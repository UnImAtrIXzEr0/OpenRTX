/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include "core/settings_table.h"
#include "core/audio_codec.h"
#include "core/state.h"
#include "core/voicePrompts.h"
#include <ctype.h>
#include <string.h>

// Attenuations the radio cannot use are accepted from 0 dB on, as from older
// host tools: it uses its lowest one instead
#define MIC_ATT_MIN(min) (((min) < 0) ? (min) : 0)

// Entries of settings a radio does not have stay empty, see settingsTable_info()
static const struct settingInfo table[SETTINGS_TABLE_NUM] = {
    [SETTING_CALLSIGN] = { "callsign", SETTING_KIND_TEXT, 0, 9 },
    [SETTING_LOCATOR] = { "locator", SETTING_KIND_TEXT, 0,
                          POSITION_LOCATOR_LEN },
    [SETTING_BRIGHTNESS] = { "brightness", SETTING_KIND_INT, 5, 100 },
    [SETTING_STANDBY] = { "standby", SETTING_KIND_INT, 0, 100 },
    [SETTING_CONTRAST] = { "contrast", SETTING_KIND_INT, 0, 255 },
    [SETTING_TIMER] = { "timer", SETTING_KIND_INT, 0, 15 },
    [SETTING_BATTERY_ICON] = { "battery_icon", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_TIMEZONE] = { "timezone", SETTING_KIND_INT, -24, 28 },
    [SETTING_GPS] = { "gps", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_GPS_TIME] = { "gps_time", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_VOICE] = { "voice", SETTING_KIND_INT, 0, vpHigh },
    [SETTING_PHONETIC] = { "phonetic", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_MACRO_LATCH] = { "macro_latch", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_AUTO_SHIFT] = { "auto_shift", SETTING_KIND_INT, 0, 3 },
    [SETTING_STEP] = { "step", SETTING_KIND_INT, 0, 10 },
    [SETTING_TX_TIMEOUT] = { "tx_timeout", SETTING_KIND_INT, 0, 7 },
    [SETTING_M17_CAN_RX] = { "m17_can_rx", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_M17_MIC_DB] = { "m17_mic_db", SETTING_KIND_INT, 0,
                             CODEC_MIC_GAIN_MAX_DB },
    [SETTING_M17_MIC_FILTER] = { "m17_mic_filter", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_M17_SEND_LOC] = { "m17_send_loc", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_META_TEXT] = { "meta_text", SETTING_KIND_TEXT, 0, 52 },
    [SETTING_STANDBY_LED] = { "standby_led", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_FM_MIC_ATT_NFM] = { "fm_mic_att_nfm", SETTING_KIND_INT,
                                 MIC_ATT_MIN(FM_MIC_ATT_NFM_MIN), 15 },
    [SETTING_FM_MIC_ATT_FM] = { "fm_mic_att_fm", SETTING_KIND_INT,
                                MIC_ATT_MIN(FM_MIC_ATT_FM_MIN), 15 },
    [SETTING_M17_TX_BASS] = { "m17_tx_bass", SETTING_KIND_INT, 0,
                              2 * AUDIO_EQ_ZERO },
    [SETTING_M17_TX_TREBLE] = { "m17_tx_treble", SETTING_KIND_INT, 0,
                                2 * AUDIO_EQ_ZERO },
    [SETTING_M17_RX_LEVEL] = { "m17_rx_level", SETTING_KIND_INT, 0, 15 },
    [SETTING_M17_RX_BASS] = { "m17_rx_bass", SETTING_KIND_INT, 0,
                              2 * AUDIO_EQ_ZERO },
    [SETTING_M17_RX_TREBLE] = { "m17_rx_treble", SETTING_KIND_INT, 0,
                                2 * AUDIO_EQ_ZERO },
    [SETTING_FM_COMPRESSOR] = { "fm_compressor", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_FM_COMP_POINT] = { "fm_comp_point", SETTING_KIND_INT, 0, 15 },
    [SETTING_FM_MIC_AGC] = { "fm_mic_agc", SETTING_KIND_BOOL, 0, 1 },
    [SETTING_FM_AGC_LEVEL] = { "fm_agc_level", SETTING_KIND_INT, 0, 7 },
#ifdef CONFIG_DTMF
    // 0 (double) is accepted on all radios, also from profiles of a host tool;
    // those with one stage store it as single
    [SETTING_FM_PREEMPH] = { "fm_preemph", SETTING_KIND_INT, FM_PREEMPH_DOUBLE,
                             FM_PREEMPH_OFF },
#ifndef CONFIG_NO_FM_DEEMPH_SWITCH
    [SETTING_FM_DEEMPH] = { "fm_deemph", SETTING_KIND_BOOL, 0, 1 },
#endif
#endif
#ifdef CONFIG_CTCSS_TAIL
    [SETTING_CTCSS_TAIL] = { "ctcss_tail", SETTING_KIND_INT, 0,
                             CTCSS_TAIL_240 },
#endif
#ifdef CONFIG_M17_DC_TRIM
    [SETTING_M17_DC] = { "m17_dc", SETTING_KIND_INT, -64, 63 },
#endif
#ifdef CONFIG_REF_TRIM
    [SETTING_REF_TRIM] = { "ref_trim", SETTING_KIND_INT, -REF_TRIM_MAX,
                           REF_TRIM_MAX },
#endif
#ifdef CONFIG_M17_TX_EQ
    [SETTING_M17_TX_EQ] = { "m17_tx_eq", SETTING_KIND_BOOL, 0, 1 },
#endif
#ifdef CONFIG_CTCSS_TAIL
    [SETTING_CTCSS_HOLD] = { "ctcss_hold", SETTING_KIND_INT, 0,
                             CTCSS_HOLD_MAX_MS },
#endif
#ifdef CONFIG_RX_TRIM
    [SETTING_RX_TRIM_VHF] = { "rx_trim_vhf", SETTING_KIND_INT, -RX_TRIM_MAX_HZ,
                              RX_TRIM_MAX_HZ },
    [SETTING_RX_TRIM_UHF] = { "rx_trim_uhf", SETTING_KIND_INT, -RX_TRIM_MAX_HZ,
                              RX_TRIM_MAX_HZ },
#endif
#ifdef CONFIG_M17_CHIP_MODEM
    [SETTING_M17_CHIP] = { "m17_chip", SETTING_KIND_BOOL, 0, 1 },
#endif
#ifdef CONFIG_M17_CHIP_MIC
    [SETTING_M17_CHIP_MIC] = { "m17_chip_mic", SETTING_KIND_BOOL, 0, 1 },
#endif
#ifdef CONFIG_M17
    [SETTING_M17_REFL_ONCE] = { "m17_refl_once", SETTING_KIND_BOOL, 0, 1 },
#endif
};

