/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "M17Replay.hpp"
#include "M17Signal.hpp"
#include "rtx/OpMode_M17.hpp"

#include "core/audio_codec.h"
extern "C" {
#include "interfaces/delays.h"
}

using namespace M17;
using namespace M17Signal;

// Reference voice baseband committed in 2021: 48 kHz, 26.6 s, generated with
// a software modulator and free of noise. The recording was cut before the
// end of the transmission, so there is no end-of-stream frame to check.
static const char *const ASSET = REPLAY_ASSET_DIR "/M17_test_baseband_dc.raw";

TEST_CASE("Reference M17 voice baseband decodes through the receive chain",
          "[m17][replay]")
{
    M17Replay replay(false, false);
    REQUIRE(replay.replay(ASSET, 48000));

    const M17Replay::Counts &c = replay.counts();
    REQUIRE(c.locks == 1);
    REQUIRE(c.lsfValid == 1);
    REQUIRE(c.lsfInvalid == 0);
    REQUIRE(c.streamFrames >= 660);
    REQUIRE(c.streamMissed == 0);
}

TEST_CASE("M17 voice transmission joined late is heard at every symbol phase",
          "[m17][replay]")
{
    // Join 2 s in, after the LSF, at each sampling phase of a symbol. 615
    // frames remain; rebuilding the LSF from the LICH takes up to 12.
    for (int phase = 0; phase < 5; phase++) {
        M17Replay replay(false, false);
        REQUIRE(replay.replay(ASSET, 48000, 2.0 + phase / 24000.0));
        REQUIRE(replay.counts().streamWithLsf >= 603);
    }
}

TEST_CASE("M17 voice transmission joined late is heard past a fake packet sync",
          "[m17][replay]")
{
    // 3 s in, a frame ending in 0x75 plus the stream syncword reads as the
    // packet one. 591 frames remain; rebuilding the LSF takes up to 12.
    for (int phase = 0; phase < 5; phase++) {
        M17Replay replay(false, false);
        REQUIRE(replay.replay(ASSET, 48000, 3.0 + phase / 24000.0));

        const M17Replay::Counts &c = replay.counts();
        REQUIRE(c.locks == 1);
        REQUIRE(c.streamWithLsf >= 579);
    }
}

TEST_CASE("Reference M17 voice baseband is rejected with inverted polarity",
          "[m17][replay]")
{
    M17Replay replay(true, false);
    REQUIRE(replay.replay(ASSET, 48000));

    const M17Replay::Counts &c = replay.counts();
    REQUIRE(c.lsfValid == 0);
    REQUIRE(c.streamFrames < 10);
}

TEST_CASE("M17 replay rejects an unsupported sample rate and a missing file",
          "[m17][replay]")
{
    M17Replay replay(false, false);
    REQUIRE_FALSE(replay.replay(ASSET, 44100));
    REQUIRE_FALSE(replay.replay(REPLAY_ASSET_DIR "/does_not_exist.raw", 48000));
}

/**
 * Replay a channel through the receive chain.
 *
 * @param channel: channel to replay.
 * @return the counters of the replay.
 */
static M17Replay::Counts receive(const NoisyChannel &channel)
{
    M17Replay replay(false, false);
    replay.replay(channel.samples().data(), channel.samples().size(),
                  channel.rate());
    return replay.counts();
}

// The first clock recovery update after a lock sets the sampling point of
// the second frame; it must ignore what was heard before the lock.

