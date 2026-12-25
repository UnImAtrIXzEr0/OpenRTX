/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * CTCSS tone detector (rtx/ctcss_rx.h) on a simulated 12 bit ADC at 8 kHz:
 * all standard tones, neighbouring tones, frequency error, noise, hum,
 * speech, phase shift before the end of a transmission, block sizes, DC
 * steps, low level and fades.
 *
 * The test cases tagged [.measure] do not run by default: they print the
 * numbers quoted in the comments here (ctcss_rx_test "[.measure]").
 */

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <vector>

#include "core/cps.h"
#include "rtx/ctcss_rx.h"
#include "rtx/ctcss_tail_rx.h"

static constexpr uint32_t RATE = 8000;
static constexpr double PI = 3.14159265358979323846;
static constexpr int MS = RATE / 1000; // Samples per millisecond
static constexpr size_t CHUNK = 240;   // Samples per call, 30 ms

/*
 * Sub-audio input of the radio: tone, band limited noise, hum and a pitch
 * with harmonics as speech leaves it there, on a DC offset, as 12 bit ADC
 * values.
 */
class SubAudio
{
public:
    explicit SubAudio(uint32_t seed = 1) : rng(seed)
    {
    }

    /*
     * Turn the phase of the tone, as a sender does before it stops.
     */
    void shift(double degrees)
    {
        tonePhase += (degrees * PI) / 180.0;
    }

    int16_t next()
    {
        double v = dc;

        tonePhase += (2.0 * PI * toneHz) / RATE;
        if (tonePhase > (2.0 * PI))
            tonePhase -= 2.0 * PI;
        v += toneAmp * std::sin(tonePhase);

        humPhase += (2.0 * PI * humHz) / RATE;
        if (humPhase > (2.0 * PI))
            humPhase -= 2.0 * PI;
        v += humAmp
           * (std::sin(humPhase) + (0.5 * std::sin(2.0 * humPhase))
              + (0.3 * std::sin(3.0 * humPhase)));

        if (noiseRms > 0.0) {
            // White noise through two low passes at 300 Hz, like the
            // hardware filter in front of the ADC
            double x = gauss(rng);
            for (double &state : lp) {
                state += LP_COEF * (x - state);
                x = state;
            }

            v += noiseRms * NOISE_GAIN * x;
        }

        if (speechAmp > 0.0)
            v += speechAmp * speech();

        t += 1.0 / RATE;

        double q = std::floor(v + 0.5);
        return static_cast<int16_t>(std::min(4095.0, std::max(0.0, q)));
    }

    double toneHz = 0.0;
    double toneAmp = 0.0;  ///< ADC steps peak.
    double noiseRms = 0.0; ///< ADC steps RMS, after the 300 Hz low pass.
    double humHz = 50.0;
    double humAmp = 0.0;
    double speechAmp = 0.0;
    double speechPitch = 120.0; ///< Mean pitch, Hz.
    double speechSwing = 0.25;  ///< Pitch contour, share of the pitch.
    bool speechRaw = false;     ///< Without the high pass of a sender.
    double dc = 2048.0;

private:
    /*
     * Voiced sound with a moving pitch in syllables of a quarter second.
     * The harmonics fall with their number, rise with the 300 Hz high pass
     * of second order in the speech path of a transmitter and fall with
     * the 300 Hz low pass in front of the ADC. speechRaw leaves the high
     * pass out: a voice straight on the tone.
     */
    double speech()
    {
        double contour = std::sin(2.0 * PI * 0.37 * t)
                       + (0.5 * std::sin(2.0 * PI * 1.3 * t))
                       + (0.15 * std::sin(2.0 * PI * 5.1 * t));
        double pitch = speechPitch * (1.0 + (speechSwing * contour / 1.65));
        pitchPhase += (2.0 * PI * pitch) / RATE;
        if (pitchPhase > (2.0 * PI))
            pitchPhase -= 2.0 * PI;

        double env = std::max(0.0, std::sin(2.0 * PI * 2.0 * t));
        double v = 0.0;
        for (int k = 1; k <= 8; k++) {
            double x = (pitch * k) / 300.0;
            double gain = 1.0 / (1.0 + (x * x));
            if (speechRaw == false)
                gain *= (x * x) / (1.0 + (x * x));

            v += gain * std::sin(k * pitchPhase) / k;
        }

        return env * v;
    }