/*
 * True if this radio has the hardware for a setting.
 */
static bool available(size_t idx)
{
    if ((idx >= SETTINGS_TABLE_NUM) || (table[idx].key == NULL))
        return false;

    switch (idx) {
#ifndef CONFIG_SCREEN_BRIGHTNESS
        case SETTING_BRIGHTNESS:
        case SETTING_STANDBY:
            return false;
#endif
#ifndef CONFIG_SCREEN_CONTRAST
        case SETTING_CONTRAST:
            return false;
#endif
        case SETTING_GPS:
        case SETTING_GPS_TIME:
            return state.gpsDetected;
#ifndef CONFIG_DTMF
        case SETTING_FM_MIC_ATT_NFM:
        case SETTING_FM_MIC_ATT_FM:
        case SETTING_FM_COMPRESSOR:
        case SETTING_FM_COMP_POINT:
            return false;
#endif
#if !defined(CONFIG_DTMF) || defined(CONFIG_NO_FM_MIC_AGC)
        case SETTING_FM_MIC_AGC:
        case SETTING_FM_AGC_LEVEL:
            return false;
#endif
        default:
            return true;
    }
}

const struct settingInfo *settingsTable_info(size_t idx)
{
    return available(idx) ? &table[idx] : NULL;
}

int settingsTable_find(const char *key, size_t len)
{
    for (size_t i = 0; i < SETTINGS_TABLE_NUM; i++) {
        if (available(i) && (strlen(table[i].key) == len)
            && (strncmp(table[i].key, key, len) == 0))
            return (int)i;
    }

    return -1;
}

