/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Macro menu key handling. The events fed to the UI are the ones
 * input_scanKeyboard() produces: one event per change of the key state, with
 * all keys held, and one long-press event per key 700 ms after it was
 * pressed, again with all keys held at that moment.
 */

#include <catch2/catch_test_macros.hpp>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "ui/ui_default.h"
}

extern state_t state;
extern bool macro_latched;

static void keys(keyboard_t k, bool longPress = false)
{
    kbd_msg_t msg;
    msg.value = 0;
    msg.keys = k;
    msg.long_press = longPress ? 1 : 0;

    bool sync = false;
    REQUIRE(ui_pushEvent(EVENT_KBD, msg.value));
    ui_updateFSM(&sync);
}

static void setup(uint8_t latchSetting)
{
    // Release everything left over from a previous section
    keys(0);
    macro_latched = false;
    state.ui_screen = MAIN_VFO;
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings.macroMenuLatch = latchSetting;
    keys(0);
}

TEST_CASE("Macro menu: key 5 toggles the mode once", "[ui][macro]")
{
    SECTION("MONI passes its long press while 5 is held")
    {
        setup(1);
        keys(KEY_MONI);               //   0 ms
        keys(KEY_MONI | KEY_5);       // 560 ms
        keys(KEY_MONI | KEY_5, true); // 700 ms: MONI long press
        keys(KEY_MONI);               // 800 ms
        keys(0);                      // 1000 ms
        REQUIRE(state.channel.mode == OPMODE_M17);
        // A key was used while MONI was held: no latch
        REQUIRE(macro_latched == false);
    }

    SECTION("Key 5 held for longer than the long-press time")
    {
        setup(0);
        keys(KEY_MONI);
        keys(KEY_MONI | KEY_5);
        keys(KEY_MONI | KEY_5, true); // long press of key 5
        keys(KEY_MONI);
        keys(0);
        REQUIRE(state.channel.mode == OPMODE_M17);
    }

    SECTION("Another key pressed while 5 is still held")
    {
        setup(0);
        keys(KEY_MONI);
        keys(KEY_MONI | KEY_5);
        keys(KEY_MONI | KEY_5 | KEY_UP);
        keys(KEY_MONI);
        keys(0);
        REQUIRE(state.channel.mode == OPMODE_M17);
    }

    SECTION("Two separate presses toggle twice")
    {
        setup(0);
        keys(KEY_MONI);
        keys(KEY_MONI | KEY_5);
        keys(KEY_MONI);
        keys(KEY_MONI | KEY_5);
        keys(KEY_MONI);
        keys(0);
        REQUIRE(state.channel.mode == OPMODE_FM);
    }
}

TEST_CASE("Macro menu latch", "[ui][macro]")
{
    SECTION("Holding MONI on its own latches")
    {
        setup(1);
        keys(KEY_MONI);
        keys(KEY_MONI, true);
        keys(0);
        REQUIRE(macro_latched == true);

        // Latched: key 5 alone toggles once, also if held long
        keys(KEY_5);
        keys(KEY_5, true);
        keys(0);
        REQUIRE(state.channel.mode == OPMODE_M17);

        // A new MONI press releases the latch, holding it does not latch
        // again
        keys(KEY_MONI);
        REQUIRE(macro_latched == false);
        keys(KEY_MONI, true);
        keys(0);
        REQUIRE(macro_latched == false);
    }
}
