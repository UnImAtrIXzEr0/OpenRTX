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
 * FM TX pre-emphasis. On MD-UV3x0 and DM-1701 both the HR_C6000 (mic path) and
 * the AT1846S can apply it. Receivers take back only one stage, so the default
 * is single; double is the original OpenRTX behaviour. Radios with
 * CONFIG_FM_PREEMPH_ONE_STAGE do not offer double: a stored one from older
 * firmware counts as single, see settings_fmPreEmph().
 */
enum fmPreEmph
{
    FM_PREEMPH_DOUBLE = 0,   ///< HR_C6000 and AT1846S (original behaviour)
    FM_PREEMPH_SINGLE = 1,   ///< One stage: CONFIG_FM_PREEMPH_C6000, or AT1846S
    FM_PREEMPH_OFF    = 2,   ///< No pre-emphasis
};

/** First choice of enum fmPreEmph: radios with a single stage have no double */
#ifdef CONFIG_FM_PREEMPH_ONE_STAGE
#define FM_PREEMPH_FIRST FM_PREEMPH_SINGLE
#else
#define FM_PREEMPH_FIRST FM_PREEMPH_DOUBLE
#endif

/**
 * FM receive with tone squelch: time the audio stays open when the CTCSS tone
 * is lost while the squelch is open. A weak or fading signal drops the tone
 * for 100 to 150 ms; without a hold every drop cuts the audio. A tail
 * elimination mute closes at once. 0 turns the hold off.
 */
#define CTCSS_HOLD_DEFAULT_MS 200
#define CTCSS_HOLD_MAX_MS     1000

/** Largest RX frequency correction, Hz */
#define RX_TRIM_MAX_HZ 4000

/**
 * CTCSS squelch tail elimination: at the end of a transmission the CTCSS
 * tone keeps going for a short time with its phase shifted, which tells the
 * receiver to mute at once instead of letting the squelch tail through. The
 * same setting makes the receiver mute on such a phase shift.
 */
enum ctcssTail
{
    CTCSS_TAIL_OFF = 0,
    CTCSS_TAIL_120 = 1,   ///< 120 degree phase shift
    CTCSS_TAIL_180 = 2,   ///< 180 degree phase shift ("reverse burst")
    CTCSS_TAIL_240 = 3,   ///< 240 degree phase shift
};

/**
 * Audio equalizer settings (bass and treble shelves) are stored as the gain
 * in dB plus AUDIO_EQ_ZERO, from AUDIO_EQ_MIN_DB to AUDIO_EQ_MAX_DB.
 */
#define AUDIO_EQ_ZERO     6
#define AUDIO_EQ_MIN_DB  -6
#define AUDIO_EQ_MAX_DB   6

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
             _unusedTxStart  : 2,  ///< Was the TX start sequence test, keep the bits
             fmMicGainWide   : 2;  ///< FM mic gain on 25 kHz channels, like fmMicGain
#if defined(CONFIG_DTMF) && !defined(CONFIG_DTMF_SETTINGS_LAST)
    uint8_t  _unusedDtmf     : 3,  ///< Was the DTMF sidetone level, keep the bits
             fmPreEmph       : 2,  ///< FM TX pre-emphasis, see enum fmPreEmph
             fmDeEmphOff     : 1,  ///< FM RX de-emphasis off
             fmMicGain       : 2;  ///< FM mic gain on 12.5 kHz: -3 dB - 3 dB * value
    char     dtmfMem[DTMF_MEM_NUM][DTMF_SEQ_LEN + 1]; ///< Stored DTMF sequences
#endif
    char     locator[POSITION_LOCATOR_LEN + 1]; ///< Own Maidenhead locator
    uint8_t  vfoStep         : 4,  ///< VFO frequency step, index + 1, 0 = default
             txTimeout       : 3,  ///< Transmit time limit, see enum txTimeout
             _reserved2      : 1;  ///< Reserved for future use, keep set to 0
    // Settings > Audio, 1 dB steps. These replace fmMicGain, fmMicGainWide
    // and m17MicGain, whose bits are kept but no longer used.
    uint8_t  fmMicAttNfm     : 4,  ///< FM mic gain 12.5 kHz, 0 to -15 dB (value = -dB)
             fmMicAttFm      : 4;  ///< FM mic gain 25 kHz, 0 to -15 dB (value = -dB)
    uint8_t  m17MicDb        : 5,  ///< M17 mic gain in dB, 0 = platform default
             fmCompressor    : 1,  ///< FM TX: HR_C6000 2:1 compressor on
             fmMicAgc        : 1,  ///< FM TX: HR_C6000 mic AGC on
             m17KeepReflDest : 1;  ///< M17: keep a reflector as destination after an over (1) or go back to ALL
    uint8_t  fmCompPoint     : 4,  ///< FM compressor 0 dB point, HR_C6000 0x2D[3:0]
             m17RxLevel      : 4;  ///< M17 RX audio level, 0 to +15 dB
    uint8_t  m17TxBass       : 4,  ///< M17 TX bass shelf, dB + AUDIO_EQ_ZERO
             m17TxTreble     : 4;  ///< M17 TX treble shelf, dB + AUDIO_EQ_ZERO
    uint8_t  m17RxBass       : 4,  ///< M17 RX bass shelf, dB + AUDIO_EQ_ZERO
             m17RxTreble     : 4;  ///< M17 RX treble shelf, dB + AUDIO_EQ_ZERO
    uint8_t  fmAgcLevel      : 3,  ///< FM mic AGC target, HR_C6000 0xC3 = 2 * (value + 1)
             ctcssTail       : 2,  ///< CTCSS tail elimination, see enum ctcssTail
             batteryPercent  : 1,  ///< With showBatteryIcon: percentage inside the icon
             m17AdcMic       : 1,  ///< With the chip's modem: M17 mic from the ADC, not the chip's codec
             m17OtherModem   : 1;  ///< M17 not by the platform's default modem, see settings_m17Chip()
    int8_t   m17DcTrim;            ///< M17 TX carrier correction, 10 Hz steps
    int16_t  refTrim;              ///< Reference oscillator correction, bias steps
    uint8_t  m17MicGainDb;         ///< M17 mic gain in dB up to 42, 0 = m17MicDb
    uint8_t  m17TxEq;              ///< M17 TX low shelf correction on (1) or off
    uint16_t ctcssHoldMs;          ///< FM RX: keep the audio open for a short CTCSS loss
    int16_t  rxTrimVhf;            ///< RX frequency correction below 300 MHz, Hz
    int16_t  rxTrimUhf;            ///< RX frequency correction from 300 MHz, Hz