    // Two one pole low passes at 300 Hz and the gain that brings white
    // noise of unit variance back to unit RMS behind them (measured)
    static constexpr double LP_COEF = 0.2099;
    static constexpr double NOISE_GAIN = 4.102;

    std::mt19937 rng;
    std::normal_distribution<double> gauss{ 0.0, 1.0 };
    double lp[2] = { 0.0, 0.0 };
    double tonePhase = 0.0;
    double humPhase = 0.0;
    double pitchPhase = 0.0;
    double t = 0.0;
};

constexpr double SubAudio::LP_COEF;
constexpr double SubAudio::NOISE_GAIN;

/*
 * A signal source and a detector for one tone.
 */
class Rig
{
public:
    explicit Rig(uint16_t toneTenthHz, uint32_t seed = 1) : src(seed)
    {
        REQUIRE(det.configure(RATE, toneTenthHz) == 0);
        src.toneHz = toneTenthHz / 10.0;
    }

    /*
     * Feed the detector for some time in calls of 'chunk' samples.
     *
     * @return number of calls after which the tone was detected.
     */
    size_t run(int ms, size_t chunk = CHUNK)
    {
        size_t left = static_cast<size_t>(ms) * MS;
        size_t open = 0;
        while (left > 0) {
            size_t n = std::min(left, chunk);
            buf.resize(n);
            for (int16_t &s : buf)
                s = src.next();

            det.process(buf.data(), 1, n);
            left -= n;
            samples += n;
            if (det.detected())
                open++;
        }

        return open;
    }

    /*
     * Feed the detector for some time.
     *
     * @return true when the tone was detected after every call.
     */
    bool stays(int ms, size_t chunk = CHUNK)
    {
        size_t calls = ((static_cast<size_t>(ms) * MS) + chunk - 1) / chunk;
        return run(ms, chunk) == calls;
    }

    /*
     * Feed in steps of 1 ms until the detector state is 'state'.
     *
     * @return time it took in ms, -1 when it did not happen in 'maxMs'.
     */
    int waitFor(bool state, int maxMs)
    {
        for (int ms = 1; ms <= maxMs; ms++) {
            run(1, MS);
            if (det.detected() == state)
                return ms;
        }

        return -1;
    }

    /*
     * Feed in steps of 1 ms until the number of phase shifts changes.
     */
    int waitForTail(int maxMs)
    {
        uint8_t before = det.tail();
        for (int ms = 1; ms <= maxMs; ms++) {
            run(1, MS);
            if (det.tail() != before)
                return ms;
        }

        return -1;
    }

    SubAudio src;
    CtcssRx det;
    size_t samples = 0;

private:
    std::vector<int16_t> buf;
};

static constexpr double TONE_AMP = 100.0; // ADC steps peak

/*
 * Noise of a receiver without a carrier: far above the tone.
 */
static constexpr double OPEN_NOISE = 400.0;

// Calls of 30 ms with the tone detected accepted in 250 minutes of speech
static constexpr size_t SPEECH_LIMIT = 2000;

static const uint16_t SOME_TONES[] = { 670, 885, 1000, 1318, 1622, 2035, 2541 };

static uint16_t toneFor(size_t i)
{
    return ctcss_tone[i];
}

TEST_CASE("CTCSS RX rejects a configuration out of range", "[ctcss_rx]")
{
    CtcssRx det;
    REQUIRE(det.configure(RATE, 590) != 0);
    REQUIRE(det.configure(RATE, 2610) != 0);
    REQUIRE(det.configure(2000, 885) != 0);
    REQUIRE(det.configure(RATE, 885) == 0);
    REQUIRE(det.configure(48000, 885) == 0);

    // RAM is short on the radios this is for
    REQUIRE(sizeof(CtcssRx) <= 320);

    // An unconfigured detector takes samples and stays closed
    CtcssRx idle;
    std::vector<int16_t> buf(1000, 2048);
    idle.process(buf.data(), 1, buf.size());
    REQUIRE_FALSE(idle.detected());
}

