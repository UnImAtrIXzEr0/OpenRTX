/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_H
#define SETTINGS_H

#include "hwconfig.h"
#include "core/dtmf.h"
#include "core/position.h"
#include <stdbool.h>

/**
 * \file
 * This file contains the definition for the device settings data structure and
 * the functions to load/save its content from non-volatile memory.
 *
 * Settings are saved alternately across two partitions using an A/B partitions
 * scheme to ensure that there is always a valid copy of the settings on the
 * device. If an error occurs during the save, or if the latest copy gets
 * corruptes, there is at lease one previous copy stored in the other
 * partition.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
    TIMER_OFF =  0,
    TIMER_5S  =  1,
    TIMER_10S =  2,
    TIMER_15S =  3,
    TIMER_20S =  4,
    TIMER_25S =  5,
    TIMER_30S =  6,
    TIMER_1M  =  7,
    TIMER_2M  =  8,
    TIMER_3M  =  9,
    TIMER_4M  = 10,
    TIMER_5M  = 11,
    TIMER_15M = 12,
    TIMER_30M = 13,
    TIMER_45M = 14,
    TIMER_1H  = 15
}
display_timer_t;

/**
 * Band plan used to set the VFO repeater shift automatically. 0 is IARU
 * Region 1, so that settings saved before this field existed get it.
 */
enum autoShift
{
    AUTO_SHIFT_R1  = 0,   ///< IARU Region 1 (Europe, DARC band plan)
    AUTO_SHIFT_R2  = 1,   ///< IARU Region 2 (USA, ARRL band plan)
    AUTO_SHIFT_R3  = 2,   ///< IARU Region 3 (Australia, WIA band plan)
    AUTO_SHIFT_OFF = 3,   ///< Manual shift only
};

/**
 * TX start sequence (MD-UV3x0, CONFIG_TX_START_SETTING). The carrier starts up
 * to about 1 kHz off frequency if the PA is turned on less than ~200 ms after
 * the transmitter chips were switched to TX.
 */
enum txStart
{
    TX_START_SETTLE = 0,  ///< PA on 200 ms after the synthesizer is set to TX
    TX_START_FAST   = 1,  ///< PA on after 50 ms, start offset of ~1 kHz
    TX_START_FM_BPF = 2,  ///< As SETTLE, HR_C6000 band-pass filter on in FM TX (test)
};

/**
 * Transmit time limits. Transmission stops when the limit is reached and
 * starts again only after the PTT has been released.
 */
enum txTimeout
{
    TX_TIMEOUT_OFF  = 0,
    TX_TIMEOUT_30S  = 1,
    TX_TIMEOUT_1M   = 2,
    TX_TIMEOUT_2M   = 3,
    TX_TIMEOUT_3M   = 4,
    TX_TIMEOUT_5M   = 5,
    TX_TIMEOUT_10M  = 6,
    TX_TIMEOUT_15M  = 7,
};

/**
 * FM TX pre-emphasis. On MD-UV3x0 both the HR_C6000 (mic path) and the
 * AT1846S can apply it; until it is measured which one is needed, it can be
 * set here. The default keeps the original behaviour (both).
 */
enum fmPreEmph
{
    FM_PREEMPH_DOUBLE = 0,   ///< HR_C6000 and AT1846S (original behaviour)
    FM_PREEMPH_SINGLE = 1,   ///< AT1846S only
    FM_PREEMPH_OFF    = 2,   ///< No pre-emphasis
};

struct oldSettings
{
    uint8_t brightness;           // Display brightness
    uint8_t contrast;             // Display contrast
    uint8_t sqlLevel;             // Squelch level
    uint8_t voxLevel;             // Vox level
    int8_t  utc_timezone;         // Timezone, in units of half hours
    bool    gps_enabled;          // GPS active
    char    callsign[10];         // Plaintext callsign
    uint8_t display_timer   : 4,  // Standby timer
            m17_can         : 4;  // M17 CAN
    uint8_t vpLevel         : 3,  // Voice prompt level
            vpPhoneticSpell : 1,  // Phonetic spell enabled
            macroMenuLatch  : 1,  // Automatic latch of macro menu
            _reserved       : 3;
    bool    m17_can_rx;           // Check M17 CAN on RX
    char    m17_dest[10];         // M17 destination
    bool    showBatteryIcon;      // Battery display true: icon, false: percentage
    bool    gpsSetTime;           // Use GPS to ajust RTC time
    char    M17_meta_text[53];    // M17 Meta Text to send
}
__attribute__((packed));

typedef struct oldSettings settings_t;

/**
 * Device settings data structure.
 *
 * Updating the data structure MUST be done according to the following rules:
 * - obsolete fields are never removed;
 * - new fields have to be added at the end of the structure;
 * - for entries requiring less than 8 bits, use bitfields;
 * - do not use bool for true/false settings entries.
 */
