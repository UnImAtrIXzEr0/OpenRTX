/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef STATE_H
#define STATE_H

#include "core/datatypes.h"
#include "core/settings.h"
#include <pthread.h>
#include <stdbool.h>
#include "core/cps.h"
#include "core/gps.h"
#include "core/test_signal.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Part of this structure has been commented because the corresponding
 * functionality is not yet implemented.
 * Uncomment once the related feature is ready
 */
typedef struct {
    uint8_t devStatus;
    datetime_t time;
    uint16_t v_bat;
    uint8_t charge;
    rssi_t rssi;
    uint8_t volume;

    uint8_t ui_screen;
    uint8_t tuner_mode;

    uint16_t channel_index;
    channel_t channel;
    channel_t vfo_channel;
    bool bank_enabled;
    uint16_t bank;
    bool memMode; ///< Channel mode: the channel is a memory, vfo_channel the VFO
    uint8_t rtxStatus;
    bool tone_enabled;
    bool monitor; ///< FM squelch held open (function key)

    bool emergency;
    struct settings settings;
    gps_t gps_data;
    bool gps_set_time;
#ifdef CONFIG_RTC
    bool timeValid; ///< Clock set by GPS or by hand and not reset since
#endif
    bool gpsDetected;
    bool backup_eflash;
    bool restore_eflash;
    bool pttDisable;
    uint8_t step_index;
    bool txTimeout; ///< Transmit time limit reached, TX blocked until PTT release
    bool reverse; ///< RX and TX frequencies swapped (repeater input listening)
    uint8_t testSignal; ///< Test signal sent instead of the mic, never saved
} state_t;

extern const uint32_t freq_steps[];
extern const size_t n_freq_steps;

enum TunerMode {
    VFO = 0,
    CH,
    SCAN,
    CHSCAN,
};

enum RtxStatus {
    RTX_OFF = 0,
    RTX_RX,
    RTX_TX,
};

enum DeviceStatus {
    PWROFF = 0,
    STARTUP,
    RUNNING,
    DATATRANSFER,
    SHUTDOWN,
};

extern state_t state;
extern pthread_mutex_t state_mutex;

/**
 * Initialise radio state mutex and radio state variable, reading the
 * informations from device drivers.
 */
void state_init();

/**
 * Terminate the radio state saving persistent settings to flash and destroy
 * the state mutex.
 */
void state_terminate();

/**
 * Update radio state fetching data from device drivers.
 */
void state_task();

/**
 * Store the settings and the VFO channel right away if they changed, without
 * waiting for the debounce time of the periodic save. For use before the radio
 * restarts without state_terminate(), e.g. after a flash transfer. The channel
 * set by the USB test mode is never stored. To be called from the thread that
 * runs state_task().
 */
void state_saveNow();

/**
 * Reset the fields of radio state containing user settings and VFO channel.
 * The callsign and the locator are kept.
 */
void state_resetSettingsAndVfo();

#ifdef __cplusplus
} // extern "C"
#endif

#endif /* STATE_H */
