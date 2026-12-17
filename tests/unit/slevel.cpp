/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include "core/utils.h"

TEST_CASE("S-level thresholds invert the S-meter scale", "[utils]")
{
    // Each S-level starts at its threshold, the dB below is the level under
    for (uint8_t s = 1; s <= SLEVEL_MAX; s++) {
        rssi_t rssi = sLevelToRssi(s);

        REQUIRE(rssiToSlevel(rssi) == s);
        REQUIRE(rssiToSlevel(rssi - 1) == s - 1);
    }

    REQUIRE(sLevelToRssi(9) == -73);
    REQUIRE(sLevelToRssi(SLEVEL_MAX) == -53);
    REQUIRE(sLevelToRssi(0) == -127);

    // Levels saved by older versions, up to 15, are S9 + 20 dB
    REQUIRE(sLevelToRssi(15) == sLevelToRssi(SLEVEL_MAX));
}

TEST_CASE("S-meter display uses the VHF/UHF scale", "[utils]")
{
    const uint16_t full = SLEVEL_MAX * SMETER_STEPS;

    REQUIRE(rssiToSmeter(-93) == 9 * SMETER_STEPS);  // S9
    REQUIRE(rssiToSmeter(-99) == 8 * SMETER_STEPS);  // S8
    REQUIRE(rssiToSmeter(-141) == 1 * SMETER_STEPS); // S1
    REQUIRE(rssiToSmeter(-147) == 0);                // S0
    REQUIRE(rssiToSmeter(-160) == 0);
    REQUIRE(rssiToSmeter(-83) == 10 * SMETER_STEPS); // S9 + 10 dB
    REQUIRE(rssiToSmeter(-73) == full);              // S9 + 20 dB
    REQUIRE(rssiToSmeter(-20) == full);

    // Half an S-unit is half the steps
    REQUIRE(rssiToSmeter(-96) == 9 * SMETER_STEPS - SMETER_STEPS / 2);

    // Never decreasing with the signal
    for (rssi_t rssi = -160; rssi < -20; rssi++)
        REQUIRE(rssiToSmeter(rssi + 1) >= rssiToSmeter(rssi));
}

TEST_CASE("RSSI bar uses a linear dBm scale", "[utils]")
{
    const uint16_t w = 71; // 70 dB over 70 pixel steps: 1 px per dB

    REQUIRE(RSSI_BAR_MIN_DBM == SMETER_FLOOR_DBM);
    REQUIRE(rssiToBarPos(RSSI_BAR_MIN_DBM, w) == 0);
    REQUIRE(rssiToBarPos(-160, w) == 0);
    REQUIRE(rssiToBarPos(RSSI_BAR_MAX_DBM, w) == w - 1);
    REQUIRE(rssiToBarPos(-20, w) == w - 1);
    REQUIRE(rssiToBarPos(-100, w) == 25);
    REQUIRE(rssiToBarPos(-93, 0) == 0);

    // The lowest squelch threshold is just inside the bar
    REQUIRE(rssiToBarPos(-SQL_DBM_BOTTOM, w) == 1);

    // The highest squelch level stays on the bar
    REQUIRE(rssiToBarPos(sLevelToRssi(SLEVEL_MAX), w) == w - 1);

    // Never decreasing with the signal
    for (rssi_t rssi = -160; rssi < -20; rssi++)
        REQUIRE(rssiToBarPos(rssi + 1, 128) >= rssiToBarPos(rssi, 128));
}

