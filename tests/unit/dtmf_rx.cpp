/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * DTMF decoder (rtx/dtmf_rx.h) on a simulated 12 bit ADC at 8 kHz: all
 * digits with twist, short digits, frequency error, noise, speech, level,
 * interruptions, and the way OpMode_FM reads it.
 *
 * The test cases tagged [.measure] do not run by default: they print the
 * numbers quoted in the comments here (dtmf_rx_test "[.measure]").
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "rtx/dtmf_rx.h"

static constexpr uint32_t RATE = DtmfRx::SAMPLE_RATE;
static constexpr double PI = 3.14159265358979323846;
static constexpr int MS = RATE / 1000;
static constexpr size_t CHUNK = 240; // Samples per call, 30 ms

static const char DIGITS[] = "123A456B789C*0#D";

// False digits accepted in 50 minutes of synthetic speech
static constexpr size_t SPEECH_LIMIT = 12;
static const double ROWS[] = { 697.0, 770.0, 852.0, 941.0 };
static const double COLS[] = { 1209.0, 1336.0, 1477.0, 1633.0 };

/*
 * Voice band input of the radio: a tone pair, noise and a voiced sound on
 * a DC offset, as 12 bit ADC values.
 */
class Voice
{
public:
    explicit Voice(uint32_t seed = 1) : rng(seed)
    {
    }

    /*
     * Turn the tones of a digit on, or off with 0.
     *
     * @param twistDb: level of the high tone against the low one.
     */
    void key(char digit, double twistDb = 0.0)
    {
        on = false;
        for (int i = 0; (digit != 0) && (i < 16); i++) {
            if (DIGITS[i] != digit)
                continue;

            lowHz = ROWS[i / 4] * lowScale;
            highHz = COLS[i % 4] * highScale;
            lowAmp = level * std::pow(10.0, -twistDb / 40.0);
            highAmp = level * std::pow(10.0, twistDb / 40.0);
            on = true;
        }
    }

    int16_t next()
    {
        double v = dc;

        lowPhase += (2.0 * PI * lowHz) / RATE;
        highPhase += (2.0 * PI * highHz) / RATE;
        if (on && (faded == false)) {
            v += (lowAmp * std::sin(lowPhase))
               + (highAmp * std::sin(highPhase));
        }

        if (noiseRms > 0.0)
            v += noiseRms * gauss(rng);

        if (speechAmp > 0.0)
            v += speechAmp * speech();

        t += 1.0 / RATE;

        double q = std::floor(v + 0.5);
        return static_cast<int16_t>(std::min(4095.0, std::max(0.0, q)));
    }

    double level = 300.0;   ///< Mean tone amplitude, ADC steps peak.
    bool faded = false;     ///< Tones cut off while they go on.
    double lowScale = 1.0;  ///< Frequency error of the low tone.
    double highScale = 1.0; ///< Frequency error of the high tone.
    double noiseRms = 0.0;  ///< White noise, ADC steps RMS.
    double speechAmp = 0.0;
    double speechPitch = 120.0;
    double dc = 2048.0;

private:
    /*
     * Level of a resonance of centre 'f0' and width 'bw' at 'f'.
     */
    static double formant(double f, double f0, double bw)
    {
        double d = (f0 * f0) - (f * f);
        return (f0 * f0) / std::sqrt((d * d) + (bw * bw * f * f));
    }

    /*
     * Voiced sound as source and filter: harmonics of a moving pitch that
     * fall with their number, through three formants of which two move,
     * and the 300 Hz high pass of a transmitter, in syllables.
     */
    double speech()
    {
        double pitch = speechPitch
                     * (1.0 + (0.15 * std::sin(2.0 * PI * 0.41 * t))
                        + (0.05 * std::sin(2.0 * PI * 1.7 * t)));
        pitchPhase += (2.0 * PI * pitch) / RATE;
        if (pitchPhase > (2.0 * PI))
            pitchPhase -= 2.0 * PI;

        double f1 = 550.0 + (250.0 * std::sin(2.0 * PI * 0.23 * t));
        double f2 = 1500.0 + (600.0 * std::sin(2.0 * PI * 0.31 * t));
        double env = std::max(0.0, std::sin(2.0 * PI * 1.5 * t));
        double v = 0.0;
        for (int k = 1; (pitch * k) < 3400.0; k++) {
            double f = pitch * k;
            double gain = formant(f, f1, 80.0) * formant(f, f2, 100.0)
                        * formant(f, 2500.0, 150.0);
            gain *= f / std::sqrt((f * f) + (300.0 * 300.0));
            v += (gain / k) * std::sin(k * pitchPhase);
        }

        return env * v * 0.3;
    }

