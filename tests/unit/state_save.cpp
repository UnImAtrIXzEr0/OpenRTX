/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * state_saveNow(): changes not stored yet are written before a restart, and
 * the channel of the USB test mode is not. Also what a reset to the defaults
 * keeps.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <string>

extern "C" {
#include "core/state.h"
#include "core/battery.h"
#include "core/event.h"
#include "core/ui.h"
#include "core/usb_test.h"
#include "core/vfo.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
}

static struct settings storedSettings;
static channel_t storedVfo;
static int settingsWrites = 0;
static int vfoWrites = 0;
static bool testMode = false;
static bool testChannel = false;
static rtxStatus_t rtxStatus;

extern "C" {
int settings_load(struct settings *s)
{
    *s = storedSettings;
    return 0;
}

int settings_save(const struct settings *s)
{
    storedSettings = *s;
    settingsWrites++;
    return 0;
}

int vfo_load(channel_t *vfo)
{
    *vfo = storedVfo;
    return 0;
}

int vfo_save(const channel_t *vfo)
{
    storedVfo = *vfo;
    vfoWrites++;
    return 0;
}

int nvm_readSettings(settings_t *)
{
    return -1;
}

int nvm_readVfoChannelData(channel_t *)
{
    return -1;
}

channel_t cps_getDefaultChannel()
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.rx_frequency = 430000000;
    return ch;
}

bool usbTest_active()
{
    return testMode;
}

bool usbTest_ownsChannel()
{
    return testChannel;
}

void usbTest_shutdown()
{
}

datetime_t platform_getCurrentTime()
{
    return {};
}

uint16_t platform_getVbat()
{
    return 7400;
}

uint8_t platform_getVolumeLevel()
{
    return 0;
}

bool platform_getPttStatus()
{
    return false;
}

uint8_t battery_getCharge(uint16_t)
{
    return 100;
}

const rtxStatus_t *rtx_getStatus()
{
    return &rtxStatus;
}

rssi_t rtx_getRssi()
{
    return -127;
}

long long getTick()
{
    return 0;
}

bool ui_pushEvent(const uint8_t, const uint32_t)
{
    return true;
}
}

static void start()
{
    storedSettings = default_settings;
    storedVfo = cps_getDefaultChannel();
    settingsWrites = 0;
    vfoWrites = 0;
    testMode = false;
    testChannel = false;
    state_init();
}

TEST_CASE("Changes are saved at once", "[state]")
{
    start();
    state_saveNow();
    CHECK(settingsWrites == 0);
    CHECK(vfoWrites == 0);

    state.settings.txTimeout = 5;
    state_saveNow();
    CHECK(settingsWrites == 1);
    CHECK(storedSettings.txTimeout == 5);
    CHECK(vfoWrites == 0);

    // Also while the periodic save waits for the end of the changes
    state.channel.rx_frequency = 433475000;
    state_task();
    CHECK(vfoWrites == 0);
    state_saveNow();
    CHECK(vfoWrites == 1);
    CHECK(storedVfo.rx_frequency == 433475000);

    // Nothing left to do, neither now nor later
    state_saveNow();
    for (int i = 0; i < 100; i++)
        state_task();
    CHECK(settingsWrites == 1);
    CHECK(vfoWrites == 1);
}

TEST_CASE("The channel of the test mode is not saved", "[state]")
{
    start();
    testMode = true;
    testChannel = true;
    state.channel.rx_frequency = 144800000;
    state.settings.txTimeout = 5;
    state_saveNow();
    CHECK(settingsWrites == 1);
    CHECK(vfoWrites == 0);

    // The mode has ended, but the user's channel is not back yet
    testMode = false;
    state_saveNow();
    CHECK(vfoWrites == 0);

    testChannel = false;
    state.channel.rx_frequency = 430000000;
    state_saveNow();
    CHECK(storedVfo.rx_frequency == 430000000);
}

TEST_CASE("A dark display is not saved", "[state]")
{
    start();
    state.settings.brightness = 0;
    state_saveNow();
    CHECK(storedSettings.brightness == 5);
}

TEST_CASE("Reset to the defaults keeps callsign and locator", "[state]")
{
    start();
    strcpy(state.settings.callsign, "AB1CDE");
    strcpy(state.settings.locator, "JO62");
    state.settings.txTimeout = 5;
    state.channel.rx_frequency = 433475000;

    state_resetSettingsAndVfo();
    CHECK(std::string(state.settings.callsign) == "AB1CDE");
    CHECK(std::string(state.settings.locator) == "JO62");
    CHECK(state.settings.txTimeout == default_settings.txTimeout);
    CHECK(state.channel.rx_frequency == 430000000);
}

TEST_CASE("Mode, channel and VFO survive a restart", "[state]")
{
    start();
    CHECK_FALSE(state.memMode);
    CHECK(state.channel_index == 0);

    // Channel mode: the channel in use is not the VFO
    state.vfo_channel.rx_frequency = 433475000;
    state.channel.rx_frequency = 439000000;
    state.memMode = true;
    state.channel_index = 7;
    state.bank_enabled = true;
    state.bank = 3;

    SECTION("stored before a transfer")
    {
        state_saveNow();
    }
    SECTION("stored at power off")
    {
        state_terminate();
    }

    CHECK(storedVfo.rx_frequency == 433475000);
    state.memMode = false;
    state.channel_index = 0;
    state.bank_enabled = false;
    state.bank = 0;
    state_init();
    CHECK(state.memMode);
    CHECK(state.channel_index == 7);
    CHECK(state.bank_enabled);
    CHECK(state.bank == 3);
    CHECK(state.channel.rx_frequency == 433475000);
    CHECK(state.vfo_channel.rx_frequency == 433475000);
}

TEST_CASE("The test mode does not change the last channel", "[state]")
{
    start();
    state.channel_index = 7;
    state.memMode = true;
    state_saveNow();

    testChannel = true;
    state.memMode = false;
    state.channel_index = 2;
    state_saveNow();
    CHECK(storedSettings.lastMemMode == 1);
    CHECK(storedSettings.lastChannel == 7);
    state.memMode = false;
}
