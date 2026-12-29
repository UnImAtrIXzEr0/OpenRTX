/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_test.h"
#include "core/ui.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "core/event.h"
#include "core/state.h"
#include "core/battery.h"
#include "core/vfo.h"
#include "hwconfig.h"
#include "interfaces/platform.h"
#include "interfaces/nvmem.h"
#include "core/crc.h"
#include "interfaces/delays.h"

#define STATE_UPDATE_TICK_MS 100
#define NVM_WRITE_DEBOUNCE_MS 3000

/*
 * Battery voltage: the load of the RF power amplifier pulls the voltage down
 * by some hundred millivolt while transmitting. The filtered value is held
 * during a transmission and for a short recovery time after it, so that the
 * battery charge does not drop at every PTT press.
 */
#define VBAT_TX_HOLD_MS 5000
#define VBAT_INIT_SAMPLES 8

struct debouncer {
    uint16_t timeout;
    uint16_t crc;
};

state_t state;
pthread_mutex_t state_mutex;
static long long int lastUpdate = 0;
static long long int vbatHoldUntil = 0;
static uint32_t vbatFilt = 0; // Filtered battery voltage, mV in Q8.8
static struct debouncer settingsDb;
static struct debouncer vfoDb;

// Commonly used frequency steps, expressed in Hz
const uint32_t freq_steps[] = { 1000,  5000,  6250,  10000, 12500,
                                15000, 20000, 25000, 50000, 100000 };
const size_t n_freq_steps = sizeof(freq_steps) / sizeof(freq_steps[0]);

static void debouncer_init(struct debouncer *db, const void *data,
                           const size_t len)
{
    db->crc = crc_ccitt(data, len);
    db->timeout = 0;
}

static bool debouncer_update(struct debouncer *db, const void *data,
                             const size_t len)
{
    uint16_t crc = crc_ccitt(data, len);
    if (crc != db->crc) {
        db->crc = crc;
        db->timeout = NVM_WRITE_DEBOUNCE_MS / STATE_UPDATE_TICK_MS;
    } else if (db->timeout > 0) {
        db->timeout -= 1;
        return (db->timeout == 0);
    }

    return false;
}

static void migrateSettings(struct settings *new_settings,
                            const settings_t *old_settings)
{
    new_settings->brightness = old_settings->brightness;
    new_settings->contrast = old_settings->contrast;
    new_settings->voxLevel = old_settings->voxLevel;
    new_settings->utc_timezone = old_settings->utc_timezone;
    new_settings->display_timer = old_settings->display_timer;
    new_settings->vpLevel = old_settings->vpLevel;
    new_settings->vpPhoneticSpell = old_settings->vpPhoneticSpell;
    new_settings->macroMenuLatch = old_settings->macroMenuLatch;
    new_settings->gps_enabled = old_settings->gps_enabled;
    new_settings->gpsSetTime = old_settings->gpsSetTime;
    new_settings->m17_can_rx = old_settings->m17_can_rx;
    new_settings->showBatteryIcon = old_settings->showBatteryIcon;

    memset(new_settings->callsign, 0, sizeof(new_settings->callsign));
    strncpy(new_settings->callsign, old_settings->callsign, 10);
}

static void migrateVfo(channel_t *new_vfo, const channel_t *old_vfo,
                       const settings_t *old_settings)
{
    *new_vfo = cps_getDefaultChannel();

    new_vfo->mode = old_vfo->mode;
    new_vfo->bandwidth = old_vfo->bandwidth;
    new_vfo->rx_only = old_vfo->rx_only;
    new_vfo->m17_can = old_settings->m17_can;
    new_vfo->sqlLevel = old_settings->sqlLevel;
    new_vfo->power = old_vfo->power;
    new_vfo->rx_frequency = old_vfo->rx_frequency;
    new_vfo->tx_frequency = old_vfo->tx_frequency;
    new_vfo->scanList_index = old_vfo->scanList_index;
    new_vfo->groupList_index = old_vfo->groupList_index;
    strncpy(new_vfo->name, old_vfo->name, 32);
    strncpy(new_vfo->descr, old_vfo->descr, 32);
    new_vfo->ch_location = old_vfo->ch_location;
    strncpy(new_vfo->m17_dest, old_settings->m17_dest, 10);
    strncpy(new_vfo->M17_meta_text, old_settings->M17_meta_text, 53);

    switch (new_vfo->mode) {
        case OPMODE_M17:
            new_vfo->m17 = old_vfo->m17;
            break;
        case OPMODE_FM:
            new_vfo->fm = old_vfo->fm;
            break;
        case OPMODE_DMR:
            new_vfo->dmr = old_vfo->dmr;
            break;
    }
}