    std::mt19937 rng;
    std::normal_distribution<double> gauss{ 0.0, 1.0 };
    bool on = false;
    double lowHz = 0.0;
    double highHz = 0.0;
    double lowAmp = 0.0;
    double highAmp = 0.0;
    double lowPhase = 0.0;
    double highPhase = 0.0;
    double pitchPhase = 0.0;
    double t = 0.0;
};

/*
 * The reader of OpMode_FM::readRxDtmf(): a digit counts when two reads in
 * a row agree, and not again within 100 ms of its last read.
 */
class Reader
{
public:
    void poll(char code, long long now)
    {
        if (code == 0) {
            candCode = 0;
            return;
        }

        bool confirmed = (code == candCode) && ((now - candTime) <= 100);
        candCode = code;
        candTime = now;
        if (confirmed == false)
            return;

        bool repeat = (code == lastCode) && ((now - lastTime) < 100);
        lastCode = code;
        lastTime = now;
        if (repeat == false)
            text += code;
    }

    std::string text;

private:
    char candCode = 0;
    long long candTime = 0;
    char lastCode = 0;
    long long lastTime = -1000;
};

/*
 * A signal source and a decoder, read in three ways.
 */
class Rig
{
public:
    explicit Rig(uint32_t seed = 1) : src(seed)
    {
    }

    /*
     * Feed the decoder in calls of 'chunk' samples. After each call
     * digit() goes to the reader, read() into 'events'.
     */
    void run(int ms, size_t chunk = CHUNK)
    {
        runSamples(static_cast<size_t>(ms) * MS, chunk);
    }

    void runSamples(size_t left, size_t chunk = CHUNK)
    {
        while (left > 0) {
            size_t n = std::min(left, chunk - fill);
            for (size_t i = 0; i < n; i++)
                buf.push_back(src.next());

            left -= n;
            fill += n;
            if (fill < chunk)
                break;

            dec.process(buf.data(), 1, buf.size());
            samples += buf.size();
            buf.clear();
            fill = 0;

            char code = dec.digit();
            reader.poll(code, static_cast<long long>(samples / MS));
            if (code != 0)
                shownCalls++;

            for (char c = dec.read(); c != 0; c = dec.read())
                events += c;
        }
    }

    /*
     * Send digits as tones of 'onMs' with pauses of 'offMs'.
     */
    void send(const char *digits, int onMs, int offMs, double twistDb = 0.0)
    {
        for (const char *d = digits; *d != '\0'; d++) {
            src.key(*d, twistDb);
            run(onMs);
            src.key(0);
            run(offMs);
        }
    }

    Voice src;
    DtmfRx dec;
    Reader reader;
    std::string events;    ///< Digits from read().
    size_t shownCalls = 0; ///< Calls after which digit() gave a digit.
    size_t samples = 0;

private:
    std::vector<int16_t> buf;
    size_t fill = 0;
};

TEST_CASE("DTMF RX decodes all digits with twist", "[dtmf_rx]")
{
    for (double twist : { 0.0, 6.0, -6.0 }) {
        for (int onMs : { 40, 50, 70, 100, 300 }) {
            INFO("twist " << twist << " on " << onMs);
            Rig rig;
            rig.src.noiseRms = 10.0;
            rig.run(100);
            rig.send(DIGITS, onMs, 40, twist);
            rig.run(200);
            REQUIRE(rig.events == DIGITS);
            REQUIRE(rig.reader.text == DIGITS);
        }
    }
}

TEST_CASE("DTMF RX decodes 40 ms digits from any start", "[dtmf_rx]")
{
    // 40 ms tone, 40 ms pause; the start moves through a step of the
    // decoder and through the 30 ms of a call
    for (int start = 0; start < 240; start += 7) {
        for (double twist : { 0.0, 6.0, -6.0 }) {
            INFO("start " << start << " twist " << twist);
            Rig rig(static_cast<uint32_t>(start + 1));
            rig.src.noiseRms = 15.0; // 20 dB below the pair
            rig.runSamples(800 + static_cast<size_t>(start));
            rig.send(DIGITS, 40, 40, twist);
            rig.send("1590#D", 40, 40, twist);
            rig.run(200);
            REQUIRE(rig.events == std::string(DIGITS) + "1590#D");
            REQUIRE(rig.reader.text == std::string(DIGITS) + "1590#D");
        }
    }
}

