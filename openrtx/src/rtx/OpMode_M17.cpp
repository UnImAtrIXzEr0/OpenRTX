/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "protocols/M17/Datatypes.hpp"
#include "protocols/M17/PacketFrame.hpp"
#include "rtx/OpMode_M17.hpp"
#include "core/audio_codec.h"
#include "hwconfig.h"
#include <errno.h>
#include "core/gps.h"
#include "core/position.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "core/usb_test.h"
#include <cstring>

#ifdef PLATFORM_MOD17
#include "calibration/calibInfo_Mod17.h"
#include "interfaces/platform.h"

extern mod17Calib_t mod17CalData;
#endif

/**
 * M17 TX low shelf correction: the setting, or the host's choice in the USB
 * test mode.
 */
static bool txEqEnabled()
{
    bool on = (state.settings.m17TxEq != 0);
#ifdef CONFIG_USB_TEST
    int8_t host = usbTest_m17TxEq();
    if (host >= 0)
        on = (host != 0);
#endif
    return on;
}

/*
 * Gain on the decoded voice of received M17 calls.
 */
#ifndef CONFIG_M17_DECODE_GAIN
#define CONFIG_M17_DECODE_GAIN 1
#endif

// Equalizer setting (dB + AUDIO_EQ_ZERO) to gain in dB
static inline int8_t eqDb(const uint8_t value)
{
    return static_cast<int8_t>(value) - AUDIO_EQ_ZERO;
}

using namespace std;
using namespace M17;

// Test signal of the current transmission (enum testSignal), latched at its
// start, and the PRBS9 sequence of the BERT frames
static uint8_t txTest = TEST_OFF;
static Prbs9Generator bertSequence;

// Codec2 3200 frame encoding 20 ms of silence, as the encoder settles on it
static const uint8_t silenceFrame[8] = { 0x01, 0x00, 0x09, 0x43,
                                         0x9C, 0xE4, 0x21, 0x08 };

// Symbol patterns of the tone test signals
static const int8_t calPattern[4] = { +3, +3, -3, -3 }; // 1.2 kHz
static const int8_t outerPattern[2] = { +3, -3 };       // 2.4 kHz
static const int8_t innerPattern[2] = { +1, -1 };       // 2.4 kHz

static bool txTestIsTone()
{
    return (txTest == TEST_M17_CAL) || (txTest == TEST_M17_OUTER)
        || (txTest == TEST_M17_INNER);
}

// Receive quality for the test page, written by the RTX thread
/*
 * A transmission is requested by the PTT, unless the UI blocks it, or by a
 * host tool in test mode, which only the hard lockout blocks.
 */
static bool pttTxRequest(const rtxStatus_t *status)
{
    bool ptt = platform_getPttStatus() && (status->pttDisable == 0);
    bool host = rtx_hostPtt() && (status->txDisable == 0);
    return ptt || host;
}

static volatile struct m17RxQuality rxQuality = { false, -1, 0, 0, false, 0, 0 };
static uint32_t rxErrorBits = 0;   // Bit errors of the accepted frames
static uint32_t rxCheckedBits = 0; // Coded bits of the accepted frames

// BERT counters since power-on: the checker restarts with every new lock of
// the demodulator, which a fade causes in a long BERT transmission
static uint32_t bertBitsSum = 0;
static uint32_t bertErrorsSum = 0;
static uint32_t bertLocks = 0;
static uint32_t bertPrevBits = 0; // Checker values already added
static uint32_t bertPrevErrors = 0;
static bool bertPrevLocked = false;

void rtx_m17RxQuality(struct m17RxQuality *quality)
{
    quality->locked = rxQuality.locked;
    quality->berPermille = rxQuality.berPermille;
    quality->frames = rxQuality.frames;
    quality->badFrames = rxQuality.badFrames;
    quality->bertLocked = rxQuality.bertLocked;
    quality->bertBits = rxQuality.bertBits;
    quality->bertErrors = rxQuality.bertErrors;
    quality->bertBitsSum = bertBitsSum;
    quality->bertErrorsSum = bertErrorsSum;
    quality->bertLocks = bertLocks;
}

// Add a BERT frame: channel bit errors as for the stream frames, plus the
// errors left in the PRBS9 payload after the error correction
static void rxQualityAddBert(const FrameDecoder &decoder)
{
    rxQuality.frames = rxQuality.frames + 1;
    rxErrorBits += decoder.bertBitErrors();
    rxCheckedBits += FrameDecoder::bertCodedBits();
    rxQuality.berPermille = (int16_t)((rxErrorBits * 1000) / rxCheckedBits);

    const Prbs9Checker &prbs = decoder.bertChecker();
    rxQuality.bertLocked = prbs.isLocked();
    rxQuality.bertBits = prbs.bits();
    rxQuality.bertErrors = prbs.errors();

    // Add what the checker counted since the last frame
    uint32_t bits = prbs.bits();
    uint32_t errors = prbs.errors();
    if ((bits < bertPrevBits) || (errors < bertPrevErrors)) {
        bertPrevBits = 0;
        bertPrevErrors = 0;
    }
    bertBitsSum += bits - bertPrevBits;
    bertErrorsSum += errors - bertPrevErrors;
    bertPrevBits = bits;
    bertPrevErrors = errors;

    if (prbs.isLocked() && (bertPrevLocked == false))
        bertLocks++;
    bertPrevLocked = prbs.isLocked();
}

