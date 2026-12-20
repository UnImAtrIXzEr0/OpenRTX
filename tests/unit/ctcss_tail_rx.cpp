/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * RX squelch tail elimination state (rtx/ctcss_tail_rx.h): mute on a shift
 * during a transmission, latched receiver flag, timeout, re-arm.
 */

#include <catch2/catch_test_macros.hpp>

#include "rtx/ctcss_tail_rx.h"

static struct ctcssTailRx t;
static long long now = 0;

/*
 * One receive loop pass, 5 ms later.
 */
static bool step(bool active, bool shift)
{
    now += 5;
    return ctcssTailRx_update(&t, active, shift, now);
}

TEST_CASE("CTCSS tail mutes on a shift until the tone is gone", "[tail]")
{
    ctcssTailRx_reset(&t);

    for (int i = 0; i < 100; i++)
        step(true, false);
    REQUIRE(t.muted == false);

    step(true, true);
    REQUIRE(t.muted);
    step(true, true);
    REQUIRE(t.muted);

    // Tone gone: re-arm once, mute cleared
    REQUIRE(step(false, false));
    REQUIRE(t.muted == false);
    REQUIRE(step(false, false) == false);
}

TEST_CASE("CTCSS tail ignores a latched flag of the receiver", "[tail]")
{
    ctcssTailRx_reset(&t);

    // A transmission with a shift
    step(true, false);
    step(true, true);
    REQUIRE(t.muted);
    step(false, true);

    // The flag stays set (re-arm without effect): the next transmissions
    // must not be muted
    for (int n = 0; n < 3; n++) {
        for (int i = 0; i < 200; i++) {
            step(true, true);
            REQUIRE(t.muted == false);
        }
        step(false, true);
    }

    // Re-armed flag: the next shift mutes again
    step(true, false);
    step(true, true);
    REQUIRE(t.muted);
}

TEST_CASE("CTCSS tail mute ends after its time limit", "[tail]")
{
    ctcssTailRx_reset(&t);

    step(true, false);
    step(true, true);
    REQUIRE(t.muted);

    long long start = now;
    while ((now - start) <= CTCSS_TAIL_RX_MAX_MS) {
        REQUIRE(t.muted);
        step(true, true);
    }
    REQUIRE(t.muted == false);

    // Ignored until the tone is gone, also a new edge
    step(true, false);
    step(true, true);
    REQUIRE(t.muted == false);

    step(false, false);
    step(true, false);
    step(true, true);
    REQUIRE(t.muted);
}