TEST_CASE("DTMF RX shows a short digit to two reads", "[dtmf_rx]")
{
    for (int start = 0; start < 240; start += 5) {
        for (int i = 0; i < 16; i++) {
            INFO("start " << start << " digit " << DIGITS[i]);
            Rig rig;
            rig.runSamples(480 + static_cast<size_t>(start));
            rig.src.key(DIGITS[i]);
            rig.run(40);
            rig.src.key(0);
            rig.run(300);
            REQUIRE(rig.shownCalls >= 2);
            REQUIRE(rig.shownCalls <= 4);
            REQUIRE(rig.dec.digit() == 0);
            REQUIRE(rig.events == std::string(1, DIGITS[i]));
        }
    }
}

TEST_CASE("DTMF RX reports a repeated digit once per tone", "[dtmf_rx]")
{
    Rig rig;
    rig.send("5555", 50, 50);
    rig.send("77", 40, 40);
    rig.run(200);
    REQUIRE(rig.events == "555577");

    // The reader of OpMode_FM drops a digit it read less than 100 ms
    // before: a repeated digit needs a pause of that length there
    Rig slow;
    slow.send("5555", 100, 150);
    slow.run(200);
    REQUIRE(slow.events == "5555");
    REQUIRE(slow.reader.text == "5555");

    // A held key is one digit, shown as long as it lasts
    Rig held;
    held.send("3", 3000, 100);
    REQUIRE(held.events == "3");
    REQUIRE(held.shownCalls >= 98);
    REQUIRE(held.shownCalls <= 102);
    REQUIRE(held.reader.text == "3");
}

TEST_CASE("DTMF RX takes a frequency error of 1.5 %", "[dtmf_rx]")
{
    const double errs[][2] = {
        { 1.015, 1.015 }, { 0.985, 0.985 }, { 1.015, 0.985 },
        { 0.985, 1.015 }, { 1.015, 1.0 },   { 1.0, 0.985 },
    };

    for (const double *err : errs) {
        for (double twist : { 0.0, 6.0, -6.0 }) {
            INFO("low " << err[0] << " high " << err[1] << " twist " << twist);
            Rig rig;
            rig.src.lowScale = err[0];
            rig.src.highScale = err[1];
            rig.src.noiseRms = 10.0;
            rig.send(DIGITS, 50, 50, twist);
            rig.run(200);
            REQUIRE(rig.events == DIGITS);
        }
    }
}

TEST_CASE("DTMF RX rejects a frequency error of 3.5 %", "[dtmf_rx]")
{
    const double errs[][2] = {
        { 1.035, 1.0 },   { 0.965, 1.0 },   { 1.0, 1.035 },   { 1.0, 0.965 },
        { 1.035, 1.035 }, { 0.965, 0.965 }, { 1.035, 0.965 }, { 0.965, 1.035 },
    };

    for (const double *err : errs) {
        for (double twist : { 0.0, 6.0, -6.0 }) {
            INFO("low " << err[0] << " high " << err[1] << " twist " << twist);
            Rig rig;
            rig.src.lowScale = err[0];
            rig.src.highScale = err[1];
            rig.src.noiseRms = 10.0;
            rig.send(DIGITS, 200, 50, twist);
            rig.run(200);
            REQUIRE(rig.events == "");
            REQUIRE(rig.shownCalls == 0);
        }
    }
}

TEST_CASE("DTMF RX rejects single tones and too much twist", "[dtmf_rx]")
{
    Rig twisted;
    twisted.send(DIGITS, 100, 50, 14.0);
    twisted.send(DIGITS, 100, 50, -14.0);
    REQUIRE(twisted.events == "");

    // One tone of the pair 40 dB down
    Rig single;
    single.send(DIGITS, 100, 50, 40.0);
    single.send(DIGITS, 100, 50, -40.0);
    REQUIRE(single.events == "");

    // Tones shorter than a digit: 15 ms
    Rig brief;
    for (int k = 0; k < 200; k++) {
        brief.src.key(DIGITS[k % 16]);
        brief.runSamples(120);
        brief.src.key(0);
        brief.runSamples(400 + static_cast<size_t>(k));
    }

    REQUIRE(brief.events == "");
}

