/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Frequency correction on Info > Test Page: built with CONFIG_REF_TRIM, see
 * ui_ref_trim_test in meson.build.
 */

#include <catch2/catch_test_macros.hpp>
#include <string>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "hwconfig.h"
#include "ui/ui_default.h"

int _ui_getTestPageValueName(char *buf, uint8_t max_len, uint8_t index);
}

// Returns true if the press asked for a new radio configuration
static bool press(keyboard_t k)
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
    return sync;
}

static std::string shown()
{
    char buf[32];
    ui_saveState();
    _ui_getTestPageValueName(buf, sizeof(buf), TP_REF_TRIM);
    return buf;
}

TEST_CASE("Frequency trim on the test page", "[ui][trim]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.channel.tx_frequency = 435000000;
    state.settings.refTrim = 0;
    state.testSignal = TEST_OFF;

    // Open Info > Test Page from its last but one entry
    state.ui_screen = MENU_INFO;
    press(KEY_UP);
    press(KEY_UP);
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MENU_TEST_PAGE);

    // The first entry is the test signal: no effect on the trim
    press(KEY_0);
    press(KNOB_RIGHT);
    press(KNOB_LEFT);
    CHECK(state.settings.refTrim == 0);

    press(KEY_DOWN);
    CHECK(shown() == "0");

    CHECK(press(KNOB_RIGHT));
    CHECK(shown() == "+1 +42Hz");
    for (int i = 0; i < 6; i++)
        CHECK(press(KNOB_LEFT));
    CHECK(shown() == "-5 -211Hz");
    state.channel.tx_frequency = 145000000;
    CHECK(shown() == "-5 -70Hz");

    // 0 resets, once
    CHECK(press(KEY_0));
    CHECK(state.settings.refTrim == 0);
    CHECK_FALSE(press(KEY_0));

    // Stops at both ends
    state.settings.refTrim = REF_TRIM_MAX;
    CHECK_FALSE(press(KNOB_RIGHT));
    CHECK(state.settings.refTrim == REF_TRIM_MAX);
    state.settings.refTrim = -REF_TRIM_MAX;
    CHECK_FALSE(press(KNOB_LEFT));
    CHECK(state.settings.refTrim == -REF_TRIM_MAX);

    // On another entry 0 does nothing, and the value stays when leaving
    state.settings.refTrim = 7;
    press(KEY_DOWN);
    press(KEY_0);
    press(KNOB_RIGHT);
    press(KEY_ESC);
    CHECK(state.ui_screen == MENU_INFO);
    CHECK(state.settings.refTrim == 7);
}
