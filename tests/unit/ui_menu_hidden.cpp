/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Menu entries without any effect on the radio are hidden. Built twice: with
 * the configuration of the emulator and with the CONFIG_NO_* flags set, see
 * ui_menu_hidden_none_test in meson.build.
 */

#include <catch2/catch_test_macros.hpp>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "interfaces/platform.h"
#include "hwconfig.h"
#include "ui/ui_default.h"

extern bool _ui_menuItemHidden(uint8_t screen, uint8_t item);
int _ui_handleToneSelectScroll(bool direction_up);
}

#ifdef CONFIG_NO_LED
static const bool missing = true;
#else
static const bool missing = false;
#endif

static const uint8_t INFO_HW_VERSION = 6;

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

TEST_CASE("Entries without effect on the radio are hidden", "[ui][menu]")
{
    state.channel.mode = OPMODE_FM;
    CHECK(_ui_menuItemHidden(MENU_TOP, M_BANK) == missing);
    CHECK(_ui_menuItemHidden(MENU_TOP, M_CHANNEL) == missing);
    CHECK(_ui_menuItemHidden(MENU_CHANNEL_SETUP, CH_RX_TONE) == missing);
    CHECK(_ui_menuItemHidden(MENU_INFO, INFO_HW_VERSION) == missing);
    CHECK(_ui_menuItemHidden(SETTINGS_DISPLAY, D_STANDBY_LED) == missing);
    CHECK(_ui_menuItemHidden(SETTINGS_ACCESSIBILITY, A_LEVEL) == missing);
    CHECK(_ui_menuItemHidden(SETTINGS_ACCESSIBILITY, A_PHONETIC) == missing);
    CHECK(_ui_menuItemHidden(MENU_TEST_PAGE, TP_CTCSS) == missing);

    // Always there
    CHECK_FALSE(_ui_menuItemHidden(MENU_TOP, M_SETTINGS));
    CHECK_FALSE(_ui_menuItemHidden(MENU_CHANNEL_SETUP, CH_TONE_MODE));
    CHECK_FALSE(_ui_menuItemHidden(SETTINGS_DISPLAY, D_TIMER));
    CHECK_FALSE(_ui_menuItemHidden(SETTINGS_ACCESSIBILITY, A_MACRO_LATCH));
}

TEST_CASE("Info shows the ranges of the fitted bands only", "[ui][menu]")
{
    const hwInfo_t *info = platform_getHwInfo();
    CHECK(_ui_menuItemHidden(MENU_INFO, 4) == (info->vhf_band == 0));
    CHECK(_ui_menuItemHidden(MENU_INFO, 5) == (info->uhf_band == 0));
}

TEST_CASE("Cursor moves off a hidden first entry", "[ui][menu]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings.macroMenuLatch = 0;
    state.settings.vpLevel = 0;
    state.ui_screen = SETTINGS_ACCESSIBILITY;
    press(KEY_RIGHT);

    // The first shown entry takes the key: Macro Latch without Voice
    CHECK(state.settings.macroMenuLatch == (missing ? 1 : 0));
    CHECK((state.settings.vpLevel == 0) == missing);
}

TEST_CASE("CTCSS cycles without RX tone if it cannot be decoded", "[ui][menu]")
{
    state.channel.fm.txToneEn = 0;
    state.channel.fm.rxToneEn = 1;

    bool rxSeen = false;
    bool txSeen = false;
    for (int i = 0; i < 4; i++) {
        _ui_handleToneSelectScroll(true);
        rxSeen |= state.channel.fm.rxToneEn;
        txSeen |= state.channel.fm.txToneEn;
    }

    CHECK(rxSeen == !missing);
    CHECK(txSeen);
}