TEST_CASE("DTMF RX stays quiet on silence, noise and speech", "[dtmf_rx]")
{
    Rig idle;
    idle.run(5000);
    REQUIRE(idle.events == "");

    // Ten minutes of noise at each level
    for (double rms : { 0.5, 20.0, 300.0, 900.0 }) {
        INFO("noise " << rms);
        Rig rig(static_cast<uint32_t>(rms) + 1);
        rig.src.noiseRms = rms;
        rig.run(600000);
        REQUIRE(rig.events == "");
        REQUIRE(rig.shownCalls == 0);
    }
}

TEST_CASE("DTMF RX takes few digits out of speech", "[dtmf_rx]")
{
    // Ten minutes of each voice without a pause. Two harmonics of a voice
    // can be a tone pair for 25 ms: pitch 173 Hz gives 692 and 1211 Hz,
    // digit 1, when the formants favour them. Measured: 6 digits
    // in these 50 minutes; the limit only keeps it from getting worse.
    size_t digits = 0;
    for (double pitch : { 95.0, 120.0, 160.0, 210.0, 260.0 }) {
        Rig rig(static_cast<uint32_t>(pitch));
        rig.src.speechPitch = pitch;
        rig.src.speechAmp = 400.0;
        rig.src.noiseRms = 10.0;
        rig.run(600000);
        digits += rig.events.size();
    }

    CAPTURE(digits);
    REQUIRE(digits <= SPEECH_LIMIT);
}

TEST_CASE("DTMF RX works from low to full level", "[dtmf_rx]")
{
    // Each tone from 20 ADC steps peak to nearly half the range
    for (double level : { 20.0, 60.0, 300.0, 1000.0 }) {
        INFO("level " << level);
        Rig rig;
        rig.src.level = level;
        rig.src.noiseRms = level / 20.0;
        rig.send(DIGITS, 50, 50);
        rig.send(DIGITS, 50, 50, 6.0);
        rig.send(DIGITS, 50, 50, -6.0);
        rig.run(200);
        REQUIRE(rig.events
                == std::string(DIGITS) + std::string(DIGITS)
                       + std::string(DIGITS));
    }

    // Below the floor
    Rig faint;
    faint.src.level = 0.4 * DtmfRx::MIN_AMPLITUDE;
    faint.send(DIGITS, 100, 50);
    REQUIRE(faint.events == "");
}

TEST_CASE("DTMF RX decodes in noise", "[dtmf_rx]")
{
    // White noise over the whole 4 kHz, 12 dB below the pair
    Rig rig(3);
    rig.src.noiseRms = 300.0 / 4.0;
    for (int k = 0; k < 20; k++)
        rig.send(DIGITS, 60, 60);

    rig.run(200);
    std::string expected;
    for (int k = 0; k < 20; k++)
        expected += DIGITS;

    REQUIRE(rig.events == expected);
}

TEST_CASE("DTMF RX bridges a short interruption", "[dtmf_rx]")
{
    for (int start = 0; start < 40; start += 3) {
        INFO("start " << start);
        Rig rig;
        rig.runSamples(400 + static_cast<size_t>(start));

        // 8 ms out of a digit: one digit
        rig.src.key('8');
        rig.run(60);
        rig.src.faded = true;
        rig.run(8);
        rig.src.faded = false;
        rig.run(60);
        rig.src.key(0);
        rig.run(100);
        REQUIRE(rig.events == "8");

        // 30 ms: two
        rig.src.key('8');
        rig.run(60);
        rig.src.key(0);
        rig.run(30);
        rig.src.key('8');
        rig.run(60);
        rig.src.key(0);
        rig.run(100);
        REQUIRE(rig.events == "888");
    }
}

TEST_CASE("DTMF RX takes steps of the DC offset", "[dtmf_rx]")
{
    Rig rig;
    rig.src.noiseRms = 5.0;
    for (int k = 0; k < 100; k++) {
        rig.src.dc = (k % 2) ? 2500.0 : 1700.0;
        rig.run(100 + k);
    }

    REQUIRE(rig.events == "");

    // A step in a digit does not split it
    for (int k = 0; k < 20; k++) {
        rig.src.key('6');
        rig.run(60 + k);
        rig.src.dc = (k % 2) ? 2148.0 : 2048.0;
        rig.run(60);
        rig.src.key(0);
        rig.run(100);
    }

    REQUIRE(rig.events == std::string(20, '6'));
}