TEST_CASE("CTCSS RX detects every standard tone", "[ctcss_rx]")
{
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        Rig rig(toneFor(i));
        INFO("tone " << toneFor(i));

        // From silence
        REQUIRE(rig.run(500) == 0);
        rig.src.toneAmp = TONE_AMP;
        int ms = rig.waitFor(true, 1000);
        REQUIRE(ms > 0);
        REQUIRE(ms <= 180);
        REQUIRE(rig.det.tail() == 0);

        // Stays for 20 s with some noise, level and error as sent
        rig.src.noiseRms = 15.0;
        REQUIRE(rig.stays(20000));
        REQUIRE(rig.det.tail() == 0);
        REQUIRE(std::fabs(rig.det.amplitude() - TONE_AMP) < (0.4 * TONE_AMP));
        REQUIRE(std::fabs(rig.det.freqError()) < 0.3f);
        REQUIRE(rig.det.ratio() > 0.8f);

        // Gone with the carrier
        rig.src.toneAmp = 0.0;
        rig.src.noiseRms = OPEN_NOISE;
        ms = rig.waitFor(false, 1000);
        REQUIRE(ms > 0);
        REQUIRE(ms <= 250);
    }
}

TEST_CASE("CTCSS RX detects a tone after noise within 250 ms", "[ctcss_rx]")
{
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        INFO("tone " << toneFor(i));
        for (uint32_t seed = 1; seed <= 5; seed++) {
            Rig rig(toneFor(i), seed);

            // Start of the tone at any place in a block
            rig.src.noiseRms = OPEN_NOISE;
            REQUIRE(rig.run(500 + (7 * static_cast<int>(seed))) == 0);
            rig.src.noiseRms = 15.0;
            rig.src.toneAmp = TONE_AMP;
            int ms = rig.waitFor(true, 1000);
            REQUIRE(ms > 0);
            REQUIRE(ms <= 250);
        }
    }
}

TEST_CASE("CTCSS RX accepts a sender 0.5 % off", "[ctcss_rx]")
{
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (double off : { -0.005, 0.005 }) {
            Rig rig(toneFor(i));
            INFO("tone " << toneFor(i) << " off " << off);
            rig.src.toneHz *= 1.0 + off;
            rig.src.toneAmp = TONE_AMP;
            rig.src.noiseRms = 15.0;
            int ms = rig.waitFor(true, 1000);
            REQUIRE(ms > 0);
            REQUIRE(ms <= 250);
            REQUIRE(rig.stays(10000));
            REQUIRE(rig.det.tail() == 0);
        }
    }
}

TEST_CASE("CTCSS RX rejects every other standard tone", "[ctcss_rx]")
{
    // 50 * 49 pairs, clean and with noise, the other tone also 0.5 % off
    // towards the wanted one
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (size_t j = 0; j < CTCSS_FREQ_NUM; j++) {
            if (i == j)
                continue;

            INFO("wanted " << toneFor(i) << " sent " << toneFor(j));
            Rig rig(toneFor(i), static_cast<uint32_t>((i * 64) + j));
            double sent = toneFor(j) / 10.0;
            rig.src.toneHz = sent;
            rig.src.toneAmp = TONE_AMP;
            REQUIRE(rig.run(1000) == 0);
            rig.src.noiseRms = 30.0;
            REQUIRE(rig.run(1000) == 0);
            rig.src.toneHz = sent * ((j < i) ? 1.005 : 0.995);
            REQUIRE(rig.run(1000) == 0);
        }
    }
}