// The decoder and its BERT checker were reset: count from zero again
static void bertSumRestart()
{
    bertPrevBits = 0;
    bertPrevErrors = 0;
    bertPrevLocked = false;
}

// Add a decoded stream frame to the receive quality of this transmission
static void rxQualityAddFrame(const FrameDecoder &decoder)
{
    rxQuality.frames = rxQuality.frames + 1;
    if (decoder.streamFrameValid() == false) {
        rxQuality.badFrames = rxQuality.badFrames + 1;
        return;
    }

    rxErrorBits += decoder.streamBitErrors();
    rxCheckedBits += FrameDecoder::streamBits();
    rxQuality.berPermille = (int16_t)((rxErrorBits * 1000) / rxCheckedBits);
}

static inline void setPktError(struct pktDesc *pkt, int error)
{
    if (!pkt)
        return;

    pkt->res = error;
    pkt->status = PKT_STATUS_ERROR;
}

OpMode_M17::OpMode_M17() :
    startRx(false), startTx(false), locked(false), dataValid(false),
    extendedCall(false), rxFrameSeen(false), streamEnded(false),
    lastRxType(FrameType::UNKNOWN), invertTxPhase(false), invertRxPhase(false),
    txLateBlocks(0), txDroppedFrames(0), txOverdrivenFrames(0), txClipTicks(0),
    rxUnderruns(0), rxDroppedFrames(0), rxGlitchTicks(0), currRxPkt(nullptr),
    currTxPkt(nullptr), csmaStart(0), csmaSlot(0), csmaRand(0x4D3137)
{
}

OpMode_M17::~OpMode_M17()
{
    disable();
}

void OpMode_M17::enable()
{
    codec_init();
    modulator.init();
    demodulator.init();
    locked = false;
    dataValid = false;
    extendedCall = false;
    pktShown = false;
    pktShownOld = false;
    startRx = true;
    startTx = false;
    pktDeframer.reset();
    cancelPackets();
}

void OpMode_M17::disable()
{
    startRx = false;
    startTx = false;
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    codec_terminate();
    radio_disableRtx();
    modulator.terminate();
    demodulator.terminate();
    cancelPackets();
    rxQuality.locked = false;
}

void OpMode_M17::update(rtxStatus_t *const status, const bool newCfg)
{
    (void)newCfg;
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    //
    // Invert TX phase for all MDx models.
    // Invert RX phase for MD-3x0 VHF and MD-UV3x0 radios.
    //
    const hwInfo_t *hwinfo = platform_getHwInfo();
    invertTxPhase = true;
    if (hwinfo->vhf_band == 1)
        invertRxPhase = true;
    else
        invertRxPhase = false;
#elif defined(PLATFORM_MOD17)
    //
    // Get phase inversion settings from calibration.
    //
    invertTxPhase = (mod17CalData.bb_tx_invert == 1) ? true : false;
    invertRxPhase = (mod17CalData.bb_rx_invert == 1) ? true : false;
#elif defined(PLATFORM_CS7000) || defined(PLATFORM_CS7000P)
    invertTxPhase = true;
#elif defined(PLATFORM_DM1701)
    invertTxPhase = true;
    invertRxPhase = true;
#endif

    // A modem change takes effect at once: receive again from the new source
    if (status->m17Chip != chipModem) {
        chipModem = status->m17Chip;
        if (status->opStatus == RX) {
            demodulator.stopBasebandSampling();
            codec_stop(rxAudioPath);
            audioPath_release(rxAudioPath);
            rxClearTransmission(status);
            locked = false;
            startRx = true;
            status->opStatus = OFF;
        }
    }

    // Main FSM logic
    switch (status->opStatus) {
        case OFF:
            offState(status);
            break;

        case RX:
            rxState(status);
            break;

        case TX:
            if (currTxPkt != nullptr)
                txPacketState(status);
            else
                txState(status);
            break;

        default:
            break;
    }

    // Led control logic
    switch (status->opStatus) {
        case RX: {
            // Diagnostics: show green and red (orange) for about half a
            // second when the voice decoder ran out of frames in the middle
            // of a stream, or had to drop a frame because its queue was full.
            // Both cut 20ms of the received speech. The counters restart from
            // zero each time the decoder starts.
            uint32_t underruns = codec_underruns();
            uint32_t dropped = codec_droppedFrames();

            if ((underruns < rxUnderruns) || (dropped < rxDroppedFrames)) {
                rxUnderruns = underruns;
                rxDroppedFrames = dropped;
            }

            if ((underruns != rxUnderruns) || (dropped != rxDroppedFrames)) {
#ifdef CONFIG_USB_TEST
                usbTest_countM17Glitches(underruns - rxUnderruns, 0);
#endif
                rxUnderruns = underruns;
                rxDroppedFrames = dropped;
                rxGlitchTicks = 25;
            }

            if (rxGlitchTicks > 0) {
                platform_ledOn(GREEN);
                platform_ledOn(RED);
                rxGlitchTicks--;
            } else {
                platform_ledOff(RED);
                // Idle: only the LED heartbeat, if enabled
                if (dataValid || rtx_ledHeartbeat())
                    platform_ledOn(GREEN);
                else
                    platform_ledOff(GREEN);
            }
            break;
        }

        case TX:
            // Yellow (green and red) for about one second after the mic was
            // strongly overdriven, see txState(); red alone otherwise, also
            // for loud speech that the soft limiter only shapes.
            if (txClipTicks > 0) {
                platform_ledOn(GREEN);
                platform_ledOn(RED);
            } else {
                platform_ledOff(GREEN);
                platform_ledOn(RED);
            }

            if (txClipTicks > 0)
                txClipTicks--;
            break;

        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }
}