#if defined(CONFIG_DTMF) && defined(CONFIG_DTMF_SETTINGS_LAST)
    // The same fields as above, on radios which got them later: settings stored
    // by older firmware stay readable
    uint8_t  _unusedDtmf     : 3,  ///< Was the DTMF sidetone level, keep the bits
             fmPreEmph       : 2,  ///< FM TX pre-emphasis, see enum fmPreEmph
             fmDeEmphOff     : 1,  ///< FM RX de-emphasis off
             fmMicGain       : 2;  ///< FM mic gain on 12.5 kHz: -3 dB - 3 dB * value
    char     dtmfMem[DTMF_MEM_NUM][DTMF_SEQ_LEN + 1]; ///< Stored DTMF sequences
#endif
    uint8_t  fmMicBoostNfm   : 4,  ///< FM mic gain 12.5 kHz above 0 dB, see settings_fmMicGain()
             fmMicBoostFm    : 4;  ///< FM mic gain 25 kHz above 0 dB
    // Where the radio was, stored by state.c and restored at power on
    uint16_t lastChannel;          ///< state.channel_index
    uint16_t lastBank;             ///< state.bank
    uint8_t  lastBankOn      : 1,  ///< state.bank_enabled
             lastMemMode     : 1,  ///< state.memMode
             _reserved3      : 6;  ///< Reserved for future use, keep set to 0
}
__attribute__((packed));

/*
 * Default FM mic attenuation on 12.5 and 25 kHz channels in dB, unless
 * hwconfig.h sets one measured on that radio.
 */
#ifndef FM_MIC_ATT_NFM_DEFAULT
#define FM_MIC_ATT_NFM_DEFAULT 9
#endif
#ifndef FM_MIC_ATT_FM_DEFAULT
#define FM_MIC_ATT_FM_DEFAULT 6
#endif

/**
 * Lowest FM mic attenuation on 12.5 and 25 kHz channels in dB, unless
 * hwconfig.h sets what the radio can do. Negative for a gain above 0 dB.
 */
#ifndef FM_MIC_ATT_NFM_MIN
#define FM_MIC_ATT_NFM_MIN 0
#endif
#ifndef FM_MIC_ATT_FM_MIN
#define FM_MIC_ATT_FM_MIN 0
#endif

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
    0,                            // not used
    1,                            // FM mic gain on 25 kHz channels: -6 dB
#if defined(CONFIG_DTMF) && !defined(CONFIG_DTMF_SETTINGS_LAST)
    0,                            // not used
    FM_PREEMPH_SINGLE,            // FM pre-emphasis in one stage
    false,                        // FM de-emphasis on
    2,                            // FM mic gain: -9 dB (NFM), see radio driver
    { "", "", "", "" },           // No stored DTMF sequences
#endif
    "",                           // No locator
    0,                            // Default VFO frequency step
    TX_TIMEOUT_3M,                // Transmit time limit: 3 minutes
    0,                            // not used
    FM_MIC_ATT_NFM_DEFAULT,       // FM mic gain 12.5 kHz: -9 dB or per radio
    FM_MIC_ATT_FM_DEFAULT,        // FM mic gain 25 kHz: -6 dB or per radio
    0,                            // M17 mic gain: platform default
    false,                        // FM compressor off
    false,                        // FM mic AGC off
    0,                            // M17 reflector destination for one over
    11,                           // FM compressor point: HR_C6000 default
    0,                            // M17 RX level: +0 dB
    AUDIO_EQ_ZERO,                // M17 TX bass 0 dB
    AUDIO_EQ_ZERO,                // M17 TX treble 0 dB
    AUDIO_EQ_ZERO,                // M17 RX bass 0 dB
    AUDIO_EQ_ZERO,                // M17 RX treble 0 dB
    3,                            // FM mic AGC target: HR_C6000 default 0x08
    CTCSS_TAIL_OFF,               // No CTCSS tail elimination
    0,                            // Battery: no percentage next to the icon
    0,                            // M17 mic through the baseband chip's codec
    0,                            // M17 modem: platform default
