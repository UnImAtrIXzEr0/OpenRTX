/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * M17 demo signal generator for the Linux emulator.
 *
 * Writes a raw 24 kHz, 16 bit baseband file holding one M17 transmission
 * (a voice stream or an SMS packet) with the callsigns, reflector, position
 * and meta text given on the command line. The emulator reads its receive
 * baseband from /tmp/baseband.raw, so feeding it such a file shows a
 * simulated reception on the emulated radio: nothing in the radio firmware
 * is changed for it.
 *
 * Usage:
 *   m17_demo_signal voice|sms -o FILE [options]
 *     --src CALL     originating station (default N0CALL)
 *     --dst CALL     destination (default ALL)
 *     --link CALL    relay (repeater/hotspot) that sends the signal: the
 *                    LSF source then holds it and the originator goes into
 *                    extended callsign data
 *     --refl NAME    reflector named in the extended callsign data
 *     --text TEXT    voice: meta text; sms: message body
 *     --pos LAT,LON  voice: position in degrees, sent as GNSS metadata
 *     --seconds S    voice: length of the transmission (default 5)
 *     --lead S       silence (low noise) before the signal (default 0.2)
 *     --tail S       silence after the signal (default 0.3)
 */

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "protocols/M17/Callsign.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/LinkSetupFrame.hpp"
#include "protocols/M17/MetaText.hpp"
#include "protocols/M17/PacketFrame.hpp"
#include "protocols/M17/PacketFramer.hpp"
#include "protocols/M17/SmsPacket.hpp"
#include "M17Signal.hpp"

using namespace M17;

struct options {
    std::string mode;
    std::string out;
    std::string src = "N0CALL";
    std::string dst = "ALL";
    std::string link;
    std::string refl;
    std::string text;
    bool hasPos = false;
    double lat = 0.0;
    double lon = 0.0;
    double seconds = 5.0;
    double lead = 0.2;
    double tail = 0.3;
};

static void usage()
{
    fprintf(stderr, "usage: m17_demo_signal voice|sms -o FILE [--src CALL] "
                    "[--dst CALL] [--link CALL] [--refl NAME] [--text TEXT] "
                    "[--pos LAT,LON] [--seconds S] [--lead S] [--tail S]\n");
}

static bool parse(int argc, char **argv, options &opt)
{
    if (argc < 2)
        return false;

    opt.mode = argv[1];
    if ((opt.mode != "voice") && (opt.mode != "sms"))
        return false;

    for (int i = 2; i < argc; i++) {
        std::string arg = argv[i];
        if ((i + 1) >= argc)
            return false;

        const char *val = argv[++i];
        if (arg == "-o")
            opt.out = val;
        else if (arg == "--src")
            opt.src = val;
        else if (arg == "--dst")
            opt.dst = val;
        else if (arg == "--link")
            opt.link = val;
        else if (arg == "--refl")
            opt.refl = val;
        else if (arg == "--text")
            opt.text = val;
        else if (arg == "--seconds")
            opt.seconds = atof(val);
        else if (arg == "--lead")
            opt.lead = atof(val);
        else if (arg == "--tail")
            opt.tail = atof(val);
        else if (arg == "--pos") {
            if (sscanf(val, "%lf,%lf", &opt.lat, &opt.lon) != 2)
                return false;
            opt.hasPos = true;
        } else
            return false;
    }

    return !opt.out.empty();
}

static LinkSetupFrame baseLsf(const options &opt, const uint8_t dataMode,
                              const uint8_t dataType)
{
    LinkSetupFrame lsf;
    lsf.clear();
    lsf.setSource(Callsign(opt.link.empty() ? opt.src : opt.link));
    lsf.setDestination(Callsign(opt.dst));

    streamType_t type;
    type.value = 0;
    type.fields.dataMode = dataMode;
    type.fields.dataType = dataType;
    lsf.setType(type);

    return lsf;
}

static void setExtendedCall(LinkSetupFrame &lsf, const options &opt)
{
    streamType_t type = lsf.getType();
    type.fields.encSubType = META_EXTD_CALLSIGN;
    lsf.setType(type);

    meta_t &meta = lsf.metadata();
    memset(&meta, 0, sizeof(meta));
    meta.extended_call_sign.call1 = Callsign(opt.src);
    if (opt.refl.empty() == false)
        meta.extended_call_sign.call2 = Callsign(opt.refl);
}

static bool relayed(const options &opt)
{
    return (opt.link.empty() == false) || (opt.refl.empty() == false);
}

/*
 * Voice stream: the LSF metadata cycles through extended callsign data,
 * position and meta text blocks, one kind per superframe, as relays do.
 */