int OpMode_M17::addPacketRx(struct pktDesc *packet)
{
    if ((packet->buffer == NULL) || (packet->size < M17_PKT_HEADER))
        return -EINVAL;

    int ret = rxPktQueue.tryPush(packet);
    if (ret != 0)
        return -EAGAIN;
    return 0;
}

int OpMode_M17::addPacketTx(struct pktDesc *packet)
{
    if ((packet->buffer == NULL) || (packet->size < M17_PKT_HEADER))
        return -EINVAL;

    struct pktDesc *expected = nullptr;
    if (!currTxPkt.compare_exchange_strong(expected, packet,
                                           std::memory_order_acq_rel,
                                           std::memory_order_relaxed))
        return -EBUSY;
    return 0;
}

void OpMode_M17::offState(rtxStatus_t *const status)
{
    radio_disableRtx();

    codec_stop(txAudioPath);
    audioPath_release(txAudioPath);

    if (startRx) {
        status->opStatus = RX;
        return;
    }

    if (pttTxRequest(status) && (txFailed == false)) {
        startTx = true;
        status->opStatus = TX;
        return;
    }

    if (currTxPkt != nullptr) {
        // Packet TX bypasses pttDisable (caller authorization via addPacketTx()
        // is sufficient), but the hard RF lockout must still be respected.
        if (status->txDisable) {
            struct pktDesc *pkt = currTxPkt.load(std::memory_order_acquire);
            setPktError(pkt, -EPERM);
            currTxPkt.store(nullptr, std::memory_order_release);
            startRx = true;
            return;
        }
        startTx = false;
        status->opStatus = TX;
        return;
    }

    // Nothing to transmit: go back to reception. Without this, the radio
    // stayed off, and deaf, after the PTT had been pressed while it was
    // blocked (transmit time limit reached, RX only channel, menu open)
    // until the next transmission.
    startRx = true;

    // Sleep for 30ms if there is nothing else to do in order to prevent the
    // rtx thread looping endlessly and locking up all the other tasks
    sleepFor(0, 30);
}

