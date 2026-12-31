/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef SETTINGS_TABLE_H
#define SETTINGS_TABLE_H

#include "core/settings.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Table of all radio settings, as host tools read and change them over USB
 * ("ORTX-GET", "ORTX-SET", "ORTX-SETTINGS", see core/backup.h). Each setting has
 * a stable text key, so host tools do not depend on the binary layout of struct
 * settings, and can be read and changed whatever the operating mode of the radio
 * is.
 *
 * Every field of struct settings which is not a live value needs an entry here:
 * tests/unit/settings_table.cpp fails for one without.
 */

enum settingId {
    SETTING_CALLSIGN,
    SETTING_LOCATOR,
    SETTING_BRIGHTNESS,
    SETTING_STANDBY,
    SETTING_CONTRAST,
    SETTING_TIMER,
    SETTING_BATTERY_ICON,
    SETTING_TIMEZONE,
    SETTING_GPS,
    SETTING_GPS_TIME,
    SETTING_VOICE,
    SETTING_PHONETIC,
    SETTING_MACRO_LATCH,
    SETTING_AUTO_SHIFT,
    SETTING_STEP,
    SETTING_TX_TIMEOUT,
    SETTING_M17_CAN_RX,
    SETTING_M17_MIC_DB,
    SETTING_M17_MIC_FILTER,
    SETTING_M17_SEND_LOC,
    SETTING_META_TEXT,
    SETTING_STANDBY_LED,
    SETTING_FM_MIC_ATT_NFM,
    SETTING_FM_MIC_ATT_FM,
    SETTING_M17_TX_BASS,
    SETTING_M17_TX_TREBLE,
    SETTING_M17_RX_LEVEL,
    SETTING_M17_RX_BASS,
    SETTING_M17_RX_TREBLE,
    SETTING_FM_COMPRESSOR,
    SETTING_FM_COMP_POINT,
    SETTING_FM_MIC_AGC,
    SETTING_FM_AGC_LEVEL,
    SETTING_FM_PREEMPH,
    SETTING_FM_DEEMPH,
    SETTING_CTCSS_TAIL,
    SETTING_M17_DC,
    SETTING_REF_TRIM,
    SETTING_M17_TX_EQ,
    SETTING_CTCSS_HOLD,
    SETTING_RX_TRIM_VHF,
    SETTING_RX_TRIM_UHF,
    SETTING_M17_CHIP,
    SETTING_M17_CHIP_MIC,
    SETTING_M17_REFL_ONCE,
    SETTING_DTMF1,
    SETTING_DTMF2,
    SETTING_DTMF3,
    SETTING_DTMF4,
    SETTING_BATTERY_NUM,
    SETTINGS_TABLE_NUM
};

enum settingKind {
    SETTING_KIND_INT,
    SETTING_KIND_BOOL, ///< Integer, 0 or 1
    SETTING_KIND_TEXT  ///< max is the longest text, without the NUL
};

/** Operating mode in which a setting has an effect. For display only. */
enum settingScope { SETTING_SCOPE_ALL, SETTING_SCOPE_FM, SETTING_SCOPE_M17 };

struct settingInfo {
    const char *key;
    const char *label; ///< English name, at most 20 characters
    uint8_t kind;      ///< enum settingKind
    uint8_t scope;     ///< enum settingScope
    int16_t min;
    int16_t max;
};

/**
 * @param idx: entry, one of enum settingId.
 * @return the entry, NULL if this radio does not have the setting. The others
 * are neither listed nor changed over USB, as their menu entries are hidden.
 */
const struct settingInfo *settingsTable_info(size_t idx);

/**
 * Find a setting of this radio.
 *
 * @param key: key, does not need to be terminated.
 * @param len: length of the key.
 * @return entry, or -1 if the radio has no such setting.
 */
int settingsTable_find(const char *key, size_t len);

/**
 * Value of a setting which is not a text.
 */
int settingsTable_get(size_t idx, const struct settings *s);

/**
 * Change a setting which is not a text. The value must be within the limits of
 * the entry.
 */
void settingsTable_set(size_t idx, struct settings *s, int v);

/**
 * Text field of a setting.
 *
 * @param size: size of the field.
 * @return the field, NULL if the setting is no text in struct settings: the M17
 * meta text belongs to the channel.
 */
char *settingsTable_text(size_t idx, struct settings *s, size_t *size);

/**
 * Change a text setting, letters are stored in upper case except in the
 * locator.
 *
 * @return false if the text is too long or has characters which are not
 * allowed. The setting stays as it is then.
 */
bool settingsTable_setText(size_t idx, struct settings *s, const char *text);

/**
 * Describe an entry for host tools: "key=kind,scope,min,max,label", with the
 * kinds "int", "bool" and "text" and the scopes "all", "fm" and "m17".
 *
 * @return false if this radio does not have the setting.
 */
bool settingsTable_describe(size_t idx, char *buf, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* SETTINGS_TABLE_H */
