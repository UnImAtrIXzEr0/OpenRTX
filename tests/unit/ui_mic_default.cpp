/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Settings > Audio > Microphone shows the gains relative to the default, up to
 * 6 dB away from it, and an M17 gain set back to the default is stored as such.
 */

#include <catch2/catch_test_macros.hpp>
#include <string>

extern "C" {
#include "core/state.h"
#include "core/input.h"
#include "core/ui.h"
#include "core/event.h"
#include "core/audio_codec.h"
#include "hwconfig.h"
#include "ui/ui_default.h"

extern state_t last_state;

#ifdef CONFIG_DTMF
// The emulator has no DTMF decoder
char radio_readRxDtmf()
{
    return 0;
}
#endif

int _ui_getAudioMicValueName(char *buf, uint8_t max_len, uint8_t index);
}

static std::string value(uint8_t item)
{
    char buf[32] = "";
    last_state = state;
    _ui_getAudioMicValueName(buf, sizeof(buf), item);
    return buf;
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

TEST_CASE("Microphone gains are relative to the default", "[ui][audio]")
{
    state.settings = default_settings;
    const int def = codec_micGainDefaultDb();
    REQUIRE(def == 30);

    CHECK(value(AM_GAIN_M17) == "0 dB");
    // Set by hand to the same gain
    settings_setM17MicDb(&state.settings, def);
    CHECK(value(AM_GAIN_M17) == "0 dB");
    settings_setM17MicDb(&state.settings, 33);
    CHECK(value(AM_GAIN_M17) == "+3 dB");
    // Out of the range, stored by an older version
    settings_setM17MicDb(&state.settings, 20);
    CHECK(value(AM_GAIN_M17) == "-10 dB");

#ifdef CONFIG_DTMF
    CHECK(value(AM_GAIN_NFM) == "0 dB");
    CHECK(value(AM_GAIN_FM) == "0 dB");
    state.settings.fmMicAttNfm = 9;
    state.settings.fmMicAttFm = 0;
    CHECK(value(AM_GAIN_NFM) == "-5 dB");
    CHECK(value(AM_GAIN_FM) == "+3 dB");

    // The compressor has no zero, its default is marked
    CHECK(value(AM_COMPRESSOR).find(" (Std)") != std::string::npos);
    state.settings.fmCompressor ^= 1;
    CHECK(value(AM_COMPRESSOR).find("(Std)") == std::string::npos);
#endif
}

#ifdef CONFIG_DTMF
TEST_CASE("Choices of the FM pre-emphasis", "[ui][audio]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings = default_settings;
    state.settings.vpLevel = 0;

    ui_init();
    state.ui_screen = SETTINGS_AUDIO_MIC;
    // From Gain NFM over Gain FM, the M17 entries are hidden in FM
    press(KEY_DOWN);
    press(KEY_DOWN);

    CHECK(value(AM_PREEMPH) == "single");
    const char *next[] = { "OFF", "C6000", "double", "single" };
    for (const char *name : next) {
        press(KEY_RIGHT);
        CHECK(value(AM_PREEMPH) == name);
    }
}

TEST_CASE("Range of the FM mic gain", "[ui][audio]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings = default_settings;
    state.settings.vpLevel = 0;

    ui_init();
    state.ui_screen = SETTINGS_AUDIO_MIC;
    // The cursor starts on Gain NFM

    // The radio has no more gain than 4 dB above the default
    for (int i = 0; i < 10; i++)
        press(KEY_RIGHT);
    CHECK(state.settings.fmMicAttNfm == 0);
    CHECK(value(AM_GAIN_NFM) == "+4 dB");

    for (int i = 0; i < 20; i++)
        press(KEY_LEFT);
    CHECK(state.settings.fmMicAttNfm == 10);
    CHECK(value(AM_GAIN_NFM) == "-6 dB");

    // Out of the range: shown as it is, a step goes to the end of the range
    state.settings.fmMicAttNfm = 15;
    CHECK(value(AM_GAIN_NFM) == "-11 dB");
    press(KEY_RIGHT);
    CHECK(state.settings.fmMicAttNfm == 10);
}
#endif

TEST_CASE("M17 gain back on the default is stored as default", "[ui][audio]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_M17;
    state.settings = default_settings;
    state.settings.vpLevel = 0;
    const int def = codec_micGainDefaultDb();

    ui_init();
    state.ui_screen = SETTINGS_AUDIO_MIC;
    // The FM entries are hidden in M17 mode: the cursor starts on Gain M17

    press(KEY_RIGHT);
    CHECK(settings_m17MicDb(&state.settings) == def + 1);
    press(KEY_LEFT);
    CHECK(settings_m17MicDb(&state.settings) == 0);
    press(KEY_LEFT);
    CHECK(settings_m17MicDb(&state.settings) == def - 1);
    press(KEY_RIGHT);
    CHECK(settings_m17MicDb(&state.settings) == 0);

    // Up to 6 dB away from the default
    for (int i = 0; i < 10; i++)
        press(KEY_RIGHT);
    CHECK(settings_m17MicDb(&state.settings) == def + 6);
    for (int i = 0; i < 20; i++)
        press(KEY_LEFT);
    CHECK(settings_m17MicDb(&state.settings) == def - 6);
}
