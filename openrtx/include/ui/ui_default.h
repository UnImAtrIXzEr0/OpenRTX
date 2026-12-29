/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UI_DEFAULT_H
#define UI_DEFAULT_H

#include <stdbool.h>
#include "core/state.h"
#include "core/dtmf.h"
#include "core/graphics.h"
#include "interfaces/keyboard.h"
#include <stdint.h>
#include "core/event.h"
#include "hwconfig.h"
#include "core/ui.h"
#include "core/messages.h"

// Maximum menu entry length
#define MAX_ENTRY_LEN 21
// Frequency digits
#define FREQ_DIGITS 7
// Time & Date digits
#define TIMEDATE_DIGITS 10
// Max number of UI events
#define MAX_NUM_EVENTS 16

// Settings > Audio, with the FM (CONFIG_DTMF) and M17 audio settings
#if defined(CONFIG_M17) || defined(CONFIG_DTMF)
#define CONFIG_AUDIO_MENU
#endif

/**
 * Settings > Audio > Microphone shows the mic gains relative to the default of
 * the radio, 0 dB, and changes them by up to this many dB. The settings and the
 * USB keys keep the values of the driver.
 */
#define MIC_GAIN_RANGE_DB 6

enum uiScreen
{
    MAIN_VFO = 0,
    MAIN_VFO_INPUT,
    MAIN_MEM,
    MODE_VFO,
    MODE_MEM,
    MENU_TOP,
    MENU_CHANNEL_SETUP,
    MENU_LAST_HEARD,
    MENU_BANK,
    MENU_CHANNEL,
    MENU_CONTACTS,
    MENU_GPS,
    MENU_SETTINGS,
    MENU_BACKUP_RESTORE,
    MENU_BACKUP,
    MENU_RESTORE,
    MENU_INFO,
    MENU_ABOUT,
    SETTINGS_TIMEDATE,
    SETTINGS_TIMEDATE_SET,
    SETTINGS_DISPLAY,
    SETTINGS_GPS,
    SETTINGS_RADIO,
    SETTINGS_M17,
    SETTINGS_FM,
    SETTINGS_AUDIO,
    SETTINGS_AUDIO_MIC,
    SETTINGS_AUDIO_SPK,
    SETTINGS_ACCESSIBILITY,
    SETTINGS_RESET2DEFAULTS,
    LOW_BAT,
    MESSAGES_LIST,
    MESSAGES_DETAIL,
    MESSAGES_COMPOSE,
    MESSAGES_TEMPLATES,
    MENU_DEVMEM_SAVE,
    MENU_TEST_PAGE,
};

enum SetRxTx
{
    SET_RX = 0,
    SET_TX
};

// This enum is needed to have item numbers that match
// menu elements even if some elements may be missing (GPS)
// Frequently used entries come first, rarely used ones last.
enum menuItems
{
    M_CHANNEL_SETUP = 0,
    M_CONTACTS,             // "Destinations" with M17, "Contacts" without
#ifdef CONFIG_MESSAGES
    M_MESSAGES,
#endif
#ifdef CONFIG_M17
    M_LAST_HEARD,
#endif
    M_CHANNEL,
    M_BANK,
    M_SCAN,
#ifdef CONFIG_DEVMEM
    M_SAVE_MEM,
#endif
#ifdef CONFIG_GPS
    M_GPS,
#endif
    M_SETTINGS,
    M_INFO
};

enum settingsItems
{
    S_DISPLAY = 0,
    S_RADIO,
#ifdef CONFIG_AUDIO_MENU
    S_AUDIO,
#endif
#ifdef CONFIG_M17
    S_M17,
#endif
#ifdef CONFIG_DTMF
    S_FM,
#endif
#ifdef CONFIG_GPS
    S_GPS,
#endif
#ifdef CONFIG_RTC
    S_TIMEDATE,
#endif
    S_ACCESSIBILITY,
// Backup & Restore runs from qRTX over USB; the menu entry is optional
#ifdef CONFIG_EFLASH_BACKUP_MENU
    S_BACKUP_RESTORE,
#endif
    S_RESET2DEFAULTS,
};

enum backupRestoreItems
{
    BR_BACKUP = 0,
    BR_RESTORE
};

enum displayItems
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    D_BRIGHTNESS = 0,
    D_STANDBY,
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    D_CONTRAST,
#endif
    D_TIMER,
    D_STANDBY_LED,
    D_BATTERY
};

#ifdef CONFIG_GPS
enum settingsGPSItems
{
    G_ENABLED = 0,
#ifdef CONFIG_RTC
    G_SET_TIME,
#endif
};
#endif

enum settingsAccessibilityItems
{
    A_LEVEL = 0,
    A_PHONETIC,
    A_MACRO_LATCH,
};

enum settingsRadioItems
{
    R_STEP = 0,
    R_AUTO_SHIFT,
    R_TX_TIMEOUT,
};

/*
 * Settings of the channel in use (VFO or memory). Entries which do not apply
 * to the current mode are shown greyed out.
 */