TEST_CASE("M17 SMS sent after idle channel noise is received", "[m17][replay]")
{
    // 2 to 9 s of noise before each SMS.
    static constexpr uint32_t TRIALS = 24;

    for (size_t numFrames : { 4, 12 }) {
        const uint32_t seed = (numFrames == 4) ? 12300 : 22300;
        uint32_t received = 0;

        for (uint32_t trial = 0; trial < TRIALS; trial++) {
            M17NoisyChannel channel(seed + trial);
            channel.idle(2.0 + (trial % 8));
            channel.transmit(m17Symbols(smsFrames(numFrames, 'a' + trial)),
                             2 * (trial % 5));
            channel.idle(0.05);

            M17Replay::Counts c = receive(channel);
            if ((c.packetsOk == 1) && (c.packetsCrc == 0)
                && (c.packetsAborted == 0))
                received++;
        }

        CAPTURE(numFrames);
        CHECK(received == TRIALS);
    }
}

// Any noise, also the one that forms a syncword right before the start of a
// transmission: about one in a hundred was missed when the false lock hid it.
TEST_CASE("M17 SMS starting during a false lock on noise is received",
          "[m17][replay]")
{
    static constexpr uint32_t TRIALS = 600;
    uint32_t received = 0;

    for (uint32_t trial = 0; trial < TRIALS; trial++) {
        M17NoisyChannel channel(50000 + trial);
        channel.idle(0.3);
        channel.transmit(m17Symbols(smsFrames(2, 'a')), 2 * (trial % 5));
        channel.idle(0.05);

        if (receive(channel).packetsOk == 1)
            received++;
    }

    CHECK(received == TRIALS);
}

TEST_CASE("M17 SMS is received after a transmission with other symbol timing",
          "[m17][replay]")
{
    // Another 4FSK mode, 0.2 s of noise, then an SMS half a symbol off.
    static constexpr uint32_t TRIALS = 20;
    uint32_t received = 0;

    for (uint32_t trial = 0; trial < TRIALS; trial++) {
        const size_t phase = (2 * (trial % 5)) + 1;
        M17NoisyChannel channel(32300 + trial);
        channel.idle(0.1);
        channel.transmit(otherSymbols(33300 + trial, 1.0 + (trial % 4) * 0.5),
                         phase);
        channel.idle(0.2);
        channel.transmit(m17Symbols(smsFrames(4, 'a' + trial)),
                         (phase + 5) % M17NoisyChannel::SAMPLES_PER_SYMBOL);
        channel.idle(0.05);

        M17Replay::Counts c = receive(channel);
        if ((c.packetsOk == 1) && (c.packetsCrc == 0)
            && (c.packetsAborted == 0))
            received++;
    }

    REQUIRE(received == TRIALS);
}

TEST_CASE("M17 voice transmission after idle channel noise is heard whole",
          "[m17][replay]")
{
    // 2 to 9 s of noise, then every stream frame must be decoded.
    static constexpr uint32_t TRIALS = 24;
    static constexpr size_t FRAMES = 10;
    const std::vector<int8_t> symbols = m17Symbols(voiceFrames(FRAMES));
    uint32_t heard = 0;

    for (uint32_t trial = 0; trial < TRIALS; trial++) {
        M17NoisyChannel channel(42300 + trial);
        channel.idle(2.0 + (trial % 8));
        channel.transmit(symbols, 2 * (trial % 5));
        channel.idle(0.05);

        M17Replay::Counts c = receive(channel);
        if ((c.lsfValid == 1) && ((c.streamFrames - c.streamRejected) == FRAMES)
            && (c.streamMissed == 0))
            heard++;
    }

    REQUIRE(heard == TRIALS);
}

TEST_CASE("M17 voice transmission joined after idle channel noise is heard",
          "[m17][replay]")
{
    // After noise, the transmission starts 100 symbols into its sixth stream
    // frame: every frame from the seventh must be decoded.
    static constexpr uint32_t TRIALS = 24;
    static constexpr size_t FRAMES = 30;
    static constexpr size_t HEARD = FRAMES - 6;
    const std::vector<int8_t> symbols = m17Symbols(voiceFrames(FRAMES));
    const size_t join = (7 * FRAME_SYMBOLS) + 100;
    uint32_t heard = 0;

    for (uint32_t trial = 0; trial < TRIALS; trial++) {
        M17NoisyChannel channel(52400 + trial);
        channel.idle(2.0 + (trial % 8));
        channel.transmit(std::vector<int8_t>(symbols.begin() + join,
                                             symbols.end()),
                         2 * (trial % 5));
        channel.idle(0.05);

        M17Replay::Counts c = receive(channel);
        if (((c.streamFrames - c.streamRejected) == HEARD)
            && (c.streamMissed == 0))
            heard++;
    }

    REQUIRE(heard == TRIALS);
}

