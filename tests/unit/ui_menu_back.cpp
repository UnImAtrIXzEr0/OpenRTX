/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Red leaves a menu on the entry that was open. Entries whose function is
 * switched off are hidden, the callsign is reachable in both modes, and the
 * tail elimination is in the FM settings.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <string>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "interfaces/radio.h"
#include "hwconfig.h"
#include "ui/ui_default.h"

extern state_t last_state;
extern bool _ui_menuItemHidden(uint8_t screen, uint8_t item);
int _ui_getAudioMicValueName(char *buf, uint8_t max_len, uint8_t index);
int _ui_getFMValueName(char *buf, uint8_t max_len, uint8_t index);

// The emulator has neither a DTMF decoder nor tail elimination
char radio_readRxDtmf()
{
    return 0;
}

uint8_t radio_checkRxTail()
{
    return 0;
}

void radio_rearmRxTail()
{
}

void radio_startTxTail(const uint8_t)
{
}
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

static void start(uint8_t mode)
{
    ui_init();
    state.charge = 100;
    state.channel.mode = mode;
    state.settings = default_settings;
    state.settings.vpLevel = 0;
    state.ui_screen = MAIN_VFO;
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MENU_TOP);
}

// Entry n of the menu (0 = first), counted as shown, is opened and left again
static uint8_t openEntry(int n)
{
    for (int i = 0; i < n; i++)
        press(KEY_DOWN);
    press(KEY_ENTER);
    return state.ui_screen;
}

TEST_CASE("Red goes back to the entry that was open", "[ui][menu]")
{
    const uint8_t mode = GENERATE(OPMODE_FM, OPMODE_M17);
    start(mode);

    // Settings is the last but one entry: up twice
    press(KEY_UP);
    press(KEY_UP);
    press(KEY_ENTER);
    REQUIRE(state.ui_screen == MENU_SETTINGS);

    // Each entry of Settings: after red, green opens the same screen again
    uint8_t opened = 0;
    for (int i = 0; i < settings_num; i++) {
        const uint8_t screen = openEntry((i == 0) ? 0 : 1);
        INFO("Settings entry " << i << ", screen " << int(screen));
        REQUIRE(screen != MENU_SETTINGS);
        press(KEY_ESC);
        REQUIRE(state.ui_screen == MENU_SETTINGS);
        press(KEY_ENTER);
        CHECK(state.ui_screen == screen);
        press(KEY_ESC);
        if (screen == SETTINGS_DISPLAY)
            opened++;
    }
    // Hidden entries make the list shorter: it wrapped around at most once
    CHECK(opened >= 1);
    CHECK(opened <= 2);

    press(KEY_ESC);
    REQUIRE(state.ui_screen == MENU_TOP);
    press(KEY_ENTER);
    CHECK(state.ui_screen == MENU_SETTINGS);
    press(KEY_ESC);
    press(KEY_ESC);
    REQUIRE(state.ui_screen == MAIN_VFO);

    // Opened anew, a menu starts at the top
    press(KEY_ENTER);
    press(KEY_ENTER);
    CHECK(state.ui_screen == MENU_CHANNEL_SETUP);
}

TEST_CASE("Main menu entries come back as well", "[ui][menu]")
{
    start(OPMODE_M17);
    state.gpsDetected = true; // All entries shown: position = item
    int tested = 0;
    for (int item = 0; item < menu_num; item++) {
        // Those need a codeplug
        if ((item != M_BANK) && (item != M_CHANNEL) && (item != M_SCAN)) {
            press(KEY_ENTER);
            const uint8_t screen = state.ui_screen;
            INFO("Entry " << item << ", screen " << int(screen));
            REQUIRE(screen != MENU_TOP);
            press(KEY_ESC);
            REQUIRE(state.ui_screen == MENU_TOP);
            press(KEY_ENTER);
            CHECK(state.ui_screen == screen);
            press(KEY_ESC);
            tested++;
        }
        press(KEY_DOWN);
    }
    CHECK(tested >= 4);
}