void OpMode_M17::rxState(rtxStatus_t *const status)
{
    if (startRx) {
        demodulator.startBasebandSampling();

        radio_enableRx();

        startRx = false;
    }

    bool newData = demodulator.update(invertRxPhase);
    bool lock = demodulator.isLocked();

    // Reset frame decoder when transitioning from unlocked to locked state.
    if ((lock == true) && (locked == false)) {
        // A new transmission opens its own audio path: end a held one
        codec_stop(rxAudioPath);
        audioPath_release(rxAudioPath);

        decoder.reset();
        bertSumRestart();
        locked = lock;
        rxFrameSeen = false;
        pktShownOld = pktShown;
        streamEnded = false;
        lastRxType = FrameType::UNKNOWN;
        rxConceal.reset();
        rxQualityRestart();
    }

    if (locked) {
        // Process new data
        if (newData) {
            // The demodulator keeps the frame timing through a fade: a frame
            // whose sync word is damaged, in a stream or BERT transmission,
            // is decoded as one more frame of it
            auto type = decoder.decodeFrame(demodulator.getSoftFrame(),
                                            lastRxType);
            bool cont = (type == FrameType::STREAM)
                     || (type == FrameType::BERT);
            lastRxType = cont ? type : FrameType::UNKNOWN;

            // A new LSF ends the stream received so far (M17 spec, stream
            // mode), as when a station follows another one without its EOT
            // frame being received: the data of the previous one must not
            // be kept, such as its extended callsign. The LSF can be lost as
            // well: the source is then known once the LICH told it.
            const bool newStream = rxNewStream(type);
            if (newStream)
                decoder.clearLsf();
            if (newStream || ((type == FrameType::LINK_SETUP) && rxFrameSeen)) {
                codec_stop(rxAudioPath);
                audioPath_release(rxAudioPath);
                rxClearTransmission(status);
                rxQualityRestart();
                streamEnded = false;
                rxConceal.reset();
            }

            rxFrameSeen = true;
            if (type == FrameType::STREAM)
                rxQualityAddFrame(decoder);
            else if (type == FrameType::BERT)
                rxQualityAddBert(decoder);
            auto lsf = decoder.getLsf();
            const bool lsfValid = lsf.valid();

            // Another transmission replaces a packet still shown, a false
            // lock on noise does not
            if (lsfValid && pktShownOld) {
                rxClearTransmission(status);
                pktShown = false;
                pktShownOld = false;
            }

            if (lsfValid || (pktShownOld == false))
                status->lsfOk = lsfValid;

            if (lsfValid) {
                dataValid = true;

                // Retrieve stream source and destination data
                Callsign dst = lsf.getDestination();
                Callsign src = lsf.getSource();
                strncpy(status->M17_dst, dst, 10);

                // Copy source callsign (may be overridden for extended callsigns).
                // Once extended callsign data was seen in this stream keep its
                // originator: relays may alternate it with META text, and the
                // source field then only holds the relay callsign.
                if (extendedCall == false)
                    strncpy(status->M17_src, src, 10);

                // Retrieve extended callsign data
                streamType_t streamType = lsf.getType();

                if (lsf.isEncrypted()) {
                    // The META field holds cryptographic data: use the line
                    // of the meta text to tell why nothing is heard
                    strncpy(status->M17_meta_text, "Encrypted",
                            sizeof(status->M17_meta_text) - 1);
                } else {
                    meta_t &meta = lsf.metadata();

                    switch (streamType.fields.encSubType) {
                        case META_EXTD_CALLSIGN: {
                            Callsign exCall1(meta.extended_call_sign.call1);
                            // The first callsign is always present (M17 spec).
                            // MMDVMHost sends it all-zero when a network
                            // stream ends during an RF one: keep the callsign
                            // already known
                            if (exCall1 == Callsign())
                                break;

                            extendedCall = true;
                            Callsign exCall2(meta.extended_call_sign.call2);

                            // The source callsign only contains the last link when
                            // receiving extended callsign data: store the first
                            // extended callsign in M17_src.
                            strncpy(status->M17_src, exCall1, 10);
                            // An all-zero second callsign means none was
                            // sent (MMDVMHost RF repeats): no reflector
                            if (exCall2 == Callsign())
                                status->M17_refl[0] = '\0';
                            else
                                strncpy(status->M17_refl, exCall2, 10);
                            strncpy(status->M17_link, src, 10);
                            break;
                        }
                        case META_GNSS: {
                            int32_t lat;
                            int32_t lon;
                            if (lsf.getGnssPosition(lat, lon)) {
                                status->M17_lat = lat;
                                status->M17_lon = lon;
                                status->M17_gnssValid = true;
                            }
                            break;
                        }
                        case META_TEXT: {
                            metaText.addBlock(meta);
                            const char *txt = metaText.getText();
                            if (txt != nullptr)
                                strncpy(status->M17_meta_text, txt,
                                        sizeof(status->M17_meta_text) - 1);
                            break;
                        }
                        default:
                            // M17_src already set above
                            break;
                    }
                }
                // Check CAN on RX, if enabled.
                // If check is disabled, force match to true.
                bool canMatch = (streamType.fields.CAN == status->m17_can)
                             || (status->canRxEn == false);

                // Check if the destination callsign of the incoming transmission
                // matches with ours. A transmission to a reflector is meant
                // for everybody listening to it: a repeater sends it out again
                // with the reflector still as destination
                bool callMatch = (Callsign(status->source_address) == dst)
                              || dst.isSpecial() || dst.isReflector();

                // Open audio path only for stream frames of a voice stream
                // (M17 spec: Data, Voice+Data and encrypted streams are not
                // played as plain 3200 bit/s voice) with matching
                // CAN/callsign, and only on one whose payload was decoded: a
                // rejected frame repeats the previous one, and before the
                // first accepted frame there is none to repeat.
                uint8_t pthSts = audioPath_getStatus(rxAudioPath);

                // The LICH may tell only now that another transmission, not
                // to be played, followed the one heard so far
                if ((pthSts == PATH_OPEN) && (lsf.isVoiceStream() == false)) {
                    codec_stop(rxAudioPath);
                    audioPath_release(rxAudioPath);
                    pthSts = PATH_CLOSED;
                }

                if ((pthSts == PATH_CLOSED) && (streamEnded == false)
                    && lsf.isVoiceStream() && (canMatch == true)
                    && (callMatch == true) && (type == FrameType::STREAM)
                    && decoder.streamFrameValid()) {
                    rxAudioPath = audioPath_request(SOURCE_MCU, SINK_SPK,
                                                    PRIO_RX);
                    pthSts = audioPath_getStatus(rxAudioPath);
                }

                // Extract audio data and sent it to codec, up to the frame
                // marked as the last one of the stream: what follows until
                // the EOT frame or the loss of the lock is not played
                if ((type == FrameType::STREAM) && (pthSts == PATH_OPEN)
                    && (streamEnded == false)) {
                    // (re)start codec2 module if not already up
                    if (codec_running() == false) {
                        codec_setRxConfig(state.settings.m17RxLevel,
                                          eqDb(state.settings.m17RxBass),
                                          eqDb(state.settings.m17RxTreble));
                        codec_startDecode(rxAudioPath, CONFIG_M17_DECODE_GAIN,
                                          true);
                    }

                    // A frame that could not be decoded is replaced by the
                    // previous one, then by silence (M17 spec, lost frames):
                    // the decoder keeps its timing without repeating a
                    // syllable through a whole fade
                    StreamFrame sf = decoder.getStreamFrame();
                    auto action = rxConceal.next(decoder.streamFrameValid());
                    bool silent = (action == VoiceConcealment::Action::SILENCE);
                    codec_pushFrame(silent ? silenceFrame : sf.data(), false);
                    codec_pushFrame(silent ? silenceFrame : sf.data() + 8,
                                    false);
                }

                // The stream ends at the frame whose frame number has its
                // most significant bit set (M17 spec, stream mode). Only an
                // accepted frame counts: a rejected one repeats the previous.
                if ((type == FrameType::STREAM) && decoder.streamFrameValid()) {
                    StreamFrame sf = decoder.getStreamFrame();
                    if (sf.isLastFrame())
                        streamEnded = true;
                }

                // Keep the sender in the status after the packet, whoever it
                // is for: see below, where the lock is lost
                if (type == FrameType::PACKET) {
                    pktShown = true;
                    pktShownTick = getTick();
                }

                // Handle incoming packet frame; CAN and callsign filters apply.
                // Packet mode has no encryption: a packet marked as encrypted
                // is discarded (M17 spec)
                if ((type == FrameType::PACKET) && canMatch && callMatch
                    && (lsf.isEncrypted() == false)) {
                    PacketFrame pf = decoder.getPacketFrame();

                    // Claim an RX descriptor on the first frame of
                    // a new packet (currRxPkt == nullptr means idle).
                    if (currRxPkt == nullptr) {
                        if (rxPktQueue.tryPop(currRxPkt) != 0)
                            currRxPkt = nullptr;
                        if (currRxPkt != nullptr) {
                            struct m17Packet *packet =
                                static_cast<struct m17Packet *>(
                                    currRxPkt->buffer);
                            pktDeframer.init(packet->payload,
                                             currRxPkt->size - M17_PKT_HEADER);
                        } else {
                            pktDeframer.reset();
                        }
                    }

                    auto result = pktDeframer.pushFrame(pf);

                    if (result == DeframerResult::COMPLETE) {
                        if (currRxPkt != nullptr) {
                            struct m17Packet *packet =
                                static_cast<struct m17Packet *>(
                                    currRxPkt->buffer);
                            Callsign dst = lsf.getDestination();
                            Callsign src = lsf.getSource();
                            strncpy(packet->dst, dst, 10);
                            strncpy(packet->src, src, 10);
                            // Reflector named by the gateway that relayed
                            // the packet (extended callsign data), if any
                            if (extendedCall)
                                strncpy(packet->via, status->M17_refl, 10);
                            else
                                packet->via[0] = '\0';
                            packet->via[9] = '\0';
                            currRxPkt->res = (ssize_t)pktDeframer.length();
                            currRxPkt->status = PKT_STATUS_DONE;
                            currRxPkt = nullptr;
                        }
                    } else if (result != DeframerResult::IN_PROGRESS) {
                        // Any error: abort reassembly
                        if (currRxPkt != nullptr) {
                            setPktError(currRxPkt, -EIO);
                            currRxPkt = nullptr;
                        }
                    }
                }
            }
        }
    }

    locked = lock;
    rxQuality.locked = lock;

    // Leave RX to transmit: on PTT, unless it is blocked, or for a packet
    // once the channel is free
    bool pttTx = pttTxRequest(status);
    if (pttTx == false)
        txFailed = false;
    else if (txFailed)
        pttTx = false;

    bool pktTx = false;
    if ((pttTx == false) && (currTxPkt != nullptr)) {
        pktTx = pktChannelAccess(lock);
        if ((pktTx == false) && (csmaStart != 0)
            && ((getTick() - csmaStart) > CSMA_TIMEOUT_MS)) {
            pktTxAbort(-EBUSY);
        }
    }

    bool shouldExit = pttTx || pktTx;
    if (shouldExit) {
        demodulator.stopBasebandSampling();
        locked = false;
        status->opStatus = OFF;
    }

    // Force invalidation of LSF data as soon as lock is lost (for whatever
    // cause), except after a packet: a short one is over before the UI, which
    // looks every 100 ms, has seen who sent it
    if (pktShown
        && (shouldExit || ((getTick() - pktShownTick) >= PKT_SHOWN_MS))) {
        pktShown = false;
        pktShownOld = false;
    }

    if (locked == false) {
        if (pktShown) {
            dataValid = false;
            extendedCall = false;
        } else {
            rxClearTransmission(status);
        }

        // Let the codec play the audio already queued, unless leaving RX
        if ((status->opStatus != RX) || codec_queueEmpty(rxAudioPath)) {
            codec_stop(rxAudioPath);
            audioPath_release(rxAudioPath);
        }
    }
}

