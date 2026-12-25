/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Mute on the end of the carrier with tone squelch (rtx/carrier_drop.h), in
 * steps of 30 ms as in OpMode_FM.
 */

#include <catch2/catch_test_macros.hpp>

#include "rtx/carrier_drop.h"

static struct carrierDrop c;
static long long now = 0;

static bool step(bool open, int rssi)
{
    now += 30;
    return carrierDrop_update(&c, open, rssi, now);
}

static void receive(int rssi)
{
    carrierDrop_reset(&c);
    for (int i = 0; i < 100; i++)
        REQUIRE(step(true, rssi));
}

TEST_CASE("Carrier end mutes before the tone detector", "[carrier]")
{
    receive(-74);

    // The detector still reports the tone, then drops it
    for (int i = 0; i < 6; i++)
        REQUIRE(step(true, -118) == false);
    for (int i = 0; i < 40; i++)
        REQUIRE(step(false, -118) == false);

    // The next transmission opens with its tone, not before
    REQUIRE(step(false, -90) == false);
    REQUIRE(step(true, -90));
    REQUIRE(step(true, -90));
}

TEST_CASE("Carrier back after a fade opens without waiting", "[carrier]")
{
    receive(-85);

    for (int i = 0; i < 5; i++)
        REQUIRE(step(i < 2, -115) == false);

    // The tone detector needs a while to find the tone again
    for (int i = 0; i < 8; i++)
        REQUIRE(step(false, -86));

    REQUIRE(step(true, -86));
}

TEST_CASE("Carrier without tone after a fade closes again", "[carrier]")
{
    receive(-85);
    REQUIRE(step(true, -115) == false);

    int opened = 0;
    for (int i = 0; i < 50; i++)
        opened += step(false, -85) ? 1 : 0;

    REQUIRE(opened <= (CARRIER_FADE_OPEN_MS / 30) + 1);
    REQUIRE(step(false, -85) == false);
}

TEST_CASE("Another carrier after the end stays muted", "[carrier]")
{
    receive(-85);
    for (int i = 0; i < 30; i++)
        step(i < 5, -120);

    for (int i = 0; i < 30; i++)
        REQUIRE(step(false, -80) == false);
}

TEST_CASE("Slow changes and weak signals do not mute", "[carrier]")
{
    // 15 dB per second down to the noise
    receive(-70);
    for (int i = 0; i < 100; i++)
        REQUIRE(step(true, -70 - (i * 30 * 15) / 1000));

    // Flutter of a weak signal
    receive(-112);
    for (int i = 0; i < 100; i++)
        REQUIRE(step(true, (i & 1) ? -112 : -122));

    // Deep changes of a strong signal, still far above the noise
    receive(-50);
    for (int i = 0; i < 100; i++)
        REQUIRE(step(true, (i & 1) ? -50 : -80));
}