int settingsTable_get(size_t idx, const struct settings *s)
{
    switch (idx) {
        case SETTING_BRIGHTNESS:
            return s->brightness;
        case SETTING_STANDBY:
            return s->standbyBright;
        case SETTING_CONTRAST:
            return s->contrast;
        case SETTING_TIMER:
            return s->display_timer;
        case SETTING_BATTERY_ICON:
            return s->showBatteryIcon;
        case SETTING_TIMEZONE:
            return s->utc_timezone;
        case SETTING_GPS:
            return s->gps_enabled;
        case SETTING_GPS_TIME:
            return s->gpsSetTime;
        case SETTING_VOICE:
            return s->vpLevel;
        case SETTING_PHONETIC:
            return s->vpPhoneticSpell;
        case SETTING_MACRO_LATCH:
            return s->macroMenuLatch;
        case SETTING_AUTO_SHIFT:
            return s->autoShift;
        case SETTING_STEP:
            return s->vfoStep;
        case SETTING_TX_TIMEOUT:
            return s->txTimeout;
        case SETTING_M17_CAN_RX:
            return s->m17_can_rx;
        case SETTING_M17_MIC_DB:
            return settings_m17MicDb(s);
        case SETTING_M17_MIC_FILTER:
            return s->m17MicFilter;
        case SETTING_M17_SEND_LOC:
            return s->m17SendLocator;
        case SETTING_STANDBY_LED:
            return (s->standbyLedOff == 0) ? 1 : 0;
        case SETTING_FM_MIC_ATT_NFM:
            return -settings_fmMicGain(s, false);
        case SETTING_FM_MIC_ATT_FM:
            return -settings_fmMicGain(s, true);
        case SETTING_M17_TX_BASS:
            return s->m17TxBass;
        case SETTING_M17_TX_TREBLE:
            return s->m17TxTreble;
        case SETTING_M17_RX_LEVEL:
            return s->m17RxLevel;
        case SETTING_M17_RX_BASS:
            return s->m17RxBass;
        case SETTING_M17_RX_TREBLE:
            return s->m17RxTreble;
        case SETTING_FM_COMPRESSOR:
            return s->fmCompressor;
        case SETTING_FM_COMP_POINT:
            return s->fmCompPoint;
        case SETTING_FM_MIC_AGC:
            return s->fmMicAgc;
        case SETTING_FM_AGC_LEVEL:
            return s->fmAgcLevel;
#ifdef CONFIG_DTMF
        case SETTING_FM_PREEMPH:
            return settings_fmPreEmph(s);
        case SETTING_FM_DEEMPH:
            return (s->fmDeEmphOff == 0) ? 1 : 0;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case SETTING_CTCSS_TAIL:
            return s->ctcssTail;
#endif
#ifdef CONFIG_M17_DC_TRIM
        case SETTING_M17_DC:
            return s->m17DcTrim;
#endif
#ifdef CONFIG_REF_TRIM
        case SETTING_REF_TRIM:
            return s->refTrim;
#endif
#ifdef CONFIG_M17_TX_EQ
        case SETTING_M17_TX_EQ:
            return s->m17TxEq;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case SETTING_CTCSS_HOLD:
            return s->ctcssHoldMs;
#endif
#ifdef CONFIG_RX_TRIM
        case SETTING_RX_TRIM_VHF:
            return s->rxTrimVhf;
        case SETTING_RX_TRIM_UHF:
            return s->rxTrimUhf;
#endif
#ifdef CONFIG_M17_CHIP_MODEM
        case SETTING_M17_CHIP:
            return settings_m17Chip(s) ? 1 : 0;
#endif
#ifdef CONFIG_M17_CHIP_MIC
        case SETTING_M17_CHIP_MIC:
            return s->m17AdcMic ? 0 : 1;
#endif
#ifdef CONFIG_M17
        case SETTING_M17_REFL_ONCE:
            return s->m17KeepReflDest ? 0 : 1;
#endif
        default:
            return 0;
    }
}