TEST_CASE("CTCSS RX stays closed on silence and noise", "[ctcss_rx]")
{
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        INFO("tone " << toneFor(i));

        // Idle input, then one that toggles by a step
        Rig idle(toneFor(i));
        REQUIRE(idle.run(2000) == 0);
        idle.src.noiseRms = 0.4;
        REQUIRE(idle.run(5000) == 0);

        // A minute of noise at each of three levels
        for (double rms : { 10.0, 100.0, 600.0 }) {
            Rig rig(toneFor(i), static_cast<uint32_t>(i + 100));
            rig.src.noiseRms = rms;
            REQUIRE(rig.run(60000) == 0);
            REQUIRE(rig.det.tail() == 0);
        }
    }
}

TEST_CASE("CTCSS RX stays closed on mains hum", "[ctcss_rx]")
{
    // Hum with its second and third harmonic. A tone a harmonic falls on
    // can not be told from it and is left out: 100.0 Hz (50 Hz mains),
    // 179.9 Hz (60 Hz mains, 0.1 Hz off).
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (double hum : { 50.0, 60.0 }) {
            uint16_t tone = toneFor(i);
            if (((hum == 50.0) && (tone == 1000))
                || ((hum == 60.0) && (tone == 1799)))
                continue;

            INFO("tone " << tone << " hum " << hum);
            Rig rig(tone);
            rig.src.humHz = hum;
            rig.src.humAmp = 200.0;
            REQUIRE(rig.run(3000) == 0);
            rig.src.noiseRms = 20.0;
            REQUIRE(rig.run(3000) == 0);

            // Mains 0.2 % off
            rig.src.humHz = hum * 1.002;
            REQUIRE(rig.run(3000) == 0);
            rig.src.humHz = hum * 0.998;
            REQUIRE(rig.run(3000) == 0);
        }
    }
}

TEST_CASE("CTCSS RX detects a tone next to hum", "[ctcss_rx]")
{
    for (uint16_t tone : SOME_TONES) {
        INFO("tone " << tone);
        Rig rig(tone);
        rig.src.humAmp = 30.0;
        rig.src.toneAmp = TONE_AMP;
        REQUIRE(rig.waitFor(true, 400) > 0);
        REQUIRE(rig.stays(5000));
    }
}

TEST_CASE("CTCSS RX rarely opens on speech", "[ctcss_rx]")
{
    // Voices of a mean pitch from 85 to 220 Hz that moves by a quarter,
    // each for a minute without a pause. A pitch that rests on the tone
    // for a fifth of a second is the tone as far as the band below 300 Hz
    // shows, so this can not be zero. Measured: open after 951 of
    // the 500 000 calls; the limit only keeps it from getting worse.
    size_t open = 0;
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (double pitch : { 85.0, 110.0, 140.0, 180.0, 220.0 }) {
            Rig rig(toneFor(i), static_cast<uint32_t>(pitch));
            rig.src.speechPitch = pitch;
            rig.src.speechAmp = 300.0;
            rig.src.noiseRms = 10.0;
            open += rig.run(60000);
        }
    }

    CAPTURE(open);
    REQUIRE(open <= SPEECH_LIMIT);
}

TEST_CASE("CTCSS RX keeps the tone under speech", "[ctcss_rx]")
{
    // Speech leaking into the sub-audio band at half the tone level
    for (uint16_t tone : SOME_TONES) {
        INFO("tone " << tone);
        Rig rig(tone);
        rig.src.toneAmp = TONE_AMP;
        rig.src.speechAmp = 0.5 * TONE_AMP;
        rig.src.speechPitch = tone / 10.0;
        rig.src.noiseRms = 10.0;
        REQUIRE(rig.waitFor(true, 400) > 0);
        REQUIRE(rig.stays(60000));
        REQUIRE(rig.det.tail() == 0);
    }
}

