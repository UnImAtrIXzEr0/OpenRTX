/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * A reflector as M17 destination applies to one transmission, then the
 * destination goes back to ALL, unless the setting keeps it.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <string>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "emulator.h"
#include "ui/ui_default.h"
}

extern state_t state;

/** Set the PTT and let the UI process an event, as during normal operation */
static bool ptt(bool pressed)
{
    bool sync = false;

    emulator_state.PTTstatus = pressed;
    REQUIRE(ui_pushEvent(EVENT_STATUS, 0));
    ui_updateFSM(&sync);

    return sync;
}

static void setDest(const char *dest)
{
    memset(state.channel.m17_dest, 0, sizeof(state.channel.m17_dest));
    strncpy(state.channel.m17_dest, dest, sizeof(state.channel.m17_dest) - 1);
}

static std::string dest()
{
    return std::string(state.channel.m17_dest);
}

static void setup(const char *dst)
{
    ptt(false);
    state.ui_screen = MAIN_VFO;
    state.charge = 100;
    state.channel.mode = OPMODE_M17;
    state.channel.rx_only = false;
    state.txTimeout = false;
    state.pttDisable = false;
    state.settings.m17KeepReflDest = 0;
    setDest(dst);
}

TEST_CASE("Reflector destination applies to one transmission", "[ui][m17]")
{
    setup("M17-D22 C");

    // Kept until and while transmitting
    ptt(false);
    CHECK(dest() == "M17-D22 C");
    ptt(true);
    ptt(true);
    CHECK(dest() == "M17-D22 C");

    // The RTX has to get the new destination
    CHECK(ptt(false));
    CHECK(dest() == "ALL");

    // Selected again it applies once more
    setDest("M17-D22 C");
    ptt(true);
    CHECK(dest() == "M17-D22 C");
    ptt(false);
    CHECK(dest() == "ALL");
}

TEST_CASE("Reflector destination is kept if set so", "[ui][m17]")
{
    setup("M17-D22 C");
    state.settings.m17KeepReflDest = 1;
    ptt(true);
    ptt(false);
    CHECK(dest() == "M17-D22 C");
}

TEST_CASE("Other destinations are kept", "[ui][m17]")
{
    for (const char *call : { "DB2OE", "ECHO", "ALL", "" }) {
        setup(call);
        ptt(true);
        ptt(false);
        CHECK(dest() == call);
    }
}

TEST_CASE("Destination changed while transmitting is kept", "[ui][m17]")
{
    setup("M17-D22 C");
    ptt(true);
    setDest("M17-DEU A");
    ptt(false);
    CHECK(dest() == "M17-DEU A");

    // It was not sent yet: it applies to the next transmission
    ptt(true);
    ptt(false);
    CHECK(dest() == "ALL");
}

TEST_CASE("PTT without a transmission does not use up the reflector",
          "[ui][m17]")
{
    SECTION("FM")
    {
        setup("M17-D22 C");
        state.channel.mode = OPMODE_FM;
    }

    SECTION("Receive only channel")
    {
        setup("M17-D22 C");
        state.channel.rx_only = true;
    }

    ptt(true);
    ptt(false);
    CHECK(dest() == "M17-D22 C");
}

TEST_CASE("Transmission stopped by the time limit uses up the reflector",
          "[ui][m17]")
{
    setup("M17-D22 C");
    ptt(true);
    state.txTimeout = true;
    ptt(true);
    ptt(false);
    CHECK(dest() == "ALL");
}
