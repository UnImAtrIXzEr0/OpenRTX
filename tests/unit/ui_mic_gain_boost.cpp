/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Settings > Audio > Microphone on a radio that can do more than 0 dB of FM mic
 * gain: the whole range around the default, and how the gain is stored.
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

extern state_t last_state;

// The emulator has no DTMF decoder
char radio_readRxDtmf()
{
    return 0;
}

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

TEST_CASE("FM mic gain above 0 dB", "[ui][audio]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings = default_settings;
    state.settings.vpLevel = 0;

    ui_init();
    state.ui_screen = SETTINGS_AUDIO_MIC;
    // The cursor starts on Gain NFM, default -1 dB
    CHECK(value(AM_GAIN_NFM) == "0 dB");
    press(KEY_RIGHT);
    CHECK(settings_fmMicGain(&state.settings, false) == 0);
    press(KEY_RIGHT);
    CHECK(settings_fmMicGain(&state.settings, false) == 1);
    CHECK(value(AM_GAIN_NFM) == "+2 dB");
    // Above 0 dB there is no attenuation
    CHECK(state.settings.fmMicAttNfm == 0);

    for (int i = 0; i < 10; i++)
        press(KEY_RIGHT);
    CHECK(settings_fmMicGain(&state.settings, false) == 5);
    CHECK(value(AM_GAIN_NFM) == "+6 dB");
    // The other bandwidth is not touched
    CHECK(settings_fmMicGain(&state.settings, true) == -3);

    for (int i = 0; i < 20; i++)
        press(KEY_LEFT);
    CHECK(settings_fmMicGain(&state.settings, false) == -7);
    CHECK(state.settings.fmMicBoostNfm == 0);
    CHECK(value(AM_GAIN_NFM) == "-6 dB");

    press(KEY_DOWN);
    for (int i = 0; i < 10; i++)
        press(KEY_RIGHT);
    CHECK(settings_fmMicGain(&state.settings, true) == 3);
    CHECK(value(AM_GAIN_FM) == "+6 dB");
}

TEST_CASE("A gain outside the range only moves towards it", "[ui][audio]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings = default_settings;
    state.settings.vpLevel = 0;
    ui_init();
    state.ui_screen = SETTINGS_AUDIO_MIC;

    // As stored by beta.4: 9 dB of attenuation, the range ends at -7 dB
    settings_setFmMicGain(&state.settings, false, -9);
    press(KEY_LEFT);
    CHECK(settings_fmMicGain(&state.settings, false) == -9);
    press(KEY_RIGHT);
    CHECK(settings_fmMicGain(&state.settings, false) == -7);
    press(KEY_LEFT);
    CHECK(settings_fmMicGain(&state.settings, false) == -7);
}

TEST_CASE("FM mic gain is stored and read back", "[settings]")
{
    struct settings s = default_settings;
    for (bool wide : { false, true }) {
        for (int gain = -15; gain <= 15; gain++) {
            settings_setFmMicGain(&s, wide, gain);
            CHECK(settings_fmMicGain(&s, wide) == gain);
        }
    }
}