enum channelSetupItems
{
    CH_MODE = 0,
    CH_POWER,
    CH_SQUELCH,
    CH_OFFSET,
    CH_REVERSE,
    CH_TONE_MODE,
    CH_RX_TONE,
    CH_TX_TONE,
    CH_BANDWIDTH,
#ifdef CONFIG_M17
    CH_M17_CAN,
#endif
};

enum settingsM17Items
{
    M17_CALLSIGN = 0,
    M17_LOCATOR,
    M17_SEND_LOCATOR,
    M17_METATEXT,
    M17_CAN_RX,
    M17_REFL_DEST,
};

#ifdef CONFIG_DTMF
enum settingsFMItems
{
#ifdef CONFIG_CTCSS_TAIL
    FM_CTCSS_TAIL,
#endif
    FM_DTMF_MEM1,
    FM_DTMF_MEM2,
    FM_DTMF_MEM3,
    FM_DTMF_MEM4,
};
#endif

#ifdef CONFIG_AUDIO_MENU
/*
 * Settings > Audio: microphone (TX) and speaker (RX) settings. FM entries
 * exist on radios with the FM settings (CONFIG_DTMF), M17 entries with M17.
 */
enum settingsAudioItems
{
    AU_MIC = 0,
    AU_SPEAKER,
};

enum settingsAudioMicItems
{
#ifdef CONFIG_DTMF
    AM_GAIN_NFM,
    AM_GAIN_FM,
#endif
#ifdef CONFIG_M17
    AM_GAIN_M17,
    AM_FILTER_M17,
    AM_BASS_M17,
    AM_TREBLE_M17,
#endif
#ifdef CONFIG_DTMF
    AM_PREEMPH,
    AM_COMPRESSOR,
    AM_COMP_POINT,
    AM_AGC,
    AM_AGC_LEVEL,
#endif
};

#ifdef CONFIG_DTMF
/**
 * @return the FM mic gain in dB as used by the radio: a stored one can be
 * higher than it is able to.
 */
static inline int8_t _ui_fmMicGain(const struct settings *st, bool wide)
{
    const int8_t gain = settings_fmMicGain(st, wide);
    const int8_t max = wide ? -(FM_MIC_ATT_FM_MIN) : -(FM_MIC_ATT_NFM_MIN);

    return (gain < max) ? gain : max;
}
#endif

enum settingsAudioSpeakerItems
{
#ifdef CONFIG_M17
    AS_LEVEL_M17,
    AS_BASS_M17,
    AS_TREBLE_M17,
#endif
#ifdef CONFIG_DTMF
    AS_DEEMPH,
#endif
};
#endif

/**
 * Struct containing a set of positions and sizes that get
 * calculated for the selected display size.
 * Using these parameters make the UI automatically adapt
 * To displays of different sizes
 */
typedef struct layout_t
{
    uint16_t hline_h;
    uint16_t top_h;
    uint16_t line1_h;
    uint16_t line2_h;
    uint16_t line3_h;
    uint16_t line3_large_h;
    uint16_t line4_h;
    uint16_t menu_h;
    uint16_t bottom_h;
    uint16_t bottom_pad;
    uint16_t status_v_pad;
    uint16_t horizontal_pad;
    uint16_t text_v_offset;
    point_t top_pos;
    point_t line1_pos;
    point_t line2_pos;
    point_t line3_pos;
    point_t line3_large_pos;
    point_t line4_pos;
    point_t bottom_pos;
    fontSize_t top_font;
    symbolSize_t top_symbol_size;
    fontSize_t line1_font;
    symbolSize_t line1_symbol_size;
    fontSize_t line2_font;
    symbolSize_t line2_symbol_size;
    fontSize_t line3_font;
    symbolSize_t line3_symbol_size;
    fontSize_t line3_large_font;
    fontSize_t line4_font;
    symbolSize_t line4_symbol_size;
    fontSize_t bottom_font;
    fontSize_t input_font;
    fontSize_t menu_font;
    fontSize_t message_font;
} layout_t;

/**
 * This structs contains state variables internal to the
 * UI that need to be kept between executions of the UI
 * This state does not need to be saved on device poweroff
 */