TEST_CASE("CTCSS RX counts a phase shift within 100 ms", "[ctcss_rx]")
{
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (double degrees : { 120.0, 180.0, 240.0 }) {
            for (int start = 0; start < 5; start++) {
                INFO("tone " << toneFor(i) << " shift " << degrees << " start "
                             << start);
                Rig rig(toneFor(i), static_cast<uint32_t>(start + 1));
                rig.src.toneAmp = TONE_AMP;
                rig.src.noiseRms = 10.0;
                rig.src.toneHz *= 1.0 + (0.0025 * (start - 2));

                // The shift at any place in a block
                REQUIRE(rig.run(1000 + (start * 5)) > 0);
                REQUIRE(rig.det.tail() == 0);
                rig.src.shift(degrees);
                int ms = rig.waitForTail(300);
                REQUIRE(ms > 0);
                REQUIRE(ms <= 100);
                REQUIRE(rig.det.tail() == 1);
                REQUIRE(rig.det.detected());

                // The tone stays for 60 ms more at least, to be read
                for (int k = 0; k < 60; k++) {
                    rig.run(1, MS);
                    REQUIRE(rig.det.detected());
                }

                // Shifted tone for 180 ms in all, then no carrier
                rig.run(180 - ms - 60);
                rig.src.toneAmp = 0.0;
                rig.src.noiseRms = OPEN_NOISE;
                REQUIRE(rig.waitFor(false, 400) > 0);
                rig.run(500);
                REQUIRE(rig.det.tail() == 1);
            }
        }
    }
}

TEST_CASE("CTCSS RX counts each phase shift once", "[ctcss_rx]")
{
    Rig rig(885);
    rig.src.toneAmp = TONE_AMP;
    rig.run(1000);

    for (int k = 1; k <= 300; k++) {
        rig.src.shift(180.0);
        rig.run(500);
        uint8_t expected = static_cast<uint8_t>(((k - 1) % 255) + 1);
        REQUIRE(rig.det.tail() == expected);
        REQUIRE(rig.det.detected());
    }

    rig.det.rearmTail();
    REQUIRE(rig.det.tail() == 0);
    rig.run(500);
    REQUIRE(rig.det.tail() == 0);

    // Small steps are none
    for (double degrees : { 30.0, -30.0, 45.0, -45.0 }) {
        rig.src.shift(degrees);
        rig.run(500);
        REQUIRE(rig.det.tail() == 0);
        REQUIRE(rig.det.detected());
    }
}

TEST_CASE("CTCSS RX phase shift mutes through the tail state", "[ctcss_rx]")
{
    // As OpMode_FM uses it: calls of 30 ms, then one read of both values
    for (uint16_t tone : SOME_TONES) {
        for (double degrees : { 120.0, 180.0, 240.0 }) {
            INFO("tone " << tone << " shift " << degrees);
            Rig rig(tone);
            struct ctcssTailRx tail;
            ctcssTailRx_reset(&tail);
            long long now = 0;
            auto loop = [&](int ms) {
                bool rearm = false;
                for (int k = 0; k < (ms / 30); k++) {
                    rig.run(30);
                    now += 30;
                    bool active = rig.det.detected();
                    uint8_t code = active ? rig.det.tail() : 0;
                    if (ctcssTailRx_update(&tail, active, code, now)) {
                        rig.det.rearmTail();
                        rearm = true;
                    }
                }

                return rearm;
            };

            for (int tx = 0; tx < 3; tx++) {
                rig.src.toneAmp = TONE_AMP;
                rig.src.noiseRms = 10.0;
                loop(1500);
                REQUIRE(tail.tone);
                REQUIRE_FALSE(tail.muted);

                rig.src.shift(degrees);
                loop(150);
                REQUIRE(tail.muted);

                // 180 ms of shifted tone, then noise: muted until the end
                loop(30);
                rig.src.toneAmp = 0.0;
                rig.src.noiseRms = OPEN_NOISE;
                loop(120);
                REQUIRE(tail.muted);
                REQUIRE(loop(600));
                REQUIRE_FALSE(tail.muted);
                REQUIRE_FALSE(rig.det.detected());
                REQUIRE(rig.det.tail() == 0);
            }
        }
    }
}