#ifdef CONFIG_M17_DC_TRIM
    M17_DC_TRIM_DEFAULT,          // M17 TX carrier correction, see hwconfig.h
#else
    0,                            // M17 TX carrier correction: none
#endif
    0,                            // Reference oscillator correction: none
    0,                            // M17 mic gain: as m17MicDb
#ifdef CONFIG_M17_TX_EQ
    M17_TX_EQ_DEFAULT,            // M17 TX low shelf correction, see hwconfig.h
#else
    0,                            // M17 TX low shelf correction: off
#endif
    CTCSS_HOLD_DEFAULT_MS,        // CTCSS hold time
    0,                            // RX frequency correction VHF: none
    0,                            // RX frequency correction UHF: none
#if defined(CONFIG_DTMF) && defined(CONFIG_DTMF_SETTINGS_LAST)
    0,                            // not used
    FM_PREEMPH_SINGLE,            // FM pre-emphasis in one stage
    false,                        // FM de-emphasis on
    2,                            // FM mic gain: -9 dB (NFM), see radio driver
    { "", "", "", "" },           // No stored DTMF sequences
#endif
    0,                            // FM mic gain 12.5 kHz: not above 0 dB
    0,                            // FM mic gain 25 kHz: not above 0 dB
    0,                            // Last channel: the first one
    0,                            // Last bank: not used
    0,                            // Last bank: all channels
    0,                            // Last mode: VFO
    0,                            // not used
};

#ifdef CONFIG_DTMF
/**
 * FM pre-emphasis in use, one of enum fmPreEmph.
 */
static inline uint8_t settings_fmPreEmph(const struct settings *s)
{
#ifdef CONFIG_FM_PREEMPH_ONE_STAGE
    if (s->fmPreEmph == FM_PREEMPH_DOUBLE)
        return FM_PREEMPH_SINGLE;
#endif
    return s->fmPreEmph;
}
#endif

/**
 * FM mic gain in dB. Above 0 dB it is in fields of its own, as the ones of the
 * attenuation have no room for it.
 *
 * @param s: settings.
 * @param wide: true for 25 kHz channels, false for 12.5 kHz.
 */
static inline int8_t settings_fmMicGain(const struct settings *s, bool wide)
{
    if (wide)
        return (int8_t)(s->fmMicBoostFm - s->fmMicAttFm);

    return (int8_t)(s->fmMicBoostNfm - s->fmMicAttNfm);
}

/**
 * Set the FM mic gain, see settings_fmMicGain().
 *
 * @param s: settings.
 * @param wide: true for 25 kHz channels, false for 12.5 kHz.
 * @param gain: gain in dB, -15 to 15.
 */
static inline void settings_setFmMicGain(struct settings *s, bool wide,
                                         int8_t gain)
{
    const uint8_t att = (gain < 0) ? -gain : 0;
    const uint8_t boost = (gain > 0) ? gain : 0;

    if (wide) {
        s->fmMicAttFm = att;
        s->fmMicBoostFm = boost;
    } else {
        s->fmMicAttNfm = att;
        s->fmMicBoostNfm = boost;
    }
}

/*
 * M17 modem used unless the setting says otherwise: 1 for the baseband chip's
 * own, 0 for the analog paths. See hwconfig.h.
 */
#ifndef M17_CHIP_DEFAULT
#define M17_CHIP_DEFAULT 1
#endif

/**
 * True if M17 goes through the baseband chip's modem, false for the analog
 * paths. The settings store only whether the platform default is changed:
 * settings written by firmware without this choice hold 0 and keep the default.
 */
static inline bool settings_m17Chip(const struct settings *s)
{
    return (s->m17OtherModem != 0) != (M17_CHIP_DEFAULT != 0);
}

static inline void settings_setM17Chip(struct settings *s, const bool chip)
{
    s->m17OtherModem = (chip != (M17_CHIP_DEFAULT != 0)) ? 1 : 0;
}

/**
 * M17 mic gain in dB, 0 for the platform default. The 5 bit m17MicDb holds
 * gains up to 31 dB only: higher gains are in m17MicGainDb, which settings
 * stored by older firmware leave at 0.
 */
static inline int8_t settings_m17MicDb(const struct settings *s)
{
    return (s->m17MicGainDb != 0) ? (int8_t) s->m17MicGainDb
                                  : (int8_t) s->m17MicDb;
}

/**
 * Set the M17 mic gain in dB, 0 for the platform default.
 */
static inline void settings_setM17MicDb(struct settings *s, const int8_t db)
{
    s->m17MicGainDb = (db > 0) ? (uint8_t) db : 0;
    s->m17MicDb     = (db > 31) ? 31 : ((db > 0) ? (uint8_t) db : 0);
}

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
