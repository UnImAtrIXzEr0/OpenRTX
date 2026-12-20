/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Conversion of signed 16-bit samples to the 8-bit PWM output: rounding to
 * the nearest step, so that the output has no DC offset of half a step.
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

extern "C" {
#include "core/data_conversion.h"
}

static std::vector<int16_t> toU8(std::vector<int16_t> in)
{
    S16toU8(in.data(), in.size());
    return in;
}

TEST_CASE("S16toU8 rounds to the nearest step", "[dataconv]")
{
    // Even length: two samples at a time
    auto out = toU8({ -32768, 0, 127, 128, -129, -128, 32767, 32640 });
    REQUIRE(out[0] == 0);
    REQUIRE(out[1] == 128);
    REQUIRE(out[2] == 128);
    REQUIRE(out[3] == 129);
    REQUIRE(out[4] == 127);
    REQUIRE(out[5] == 128);
    REQUIRE(out[6] == 255); // saturates instead of wrapping to 0
    REQUIRE(out[7] == 255);

    // Odd length: the last sample is converted on its own
    auto odd = toU8({ 0, 128, 32767 });
    REQUIRE(odd[0] == 128);
    REQUIRE(odd[1] == 129);
    REQUIRE(odd[2] == 255);
}

TEST_CASE("S16toU8 output has no DC offset", "[dataconv]")
{
    // A symmetric ramp around zero averages to the center step
    std::vector<int16_t> ramp;
    for (int v = -16384; v < 16384; v++)
        ramp.push_back(static_cast<int16_t>(v));

    auto out = toU8(ramp);
    long long sum = 0;
    for (auto v : out)
        sum += v;

    double mean = static_cast<double>(sum) / out.size();
    REQUIRE(mean > 127.99);
    REQUIRE(mean < 128.01);
}
