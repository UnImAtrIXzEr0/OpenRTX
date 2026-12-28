/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Settings > Audio > Microphone marks the default values with "(Std)", and an
 * M17 gain set back to the default is stored as such.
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

TEST_CASE("Default microphone values are marked", "[ui][audio]")
{
    state.settings = default_settings;
    const int def = codec_micGainDefaultDb();
    const std::string gain = std::to_string(def) + " dB";

    CHECK(value(AM_GAIN_M17) == gain + " (Std)");
    // Set by hand to the same gain
    settings_setM17MicDb(&state.settings, def);
    CHECK(value(AM_GAIN_M17) == gain + " (Std)");
    settings_setM17MicDb(&state.settings, 20);
    CHECK(value(AM_GAIN_M17) == "20 dB");

#ifdef CONFIG_DTMF
    CHECK(value(AM_GAIN_NFM) == "-4 dB (Std)");
    CHECK(value(AM_GAIN_FM) == "-6 dB (Std)");

    const uint8_t items[] = { AM_GAIN_NFM, AM_GAIN_FM, AM_COMPRESSOR };
    for (uint8_t item : items)
        CHECK(value(item).find(" (Std)") != std::string::npos);

    state.settings.fmMicAttNfm ^= 1;
    state.settings.fmMicAttFm ^= 1;
    state.settings.fmCompressor ^= 1;
    for (uint8_t item : items)
        CHECK(value(item).find("(Std)") == std::string::npos);
#endif
}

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
}