typedef struct ui_state_t
{
    // Index of the currently selected menu entry
    uint8_t menu_selected;
    // If true we can change a menu entry value with UP/DOWN
    bool edit_mode;
    bool input_locked;
    // Variables used for VFO input
    uint8_t input_number;
    uint16_t input_position;
    uint8_t input_set;
    long long last_keypress;
    freq_t new_rx_frequency;
    freq_t new_tx_frequency;
    char new_rx_freq_buf[14];
    char new_tx_freq_buf[14];
    size_t m17_meta_text_scroll_position;
    long long m17_meta_text_last_scroll_tick;
    char new_meta_text[53];
    bool edit_meta_text;
#ifdef CONFIG_RTC
    // Variables used for Time & Date input
    datetime_t new_timedate;
    char new_date_buf[9];
    char new_time_buf[9];
#endif
    char new_callsign[10];
#ifdef CONFIG_DTMF
    // DTMF sequence being edited and last received DTMF digits shown
    char new_dtmf[DTMF_SEQ_LEN + 1];
    char dtmf_rx_shown[17];
    long long dtmf_rx_tick;
#endif
#ifdef CONFIG_DEVMEM
    // Name of the channel being saved to the device memory
    char new_mem_name[17];
#endif
#ifdef CONFIG_M17_CHIP_MIC
    // Info > About: last digits typed, and the M17 mic source is shown
    uint32_t about_code;
    bool about_mic_shown;
#endif
    freq_t new_offset;          // Offset being typed, in kHz
    bool   new_offset_neg;      // Direction of the offset being typed
    // Which state to return to when we exit menu
    uint8_t last_main_state;
#if defined(CONFIG_UI_NO_KEYBOARD)
    uint8_t macro_menu_selected;
#endif // UI_NO_KEYBOARD
    // Sequence number of the message currently highlighted in
    // MESSAGES_LIST, pinned the same way as messages_detail_seq below: a
    // keypress can be processed many UI-loop ticks after the frame the
    // user saw, and a new message arriving in between shifts every later
    // entry's index (newest-first sort), which would otherwise make
    // ENTER act on the wrong row. 0 means "not yet pinned" (screen just
    // entered); UINT32_MAX means the virtual "New Message" row and
    // UINT32_MAX - 1 the virtual "Delete all" row.
    uint32_t messages_list_seq;
    // Newest message when "Delete all" was chosen: one arriving before the
    // confirmation is kept.
    uint32_t messages_delete_seq;
    // Sequence number of the message pinned in MESSAGES_DETAIL. Using the
    // sequence (rather than a snapshot index) means the detail view keeps
    // showing the same message across a snapshot rebuild even if its
    // position shifts; see messages_findBySequence().
    uint32_t messages_detail_seq;
    // Body scroll offset (pixels) and its current maximum in MESSAGES_DETAIL.
    int16_t detail_scroll;
    int16_t detail_scroll_max;
    char compose_recipient[MSG_ADDR_MAX_LEN];
    // Compose draft, MSG_BODY_MAX_LEN bytes on the heap rather than paid
    // for statically: allocated when the compose screen is entered and
    // freed when it is left, so it is non-NULL exactly while ui_screen ==
    // MESSAGES_COMPOSE, or a screen opened from it (compose_picking).
    char *compose_body;
    uint8_t compose_focus;
    bool compose_editing;
    bool compose_body_editing;
    bool compose_is_reply;
    // A screen opened from compose (recipient from Destinations, template
    // list) is up: it returns to compose, which keeps its draft.
    bool compose_picking;
    uint8_t template_selected;
    // Action menu over compose or the message view (0 = none) and the
    // highlighted action in it
    uint8_t msg_popup;
    uint8_t msg_popup_sel;
}
ui_state_t;

extern layout_t layout;
extern state_t last_state;
extern bool    macro_latched;
extern const char *menu_items[];
extern const char *settings_items[];
extern const char *display_items[];
extern const char *settings_gps_items[];
extern const char *settings_radio_items[];
extern const char *channel_setup_items[];
extern const char *settings_m17_items[];
#ifdef CONFIG_AUDIO_MENU
extern const char *settings_audio_items[];
extern const char *settings_audio_mic_items[];
extern const char *settings_audio_spk_items[];
extern const uint8_t settings_audio_num;
extern const uint8_t settings_audio_mic_num;
extern const uint8_t settings_audio_spk_num;
#endif
extern const char *settings_fm_items[];
extern const char * settings_accessibility_items[];
extern const char *backup_restore_items[];
extern const char *info_items[];
extern const char *authors[];
extern const uint8_t menu_num;
extern const uint8_t settings_num;
extern const uint8_t display_num;
extern const uint8_t settings_gps_num;
extern const uint8_t settings_radio_num;
extern const uint8_t channel_setup_num;
extern const uint8_t settings_m17_num;
extern const uint8_t settings_fm_num;
extern const uint8_t settings_accessibility_num;
extern const uint8_t backup_restore_num;
extern const uint8_t info_num;
extern const char *test_page_items[];

// Entries of Info > Test Page, in the order of test_page_items
enum testPageItems
{
    TP_TEST_SIGNAL = 0,
    TP_RSSI,
#ifdef CONFIG_RSSI_MEASURE
    TP_RSSI_RAW,        // Right under the RSSI: the values that jitter
    TP_NOISE_RAW,
#endif
    TP_SMETER,
    TP_SQUELCH,
    TP_CTCSS,
#ifdef CONFIG_M17
    TP_M17_SYNC,
    TP_M17_BER,
    TP_M17_FRAMES,
    TP_M17_BERT,
#endif
#ifdef CONFIG_RSSI_MEASURE
    TP_PLL,
#endif
    TP_BATTERY,
#ifdef CONFIG_MCU_TEMP
    TP_MCU_TEMP,
#endif
    TP_VOLUME,
    TP_UPTIME
};
extern const uint8_t test_page_num;
extern const uint8_t author_num;
extern const color_t color_black;
extern const color_t color_grey;
extern const color_t color_white;
extern const color_t yellow_fab413;

#endif /* UI_DEFAULT_H */
