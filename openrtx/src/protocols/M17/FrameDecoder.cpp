/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "protocols/M17/Golay.hpp"
#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/Interleaver.hpp"
#include "protocols/M17/Decorrelator.hpp"
#include "protocols/M17/CodePuncturing.hpp"
#include "protocols/M17/Constants.hpp"
#include "protocols/M17/Utils.hpp"

using namespace M17;

FrameDecoder::FrameDecoder() : streamValid(false)
{
}

FrameDecoder::~FrameDecoder()
{
}

void FrameDecoder::reset()
{
    lsfSegmentMap = 0;
    lastSegment = NO_SEGMENT;
    lichStrict = false;
    lsf.clear();
    lsfFromLich.clear();
    streamFrame.clear();
    streamValid = false;
    packetFrame.clear();
    prbs.reset();
}

FrameType FrameDecoder::decodeFrame(const softFrame_t &soft,
                                    const FrameType expected)
{
    auto type = getFrameType(soft);

    // A frame of a stream or BERT transmission whose sync word was damaged
    if ((type == FrameType::UNKNOWN)
        && ((expected == FrameType::STREAM) || (expected == FrameType::BERT)))
        type = expected;

    // LICH segments only follow each other on consecutive stream frames
    if (type != FrameType::STREAM)
        lastSegment = NO_SEGMENT;

    switch (type) {
        case FrameType::LINK_SETUP:
            decodeLSF(soft);
            break;

        case FrameType::STREAM:
            decodeStream(soft);
            break;

        case FrameType::PACKET:
            decodePacket(soft);
            break;

        case FrameType::BERT:
            decodeBert(soft);
            break;

        case FrameType::EOT:
            break; // EOT conveys termination only; no payload to decode.

        default:
            break;
    }

    return type;
}

FrameType FrameDecoder::getFrameType(const softFrame_t &soft)
{
    syncw_t syncWord = {};
    for (size_t i = 0; i < SYNC_BITS; i++)
        setBit(syncWord, i, hardBit(soft[i]));

    // Preamble
    FrameType type = FrameType::PREAMBLE;
    uint8_t minDistance = hammingDistance(syncWord[0], 0x77)
                        + hammingDistance(syncWord[1], 0x77);

    // Link setup frame
    uint8_t hammDistance = hammingDistance(syncWord[0], LSF_SYNC_WORD[0])
                         + hammingDistance(syncWord[1], LSF_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::LINK_SETUP;
        minDistance = hammDistance;
    }

    // Stream frame
    hammDistance = hammingDistance(syncWord[0], STREAM_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], STREAM_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::STREAM;
        minDistance = hammDistance;
    }

    // Packet frame
    hammDistance = hammingDistance(syncWord[0], PACKET_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], PACKET_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::PACKET;
        minDistance = hammDistance;
    }

    // BERT frame
    hammDistance = hammingDistance(syncWord[0], BERT_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], BERT_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::BERT;
        minDistance = hammDistance;
    }

    // EOT frame
    hammDistance = hammingDistance(syncWord[0], EOT_SYNC_WORD[0])
                 + hammingDistance(syncWord[1], EOT_SYNC_WORD[1]);

    if (hammDistance < minDistance) {
        type = FrameType::EOT;
        minDistance = hammDistance;
    }

    // Check value of minimum hamming distance found, if exceeds the allowed
    // limit consider the frame as of unknown type.
    if (minDistance > MAX_SYNC_HAMM_DISTANCE) {
        type = FrameType::UNKNOWN;
    }

    return type;
}

uint16_t FrameDecoder::payloadBit(const softFrame_t &soft, const size_t pos)
{
    size_t index = interleavedIndex(pos, PAYLOAD_BITS);
    uint16_t value = soft[SYNC_BITS + index];

    // Decorrelating a soft bit inverts its confidence
    if (getBit(sequence, index))
        value = UINT16_MAX - value;

    return value;
}

