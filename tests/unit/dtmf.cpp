/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>

extern "C" {
#include "core/dtmf.h"
}

// Run the sender from 'from' to 'to' in 5 ms steps while transmitting,
// return the tone pair seen at the end
static void runUntil(long long from, long long to, uint16_t *low,
                     uint16_t *high)
{
    for (long long t = from; t <= to; t += 5)
        dtmf_task(true, t);

    dtmf_getTones(low, high);
}

TEST_CASE("DTMF digits", "[dtmf]")
{
    REQUIRE(dtmf_isDigit('0'));
    REQUIRE(dtmf_isDigit('D'));
    REQUIRE(dtmf_isDigit('*'));
    REQUIRE(dtmf_isDigit('#'));
    REQUIRE_FALSE(dtmf_isDigit('E'));
    REQUIRE_FALSE(dtmf_isDigit('\0'));
}

TEST_CASE("DTMF key held and released", "[dtmf]")
{
    uint16_t low, high;

    dtmf_stop();
    dtmf_keyDown('5', 0);
    REQUIRE(dtmf_task(true, 0));
    dtmf_getTones(&low, &high);
    REQUIRE(low == 770);
    REQUIRE(high == 1336);

    // Short press: the tone lasts the minimum duration
    dtmf_keyUp();
    runUntil(5, 95, &low, &high);
    REQUIRE(low == 770);
    runUntil(100, 105, &low, &high);
    REQUIRE(low == 0);

    // Long press: the tone lasts as long as the key
    dtmf_keyDown('D', 200);
    runUntil(200, 600, &low, &high);
    REQUIRE(low == 941);
    REQUIRE(high == 1633);
    dtmf_keyUp();
    runUntil(605, 610, &low, &high);
    REQUIRE(low == 0);
}

TEST_CASE("DTMF sequence", "[dtmf]")
{
    uint16_t low, high;

    dtmf_stop();
    dtmf_task(true, 0);
    REQUIRE(dtmf_sendSequence("xyz", 0) == -EINVAL);
    REQUIRE(dtmf_sendSequence("1#", 0) == 0);

    // Pause, '1', pause, '#', pause, done
    runUntil(0, 50, &low, &high);
    REQUIRE(low == 0);
    runUntil(100, 150, &low, &high);
    REQUIRE(low == 697);
    REQUIRE(high == 1209);
    runUntil(200, 250, &low, &high);
    REQUIRE(low == 0);
    runUntil(300, 350, &low, &high);
    REQUIRE(low == 941);
    REQUIRE(high == 1477);
    runUntil(400, 600, &low, &high);
    REQUIRE(low == 0);
}

TEST_CASE("DTMF stops with the transmission", "[dtmf]")
{
    uint16_t low, high;

    dtmf_stop();
    dtmf_keyDown('1', 0);
    dtmf_task(true, 0);
    REQUIRE(dtmf_task(false, 5));
    dtmf_getTones(&low, &high);
    REQUIRE(low == 0);
}