bool OpMode_M17::rxNewStream(const FrameType type)
{
    if ((streamEnded == false) || (type != FrameType::STREAM)
        || (decoder.streamFrameValid() == false)) {
        nextFrameNum = -1;
        return false;
    }

    StreamFrame sf = decoder.getStreamFrame();
    if (sf.isLastFrame()) {
        nextFrameNum = -1;
        return false;
    }

    const int32_t num = sf.getFrameNumber();
    const bool continued = (num == nextFrameNum);
    nextFrameNum = num + 1;
    return continued;
}

void OpMode_M17::rxClearTransmission(rtxStatus_t *const status)
{
    status->lsfOk = false;
    dataValid = false;
    extendedCall = false;
    status->M17_meta_text[0] = '\0';
    status->M17_link[0] = '\0';
    status->M17_refl[0] = '\0';
    status->M17_gnssValid = false;

    metaText.reset();

    // A packet cut short can no longer complete: hand its descriptor back
    if (currRxPkt != nullptr) {
        setPktError(currRxPkt, -EIO);
        currRxPkt = nullptr;
    }
}

void OpMode_M17::rxQualityRestart()
{
    // New transmission: measure its receive quality from scratch
    rxQuality.berPermille = -1;
    rxQuality.frames = 0;
    rxQuality.badFrames = 0;
    rxQuality.bertLocked = false;
    rxQuality.bertBits = 0;
    rxQuality.bertErrors = 0;
    rxErrorBits = 0;
    rxCheckedBits = 0;
}