TEST_CASE("CTCSS RX result does not depend on the call size", "[ctcss_rx]")
{
    // The same signal in calls of different sizes: same state at the same
    // sample, checked every 30 ms
    const size_t sizes[] = { 1, 7, 64, 240, 1000 };
    std::vector<std::vector<uint8_t>> states;

    for (size_t size : sizes) {
        Rig rig(1230, 7);
        std::vector<uint8_t> seen;
        std::mt19937 rng(3);
        for (int k = 0; k < 200; k++) {
            if (k == 20)
                rig.src.toneAmp = TONE_AMP;
            if (k == 100)
                rig.src.shift(180.0);
            if (k == 106)
                rig.src.toneAmp = 0.0;

            rig.src.noiseRms = ((k < 20) || (k >= 106)) ? OPEN_NOISE : 10.0;
            rig.run(30, (size == 1000) ? ((rng() % 400) + 1) : size);
            seen.push_back(static_cast<uint8_t>((rig.det.detected() ? 0x80 : 0)
                                                | rig.det.tail()));
        }

        states.push_back(seen);
    }

    for (size_t k = 1; k < states.size(); k++)
        REQUIRE(states[k] == states[0]);

    REQUIRE(states[0][40] == 0x80);
    REQUIRE(states[0][104] == 0x81);
    REQUIRE(states[0][199] == 0x01);
}

TEST_CASE("CTCSS RX reads samples with a stride", "[ctcss_rx]")
{
    // Two inputs interleaved, as a DMA buffer holds them
    SubAudio wanted;
    SubAudio other;
    wanted.toneHz = 88.5;
    wanted.toneAmp = TONE_AMP;
    other.toneHz = 131.8;
    other.toneAmp = 5.0 * TONE_AMP;

    CtcssRx a;
    CtcssRx b;
    REQUIRE(a.configure(RATE, 885) == 0);
    REQUIRE(b.configure(RATE, 885) == 0);

    std::vector<int16_t> buf(2 * CHUNK);
    for (int k = 0; k < 30; k++) {
        for (size_t n = 0; n < CHUNK; n++) {
            buf[2 * n] = wanted.next();
            buf[(2 * n) + 1] = other.next();
        }

        a.process(&buf[0], 2, CHUNK);
        b.process(&buf[1], 2, CHUNK);
    }

    REQUIRE(a.detected());
    REQUIRE_FALSE(b.detected());
}

TEST_CASE("CTCSS RX takes steps of the DC offset", "[ctcss_rx]")
{
    for (uint16_t tone : SOME_TONES) {
        INFO("tone " << tone);

        // Without a tone: stays closed
        Rig idle(tone);
        idle.src.noiseRms = 5.0;
        for (int k = 0; k < 40; k++) {
            idle.src.dc = (k % 2) ? 2300.0 : 1800.0;
            REQUIRE(idle.run(250 + k) == 0);
        }

        // With the tone: a step of its own size does not close it, a slow
        // drift neither, and none of them is a phase shift
        Rig rig(tone);
        rig.src.toneAmp = TONE_AMP;
        rig.src.noiseRms = 5.0;
        rig.run(1000);
        for (int k = 0; k < 40; k++) {
            rig.src.dc = (k % 2) ? 2148.0 : 2048.0;
            REQUIRE(rig.stays(240 + k));
        }

        for (int k = 0; k < 4000; k++) {
            rig.src.dc = 2048.0 + (400.0 * std::sin(k / 300.0));
            rig.run(1, MS);
            REQUIRE(rig.det.detected());
        }

        // A step far above the tone may close it, for 400 ms at most
        rig.src.dc = 2700.0;
        rig.run(400);
        REQUIRE(rig.det.detected());
        REQUIRE(rig.det.tail() == 0);
    }
}

TEST_CASE("CTCSS RX detects a weak tone and ignores a faint one", "[ctcss_rx]")
{
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        INFO("tone " << toneFor(i));

        // 20 ADC steps peak with noise 10 dB below it in the band
        Rig weak(toneFor(i));
        weak.src.toneAmp = 20.0;
        weak.src.noiseRms = 4.5;
        int ms = weak.waitFor(true, 1000);
        REQUIRE(ms > 0);
        REQUIRE(ms <= 250);
        REQUIRE(weak.stays(20000));
        REQUIRE(weak.det.tail() == 0);

        // Below the floor
        Rig faint(toneFor(i));
        faint.src.toneAmp = 0.4 * CtcssRx::MIN_AMPLITUDE;
        REQUIRE(faint.run(3000) == 0);
    }
}

