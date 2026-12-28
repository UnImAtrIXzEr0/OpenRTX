/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * On a radio that can't do the highest FM mic gains, Settings > Audio >
 * Microphone > Gain NFM ends at the highest one it can do and shows the gain
 * that is in use, relative to the default of -4 dB.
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

TEST_CASE("Gain NFM ends at the highest gain of the radio", "[ui][audio]")
{
    state.charge = 100;
    state.channel.mode = OPMODE_FM;
    state.settings = default_settings;
    state.settings.vpLevel = 0;

    ui_init();
    state.ui_screen = SETTINGS_AUDIO_MIC;
    // The cursor starts on Gain NFM

    state.settings.fmMicAttNfm = 4;
    press(KEY_RIGHT);
    CHECK(state.settings.fmMicAttNfm == 3);
    press(KEY_RIGHT);
    CHECK(state.settings.fmMicAttNfm == 3);
    CHECK(value(AM_GAIN_NFM) == "+1 dB");

    // Stored by an older version or restored from another radio
    state.settings.fmMicAttNfm = 0;
    CHECK(value(AM_GAIN_NFM) == "+1 dB");
    press(KEY_LEFT);
    CHECK(state.settings.fmMicAttNfm == 4);

    // 25 kHz channels have the whole range
    state.settings.fmMicAttFm = 0;
    CHECK(value(AM_GAIN_FM) == "+6 dB");
}