struct settings
{
    uint8_t  brightness;           ///< Display brightness
    uint8_t  contrast;             ///< Display contrast
    uint8_t  voxLevel;             ///< Vox level
    int8_t   utc_timezone;         ///< Timezone, in units of half hours
    char     callsign[12];         ///< Plaintext callsign
    uint32_t display_timer   : 4,  ///< Standby timer
             vpLevel         : 3,  ///< Voice prompt level
             vpPhoneticSpell : 1,  ///< Phonetic spell enabled
             macroMenuLatch  : 1,  ///< Automatic latch of macro menu
             gps_enabled     : 1,  ///< GPS active
             gpsSetTime      : 1,  ///< Use GPS to ajust RTC time
             m17_can_rx      : 1,  ///< Check M17 CAN on RX
             showBatteryIcon : 1,  ///< Battery display true: icon, false: percentage
             standbyBright   : 7,  ///< Backlight level in standby, 0 = off
             autoShift       : 2,  ///< VFO repeater shift by band plan, see enum autoShift
             m17MicGain      : 3,  ///< M17 mic gain step, 0 = platform default
             m17MicFilter    : 1,  ///< M17 mic filter (150 Hz HP, 3.2 kHz LP)
             m17SendLocator  : 1,  ///< M17: send the locator position without GPS
             standbyLedOff   : 1,  ///< No green LED heartbeat flash when idle
             txStart         : 2,  ///< TX start sequence, see enum txStart
             _reserved       : 2;  ///< Reserved for future use, keep set to 0
#ifdef CONFIG_DTMF
    uint8_t  _unusedDtmf     : 3,  ///< Was the DTMF sidetone level, keep the bits
             fmPreEmph       : 2,  ///< FM TX pre-emphasis, see enum fmPreEmph
             fmDeEmphOff     : 1,  ///< FM RX de-emphasis off
             fmMicGain       : 2;  ///< FM mic gain, 3 dB steps down from the platform default
    char     dtmfMem[DTMF_MEM_NUM][DTMF_SEQ_LEN + 1]; ///< Stored DTMF sequences
#endif
    char     locator[POSITION_LOCATOR_LEN + 1]; ///< Own Maidenhead locator
    uint8_t  vfoStep         : 4,  ///< VFO frequency step, index + 1, 0 = default
             txTimeout       : 3,  ///< Transmit time limit, see enum txTimeout
             _reserved2      : 1;  ///< Reserved for future use, keep set to 0
}
__attribute__((packed));

static const struct settings default_settings =
{
    100,                          // Brightness
#ifdef CONFIG_SCREEN_CONTRAST
    CONFIG_DEFAULT_CONTRAST,      // Contrast
#else
    255,                          // Contrast
#endif
    0,                            // Vox level
    0,                            // UTC Timezone
    "N0CALL",                     // Default callsign
    TIMER_30S,                    // 30 seconds
    0,                            // Voice prompts off
    false,                        // Phonetic spell off
    true,                         // Automatic latch of macro menu enabled
    false,                        // GPS disabled
    false,                        // Don't update RTC with GPS
    false,                        // Do not check M17 CAN on RX
    false,                        // No battery icon
    0,                            // Backlight off in standby
    AUTO_SHIFT_R1,                // Repeater shift by IARU Region 1 band plan
    0,                            // M17 mic gain: platform default
    false,                        // M17 mic filter off
    false,                        // Do not send the locator position
    false,                        // Green LED heartbeat when idle on
    TX_START_SETTLE,              // PA on once the carrier has settled
    0,                            // not used
#ifdef CONFIG_DTMF
    0,                            // not used
    FM_PREEMPH_DOUBLE,            // FM pre-emphasis as before (both chips)
    false,                        // FM de-emphasis on
    0,                            // FM mic gain: platform default
    { "", "", "", "" },           // No stored DTMF sequences
#endif
    "",                           // No locator
    0,                            // Default VFO frequency step
    TX_TIMEOUT_OFF,               // No transmit time limit
    0,                            // not used
};

/**
 * Initialize a settings storage.
 *
 * @param devA: NVM device number for storage partition A
 * @param partA: partition number for storage partition A
 * @param devB: NVM device number for storage partition B
 * @param partB: partition number for storage partition B
 * @return 0 if successful, a negative error code otherwise
 */
int settings_init(const uint32_t devA, const uint32_t partA,
                  const uint32_t devB, const uint32_t partB);

/**
 * Initialize a settings storage using a single partition.
 *
 * @param dev: NVM device number
 * @param part: partition number
 * @return 0 if successful, a negative error code otherwise
 */
#define settings_initSingle(dev, part) \
    settings_init(dev, part, NVM_DEVICE_NONE, NVM_PART_WHOLE_DEVICE)

/**
 * Load device settings from non-volatile memory.
 *
 * @param settings: pointer to settings data structure
 * @return 0 if successful, a negative error code otherwise
 */
int settings_load(struct settings *settings);

/**
 * Save device settings to non-volatile memory.
 * Will not perform any actual write if the settings haven't changed.
 *
 * @param settings: pointer to settings data structure
 * @return 0 if successful, a negative error code otherwise
 */
int settings_save(const struct settings *settings);

#ifdef __cplusplus
}
#endif

#endif /* SETTINGS_H */