void FrameDecoder::decodeLSF(const softFrame_t &soft)
{
    auto payload = [this, &soft](size_t pos) { return payloadBit(soft, pos); };

    std::array<uint8_t, sizeof(LinkSetupFrame)> tmp;
    viterbi.decodePunctured<PAYLOAD_BITS>(payload, tmp, LSF_PUNCTURE);
    memcpy(&lsf.data, tmp.data(), tmp.size());

    // An LSF starts a new transmission: LICH segments collected so far
    // belong to the previous one
    lsfSegmentMap = 0;
    lichStrict = false;
    lsfFromLich.clear();
}

void FrameDecoder::decodePacket(const softFrame_t &soft)
{
    auto payload = [this, &soft](size_t pos) { return payloadBit(soft, pos); };

    // Extract and decode packet data
    std::array<uint8_t, PacketFrame::FRAME_SIZE> tmp;

    viterbi.decodePunctured<PAYLOAD_BITS>(payload, tmp, PACKET_PUNCTURE);

    // Viterbi decoding of P3-punctured packets produces a 2-bit right shift:
    // encoding 26 bytes (208 bits) with flush gives 210 Viterbi steps → 420
    // coded bits, punctured by P3 to 368 bits (46 bytes). The 210-step decode
    // outputs 208 bits, leaving a 2-bit offset. Realign left 2 bits; the last
    // byte's low 2 bits become zero (spec reserved bits).
    for (size_t i = 0; i < tmp.size(); ++i) {
        uint8_t currentByte = tmp[i];
        uint8_t nextByte = (i < tmp.size() - 1) ? tmp[i + 1] : 0;

        tmp[i] = (currentByte << 2) | (nextByte >> 6);
    }

    // No error limit here: the packet CRC checked by the deframer is the
    // authority, and a frame that decoded badly ends the packet either way.
    memcpy(&packetFrame.frameData, tmp.data(), tmp.size());
}

void FrameDecoder::decodeStream(const softFrame_t &soft)
{
    std::array<uint8_t, 6> lsfSegment;
    bool decodeOk = decodeLich(lsfSegment, soft);

    if (decodeOk) {
        // Append LICH segment
        uint8_t segmentNum = lsfSegment[5];
        uint8_t segmentSize = lsfSegment.size() - 1;
        uint8_t *ptr = reinterpret_cast<uint8_t *>(&lsfFromLich.data);
        ptr += segmentNum * segmentSize;
        memcpy(ptr, lsfSegment.data(), segmentSize);

        // Only the META field may change during a stream, at superframe
        // boundaries; it is carried by segments 2 to 5. Segments taken from
        // two superframes then fail the CRC, and keep failing as the
        // collection stays out of phase. After such a failure, take the
        // META segments as one run, from segment 2 to 5 of one superframe.
        // Segments 0 and 1 (addresses, TYPE) never change.
        bool take = true;
        if (lichStrict && (segmentNum >= 2)) {
            uint8_t prevBit = 1 << (segmentNum - 1);
            bool follows = (lastSegment == (segmentNum - 1))
                        && ((lsfSegmentMap & prevBit) != 0);

            if ((segmentNum == 2) || (follows == false))
                lsfSegmentMap &= ADDRESS_SEGMENTS;

            take = (segmentNum == 2) || follows;
        }

        if (take)
            lsfSegmentMap |= 1 << segmentNum;

        lastSegment = segmentNum;

        // Check if we have received all the six LICH segments
        if (lsfSegmentMap == ALL_SEGMENTS) {
            if (lsfFromLich.valid()) {
                lsf = lsfFromLich;
                lsfSegmentMap = 0;
                lsfFromLich.clear();
            } else {
                lichStrict = true;
                lsfSegmentMap &= ADDRESS_SEGMENTS;
                if (segmentNum == 2)
                    lsfSegmentMap |= 1 << segmentNum;
            }
        }
    } else {
        lastSegment = NO_SEGMENT;
    }

    // Decode the stream data, which follows the LICH
    auto stream = [this, &soft](size_t pos) {
        return payloadBit(soft, LICH_BITS + pos);
    };

    std::array<uint8_t, sizeof(StreamFrame)> tmp;
    viterbi.decodePunctured<STREAM_BITS>(stream, tmp, DATA_PUNCTURE);

    StreamFrame decoded;
    memcpy(&decoded.frameData, tmp.data(), tmp.size());

    // Acceptance check: re-encode the decoded payload as the transmitter did
    // and count the coded bits that differ from the received hard decisions.
    // A decode from noise disagrees with many of them, a genuine frame only
    // where the channel flipped a bit.
    FrameEncoder encoder;
    std::array<uint8_t, STREAM_BITS / 8> punctured;
    encoder.encodeStreamPayload(decoded, punctured);

    uint16_t errors = 0;
    for (size_t i = 0; i < STREAM_BITS; i++) {
        bool received = hardBit(stream(i));
        if (received != getBit(punctured, i))
            errors++;
    }

    // A rejected payload is not copied, so the previous stream frame is kept.
    streamErrors = errors;
    streamValid = (errors < MAX_STREAM_BIT_ERRORS);
    if (streamValid)
        streamFrame = decoded;
}