void settingsTable_set(size_t idx, struct settings *s, int v)
{
    switch (idx) {
        case SETTING_BRIGHTNESS:
            s->brightness = v;
            break;
        case SETTING_STANDBY:
            s->standbyBright = v;
            break;
        case SETTING_CONTRAST:
            s->contrast = v;
            break;
        case SETTING_TIMER:
            s->display_timer = v;
            break;
        case SETTING_BATTERY_ICON:
            s->showBatteryIcon = v;
            break;
        case SETTING_TIMEZONE:
            s->utc_timezone = v;
            break;
        case SETTING_GPS:
            s->gps_enabled = v;
            break;
        case SETTING_GPS_TIME:
            s->gpsSetTime = v;
            break;
        case SETTING_VOICE:
            s->vpLevel = v;
            break;
        case SETTING_PHONETIC:
            s->vpPhoneticSpell = v;
            break;
        case SETTING_MACRO_LATCH:
            s->macroMenuLatch = v;
            break;
        case SETTING_AUTO_SHIFT:
            s->autoShift = v;
            break;
        case SETTING_STEP:
            s->vfoStep = v;
            break;
        case SETTING_TX_TIMEOUT:
            s->txTimeout = v;
            break;
        case SETTING_M17_CAN_RX:
            s->m17_can_rx = v;
            break;
        case SETTING_M17_MIC_DB:
            settings_setM17MicDb(s, v);
            break;
        case SETTING_M17_MIC_FILTER:
            s->m17MicFilter = v;
            break;
        case SETTING_M17_SEND_LOC:
            s->m17SendLocator = v;
            break;
        case SETTING_STANDBY_LED:
            s->standbyLedOff = (v == 0) ? 1 : 0;
            break;
        case SETTING_FM_MIC_ATT_NFM:
            settings_setFmMicGain(s, false, -v);
            break;
        case SETTING_FM_MIC_ATT_FM:
            settings_setFmMicGain(s, true, -v);
            break;
        case SETTING_M17_TX_BASS:
            s->m17TxBass = v;
            break;
        case SETTING_M17_TX_TREBLE:
            s->m17TxTreble = v;
            break;
        case SETTING_M17_RX_LEVEL:
            s->m17RxLevel = v;
            break;
        case SETTING_M17_RX_BASS:
            s->m17RxBass = v;
            break;
        case SETTING_M17_RX_TREBLE:
            s->m17RxTreble = v;
            break;
        case SETTING_FM_COMPRESSOR:
            s->fmCompressor = v;
            break;
        case SETTING_FM_COMP_POINT:
            s->fmCompPoint = v;
            break;
        case SETTING_FM_MIC_AGC:
            s->fmMicAgc = v;
            break;
        case SETTING_FM_AGC_LEVEL:
            s->fmAgcLevel = v;
            break;
#ifdef CONFIG_DTMF
        case SETTING_FM_PREEMPH:
            s->fmPreEmph = v;
            s->fmPreEmph = settings_fmPreEmph(s);
            break;
        case SETTING_FM_DEEMPH:
            s->fmDeEmphOff = (v == 0) ? 1 : 0;
            break;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case SETTING_CTCSS_TAIL:
            s->ctcssTail = v;
            break;
#endif
#ifdef CONFIG_M17_DC_TRIM
        case SETTING_M17_DC:
            s->m17DcTrim = v;
            break;
#endif
#ifdef CONFIG_REF_TRIM
        case SETTING_REF_TRIM:
            s->refTrim = v;
            break;
#endif
#ifdef CONFIG_M17_TX_EQ
        case SETTING_M17_TX_EQ:
            s->m17TxEq = v;
            break;
#endif
#ifdef CONFIG_CTCSS_TAIL
        case SETTING_CTCSS_HOLD:
            s->ctcssHoldMs = v;
            break;
#endif
#ifdef CONFIG_RX_TRIM
        case SETTING_RX_TRIM_VHF:
            s->rxTrimVhf = v;
            break;
        case SETTING_RX_TRIM_UHF:
            s->rxTrimUhf = v;
            break;
#endif
#ifdef CONFIG_M17_CHIP_MODEM
        case SETTING_M17_CHIP:
            settings_setM17Chip(s, v != 0);
            break;
#endif
#ifdef CONFIG_M17_CHIP_MIC
        case SETTING_M17_CHIP_MIC:
            s->m17AdcMic = (v == 0);
            break;
#endif
#ifdef CONFIG_M17
        case SETTING_M17_REFL_ONCE:
            s->m17KeepReflDest = (v == 0);
            break;
#endif
        default:
            break;
    }
}

char *settingsTable_text(size_t idx, struct settings *s, size_t *size)
{
    switch (idx) {
        case SETTING_CALLSIGN:
            *size = sizeof(s->callsign);
            return s->callsign;
        case SETTING_LOCATOR:
            *size = sizeof(s->locator);
            return s->locator;
        default:
            return NULL;
    }
}

static bool validChar(size_t idx, char c)
{
    switch (idx) {
        case SETTING_CALLSIGN:
            return (isalnum((unsigned char)c) != 0) || (c == '/') || (c == '-')
                || (c == '.');
        default:
            return isalnum((unsigned char)c) != 0;
    }
}

bool settingsTable_setText(size_t idx, struct settings *s, const char *text)
{
    size_t size = 0;
    char *field = settingsTable_text(idx, s, &size);
    const size_t len = strlen(text);

    if ((field == NULL) || (len > (size_t)table[idx].max))
        return false;

    for (size_t i = 0; i < len; i++) {
        if (validChar(idx, text[i]) == false)
            return false;
    }

    memset(field, 0, size);
    for (size_t i = 0; i < len; i++)
        field[i] = (idx == SETTING_LOCATOR) ? text[i] :
                                              toupper((unsigned char)text[i]);

    return true;
}