/*
 * True if data has not been stored yet: it changed, or its write is waiting
 * for the end of the debounce time. Nothing is pending afterwards.
 */
static bool debouncer_flush(struct debouncer *db, const void *data,
                            const size_t len)
{
    const uint16_t crc = crc_ccitt(data, len);
    const bool pending = (crc != db->crc) || (db->timeout > 0);

    db->crc = crc;
    db->timeout = 0;

    return pending;
}

/*
 * Note in the settings where the radio is: mode, channel and bank. The channel
 * of the USB test mode is not the user's, the last own one stays then.
 */
static void rememberChannel()
{
    if (usbTest_ownsChannel())
        return;

    state.settings.lastChannel = state.channel_index;
    state.settings.lastBank = state.bank;
    state.settings.lastBankOn = state.bank_enabled ? 1 : 0;
    state.settings.lastMemMode = state.memMode ? 1 : 0;
}

/*
 * The VFO to store: in channel mode the channel in use is a memory, and the VFO
 * waits in vfo_channel.
 */
static const channel_t *currentVfo()
{
    return state.memMode ? &state.vfo_channel : &state.channel;
}

static void updatePersistentStorage()
{
    struct settings settings;
    channel_t vfo;

    pthread_mutex_lock(&state_mutex);
    rememberChannel();
    settings = state.settings;
    vfo = *currentVfo();
    pthread_mutex_unlock(&state_mutex);

    if (debouncer_update(&settingsDb, &settings, sizeof(settings)))
        settings_save(&settings);

    // The channel of the USB test mode is not the user's: a radio that loses
    // its power meanwhile must not start with it
    if (usbTest_active())
        return;

    if (debouncer_update(&vfoDb, &vfo, sizeof(vfo)))
        vfo_save(&vfo);
}

void state_saveNow()
{
    struct settings settings;
    channel_t vfo;

    pthread_mutex_lock(&state_mutex);
    rememberChannel();
    settings = state.settings;
    vfo = *currentVfo();
    const bool testChannel = usbTest_ownsChannel();
    pthread_mutex_unlock(&state_mutex);

    // Never store a brightness of 0 to avoid booting with a black screen
    if (settings.brightness == 0)
        settings.brightness = 5;

    if (debouncer_flush(&settingsDb, &settings, sizeof(settings)))
        settings_save(&settings);

    // The channel of the USB test mode is not the user's
    if (testChannel)
        return;

    if (debouncer_flush(&vfoDb, &vfo, sizeof(vfo)))
        vfo_save(&vfo);
}

void state_init()
{
    settings_t oldSettings;
    channel_t oldVfo;
    int settingsRead, vfoRead;

    pthread_mutex_init(&state_mutex, NULL);

    settingsRead = nvm_readSettings(&oldSettings);
    vfoRead = nvm_readVfoChannelData(&oldVfo);

    /*
     * Load settings from new location first with a fallback to the old one.
     * TODO: remove in OpenRTX v0.6.x
     */
    if (settings_load(&state.settings) < 0) {
        if (settingsRead == 0)
            migrateSettings(&state.settings, &oldSettings);
        else
            state.settings = default_settings;
    }

    /*
     * Load VFO state from new location first with a fallback to the old one.
     * TODO: remove in OpenRTX v0.6.x
     */
    if (vfo_load(&state.channel) < 0) {
        if ((settingsRead == 0) && (vfoRead == 0))
            migrateVfo(&state.channel, &oldVfo, &oldSettings);
        else
            state.channel = cps_getDefaultChannel();
    }

    /*
     * Initialise remaining fields
     */
#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
    // The clock runs on while the radio is off, as long as it is supplied. Its
    // reset state is the year 0, so any other year means that it was set.
    state.timeValid = (state.time.year != 0);
#endif
    uint32_t vbatSum = 0;
    for (int i = 0; i < VBAT_INIT_SAMPLES; i++)
        vbatSum += platform_getVbat();
    state.v_bat = vbatSum / VBAT_INIT_SAMPLES;
    vbatFilt = ((uint32_t)state.v_bat) << 8;
    state.charge = battery_getCharge(state.v_bat);
    state.rssi = -127.0f;
    state.volume = platform_getVolumeLevel();

    // Back to the last channel. Its data is read by the user interface, once
    // the codeplug is open: until then state.channel is the VFO as well.
    state.vfo_channel = state.channel;
    state.channel_index = state.settings.lastChannel;
    state.bank = state.settings.lastBank;
    state.bank_enabled = (state.settings.lastBankOn != 0);
    state.memMode = (state.settings.lastMemMode != 0);
    state.rtxStatus = RTX_OFF;
    state.emergency = false;
    state.pttDisable = false;
    state.step_index = 4; // Default frequency step 12.5kHz
    state.txTimeout = false;
    state.reverse = false;
    state.testSignal = TEST_OFF;

    // Frequency step saved in the settings, as index + 1
    if ((state.settings.vfoStep != 0)
        && (state.settings.vfoStep <= n_freq_steps)) {
        state.step_index = state.settings.vfoStep - 1;
    }

    // Force brightness field to be in range 0 - 100
    if (state.settings.brightness > 100) {
        state.settings.brightness = 100;
    }

    debouncer_init(&settingsDb, &state.settings, sizeof(struct settings));
    debouncer_init(&vfoDb, &state.channel, sizeof(channel_t));
}

