/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Last Heard menu: the list is kept and shown in FM too, the green key opens
 * the details of a station, which stay on it while others are received.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cstring>
#include <string>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "core/lastheard.h"
#include "interfaces/delays.h"
#include "rtx/rtx.h"
#include "ui/ui_default.h"

extern bool lastHeardDetail;
extern bool _ui_menuItemHidden(uint8_t screen, uint8_t item);
extern const char *_ui_lastHeardCallsign(uint8_t index);
}

static void press(keyboard_t k)
{
    bool sync = false;
    kbd_msg_t msg;
    msg.value = 0;
    msg.keys = k;
    REQUIRE(ui_pushEvent(EVENT_KBD, msg.value));
    ui_updateFSM(&sync);
    msg.value = 0;
    REQUIRE(ui_pushEvent(EVENT_KBD, msg.value));
    ui_updateFSM(&sync);
}

static void statusEvent()
{
    bool sync = false;
    REQUIRE(ui_pushEvent(EVENT_STATUS, 0));
    ui_updateFSM(&sync);
}

// A complete transmission, ended before now
static void hear(const char *call)
{
    datetime_t time = {};
    struct lastheardRx rx = {};
    rx.receiving = true;
    rx.src = call;
    rx.dst = "ALL";
    rx.rssi = -90;
    lastheard_update(&rx, getTick() - 5000, time, false);
    rx.receiving = false;
    lastheard_update(&rx, getTick(), time, false);
}

// Two stations heard in M17, HB9AAA last
static void start(uint8_t mode)
{
    rtxStatus_t *status = const_cast<rtxStatus_t *>(rtx_getStatus());
    status->opMode = OPMODE_FM;
    status->lsfOk = false;

    ui_init();
    state.charge = 100;
    state.channel.mode = OPMODE_M17;
    strcpy(state.channel.m17_dest, "ALL");
    state.settings = default_settings;
    state.settings.vpLevel = 0;
    state.ui_screen = MAIN_VFO;
    lastHeardDetail = false;

    lastheard_terminate();
    hear("DL1BBB");
    hear("HB9AAA");
    statusEvent();
    state.channel.mode = mode;
}

static void openLastHeard()
{
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MENU_TOP);
    for (int i = 0; (i < 20) && (state.ui_screen == MENU_TOP); i++) {
        press(KEY_ENTER);
        if (state.ui_screen == MENU_LAST_HEARD)
            return;
        if (state.ui_screen != MENU_TOP)
            press(KEY_ESC);
        press(KEY_DOWN);
    }
    FAIL("Last Heard is not in the main menu");
}

TEST_CASE("Last Heard is kept between FM and M17", "[ui][lastheard]")
{
    start(OPMODE_M17);

    for (uint8_t mode : { OPMODE_FM, OPMODE_M17, OPMODE_FM }) {
        state.channel.mode = mode;
        statusEvent();
        INFO("Mode " << int(mode));
        CHECK_FALSE(_ui_menuItemHidden(MENU_TOP, M_LAST_HEARD));
        REQUIRE(lastheard_stationCount() >= 2);
        CHECK(std::string(_ui_lastHeardCallsign(0)) == "HB9AAA");
        CHECK(std::string(_ui_lastHeardCallsign(1)) == "DL1BBB");
    }
}

TEST_CASE("Green opens the details of the station", "[ui][lastheard]")
{
    const uint8_t mode = GENERATE(OPMODE_FM, OPMODE_M17);
    start(mode);
    openLastHeard();
    CHECK_FALSE(lastHeardDetail);

    press(KEY_DOWN);
    press(KEY_ENTER);
    CHECK(lastHeardDetail);
    CHECK(state.ui_screen == MENU_LAST_HEARD);
    CHECK(std::string(state.channel.m17_dest) == "ALL");

    // Red: back to the list, green again: details
    press(KEY_ESC);
    CHECK_FALSE(lastHeardDetail);
    CHECK(state.ui_screen == MENU_LAST_HEARD);
    press(KEY_ENTER);
    REQUIRE(lastHeardDetail);

    // Green in the details sets the destination, in M17 only
    press(KEY_ENTER);
    if (mode == OPMODE_M17) {
        CHECK(state.ui_screen == MAIN_VFO);
        CHECK(std::string(state.channel.m17_dest) == "DL1BBB");
    } else {
        CHECK(state.ui_screen == MENU_LAST_HEARD);
        CHECK(lastHeardDetail);
        CHECK(std::string(state.channel.m17_dest) == "ALL");
    }
}

TEST_CASE("Details stay on their station", "[ui][lastheard]")
{
    start(OPMODE_M17);
    openLastHeard();
    press(KEY_ENTER);
    REQUIRE(lastHeardDetail);

    // Another station is received and moves to the top of the list
    rtxStatus_t *status = const_cast<rtxStatus_t *>(rtx_getStatus());
    status->opMode = OPMODE_M17;
    status->lsfOk = true;
    strcpy(status->M17_src, "F4CCC");
    statusEvent();
    REQUIRE(std::string(_ui_lastHeardCallsign(0)) == "F4CCC");
    CHECK(lastHeardDetail);

    press(KEY_ENTER);
    CHECK(std::string(state.channel.m17_dest) == "HB9AAA");

    status->lsfOk = false;
    lastheard_terminate();
}

TEST_CASE("Clock set before the radio was switched on", "[state][lastheard]")
{
    // The emulator has the clock of the host, which is set
    state.timeValid = false;
    state_init();
    CHECK(state.time.year != 0);
#ifdef CONFIG_RTC
    CHECK(state.timeValid);
#endif
    state_terminate();
}