void OpMode_M17::txState(rtxStatus_t *const status)
{
    frame_t m17Frame;

    if (startTx) {
        startTx = false;

        LinkSetupFrame lsf;

        lsf.clear();
        lsf.setSource(status->source_address);

        Callsign dst(status->destination_address);
        if (!dst.isEmpty())
            lsf.setDestination(dst);

        streamType_t type;
        type.value = 0; // Unused and reserved bits shall be zero
        type.fields.dataMode = DATAMODE_STREAM; // Stream
        type.fields.dataType = DATATYPE_VOICE;  // Voice data
        type.fields.CAN = status->m17_can;      // Channel access number

        lsf.setType(type);

        if ((strlen(state.channel.M17_meta_text) > 0)
            && (strcmp(state.channel.M17_meta_text, "_") != 0)) {
            metaText.setText(state.channel.M17_meta_text);
            setMetaText(lsf);
        }

        if (ownPositionEnabled()) {
            setOwnPosition(lsf);
            gpsTimer = 0;
        }

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_MCU, PRIO_TX);
        codec_setMicConfig(settings_m17MicDb(&state.settings),
                           state.settings.m17MicFilter,
                           eqDb(state.settings.m17TxBass),
                           eqDb(state.settings.m17TxTreble));
#ifdef CONFIG_M17_CHIP_MIC
        const bool chipMic = status->m17Chip && status->m17ChipMic;
        codec_setMicSourceLevel(chipMic ? M17_CHIP_MIC_LEVEL_DB : 0);
#else
        const bool chipMic = false;
#endif
        if (chipMic == false)
            codec_startEncode(txAudioPath);

        // Start the baseband output, idling at its center value, before
        // keying the transmitter: the step from the idle output pin to the
        // center level then settles while the carrier is still off, instead
        // of being transmitted as a slowly decaying frequency offset at the
        // start of the preamble.
        // Test signals: the tones replace LSF and stream frames. A BERT
        // transmission has no LSF: its preamble, of the BERT polarity, is
        // followed by the first BERT frame (M17 spec, BERT mode). The
        // preamble then lasts one block more, to keep the 200ms of preamble
        // and LSF the encoder queue below is timed for.
        txTest = testSignalIsM17(status->testSignal) ?
                     status->testSignal :
                     static_cast<uint8_t>(TEST_OFF);
        bertSequence.reset();
        bool bert = (txTest == TEST_M17_BERT);

        // The baseband chip takes symbols, and its own mapping is the right
        // phase: the inversion is for the analog path
        modulator.outputSymbols(status->m17Chip);
        modulator.invertPhase(invertTxPhase && (status->m17Chip == false));
        modulator.setTxEq(txEqEnabled());
        if (modulator.start() == false) {
            // Nothing to send: do not key the transmitter
            txFailed = true;
            startRx = true;
            status->opStatus = OFF;
            return;
        }

        // The baseband chip's codec clocks its samples out by itself: start
        // on it only after the chip was set up to send, which writes its I2S
        // mode register
        if (chipMic)
            codec_startEncode(txAudioPath);

        radio_enableTx();
        modulator.sendPreamble(bert ? 5 : 4, bert);

        if ((txTestIsTone() == false) && (bert == false))
            modulator.sendFrame(m17Frame);

        // The encoder ran during the 200ms of preamble and LSF, filling its
        // four frame queue. From here on two frames are taken every 40ms,
        // just after a baseband block boundary, while the encoder adds one
        // every 20ms on the same timebase. Taken from a full queue, a frame
        // added a little early, by scheduling jitter, finds the queue still
        // full and the oldest one is dropped. Drop one now instead, so the
        // queue holds three frames at each boundary: one frame of margin
        // against both early and late encoder output.
        uint8_t discard[8];
        codec_popFrame(discard, false);

        // Count glitches from here on: the encoder queue overflowed during
        // the 200ms of preamble and LSF, but those frames never reach the air
        txLateBlocks = modulator.lateBlocks();
        txDroppedFrames = codec_droppedFrames();
        txOverdrivenFrames = codec_overdrivenFrames();
        txClipTicks = 0;
    }

    // The output has died: without this the loop would no longer wait for
    // anything, with the transmitter on. The PTT has to be released first
    // before it starts again.
    if (modulator.stalled()) {
        modulator.stop();
        txFailed = true;
        startRx = true;
        status->opStatus = OFF;
        return;
    }

    payload_t dataFrame;
    bool lastFrame = false;

    // Wait until there are 16 bytes of compressed speech, then send them
    // Without an encoder, e.g. when its microphone stream failed, send silence:
    // the transmission then still ends with the PTT
    for (size_t i = 0; i < 16; i += 8) {
        if (codec_popFrame(dataFrame.data() + i, true) < 0) {
            memcpy(dataFrame.data() + i, silenceFrame, 8);
#ifdef CONFIG_USB_TEST
            usbTest_countM17MicLost();
#endif
        }
    }

    // TX ends on PTT release or on a hard lockout (transmit time limit)
    bool pttAny = platform_getPttStatus() || rtx_hostPtt();
    if ((pttAny == false) || status->txDisable) {
        lastFrame = true;
        startRx = true;
        status->opStatus = OFF;
#ifdef CONFIG_USB_TEST
        usbTest_countM17Glitches(0, modulator.lateBlocks() - txLateBlocks);
#endif
    }

    if (txTestIsTone()) {
        if (txTest == TEST_M17_CAL)
            modulator.sendPattern(calPattern, 4);
        else if (txTest == TEST_M17_OUTER)
            modulator.sendPattern(outerPattern, 2);
        else
            modulator.sendPattern(innerPattern, 2);

        if (lastFrame)
            modulator.stop();

        return;
    }

    if (txTest == TEST_M17_BERT) {
        encoder.encodeBertFrame(bertSequence, m17Frame);
        modulator.sendFrame(m17Frame);

        if (lastFrame) {
            encoder.encodeEotFrame(m17Frame);
            modulator.sendFrame(m17Frame);
            modulator.stop();
        }

        return;
    }

    if (txTest == TEST_M17_MUTE) {
        memcpy(dataFrame.data(), silenceFrame, 8);
        memcpy(dataFrame.data() + 8, silenceFrame, 8);
    }

    encoder.encodeStreamFrame(dataFrame, m17Frame, lastFrame);
    modulator.sendFrame(m17Frame);

    // Signal strong mic overdrive on the LED
    uint32_t overdriven = codec_overdrivenFrames();
    if (overdriven != txOverdrivenFrames) {
        txOverdrivenFrames = overdriven;
        txClipTicks = 25;
    }

    // After encoding a stream frame the encoder advances its LICH counter.
    // When it wraps back to zero a new superframe begins and the encoder
    // will accept an updated LSF.  Schedule the next meta-text block or
    // GPS update at this boundary so the new data is transmitted during
    // the upcoming superframe.
    if (encoder.superframeBoundary()) {
        if ((strlen(state.channel.M17_meta_text) > 0)
            && (strcmp(state.channel.M17_meta_text, "_") != 0)) {
            auto lsf = encoder.getCurrentLsf();
            setMetaText(lsf);
            encoder.updateLsfData(lsf);
        }

        if (ownPositionEnabled()) {
            gpsTimer++;

            if (gpsTimer >= GPS_UPDATE_TICKS) {
                auto lsf = encoder.getCurrentLsf();
                setOwnPosition(lsf);
                encoder.updateLsfData(lsf);
                gpsTimer = 0;
            }
        }
    }

    if (lastFrame) {
        encoder.encodeEotFrame(m17Frame);
        modulator.sendFrame(m17Frame);
        modulator.stop();
    }
}