TEST_CASE("M17 voice goes on right after a short dropout", "[m17][replay]")
{
    // 120 ms of noise in place of the signal, at another point of the frame
    // each time: it covers three frames, or parts of four.
    // Only little noise before, to keep out false locks on it.
    static constexpr uint32_t TRIALS = 48;
    static constexpr size_t FRAMES = 60;
    static constexpr size_t LENGTH = (M17NoisyChannel::RATE * 12) / 100;
    const std::vector<int8_t> symbols = m17Symbols(voiceFrames(FRAMES));
    size_t lost = 0;

    for (uint32_t trial = 0; trial < TRIALS; trial++) {
        M17NoisyChannel channel(62500 + trial);
        channel.idle(0.06);
        channel.transmit(symbols, 2 * (trial % 5));
        channel.idle(0.05);

        M17NoisyChannel noise(63300 + trial);
        noise.idle(0.2);

        std::vector<int16_t> samples = channel.samples();
        const size_t start = M17NoisyChannel::RATE + (trial * 167);
        std::copy_n(noise.samples().begin(), LENGTH, samples.begin() + start);

        M17Replay replay(false, false);
        replay.replay(samples.data(), samples.size(), channel.rate());
        const M17Replay::Counts &c = replay.counts();

        CAPTURE(trial);
        CHECK(c.locks == 1);
        CHECK(c.lsfInvalid == 0);
        CHECK(c.streamWithLsf == c.streamFrames);
        lost += FRAMES - (c.streamFrames - c.streamRejected);
    }

    // Four frames on average are damaged, all others must be heard
    CAPTURE(lost);
    CHECK(lost <= (4 * TRIALS));
}

TEST_CASE("Encrypted M17 voice is shown but not played", "[m17][opmode]")
{
    for (uint8_t encType : { ENCRYPTION_NONE, ENCRYPTION_SCRAMBLER,
                             ENCRYPTION_AES, ENCRYPTION_OTHER }) {
        std::vector<int16_t> samples(24000 / 4, 0);
        const auto voice =
            rrcBaseband(m17Symbols(voiceFrames(25, true, encType)));
        samples.insert(samples.end(), voice.begin(), voice.end());
        samples.resize(samples.size() + (3 * 24000), 0);

        FILE *fp = fopen("/tmp/baseband.raw", "wb");
        REQUIRE(fp != nullptr);
        REQUIRE(fwrite(samples.data(), sizeof(int16_t), samples.size(), fp)
                == samples.size());
        fclose(fp);

        OpMode_M17 mode;
        rtxStatus_t status = {};
        status.opMode = OPMODE_M17;
        strcpy(status.source_address, "TE5T");
        mode.enable();

        bool played = false;
        std::string src, text;
        const long long start = getTick();
        while ((getTick() - start) < 1000) {
            mode.update(&status, false);
            played = played || codec_running();
            if (status.lsfOk) {
                src = status.M17_src;
                text = status.M17_meta_text;
            }
        }
        mode.disable();

        INFO("Encryption type " << (int)encType);
        CHECK(src == "N0CALL");
        CHECK(played == (encType == ENCRYPTION_NONE));
        CHECK((text == "Encrypted") == (encType != ENCRYPTION_NONE));
    }

    remove("/tmp/baseband.raw");
}