TEST_CASE("CTCSS RX holds through short fades", "[ctcss_rx]")
{
    for (uint16_t tone : SOME_TONES) {
        INFO("tone " << tone);
        Rig rig(tone);
        rig.src.toneAmp = TONE_AMP;
        rig.src.noiseRms = 10.0;
        rig.run(1000);

        for (int k = 0; k < 20; k++) {
            // Level down by 12 dB for 300 ms
            rig.src.toneAmp = TONE_AMP / 4.0;
            REQUIRE(rig.run(300 + k) > 0);
            REQUIRE(rig.det.detected());
            rig.src.toneAmp = TONE_AMP;
            rig.run(500);

            // Tone gone for 60 ms, into silence
            rig.src.toneAmp = 0.0;
            for (int ms = 0; ms < 60; ms++) {
                rig.run(1, MS);
                REQUIRE(rig.det.detected());
            }

            rig.src.toneAmp = TONE_AMP;
            for (int ms = 0; ms < 500; ms++) {
                rig.run(1, MS);
                REQUIRE(rig.det.detected());
            }

            // Tone gone for 40 ms, into noise of its own level
            rig.src.toneAmp = 0.0;
            rig.src.noiseRms = TONE_AMP * 0.707;
            for (int ms = 0; ms < 40; ms++) {
                rig.run(1, MS);
                REQUIRE(rig.det.detected());
            }

            rig.src.toneAmp = TONE_AMP;
            rig.src.noiseRms = 10.0;
            for (int ms = 0; ms < 500; ms++) {
                rig.run(1, MS);
                REQUIRE(rig.det.detected());
            }
        }

        REQUIRE(rig.det.tail() == 0);
    }
}

TEST_CASE("CTCSS RX reset forgets the tone", "[ctcss_rx]")
{
    Rig rig(885);
    rig.src.toneAmp = TONE_AMP;
    rig.run(1000);
    rig.src.shift(180.0);
    rig.run(300);
    REQUIRE(rig.det.detected());
    REQUIRE(rig.det.tail() == 1);

    rig.det.reset();
    REQUIRE_FALSE(rig.det.detected());
    REQUIRE(rig.det.tail() == 0);
    REQUIRE(rig.waitFor(true, 300) > 0);
}

/*
 * Measurements, not run by default.
 */

TEST_CASE("CTCSS RX detection and release times", "[.measure]")
{
    std::printf("tone  blk  n  silence  noise(min/avg/max)  release  "
                "shift(min/avg/max)\n");
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        Rig first(toneFor(i));
        first.run(500);
        first.src.toneAmp = TONE_AMP;
        int silence = first.waitFor(true, 1000);

        int lo = 10000, hi = 0, sum = 0, rel = 0;
        int slo = 10000, shi = 0, ssum = 0;
        const int runs = 40;
        for (int k = 0; k < runs; k++) {
            Rig rig(toneFor(i), static_cast<uint32_t>(k + 1));
            rig.src.noiseRms = OPEN_NOISE;
            rig.run(500 + k);
            rig.src.noiseRms = 15.0;
            rig.src.toneAmp = TONE_AMP;
            int ms = rig.waitFor(true, 2000);
            lo = std::min(lo, ms);
            hi = std::max(hi, ms);
            sum += ms;

            rig.run(700 + k);
            rig.src.shift((k % 3 == 0) ? 120.0 :
                                         ((k % 3 == 1) ? 180.0 : 240.0));
            ms = rig.waitForTail(1000);
            slo = std::min(slo, ms);
            shi = std::max(shi, ms);
            ssum += ms;

            rig.run(500);
            rig.src.toneAmp = 0.0;
            rig.src.noiseRms = OPEN_NOISE;
            rel = std::max(rel, rig.waitFor(false, 2000));
        }

        std::printf("%5.1f %3u %2u  %4d     %4d/%4d/%4d        %4d     "
                    "%3d/%3d/%3d\n",
                    toneFor(i) / 10.0, first.det.blockSamples(),
                    first.det.blocks(), silence, lo, sum / runs, hi, rel, slo,
                    ssum / runs, shi);
    }
}