bool OpMode_M17::pktChannelAccess(const bool busy)
{
    long long now = getTick();

    if (csmaStart == 0) {
        csmaStart = now;
        csmaSlot = now;
    }

    if (now < csmaSlot)
        return false;

    csmaSlot = now + CSMA_SLOT_MS;

    if (busy)
        return false;

    // Transmit in this slot with probability 1/4
    csmaRand = (csmaRand * 1103515245u) + 12345u + (uint32_t)now;
    if (((csmaRand >> 16) & 0x03) != 0)
        return false;

    csmaStart = 0;
    return true;
}

void OpMode_M17::pktTxAbort(const int error)
{
    struct pktDesc *pkt = currTxPkt.load(std::memory_order_acquire);
    if (pkt != nullptr)
        setPktError(pkt, error);

    currTxPkt.store(nullptr, std::memory_order_release);
    csmaStart = 0;
}

void OpMode_M17::txPacketState(rtxStatus_t *const status)
{
    frame_t m17Frame;
    struct pktDesc *pkt = currTxPkt.load(std::memory_order_acquire);

    // Phase 0: initialise and transmit preamble + LSF
    if (!pktTxStarted) {
        struct m17Packet *packet = static_cast<struct m17Packet *>(pkt->buffer);
        size_t payloadLen = pkt->size - M17_PKT_HEADER;

        if (!pktFramer.init(packet->payload, payloadLen)) {
            setPktError(pkt, -EINVAL);
            currTxPkt.store(nullptr, std::memory_order_release);
            startRx = true;
            status->opStatus = OFF;
            return;
        }

        // Build Link Setup Frame
        LinkSetupFrame lsf;
        lsf.clear();
        lsf.setSource(packet->src);

        Callsign dst(packet->dst);
        if (!dst.isEmpty())
            lsf.setDestination(dst);

        streamType_t type;
        type.value = 0; // Unused and reserved bits shall be zero
        type.fields.dataMode = DATAMODE_PACKET;
        // The Data Type field is reserved in Packet Mode
        type.fields.dataType = 0;
        type.fields.CAN = status->m17_can;
        lsf.setType(type);

        encoder.reset();
        encoder.encodeLsf(lsf, m17Frame);

        // Baseband output first, as for voice: see txState()
        // The baseband chip takes symbols, and its own mapping is the right
        // phase: the inversion is for the analog path
        modulator.outputSymbols(status->m17Chip);
        modulator.invertPhase(invertTxPhase && (status->m17Chip == false));
        modulator.setTxEq(txEqEnabled());
        if (modulator.start() == false) {
            setPktError(pkt, -EIO);
            currTxPkt.store(nullptr, std::memory_order_release);
            startRx = true;
            status->opStatus = OFF;
            return;
        }
        radio_enableTx();
        // A packet is short, often a single frame right after the LSF:
        // a longer preamble lets the transmitter frequency and the power
        // amplifier settle, and the receiver lock, before it starts. A
        // voice stream can afford to lose its first frames, a packet can
        // not lose a single bit.
        modulator.sendPreamble(PKT_PREAMBLE_BLOCKS);
        modulator.sendFrame(m17Frame);

        pktTxStarted = true;
        pktTxLastSent = false;
        return;
    }

    // The output has died: the packet did not go out
    if (modulator.stalled()) {
        modulator.stop();
        setPktError(pkt, -EIO);
        currTxPkt.store(nullptr, std::memory_order_release);
        pktTxStarted = false;
        pktTxLastSent = false;
        startRx = true;
        status->opStatus = OFF;
        return;
    }

    // Phase 2: last packet frame was already sent — send EOT and clean up
    if (pktTxLastSent) {
        encoder.encodeEotFrame(m17Frame);
        modulator.sendFrame(m17Frame);
        modulator.stop();

        pkt->res = (ssize_t)(pkt->size - M17_PKT_HEADER);
        pkt->status = PKT_STATUS_DONE;
        currTxPkt.store(nullptr, std::memory_order_release);
        pktTxStarted = false;
        pktTxLastSent = false;

        startRx = true;
        status->opStatus = OFF;
        return;
    }

    // Phase 1: send one packet frame per tick
    PacketFrame pf;
    bool isLast = pktFramer.nextFrame(pf);
    encoder.encodePacketFrame(pf, m17Frame);
    modulator.sendFrame(m17Frame);
    if (isLast)
        pktTxLastSent = true;
}

