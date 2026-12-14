/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

#include "core/bandplan.h"

static int32_t shiftOf(enum autoShift plan, freq_t rx)
{
    int32_t shift = 0;
    REQUIRE(bandplan_getRepeaterShift(plan, rx, &shift));
    return shift;
}

static bool isSimplex(enum autoShift plan, freq_t rx)
{
    int32_t shift = 0;
    return !bandplan_getRepeaterShift(plan, rx, &shift);
}

TEST_CASE("Region 1 repeater shifts", "[bandplan]")
{
    REQUIRE(shiftOf(AUTO_SHIFT_R1, 145600000) == -600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R1, 145787500) == -600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R1, 438650000) == -7600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R1, 438387500) == -7600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R1, 439800000) == -9400000);
    REQUIRE(shiftOf(AUTO_SHIFT_R1, 439950000) == -9400000);
    REQUIRE(isSimplex(AUTO_SHIFT_R1, 145500000));
    REQUIRE(isSimplex(AUTO_SHIFT_R1, 433500000));
    REQUIRE(isSimplex(AUTO_SHIFT_R1, 439700000));
}

TEST_CASE("Region 2 and 3 repeater shifts", "[bandplan]")
{
    REQUIRE(shiftOf(AUTO_SHIFT_R2, 146940000) == -600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R2, 147060000) == +600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R2, 443000000) == +5000000);
    REQUIRE(shiftOf(AUTO_SHIFT_R2, 448000000) == -5000000);
    REQUIRE(isSimplex(AUTO_SHIFT_R2, 146520000));
    REQUIRE(shiftOf(AUTO_SHIFT_R3, 146700000) == -600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R3, 147100000) == +600000);
    REQUIRE(shiftOf(AUTO_SHIFT_R3, 439500000) == -5000000);
}

TEST_CASE("No shift when automatic shift is off", "[bandplan]")
{
    REQUIRE(isSimplex(AUTO_SHIFT_OFF, 145600000));
    REQUIRE(isSimplex(AUTO_SHIFT_OFF, 439800000));
}