void FrameDecoder::decodeBert(const softFrame_t &soft)
{
    // P2 leaves 369 of the 402 coded bits, the frame carries 368: the last
    // one, read by the decoder to complete its final pair, is unknown.
    auto payload = [this, &soft](size_t pos) -> uint16_t {
        if (pos >= PAYLOAD_BITS)
            return 0x7FFF;
        return payloadBit(soft, pos);
    };

    std::array<uint8_t, BERT_PAYLOAD_BYTES> decoded;
    viterbi.decodePunctured<PAYLOAD_BITS>(payload, decoded, DATA_PUNCTURE);

    // The decoder output ends with the trellis, flush bits included: the
    // 197 payload bits start at bit 3. Realign them to the buffer start.
    for (size_t i = 0; i < decoded.size(); i++) {
        uint8_t next = (i < decoded.size() - 1) ? decoded[i + 1] : 0;
        decoded[i] = (decoded[i] << 3) | (next >> 5);
    }
    decoded[BERT_PAYLOAD_BYTES - 1] &= 0xF8; // Only 197 bits are payload

    // Channel bit errors: re-encode as the transmitter did and compare with
    // the received hard decisions, as for the stream frames
    FrameEncoder encoder;
    std::array<uint8_t, PAYLOAD_BITS / 8> punctured;
    encoder.encodeBertPayload(decoded, punctured);

    uint16_t errors = 0;
    for (size_t i = 0; i < PAYLOAD_BITS; i++) {
        bool received = hardBit(payload(i));
        if (received != getBit(punctured, i))
            errors++;
    }

    bertErrors = errors;
    prbs.checkFrame(decoded.data(), BERT_BITS);
}

bool FrameDecoder::decodeLich(std::array<uint8_t, 6> &segment,
                              const softFrame_t &soft)
{
    /*
     * Extract and unpack the LICH segment contained in the frame header.
     * The LICH segment is composed of four blocks of Golay(24,12) encoded data,
     * the first 96 bits of the payload, and carries five bytes of the original
     * Link Setup Frame. The sixth byte is the segment number, allowing to
     * determine the correct position of the segment when reassembling the LSF.
     */

    segment.fill(0x00);

    size_t index = 0;
    std::array<uint16_t, LICH_BITS / LICH_BLOCKS> block;

    for (size_t i = 0; i < LICH_BLOCKS; i++) {
        for (size_t j = 0; j < block.size(); j++)
            block[j] = payloadBit(soft, block.size() * i + j);

        uint16_t decoded = golay24_softDecode(block);

        // Unrecoverable error, abort decoding
        if (decoded == 0xFFFF) {
            segment.fill(0x00);
            return false;
        }

        if (i & 1) {
            segment[index++] |= (decoded >> 8);     // upper 4 bits
            segment[index++] = (decoded & 0xFF);    // lower 8 bits
        } else {
            segment[index++] |= (decoded >> 4);     // upper 8 bits
            segment[index] = (decoded & 0x0F) << 4; // lower 4 bits
        }
    }

    // Last byte of the segment contains the segment number, shift left
    // by five when packing the LICH. The segment number must range between
    // zero and five.
    segment[5] >>= 5;

    if (segment[5] > 5)
        return false;

    return true;
}