TEST_CASE("DTMF RX result does not depend on the call size", "[dtmf_rx]")
{
    std::string first;
    for (size_t chunk : { 1, 7, 40, 240, 333, 1000 }) {
        INFO("chunk " << chunk);
        Rig rig(9);
        rig.src.noiseRms = 20.0;
        rig.run(30, chunk);
        for (int k = 0; k < 4; k++) {
            for (const char *d = DIGITS; *d != '\0'; d++) {
                rig.src.key(*d, (k - 1) * 4.0);
                rig.run(40 + (3 * k), chunk);
                rig.src.key(0);
                rig.run(40 + k, chunk);
            }
        }

        rig.run(2000, chunk);
        REQUIRE(rig.events.size() >= 4);
        if (chunk <= 240) {
            // Read often enough for the queue of four
            REQUIRE(rig.events.size() == 64);
            if (first.empty())
                first = rig.events;
            REQUIRE(rig.events == first);
        } else {
            REQUIRE(first.find(rig.events.substr(rig.events.size() - 4))
                    != std::string::npos);
        }
    }
}

TEST_CASE("DTMF RX reads samples with a stride and resets", "[dtmf_rx]")
{
    Voice a;
    Voice b;
    DtmfRx decA;
    DtmfRx decB;
    std::vector<int16_t> buf(2 * CHUNK);
    std::string textA;
    std::string textB;

    a.key('4');
    b.key('D');
    for (int k = 0; k < 4; k++) {
        if (k == 2) {
            a.key(0);
            b.key(0);
        }

        for (size_t n = 0; n < CHUNK; n++) {
            buf[2 * n] = a.next();
            buf[(2 * n) + 1] = b.next();
        }

        decA.process(&buf[0], 2, CHUNK);
        decB.process(&buf[1], 2, CHUNK);
        if (k == 1) {
            REQUIRE(decA.digit() == '4');
            REQUIRE(decB.digit() == 'D');
        }
    }

    REQUIRE(decA.digit() == 0);
    REQUIRE(decA.read() == '4');
    REQUIRE(decA.read() == 0);

    decB.reset();
    REQUIRE(decB.read() == 0);
    REQUIRE(decB.digit() == 0);

    // RAM is short on the radios this is for
    REQUIRE(sizeof(DtmfRx) <= 480);
}

/*
 * Measurements, not run by default.
 */

TEST_CASE("DTMF RX shortest digit and timing", "[.measure]")
{
    // Share of tones of a length that are decoded, over all digits and
    // starts, clean
    std::printf("tone ms: decoded\n");
    for (int len = 12; len <= 44; len += 2) {
        int hits = 0;
        int runs = 0;
        for (int i = 0; i < 16; i++) {
            for (int start = 0; start < 40; start += 3) {
                Rig rig;
                rig.runSamples(400 + static_cast<size_t>(start));
                rig.src.key(DIGITS[i]);
                rig.run(len, 8);
                rig.src.key(0);
                rig.run(200, 8);
                hits += (rig.events.size() == 1) ? 1 : 0;
                runs++;
            }
        }

        std::printf("%2d: %5.1f %%\n", len, (100.0 * hits) / runs);
    }

    // Time from the start of a tone to the digit, and from its end to 0
    int lo = 1000, hi = 0, relLo = 1000, relHi = 0;
    for (int i = 0; i < 16; i++) {
        for (int start = 0; start < 40; start++) {
            Rig rig;
            rig.runSamples(400 + static_cast<size_t>(start));
            rig.src.key(DIGITS[i]);
            int ms = 0;
            while ((rig.dec.digit() == 0) && (ms < 500)) {
                rig.run(1, 8);
                ms++;
            }

            lo = std::min(lo, ms);
            hi = std::max(hi, ms);
            rig.run(300, 8);
            rig.src.key(0);
            ms = 0;
            while ((rig.dec.digit() != 0) && (ms < 500)) {
                rig.run(1, 8);
                ms++;
            }

            relLo = std::min(relLo, ms);
            relHi = std::max(relHi, ms);
        }
    }

    std::printf("start to digit %d to %d ms, end to none %d to %d ms\n", lo, hi,
                relLo, relHi);

    // Repeated digit through the reader of OpMode_FM, by length of the
    // pause after tones of 50 ms
    for (int gap = 40; gap <= 160; gap += 20) {
        size_t got = 0;
        for (int start = 0; start < 240; start += 16) {
            Rig rig;
            rig.runSamples(480 + static_cast<size_t>(start));
            rig.send("7777", 50, gap);
            rig.run(300);
            got += rig.reader.text.size();
        }

        std::printf("pause %3d ms: reader got %zu of 60 repeated digits\n", gap,
                    got);
    }

    // Shortest pause that splits a repeated digit
    for (int gap = 6; gap <= 40; gap += 2) {
        int split = 0;
        int runs = 0;
        for (int start = 0; start < 40; start += 3) {
            Rig rig;
            rig.runSamples(400 + static_cast<size_t>(start));
            rig.src.key('8');
            rig.run(60, 8);
            rig.src.key(0);
            rig.run(gap, 8);
            rig.src.key('8');
            rig.run(60, 8);
            rig.src.key(0);
            rig.run(100, 8);
            split += (rig.events.size() == 2) ? 1 : 0;
            runs++;
        }

        std::printf("pause %2d ms: split %5.1f %%\n", gap,
                    (100.0 * split) / runs);
    }
}