static std::vector<frame_t> voiceFrames(const options &opt)
{
    // 40 ms per stream frame
    const size_t numFrames = std::max<size_t>(12, lround(opt.seconds / 0.04));

    std::vector<LinkSetupFrame> cycle;

    if (relayed(opt)) {
        LinkSetupFrame lsf = baseLsf(opt, DATAMODE_STREAM, DATATYPE_VOICE);
        setExtendedCall(lsf, opt);
        cycle.push_back(lsf);
    }

    if (opt.hasPos) {
        LinkSetupFrame lsf = baseLsf(opt, DATAMODE_STREAM, DATATYPE_VOICE);
        lsf.setGnssPosition(lround(opt.lat * 1e6), lround(opt.lon * 1e6),
                            GNSS_STATION_HANDHELD);
        cycle.push_back(lsf);
    }

    if (opt.text.empty() == false) {
        MetaText metaText;
        std::vector<char> txt(opt.text.begin(), opt.text.end());
        txt.push_back('\0');
        metaText.setText(txt.data());

        // One LSF per 13 character block, at most four
        size_t blocks = std::min<size_t>(4, (opt.text.size() + 12) / 13);
        for (size_t i = 0; i < blocks; i++) {
            LinkSetupFrame lsf = baseLsf(opt, DATAMODE_STREAM, DATATYPE_VOICE);
            streamType_t type = lsf.getType();
            type.fields.encSubType = META_TEXT;
            lsf.setType(type);
            metaText.getNextBlock(lsf.metadata());
            cycle.push_back(lsf);
        }
    }

    if (cycle.empty())
        cycle.push_back(baseLsf(opt, DATAMODE_STREAM, DATATYPE_VOICE));

    FrameEncoder encoder;
    std::vector<frame_t> frames(1);
    encoder.encodeLsf(cycle[0], frames.back());

    size_t next = 1;
    for (size_t i = 0; i < numFrames; i++) {
        // Codec2 3200 frame of near silence
        payload_t payload;
        payload.fill(0x00);

        bool last = (i + 1) == numFrames;
        frames.emplace_back();
        encoder.encodeStreamFrame(payload, frames.back(), last);

        if (encoder.superframeBoundary() && (cycle.size() > 1)) {
            encoder.updateLsfData(cycle[next % cycle.size()]);
            next++;
        }
    }

    frames.emplace_back();
    encoder.encodeEotFrame(frames.back());

    return frames;
}

static std::vector<frame_t> smsFrames(const options &opt)
{
    std::vector<uint8_t> data(opt.text.size() + 2);
    size_t len = smsPacket_format(opt.text.c_str(), opt.text.size(),
                                  data.data(), data.size());
    if (len == 0) {
        fprintf(stderr, "message too long\n");
        exit(1);
    }

    LinkSetupFrame lsf = baseLsf(opt, DATAMODE_PACKET, 0);
    if (relayed(opt))
        setExtendedCall(lsf, opt);

    FrameEncoder encoder;
    std::vector<frame_t> frames(1);
    encoder.encodeLsf(lsf, frames.back());

    PacketFramer framer;
    framer.init(data.data(), len);

    bool last = false;
    while (last == false) {
        PacketFrame pf;
        last = framer.nextFrame(pf);
        frames.emplace_back();
        encoder.encodePacketFrame(pf, frames.back());
    }

    frames.emplace_back();
    encoder.encodeEotFrame(frames.back());

    return frames;
}

static void appendNoise(std::vector<int16_t> &out, std::mt19937 &rng,
                        const double seconds, const float rms)
{
    std::normal_distribution<float> dist(0.0f, rms);
    size_t n = lround(seconds * 24000.0);
    for (size_t i = 0; i < n; i++)
        out.push_back(static_cast<int16_t>(dist(rng)));
}

int main(int argc, char **argv)
{
    options opt;
    if (parse(argc, argv, opt) == false) {
        usage();
        return 1;
    }

    std::vector<frame_t> frames = (opt.mode == "voice") ? voiceFrames(opt) :
                                                          smsFrames(opt);
    std::vector<int8_t> symbols = M17Signal::m17Symbols(frames);
    // Let the receive filter drain after the last symbol
    symbols.insert(symbols.end(), 48, 0);

    std::vector<int16_t> signal = M17Signal::rrcBaseband(symbols);

    std::mt19937 rng(1);
    std::vector<int16_t> out;
    appendNoise(out, rng, opt.lead, 60.0f);

    std::normal_distribution<float> carrier(0.0f, 40.0f);
    for (int16_t s : signal)
        out.push_back(static_cast<int16_t>(s + carrier(rng)));

    appendNoise(out, rng, opt.tail, 60.0f);

    FILE *fp = fopen(opt.out.c_str(), "wb");
    if (fp == nullptr) {
        perror(opt.out.c_str());
        return 1;
    }

    fwrite(out.data(), sizeof(int16_t), out.size(), fp);
    fclose(fp);

    printf("%s: %zu frames, %.2f s\n", opt.out.c_str(), frames.size(),
           out.size() / 24000.0);
    return 0;
}