TEST_CASE("RSSI display smoothing", "[utils]")
{
    rssiSmooth_t s;
    rssiSmooth_reset(&s);

    // First sample sets bar and value
    rssiSmooth_update(&s, -100, 0);
    REQUIRE(s.valid);
    REQUIRE(s.bar == -100);
    REQUIRE(s.value == -100);

    // Calls within the sample period are ignored
    rssiSmooth_update(&s, -60, 50);
    REQUIRE(s.bar == -100);

    // Jitter of +/-1 dB around -100 never changes the value
    long long t = 0;
    for (int i = 0; i < 50; i++) {
        t += RSSI_SMOOTH_SAMPLE_MS;
        rssiSmooth_update(&s, (i % 2) ? -99 : -101, t);
        REQUIRE(s.value == -100);
        REQUIRE(s.bar >= -101);
        REQUIRE(s.bar <= -99);
    }

    // A station coming up: bar within 1 dB after 0.8 s, value after 1 s
    for (int i = 0; i < 8; i++) {
        t += RSSI_SMOOTH_SAMPLE_MS;
        rssiSmooth_update(&s, -70, t);
    }
    REQUIRE(s.bar >= -71);
    t += RSSI_SMOOTH_SAMPLE_MS;
    rssiSmooth_update(&s, -70, t);
    t += RSSI_SMOOTH_SAMPLE_MS;
    rssiSmooth_update(&s, -70, t);
    REQUIRE(s.value == -70);

    // A steady 1 dB change shows after two value periods
    for (int i = 0; i < 6; i++) {
        t += RSSI_SMOOTH_SAMPLE_MS;
        rssiSmooth_update(&s, -71, t);
    }
    REQUIRE(s.value == -71);

    // The value changes at most about three times a second
    long long changes = 0;
    rssi_t last = s.value;
    for (int i = 0; i < 20; i++) {
        t += RSSI_SMOOTH_SAMPLE_MS;
        rssiSmooth_update(&s, (rssi_t)(-110 + 5 * (i % 4)), t);
        if (s.value != last)
            changes++;
        last = s.value;
    }
    REQUIRE(changes <= 7);
}

TEST_CASE("Squelch settings in dBm", "[utils]")
{
    // Off, older S-levels, dBm thresholds
    REQUIRE(sqlToRssi(0) == sLevelToRssi(0));
    REQUIRE(sqlToRssi(3) == -109);
    REQUIRE(sqlToRssi(11) == -53);
    REQUIRE(sqlToRssi(15) == -53);
    REQUIRE(sqlToRssi(109) == -109);
    REQUIRE(sqlToRssi(SQL_DBM_TOP) == -55);
    REQUIRE(sqlToRssi(SQL_DBM_BOTTOM) == -124);
    REQUIRE(sqlToRssi(121) == -121);

    // Up from off starts at the bottom, down from the bottom is off
    REQUIRE(sqlStep(0, +1) == SQL_DBM_BOTTOM);
    REQUIRE(sqlStep(0, -1) == 0);
    REQUIRE(sqlStep(SQL_DBM_BOTTOM, -1) == 0);

    // 3 dB steps, ends at the top
    REQUIRE(sqlStep(109, +1) == 106);
    REQUIRE(sqlStep(109, -1) == 112);
    REQUIRE(sqlStep(SQL_DBM_TOP, +1) == SQL_DBM_TOP);

    // Older S-levels move onto the grid at their threshold
    REQUIRE(sqlStep(3, +1) == 106);
    REQUIRE(sqlStep(3, -1) == 112);
    REQUIRE(sqlStep(1, -1) == SQL_DBM_BOTTOM);
    REQUIRE(sqlStep(SQL_DBM_BOTTOM, +1) == 121);
    REQUIRE(sqlStep(11, -1) == 58);
    REQUIRE(sqlStep(15, +1) == SQL_DBM_TOP);

    // Walking up and down covers every step and stays on the grid
    uint8_t sql = 0;
    int steps = 0;
    while (true) {
        uint8_t next = sqlStep(sql, +1);
        if (next == sql)
            break;
        sql = next;
        steps++;
        REQUIRE(((SQL_DBM_BOTTOM - sql) % SQL_DBM_STEP) == 0);
        REQUIRE(sqlToRssi(sql) == -(rssi_t)sql);
    }
    REQUIRE(sql == SQL_DBM_TOP);
    REQUIRE(steps == 24);
    while (sql != 0) {
        sql = sqlStep(sql, -1);
        steps--;
    }
    REQUIRE(steps == 0);

    // Absolute knob
    REQUIRE(sqlFromIndex(0) == 0);
    REQUIRE(sqlFromIndex(1) == SQL_DBM_BOTTOM);
    REQUIRE(sqlFromIndex(6) == 109);
    REQUIRE(sqlFromIndex(200) == SQL_DBM_TOP);
}