void OpMode_M17::cancelPackets()
{
    struct pktDesc *pkt;

    setPktError(currRxPkt, -ECANCELED);
    currRxPkt = nullptr;

    int ret;
    do {
        ret = rxPktQueue.tryPop(pkt);
        if (ret == 0)
            setPktError(pkt, -ECANCELED);
    } while (ret != -EAGAIN);

    pkt = currTxPkt.exchange(nullptr, std::memory_order_acq_rel);
    setPktError(pkt, -ECANCELED);

    pktTxStarted = false;
    pktTxLastSent = false;
    csmaStart = 0;
}

void OpMode_M17::setMetaText(M17::LinkSetupFrame &lsf)
{
    // A position sent before leaves the meta type set to GNSS
    streamType_t type = lsf.getType();
    type.fields.encSubType = META_TEXT;
    lsf.setType(type);

    metaText.getNextBlock(lsf.metadata());
}

bool OpMode_M17::ownPositionEnabled() const
{
    if (state.gpsDetected && state.settings.gps_enabled)
        return true;

    return (state.settings.m17SendLocator != 0)
        && (state.settings.locator[0] != '\0');
}

void OpMode_M17::setOwnPosition(M17::LinkSetupFrame &lsf)
{
    if ((state.settings.gps_enabled)
        && (state.gps_data.fix_type >= FIX_TYPE_2D)) {
        lsf.setGnssData(&state.gps_data, GNSS_STATION_HANDHELD);
        return;
    }

    if (state.settings.m17SendLocator == 0)
        return;

    int32_t lat;
    int32_t lon;
    if (position_fromLocator(state.settings.locator, &lat, &lon) == 0)
        lsf.setGnssPosition(lat, lon, GNSS_STATION_HANDHELD);
}