TEST_CASE("Settings are shown in both modes", "[ui][menu]")
{
    state.settings = default_settings;
    for (uint8_t mode : { OPMODE_FM, OPMODE_M17 }) {
        state.channel.mode = mode;
        CHECK_FALSE(_ui_menuItemHidden(MENU_SETTINGS, S_M17));
        CHECK_FALSE(_ui_menuItemHidden(MENU_SETTINGS, S_FM));
        CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO, AU_SPEAKER));
        for (uint8_t item :
             { AM_GAIN_NFM, AM_GAIN_FM, AM_GAIN_M17, AM_FILTER_M17, AM_BASS_M17,
               AM_TREBLE_M17, AM_PREEMPH, AM_COMPRESSOR, AM_AGC })
            CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, item));
        for (uint8_t item :
             { AS_LEVEL_M17, AS_BASS_M17, AS_TREBLE_M17, AS_DEEMPH })
            CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO_SPK, item));

        // Off by default: their levels have no effect
        CHECK(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_COMP_POINT));
        CHECK(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_AGC_LEVEL));
    }
}

TEST_CASE("Levels of functions that are off are hidden", "[ui][audio]")
{
    state.channel.mode = OPMODE_FM;
    state.settings = default_settings;
    state.settings.fmCompressor = 0;
    state.settings.fmMicAgc = 0;
    CHECK(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_COMP_POINT));
    CHECK(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_AGC_LEVEL));
    CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_COMPRESSOR));
    CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_AGC));

    state.settings.fmCompressor = 1;
    CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_COMP_POINT));
    CHECK(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_AGC_LEVEL));
    state.settings.fmMicAgc = 1;
    CHECK_FALSE(_ui_menuItemHidden(SETTINGS_AUDIO_MIC, AM_AGC_LEVEL));
}

TEST_CASE("Pre-emphasis is on or off, double counts as on", "[ui][audio]")
{
    char buf[16];
    start(OPMODE_FM);
    state.settings.fmPreEmph = FM_PREEMPH_DOUBLE;
    CHECK(settings_fmPreEmph(&state.settings) == FM_PREEMPH_SINGLE);
    last_state = state;
    _ui_getAudioMicValueName(buf, sizeof(buf), AM_PREEMPH);
    CHECK(std::string(buf) == "ON");

    state.ui_screen = SETTINGS_AUDIO_MIC;
    // The M17 entries come in between, also in FM
    for (int i = 0; i < AM_PREEMPH; i++)
        press(KEY_DOWN);
    press(KEY_RIGHT);
    CHECK(state.settings.fmPreEmph == FM_PREEMPH_OFF);
    press(KEY_RIGHT);
    CHECK(state.settings.fmPreEmph == FM_PREEMPH_SINGLE);
    press(KEY_LEFT);
    CHECK(state.settings.fmPreEmph == FM_PREEMPH_OFF);
}

TEST_CASE("Tail elimination in the FM settings", "[ui][menu]")
{
    char buf[16];
    start(OPMODE_FM);
    state.ui_screen = SETTINGS_FM;
    state.settings.ctcssTail = CTCSS_TAIL_OFF;
    press(KEY_RIGHT);
    CHECK(state.settings.ctcssTail == CTCSS_TAIL_120);
    last_state = state;
    _ui_getFMValueName(buf, sizeof(buf), FM_CTCSS_TAIL);
    CHECK(std::string(buf) == "120");
    // Green has nothing to open there
    press(KEY_ENTER);
    press(KEY_LEFT);
    CHECK(state.settings.ctcssTail == CTCSS_TAIL_OFF);

    // The memories below are text inputs
    press(KEY_DOWN);
    press(KEY_ENTER);
    press(KEY_1);
    press(KEY_ENTER);
    CHECK(std::string(state.settings.dtmfMem[0]) == "1");
    press(KEY_ESC);
    CHECK(state.ui_screen == MENU_SETTINGS);
}

TEST_CASE("Meta text entered in channel mode is kept for the VFO", "[ui][menu]")
{
    start(OPMODE_M17);
    state.vfo_channel = state.channel;
    state.vfo_channel.M17_meta_text[0] = '\0';
    state.memMode = true;
    state.ui_screen = SETTINGS_M17;
    for (int i = 0; i < M17_METATEXT; i++)
        press(KEY_DOWN);
    press(KEY_ENTER);
    press(KEY_1);
    press(KEY_ENTER);
    const std::string text = state.channel.M17_meta_text;
    CHECK(text.empty() == false);
    // The one stored at power off
    CHECK(std::string(state.vfo_channel.M17_meta_text) == text);
    state.memMode = false;
}