// Neither the EOT frame of the first station nor the LSF of the second one is
// received: only the frame numbers and the LICH tell them apart.
TEST_CASE("M17 station following another one is heard without its LSF",
          "[m17][opmode]")
{
    for (uint8_t encType : { ENCRYPTION_NONE, ENCRYPTION_AES }) {
        auto frames = voiceFrames(15, true, encType);
        frames.pop_back();
        const auto second = voiceFrames(40, true, ENCRYPTION_NONE, "TE7T");
        frames.insert(frames.end(), second.begin() + 1, second.end());

        std::vector<int16_t> samples(24000 / 4, 0);
        const auto voice = rrcBaseband(m17Symbols(frames));
        samples.insert(samples.end(), voice.begin(), voice.end());
        samples.resize(samples.size() + (3 * 24000), 0);

        FILE *fp = fopen("/tmp/baseband.raw", "wb");
        REQUIRE(fp != nullptr);
        REQUIRE(fwrite(samples.data(), sizeof(int16_t), samples.size(), fp)
                == samples.size());
        fclose(fp);

        OpMode_M17 mode;
        rtxStatus_t status = {};
        status.opMode = OPMODE_M17;
        strcpy(status.source_address, "TE5T");
        mode.enable();

        long long first = 0, last = 0;
        std::string src, text;
        const long long start = getTick();
        while ((getTick() - start) < 2800) {
            mode.update(&status, false);
            if (status.lsfOk) {
                src = status.M17_src;
                text = status.M17_meta_text;
                if (codec_running() && (src == "TE7T")) {
                    last = getTick();
                    if (first == 0)
                        first = last;
                }
            }
        }
        mode.disable();

        INFO("Encryption type of the first station " << (int)encType);
        CHECK(src == "TE7T");
        CHECK(text == "");
        // 1.6 s, less the 240 ms the LICH takes
        CHECK((last - first) >= 1200);
    }

    remove("/tmp/baseband.raw");
}

// The UI looks at the status every 100 ms, a message of one packet frame is
// over in less.
TEST_CASE("Sender of a short M17 SMS stays in the status", "[m17][opmode]")
{
    std::vector<int16_t> samples(24000 / 4, 0);
    const auto sms = rrcBaseband(m17Symbols(smsFrames(1, 'a', "TE5T")));
    samples.insert(samples.end(), sms.begin(), sms.end());
    samples.resize(samples.size() + (3 * 24000), 0);

    // Where the audio driver of the emulator takes the baseband from
    FILE *fp = fopen("/tmp/baseband.raw", "wb");
    REQUIRE(fp != nullptr);
    REQUIRE(fwrite(samples.data(), sizeof(int16_t), samples.size(), fp)
            == samples.size());
    fclose(fp);

    // For this station, for another one, and with another CAN
    for (int i = 0; i < 3; i++) {
        OpMode_M17 mode;
        rtxStatus_t status = {};
        status.opMode = OPMODE_M17;
        strcpy(status.source_address, (i == 1) ? "TE6T" : "TE5T");
        status.canRxEn = (i == 2);
        status.m17_can = 7;

        struct m17Packet pkt = {};
        struct pktDesc desc = {};
        desc.status = PKT_STATUS_SUBMITTED;
        desc.buffer = &pkt;
        desc.size = sizeof(pkt);

        mode.enable();
        REQUIRE(mode.addPacketRx(&desc) == 0);

        long long first = 0, last = 0;
        std::string src;
        const long long start = getTick();
        while ((getTick() - start) < 1500) {
            mode.update(&status, false);
            if (status.lsfOk) {
                last = getTick();
                if (first == 0)
                    first = last;
                src = status.M17_src;
            }
        }

        INFO("Case " << i);
        CHECK(src == "N0CALL");
        CHECK((last - first) >= 200);
        CHECK((last - first) < 600);
        // Only the message for this station gets into the inbox
        CHECK((desc.status == PKT_STATUS_DONE) == (i == 0));
        mode.disable();
    }

    remove("/tmp/baseband.raw");
}