TEST_CASE("CTCSS RX false detections on long noise", "[.measure]")
{
    // 12 minutes of noise per tone and level
    for (double rms : { 20.0, 400.0 }) {
        size_t calls = 0;
        size_t opens = 0;
        size_t tails = 0;
        for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
            Rig rig(toneFor(i), static_cast<uint32_t>(i + 1000));
            rig.src.noiseRms = rms;
            bool was = false;
            for (int k = 0; k < (720000 / 30); k++) {
                rig.run(30);
                calls++;
                if (rig.det.detected() && (was == false))
                    opens++;
                was = rig.det.detected();
            }

            tails += rig.det.tail();
        }

        std::printf("noise %.0f RMS: %zu h, %zu openings, %zu shifts\n", rms,
                    calls / 120000, opens, tails);
    }
}

TEST_CASE("CTCSS RX false detections on speech", "[.measure]")
{
    // 10 minutes per tone of a voice whose pitch moves around the tone: by
    // a quarter, by 3 % only (a monotonous hum on the tone), and by a
    // quarter without the high pass of a transmitter
    const struct {
        double swing;
        bool raw;
    } voices[] = {
        { 0.25, false },
        { 0.03, false },
        { 0.25, true },
    };

    for (const auto &voice : voices) {
        size_t opens = 0;
        size_t openCalls = 0;
        for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
            Rig rig(toneFor(i), static_cast<uint32_t>(i + 1));
            rig.src.speechPitch = toneFor(i) / 10.0;
            rig.src.speechSwing = voice.swing;
            rig.src.speechRaw = voice.raw;
            rig.src.speechAmp = 300.0;
            rig.src.noiseRms = 10.0;
            bool was = false;
            for (int k = 0; k < (600000 / 30); k++) {
                rig.run(30);
                if (rig.det.detected()) {
                    openCalls++;
                    if (was == false)
                        opens++;
                }

                was = rig.det.detected();
            }
        }

        std::printf("pitch swing %.0f %%%s: %zu openings in %zu min, open "
                    "for %.1f s\n",
                    voice.swing * 100.0, voice.raw ? ", no high pass" : "",
                    opens, static_cast<size_t>(CTCSS_FREQ_NUM) * 10,
                    openCalls * 0.03);
    }
}

TEST_CASE("CTCSS RX sensitivity in noise", "[.measure]")
{
    // Share of 30 ms calls with the tone detected over 60 s, and false
    // phase shifts, against the tone to noise ratio in the sub-audio band
    std::printf("SNR dB:");
    const double snrs[] = { 12.0, 9.0, 6.0, 3.0, 0.0, -3.0 };
    for (double snr : snrs)
        std::printf(" %6.0f", snr);
    std::printf("\n");

    for (uint16_t tone : SOME_TONES) {
        std::printf("%5.1f: ", tone / 10.0);
        for (double snr : snrs) {
            Rig rig(tone, 5);
            rig.src.toneAmp = TONE_AMP;
            rig.src.noiseRms = (TONE_AMP * 0.707) / std::pow(10.0, snr / 20.0);
            rig.run(1000);
            size_t open = rig.run(60000);
            std::printf(" %3zu%%/%u", (open * 100) / 2000, rig.det.tail());
        }

        std::printf("\n");
    }
}

TEST_CASE("CTCSS RX phase shifts counted at the end without one", "[.measure]")
{
    // Transmissions that end without a shift, into noise
    size_t tails = 0;
    size_t runs = 0;
    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        for (uint32_t seed = 1; seed <= 200; seed++) {
            Rig rig(toneFor(i), seed);
            rig.src.toneAmp = TONE_AMP;
            rig.src.noiseRms = 10.0;
            rig.run(600 + static_cast<int>(seed % 20));
            rig.src.toneAmp = 0.0;
            rig.src.noiseRms = OPEN_NOISE;
            rig.run(600);
            tails += rig.det.tail();
            runs++;
        }
    }

    std::printf("%zu shifts counted in %zu ends without one\n", tails, runs);
}