void state_terminate()
{
    // Never store a brightness of 0 to avoid booting with a black screen
    if (state.settings.brightness == 0) {
        state.settings.brightness = 5;
    }

    // Test mode values are never saved: restore the channel first
    usbTest_shutdown();

    rememberChannel();
    settings_save(&state.settings);
    vfo_save(currentVfo());
    pthread_mutex_destroy(&state_mutex);
}

void state_task()
{
    // Update radio state once every 100ms
    if ((getTick() - lastUpdate) < STATE_UPDATE_TICK_MS)
        return;

    lastUpdate = getTick();

    pthread_mutex_lock(&state_mutex);

    /*
     * Low-pass filtering: state.v_bat += 0.02 * (vbat - state.v_bat) at every
     * update (10 Hz), a time constant of about 5 s. The filter state keeps
     * 8 fractional bits; without them the integer steps left the value up to
     * 49 mV away from the input.
     *
     * NOTE: GD77 and DM-1801 already have an hardware low-pass filter on the
     * vbat pin. Adding also the digital one seems to cause more troubles than
     * benefits.
     */
    bool txOn = (rtx_getStatus()->opStatus == TX) || platform_getPttStatus();
    if (txOn)
        vbatHoldUntil = getTick() + VBAT_TX_HOLD_MS;

    if (getTick() >= vbatHoldUntil) {
        uint16_t vbat = platform_getVbat();
#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
        vbatFilt = ((uint32_t)vbat) << 8;
#else
        int32_t diff = (int32_t)(((uint32_t)vbat) << 8) - (int32_t)vbatFilt;
        vbatFilt = (uint32_t)((int32_t)vbatFilt + (diff / 50));
#endif
        state.v_bat = (vbatFilt + 128) >> 8;
    }

    /*
     * Update volume level, as a 50% average between previous value and a new
     * read of the knob position. This gives a good reactivity while preventing
     * the volume level to jitter when the knob is not being moved.
     */
    uint16_t vol = platform_getVolumeLevel() + state.volume;
    state.volume = vol / 2;

    state.charge = battery_getCharge(state.v_bat);
    state.rssi = rtx_getRssi();

#ifdef CONFIG_RTC
    state.time = platform_getCurrentTime();
#endif

    pthread_mutex_unlock(&state_mutex);

    updatePersistentStorage();
    ui_pushEvent(EVENT_STATUS, 0);
}

void state_resetSettingsAndVfo()
{
    // Who and where the operator is are no preferences: they stay, a radio
    // reset to its defaults must not transmit as somebody else
    char callsign[sizeof(state.settings.callsign)];
    char locator[sizeof(state.settings.locator)];
    memcpy(callsign, state.settings.callsign, sizeof(callsign));
    memcpy(locator, state.settings.locator, sizeof(locator));

    state.settings = default_settings;
    memcpy(state.settings.callsign, callsign, sizeof(callsign));
    memcpy(state.settings.locator, locator, sizeof(locator));

    state.channel = cps_getDefaultChannel();
    state.vfo_channel = state.channel;
    state.step_index = 4;
    state.reverse = false;
    state.testSignal = TEST_OFF;
}
