/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * RX squelch tail elimination state (rtx/ctcss_tail_rx.h): mute on a shift
 * during a transmission, latched receiver flags, short tone loss at the
 * shift, timeout, re-arm.
 */

#include <catch2/catch_test_macros.hpp>

#include "rtx/ctcss_tail_rx.h"

static struct ctcssTailRx t;
static long long now = 0;

/*
 * One receive loop pass, 5 ms later.
 */
static bool step(bool active, uint8_t code)
{
    now += 5;
    return ctcssTailRx_update(&t, active, code, now);
}

/*
 * Tone lost for long enough to end the transmission.
 */
static bool endTx()
{
    bool rearm = false;
    for (int i = 0; i < (CTCSS_TAIL_RX_GAP_MS / 5) + 2; i++)
        rearm |= step(false, 0);
    return rearm;
}

TEST_CASE("CTCSS tail mutes on a shift until the transmission ends", "[tail]")
{
    ctcssTailRx_reset(&t);

    for (int i = 0; i < 100; i++)
        step(true, 0);
    REQUIRE(t.muted == false);

    step(true, 0x30);
    REQUIRE(t.muted);
    step(true, 0x30);
    REQUIRE(t.muted);

    // Transmission ends: re-arm once, mute cleared
    REQUIRE(endTx());
    REQUIRE(t.muted == false);
    REQUIRE(endTx() == false);
}

TEST_CASE("CTCSS tail keeps the mute over a short tone loss", "[tail]")
{
    ctcssTailRx_reset(&t);

    // As measured: the tone detector drops at the shift for ~90 ms, the
    // flags are already set when the tone comes back
    for (int i = 0; i < 100; i++)
        step(true, 0x10);
    for (int i = 0; i < 18; i++)
        REQUIRE(step(false, 0) == false);
    step(true, 0x30);
    REQUIRE(t.muted);
    for (int i = 0; i < 15; i++) {
        step(true, 0x30);
        REQUIRE(t.muted);
    }

    // Shift seen before the loss: the mute lasts over it
    endTx();
    step(true, 0);
    step(true, 0x30);
    REQUIRE(t.muted);
    for (int i = 0; i < 18; i++)
        step(false, 0);
    step(true, 0x30);
    REQUIRE(t.muted);
}

TEST_CASE("CTCSS tail ignores latched flags of the receiver", "[tail]")
{
    ctcssTailRx_reset(&t);

    // A transmission with a shift
    step(true, 0);
    step(true, 0x30);
    REQUIRE(t.muted);
    endTx();

    // The flags stay set: the next transmissions must not be muted
    for (int n = 0; n < 3; n++) {
        for (int i = 0; i < 200; i++) {
            step(true, (n == 0) ? 0x30 : 0x10);
            REQUIRE(t.muted == false);
        }
        endTx();
    }

    // A new shift changes the value: muted again
    step(true, 0x10);
    step(true, 0x30);
    REQUIRE(t.muted);
}

TEST_CASE("CTCSS tail mute ends after its time limit", "[tail]")
{
    ctcssTailRx_reset(&t);

    step(true, 0);
    step(true, 0x30);
    REQUIRE(t.muted);

    long long start = now;
    while ((now - start) <= CTCSS_TAIL_RX_MAX_MS) {
        REQUIRE(t.muted);
        step(true, 0x30);
    }
    REQUIRE(t.muted == false);

    // Ignored until the transmission ends, also a new change
    step(true, 0x10);
    step(true, 0x30);
    REQUIRE(t.muted == false);

    endTx();
    step(true, 0);
    step(true, 0x30);
    REQUIRE(t.muted);
}