TEST_CASE("DTMF RX limits of twist and frequency", "[.measure]")
{
    std::printf("twist dB: decoded of 16\n");
    for (double twist = -14.0; twist <= 14.0; twist += 1.0) {
        Rig rig;
        rig.send(DIGITS, 60, 60, twist);
        rig.run(100);
        std::printf("%5.0f: %zu\n", twist, rig.events.size());
    }

    std::printf("error %% of the low / the high / both tones: decoded of 16\n");
    for (double err = -4.0; err <= 4.01; err += 0.25) {
        size_t n[3];
        for (int which = 0; which < 3; which++) {
            Rig rig;
            if (which != 1)
                rig.src.lowScale = 1.0 + (err / 100.0);
            if (which != 0)
                rig.src.highScale = 1.0 + (err / 100.0);
            rig.src.noiseRms = 10.0;
            rig.send(DIGITS, 60, 60);
            rig.run(100);
            n[which] = rig.events.size();
        }

        std::printf("%5.2f: %2zu %2zu %2zu\n", err, n[0], n[1], n[2]);
    }
}

TEST_CASE("DTMF RX digits in noise", "[.measure]")
{
    // 1600 digits of 50 ms per level; noise is white over 4 kHz
    std::printf("pair to noise dB: missed, wrong or extra of 1600\n");
    for (double snr : { 20.0, 15.0, 12.0, 9.0, 6.0, 3.0 }) {
        Rig rig(11);
        double pairRms = 300.0; // Two tones of 300 peak
        rig.src.noiseRms = pairRms / std::pow(10.0, snr / 20.0);
        size_t missed = 0;
        size_t wrong = 0;
        for (int k = 0; k < 100; k++) {
            for (const char *d = DIGITS; *d != '\0'; d++) {
                rig.events.clear();
                rig.src.key(*d);
                rig.run(50, 40);
                rig.src.key(0);
                rig.run(50, 40);
                if (rig.events.empty())
                    missed++;
                else if (rig.events != std::string(1, *d))
                    wrong++;
            }
        }

        std::printf("%4.0f: %zu, %zu\n", snr, missed, wrong);
    }
}

TEST_CASE("DTMF RX false digits on long noise and speech", "[.measure][.talk]")
{
    for (double rms : { 20.0, 300.0 }) {
        size_t digits = 0;
        for (uint32_t seed = 1; seed <= 10; seed++) {
            Rig rig(seed);
            rig.src.noiseRms = rms;
            rig.run(360000);
            digits += rig.events.size();
            rig.events.clear();
        }

        std::printf("noise %.0f RMS: %zu digits in 1 h\n", rms, digits);
    }

    size_t digits = 0;
    std::string which;
    for (double pitch = 80.0; pitch <= 300.0; pitch += 5.0) {
        Rig rig(static_cast<uint32_t>(pitch));
        rig.src.speechPitch = pitch;
        rig.src.speechAmp = 400.0;
        rig.src.noiseRms = 10.0;
        for (int k = 0; k < 10; k++) {
            rig.run(60000);
            digits += rig.events.size();
            which += rig.events;
            rig.events.clear();
        }
    }

    std::sort(which.begin(), which.end());
    std::printf("%s\n", which.c_str());
    std::printf("synthetic speech: %zu digits in 7.5 h\n", digits);
}
