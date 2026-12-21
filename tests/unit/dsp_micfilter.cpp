/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>

#include "core/dsp.h"

static constexpr float FS = 8000.0f;
static constexpr float PI = 3.14159265f;

/**
 * Level of a tone after the mic voice filter, relative to its input level.
 * The first half second is skipped, so the filter has settled.
 */
static float toneGainDb(float freq, float amp = 10000.0f)
{
    struct micFilter mf;
    dsp_resetState(mf);

    double inSum = 0.0, outSum = 0.0;
    for (size_t i = 0; i < 16000; i++) {
        const float t = static_cast<float>(i) / FS;
        const int16_t in = static_cast<int16_t>(
            std::lrint(amp * std::sin(2.0f * PI * freq * t)));
        const int16_t out = dsp_micFilter(&mf, in);
        if (i < 4000)
            continue;
        inSum += static_cast<double>(in) * in;
        outSum += static_cast<double>(out) * out;
    }

    return static_cast<float>(10.0 * std::log10(outSum / inSum));
}

TEST_CASE("Mic filter keeps the voice band flat", "[dsp][micfilter]")
{
    for (float f : { 300.0f, 500.0f, 1000.0f, 2000.0f, 2500.0f }) {
        INFO("freq " << f);
        const float g = toneGainDb(f);
        REQUIRE(g > -0.5f);
        REQUIRE(g < 0.5f);
    }
}

TEST_CASE("Mic filter cuts hum and the top of the band", "[dsp][micfilter]")
{
    REQUIRE(toneGainDb(50.0f) < -15.0f);
    REQUIRE(toneGainDb(100.0f) < -6.0f);
    REQUIRE(toneGainDb(3500.0f) < -8.0f);
    REQUIRE(toneGainDb(3800.0f) < -20.0f);
}

TEST_CASE("Mic filter blocks DC and saturates", "[dsp][micfilter]")
{
    struct micFilter mf;
    dsp_resetState(mf);

    int16_t out = 0;
    for (size_t i = 0; i < 8000; i++)
        out = dsp_micFilter(&mf, 12000);
    REQUIRE(std::abs(out) < 2);

    // Full scale square wave overshoots in the filter: no wrap around
    dsp_resetState(mf);
    for (size_t i = 0; i < 800; i++) {
        const int16_t in = ((i / 20) % 2) ? INT16_MAX : INT16_MIN;
        out = dsp_micFilter(&mf, in);
        if (in == INT16_MAX)
            REQUIRE(out > -20000);
    }
}

TEST_CASE("Soft limiter is linear below the knee and never clips",
          "[dsp][softlimit]")
{
    bool limited = false;
    REQUIRE(dsp_softLimit(1000.0f, &limited) == 1000);
    REQUIRE(dsp_softLimit(-16384.0f, &limited) == -16384);
    REQUIRE(limited == false);

    // Above the knee: compressed, monotonic, inside the int16 range
    int16_t prev = 16384;
    for (float x = 17000.0f; x < 200000.0f; x *= 1.2f) {
        int16_t y = dsp_softLimit(x, &limited);
        REQUIRE(y >= prev);
        REQUIRE(y <= INT16_MAX);
        REQUIRE(dsp_softLimit(-x, &limited) == -y);
        prev = y;
    }
    REQUIRE(limited == true);

    // Twice full scale (6 dB over) is compressed but still below full scale
    REQUIRE(dsp_softLimit(65536.0f, &limited) < INT16_MAX);
    REQUIRE(dsp_softLimit(65536.0f, &limited) > 32000);
}
