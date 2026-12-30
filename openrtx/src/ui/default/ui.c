/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The graphical user interface (GUI) works by splitting the screen in
 * horizontal rows, with row height depending on vertical resolution.
 *
 * The general screen layout is composed by an upper status bar at the
 * top of the screen and a lower status bar at the bottom.
 * The central portion of the screen is filled by two big text/number rows
 * And a small row.
 *
 * Below is shown the row height for two common display densities.
 *
 *        160x128 display (MD380)            Recommended font size
 *      ┌─────────────────────────┐
 *      │  top_status_bar (16px)  │  8 pt (11 px) font with 2 px vertical padding
 *      │      top_pad (4px)      │  4 px padding
 *      │      Line 1 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 2 (20px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │                         │
 *      │      Line 3 (40px)      │  16 pt (xx px) font with 6 px vertical padding
 *      │ RSSI+squelch bar (20px) │  20 px
 *      │      bottom_pad (4px)   │  4 px padding
 *      └─────────────────────────┘
 *
 *         128x64 display (GD-77)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      │      top_pad (1px)      │  1 px padding
 *      │      Line 1 (10px)      │  6 pt (9 px) font without vertical padding
 *      │      Line 2 (10px)      │  6 pt (9 px) font with 2 px vertical padding
 *      │      Line 3 (18px)      │  12 pt (xx px) font with 0 px vertical padding
 *      │ RSSI+squelch bar (11px) │  11 px
 *      │      bottom_pad (1px)   │  1 px padding
 *      └─────────────────────────┘
 *
 *         128x48 display (RD-5R)
 *      ┌─────────────────────────┐
 *      │  top_status_bar (11 px) │  6 pt (9 px) font with 1 px vertical padding
 *      ├─────────────────────────┤  1 px line
 *      │      Line 2 (10px)      │  8 pt (11 px) font with 4 px vertical padding
 *      │      Line 3 (18px)      │  8 pt (11 px) font with 4 px vertical padding
 *      └─────────────────────────┘
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "ui/ui_default.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "interfaces/display.h"
#include "interfaces/cps_io.h"
#include "interfaces/nvmem.h"
#include "interfaces/delays.h"
#include <string.h>
#include "core/battery.h"
#include "core/input.h"
#include "core/utils.h"
#include "core/bandplan.h"
#include "core/position.h"
#include "core/audio_codec.h"
#include "core/devmem.h"
#include "core/m17stations.h"
#include <errno.h>
#include "hwconfig.h"
#include "core/voicePromptUtils.h"
#include "core/beeps.h"
#include "core/messages.h"
#include "core/backup.h"
#include "core/usb_test.h"

/* UI main screen functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBackground();
extern void _ui_drawMainTop(ui_state_t* ui_state);
extern void _ui_drawVFOMiddle();
extern void _ui_drawMEMMiddle();
extern void _ui_drawVFOBottom();
extern void _ui_drawMEMBottom();
extern void _ui_drawMainVFO(ui_state_t* ui_state);
extern void _ui_drawMainVFOInput(ui_state_t* ui_state);
extern void _ui_drawMainMEM(ui_state_t* ui_state);
#ifdef CONFIG_M17
extern bool _ui_m17RxInfoShown();
extern void _ui_m17DismissRxInfo();
extern void _ui_m17ShowDest();
#else
static inline void _ui_m17ShowDest() { }
#endif
/* UI menu functions, their implementation is in "ui_menu.c" */
extern void _ui_drawMenuTop(ui_state_t* ui_state);
extern void _ui_drawMenuBank(ui_state_t* ui_state);
extern void _ui_drawMenuChannel(ui_state_t* ui_state);
extern void _ui_drawMenuContacts(ui_state_t* ui_state);
#ifdef CONFIG_GPS
extern void _ui_drawMenuGPS();
extern void _ui_drawSettingsGPS(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsAccessibility(ui_state_t* ui_state);
extern void _ui_drawMenuSettings(ui_state_t* ui_state);
extern void _ui_drawMenuBackupRestore(ui_state_t* ui_state);
extern void _ui_drawMenuBackup(ui_state_t* ui_state);
extern void _ui_drawMenuRestore(ui_state_t* ui_state);
extern void _ui_drawMenuInfo(ui_state_t* ui_state);
extern void _ui_drawMenuTestPage(ui_state_t* ui_state);
extern void _ui_drawMenuAbout(ui_state_t* ui_state);
#ifdef CONFIG_RTC
extern void _ui_drawSettingsTimeDate();
extern void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state);
#endif
extern void _ui_drawSettingsDisplay(ui_state_t* ui_state);
extern void _ui_drawSettingsM17(ui_state_t* ui_state);
extern void _ui_drawSettingsFM(ui_state_t* ui_state);
extern void _ui_drawSettingsAudio(ui_state_t* ui_state);
extern void _ui_drawSettingsVoicePrompts(ui_state_t* ui_state);
extern void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state);
extern void _ui_drawSettingsRadio(ui_state_t* ui_state);
extern bool _ui_drawMacroMenu(ui_state_t* ui_state);
extern void _ui_drawMenuChannelSetup(ui_state_t* ui_state);
#ifdef CONFIG_DEVMEM
extern void _ui_drawMenuDevmemSave(ui_state_t *ui_state);
#endif
extern bool _ui_channelSetupDisabled(const state_t *st, uint8_t index, bool vfo);
#ifdef CONFIG_M17
extern void _ui_drawMenuLastHeard(ui_state_t* ui_state);
extern void _ui_lastHeardUpdate(ui_state_t* ui_state);
extern uint8_t _ui_lastHeardCount();
extern const char *_ui_lastHeardCallsign(uint8_t index);
#endif
extern bool _ui_menuItemHidden(uint8_t screen, uint8_t item);
static void _ui_changePower(int8_t dir, bool wrap);
static void _ui_menuBack(uint8_t prev_state);
extern void _ui_reset_menu_anouncement_tracking();
/* UI messages functions, their implementation is in "ui_messages.c" */
#ifdef CONFIG_MESSAGES
extern void _ui_drawMessagesList(ui_state_t *ui_state);
extern void _ui_drawMessagesDetail(ui_state_t *ui_state);
extern void _ui_drawMessagesCompose(ui_state_t *ui_state);
extern void _ui_fsmMessagesList(ui_state_t *ui_state, kbd_msg_t msg);
extern void _ui_fsmMessagesDetail(ui_state_t *ui_state, kbd_msg_t msg);
extern void _ui_fsmMessagesCompose(ui_state_t *ui_state, kbd_msg_t msg);
extern void _ui_endCompose(ui_state_t *ui_state);
extern void _ui_composeSetRecipient(ui_state_t *ui_state, const char *recipient);
extern void _ui_composeTypeRecipient(ui_state_t *ui_state);
extern void _ui_composeCancelPick(ui_state_t *ui_state);
extern void _ui_fsmMessagesTemplates(ui_state_t *ui_state, kbd_msg_t msg);
extern void _ui_drawMessagesTemplates(ui_state_t *ui_state);
extern bool _ui_fsmMessageNotice(ui_state_t *ui_state, kbd_msg_t msg);
extern void _ui_drawMessageNotice(ui_state_t *ui_state);
#endif
// TODO: get these from ui strings / currentLanguage
// Order as in enum menuItems: frequently used entries first. Entries of only
// one operating mode are hidden in the other (_ui_menuItemHidden, ui_menu.c).
const char *menu_items[] =
{
    "Channel Setup",
#ifdef CONFIG_M17
    "Destinations",
#else
    "Contacts",
#endif
#ifdef CONFIG_MESSAGES
    "Messages",
#endif
#ifdef CONFIG_M17
    "Last Heard",
#endif
    "Channels",
    "Memory Banks",
    "Scan",
#ifdef CONFIG_DEVMEM
    "Save Channel",
#endif
#ifdef CONFIG_GPS
    "GPS",
#endif
    "Settings",
    "Info"
};

const char *settings_items[] =
{
    "Display",
    "Radio",
#ifdef CONFIG_AUDIO_MENU
    "Audio",
#endif
#ifdef CONFIG_M17
    "M17",
#endif
#ifdef CONFIG_DTMF
    "FM",
#endif
#ifdef CONFIG_GPS
    "GPS",
#endif
#ifdef CONFIG_RTC
    "Time & Date",
#endif
    "Sound & Keys",
// Backup & Restore runs from qRTX over USB; the menu entry is optional
#ifdef CONFIG_EFLASH_BACKUP_MENU
    "Backup & Restore",
#endif
    "Default Settings"
};

const char *display_items[] =
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    "Brightness",
    "Standby Level",
#endif
#ifdef CONFIG_SCREEN_CONTRAST
    "Contrast",
#endif
    "Standby Timer",
    "Standby LED",
    "Battery"
};

#ifdef CONFIG_GPS
const char *settings_gps_items[] =
{
    "GPS Enabled",
#ifdef CONFIG_RTC
    "GPS Set Time",
#endif
};
#endif

const char *settings_radio_items[] =
{
    "Step",
    "Auto Shift",
    "TX Timeout",
};

const char *channel_setup_items[] =
{
    "Mode",
    "Power",
    "Squelch",
    "Offset",
    "Reverse",
    "CTCSS",
    "RX Tone",
    "TX Tone",
    "Bandwidth",
#ifdef CONFIG_M17
    "CAN",
#endif
};

const char * settings_m17_items[] =
{
    "Callsign",
    "Locator",
    "Send Locator",
    "Meta Text",
    "CAN RX Check",
    "Refl. Dest",
};

#ifdef CONFIG_DTMF
const char* settings_fm_items[] =
{
#ifdef CONFIG_CTCSS_TAIL
    "Tail Elim.",
#endif
    "DTMF Mem 1",
    "DTMF Mem 2",
    "DTMF Mem 3",
    "DTMF Mem 4",
};
#endif

#ifdef CONFIG_AUDIO_MENU
const char *settings_audio_items[] =
{
    "Microphone",
    "Speaker",
};

// Order as in enum settingsAudioMicItems
const char *settings_audio_mic_items[] =
{
#ifdef CONFIG_DTMF
    "Gain NFM",
    "Gain FM",
#endif
#ifdef CONFIG_M17
    "Gain M17",
    "Filter M17",
    "Bass M17",
    "Treble M17",
#endif
#ifdef CONFIG_DTMF
    "Pre-emph",
    "Compressor",
    "Comp Point",
    "Mic AGC",
    "AGC Level",
#endif
};

// Order as in enum settingsAudioSpeakerItems
const char *settings_audio_spk_items[] =
{
#ifdef CONFIG_M17
    "Level M17",
    "Bass M17",
    "Treble M17",
#endif
#ifdef CONFIG_DTMF
    "De-emph",
#endif
};
#endif

const char * settings_accessibility_items[] =
{
    "Voice",
    "Phonetic",
    "Macro Latch",
};

const char *backup_restore_items[] =
{
    "Backup",
    "Restore"
};

const char *info_items[] =
{
    "Build",
    "Commit",
    "Built",
    "Used heap",
    "Band",
    "VHF",
    "UHF",
    "Hw Version",
#ifdef PLATFORM_TTWRPLUS
    "Radio",
    "Radio FW",
#endif
    "Test Page",      // Always the last but one entry
    "About",          // Always the last entry
};

// Info > Test Page: live receiver status
const char *test_page_items[] =
{
    "Test Signal",
    "RSSI",
#ifdef CONFIG_RSSI_MEASURE
    "RSSI raw",
    "Noise raw",
#endif
    "S-Meter",
    "Squelch",
    "CTCSS",
#ifdef CONFIG_M17
    "M17 Sync",
    "M17 BER",
    "M17 Frames",
    "BERT",
#endif
#ifdef CONFIG_RSSI_MEASURE
    "PLL",
#endif
    "Battery",
#ifdef CONFIG_MCU_TEMP
    "MCU Temp.",
#endif
    "Volume",
    "Uptime",
};

const char *authors[] =
{
    "Niccolo' IU2KIN",
    "Silvano IU2KWO",
    "Federico IU2NUO",
    "Fred IU2NRO",
    "Joseph VK7JS",
    "Morgan ON4MOD",
    "Marco DM4RCO"
};

static const char *symbols_ITU_T_E161[] =
{
    " 0",
    ",.?1",
    "abc2ABC",
    "def3DEF",
    "ghi4GHI",
    "jkl5JKL",
    "mno6MNO",
    "pqrs7PQRS",
    "tuv8TUV",
    "wxyz9WXYZ",
    "-/*",
    "#"
};

static const char *symbols_ITU_T_E161_callsign[] =
{
    "0 ",
    "1",
    "ABC2",
    "DEF3",
    "GHI4",
    "JKL5",
    "MNO6",
    "PQRS7",
    "TUV8",
    "WXYZ9",
    "-/",
    ""
};

// Calculate number of menu entries
const uint8_t menu_num = sizeof(menu_items)/sizeof(menu_items[0]);
const uint8_t settings_num = sizeof(settings_items)/sizeof(settings_items[0]);
const uint8_t display_num = sizeof(display_items)/sizeof(display_items[0]);
#ifdef CONFIG_GPS
const uint8_t settings_gps_num = sizeof(settings_gps_items)/sizeof(settings_gps_items[0]);
#endif
const uint8_t settings_radio_num = sizeof(settings_radio_items)/sizeof(settings_radio_items[0]);
const uint8_t channel_setup_num = sizeof(channel_setup_items)/sizeof(channel_setup_items[0]);
#ifdef CONFIG_M17
const uint8_t settings_m17_num = sizeof(settings_m17_items)/sizeof(settings_m17_items[0]);
#endif
#ifdef CONFIG_DTMF
const uint8_t settings_fm_num = sizeof(settings_fm_items) / sizeof(settings_fm_items[0]);
#endif
#ifdef CONFIG_AUDIO_MENU
const uint8_t settings_audio_num = sizeof(settings_audio_items) / sizeof(settings_audio_items[0]);
const uint8_t settings_audio_mic_num = sizeof(settings_audio_mic_items) / sizeof(settings_audio_mic_items[0]);
const uint8_t settings_audio_spk_num = sizeof(settings_audio_spk_items) / sizeof(settings_audio_spk_items[0]);
#endif
const uint8_t settings_accessibility_num = sizeof(settings_accessibility_items)/sizeof(settings_accessibility_items[0]);
const uint8_t backup_restore_num = sizeof(backup_restore_items)/sizeof(backup_restore_items[0]);
const uint8_t info_num = sizeof(info_items)/sizeof(info_items[0]);
// Info: Test Page and About are always the last two entries
#define INFO_TEST_PAGE (info_num - 2)
#define INFO_ABOUT     (info_num - 1)
const uint8_t test_page_num = sizeof(test_page_items)/sizeof(test_page_items[0]);
const uint8_t author_num = sizeof(authors)/sizeof(authors[0]);

const color_t color_black = {0, 0, 0, 255};
const color_t color_grey = {60, 60, 60, 255};
const color_t color_white = {255, 255, 255, 255};
const color_t yellow_fab413 = {250, 180, 19, 255};

layout_t layout;
state_t last_state;
bool macro_latched;
// Keys of the previous keyboard event, to find newly pressed ones
static keyboard_t kbdPrevKeys = 0;
// A macro key was used or the latch released while MONI was held
static bool moniHoldUsed = false;
static ui_state_t ui_state;
static bool macro_menu = false;
static bool layout_ready = false;
static bool redraw_needed = true;

static bool standby = false;

// True if the screen stays lit, and thus has to be redrawn, while in standby
static inline bool _ui_standbyScreenOn()
{
#ifdef CONFIG_SCREEN_BRIGHTNESS
    return state.settings.standbyBright != 0;
#else
    return false;
#endif
}

static long long last_event_tick = 0;

// UI event queue
static uint8_t evQueue_rdPos;
static uint8_t evQueue_wrPos;
static event_t evQueue[MAX_NUM_EVENTS];


static void _ui_calculateLayout(layout_t *layout)
{
    // Horizontal line height
    static const uint16_t hline_h = 1;
    // Compensate for fonts printing below the start position
    static const uint16_t text_v_offset = 1;

    // Calculate UI layout depending on vertical resolution
    // Tytera MD380, MD-UV380
    #if CONFIG_SCREEN_HEIGHT > 127

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 16;
    static const uint16_t top_pad = 4;
    static const uint16_t line1_h = 20;
    static const uint16_t line2_h = 20;
    static const uint16_t line3_h = 20;
    static const uint16_t line3_large_h = 40;
    static const uint16_t line4_h = 20;
    static const uint16_t menu_h = 16;
    static const uint16_t bottom_h = 23;
    static const uint16_t bottom_pad = top_pad;
    static const uint16_t status_v_pad = 2;
    static const uint16_t small_line_v_pad = 2;
    static const uint16_t big_line_v_pad = 6;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 8 pt
    static const fontSize_t   top_font = FONT_SIZE_8PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_8PT;
    // Text line font: 8 pt
    static const fontSize_t line1_font = FONT_SIZE_8PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line2_font = FONT_SIZE_8PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line3_font = FONT_SIZE_8PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_8PT;
    static const fontSize_t line4_font = FONT_SIZE_8PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_8PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Frequency line font: 16 pt
    static const fontSize_t line3_large_font = FONT_SIZE_16PT;
    // Bottom bar font: 8 pt
    static const fontSize_t bottom_font = FONT_SIZE_8PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_12PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_8PT;

    // Radioddity GD-77
    #elif CONFIG_SCREEN_HEIGHT > 63

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 10;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 16;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 15;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 5, 8, 8 pt
    static const fontSize_t line1_font = FONT_SIZE_6PT;
    static const symbolSize_t line1_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const symbolSize_t line2_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const symbolSize_t line3_symbol_size = SYMBOLS_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_10PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const symbolSize_t line4_symbol_size = SYMBOLS_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Bottom bar font: 6 pt
    static const fontSize_t bottom_font = FONT_SIZE_6PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;

    // Radioddity RD-5R
    #elif CONFIG_SCREEN_HEIGHT > 47

    // Height and padding shown in diagram at beginning of file
    static const uint16_t top_h = 11;
    static const uint16_t top_pad = 1;
    static const uint16_t line1_h = 0;
    static const uint16_t line2_h = 10;
    static const uint16_t line3_h = 10;
    static const uint16_t line3_large_h = 18;
    static const uint16_t line4_h = 10;
    static const uint16_t menu_h = 10;
    static const uint16_t bottom_h = 0;
    static const uint16_t bottom_pad = 0;
    static const uint16_t status_v_pad = 1;
    static const uint16_t small_line_v_pad = 1;
    static const uint16_t big_line_v_pad = 0;
    static const uint16_t horizontal_pad = 4;

    // Top bar font: 6 pt
    static const fontSize_t   top_font = FONT_SIZE_6PT;
    static const symbolSize_t top_symbol_size = SYMBOLS_SIZE_6PT;
    // Middle line fonts: 16, 16
    static const fontSize_t line2_font = FONT_SIZE_6PT;
    static const fontSize_t line3_font = FONT_SIZE_6PT;
    static const fontSize_t line4_font = FONT_SIZE_6PT;
    static const fontSize_t line3_large_font = FONT_SIZE_12PT;
    // TimeDate/Frequency input font
    static const fontSize_t input_font = FONT_SIZE_8PT;
    // Menu font
    static const fontSize_t menu_font = FONT_SIZE_6PT;
    // Message font
    const fontSize_t message_font = FONT_SIZE_6PT;
    // Not present on this resolution
    static const fontSize_t line1_font = 0;
    static const fontSize_t bottom_font = 0;

    #else
    #error Unsupported vertical resolution!
    #endif

    // Calculate printing positions
    static const uint16_t top_pos   = top_h - status_v_pad - text_v_offset;
    static const uint16_t line1_pos = top_h + top_pad + line1_h - small_line_v_pad - text_v_offset;
    static const uint16_t line2_pos = top_h + top_pad + line1_h + line2_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_pos = top_h + top_pad + line1_h + line2_h + line3_h - small_line_v_pad - text_v_offset;
    static const uint16_t line4_pos = top_h + top_pad + line1_h + line2_h + line3_h + line4_h - small_line_v_pad - text_v_offset;
    static const uint16_t line3_large_pos = top_h + top_pad + line1_h + line2_h + line3_large_h - big_line_v_pad - text_v_offset;
    static const uint16_t bottom_pos = CONFIG_SCREEN_HEIGHT - bottom_pad - status_v_pad - text_v_offset;

    layout_t new_layout =
    {
        hline_h,
        top_h,
        line1_h,
        line2_h,
        line3_h,
        line3_large_h,
        line4_h,
        menu_h,
        bottom_h,
        bottom_pad,
        status_v_pad,
        horizontal_pad,
        text_v_offset,
        {horizontal_pad, top_pos},
        {horizontal_pad, line1_pos},
        {horizontal_pad, line2_pos},
        {horizontal_pad, line3_pos},
        {horizontal_pad, line3_large_pos},
        {horizontal_pad, line4_pos},
        {horizontal_pad, bottom_pos},
        top_font,
        top_symbol_size,
        line1_font,
        line1_symbol_size,
        line2_font,
        line2_symbol_size,
        line3_font,
        line3_symbol_size,
        line3_large_font,
        line4_font,
        line4_symbol_size,
        bottom_font,
        input_font,
        menu_font,
        message_font
    };

    memcpy(layout, &new_layout, sizeof(layout_t));
}

#if defined(BOOTLOADER_ENTRY)
static bool bootAskShown = false;
static bool _ui_exitStandby(long long now);

/*
 * Confirmation of a USB request to switch to the TYT bootloader, drawn over
 * any screen while the request is pending.
 */
static void _ui_drawBootloaderAsk(uint8_t req)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "Firmware update");

    point_t line = layout.line2_pos;
    if(req == BOOTREQ_GO)
    {
        gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
                  "Starting update mode");
        line.y += 18;
        gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
                  "Flash with qRTX now");
        return;
    }

    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
              "Start update mode?");
    line.y += 18;
    gfx_print(line, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white,
              "Radio stays in it until");
    line.y += 12;
    gfx_print(line, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white,
              "new firmware is flashed");
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
              "ENT Yes   ESC No");
}

/*
 * Handles a pending bootloader request: shows the confirmation screen and
 * takes all keys while it is shown. Returns true while the request is
 * pending, the normal UI then does nothing.
 */
static bool _ui_fsmBootloaderAsk()
{
    uint8_t req = eflash_bootloaderRequest();

    if(req == BOOTREQ_IDLE)
    {
        if(bootAskShown)
        {
            bootAskShown  = false;
            redraw_needed = true;
        }

        return false;
    }

    if(bootAskShown == false)
    {
        bootAskShown = true;
        _ui_exitStandby(getTick());
        redraw_needed = true;
    }

    if(req != BOOTREQ_ASK)
        return true;

    // PTT cancels, the radio must not switch while about to transmit
    if(platform_getPttStatus())
    {
        eflash_bootloaderAnswer(false);
        redraw_needed = true;
        return true;
    }

    while(evQueue_wrPos != evQueue_rdPos)
    {
        event_t event = evQueue[evQueue_rdPos];
        evQueue_rdPos = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;

        if(event.type != EVENT_KBD)
            continue;

        kbd_msg_t msg;
        msg.value = event.payload;
        if(msg.keys & KEY_ENTER)
        {
            eflash_bootloaderAnswer(true);
            redraw_needed = true;
            break;
        }
        else if(msg.keys & KEY_ESC)
        {
            eflash_bootloaderAnswer(false);
            redraw_needed = true;
            break;
        }
    }

    return true;
}
#endif

#if defined(CONFIG_USB_TEST)
static bool usbTestAskShown = false;
static bool _ui_exitStandby(long long now);

/*
 * Confirmation of the test mode requested by a host tool over USB
 * ("ORTX-TEST ON"), drawn over any screen while it is asked.
 */
static void _ui_drawUsbTestAsk()
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "PC test mode");

    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
              "Allow PC to transmit?");
    line.y += 18;
    gfx_print(line, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white,
              "Max 1 W, 30 s per TX,");
    line.y += 12;
    gfx_print(line, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white,
              "any key stops it");
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
              "ENT Yes   ESC No");
}

/*
 * Handles a pending test mode request: shows the confirmation screen and
 * takes all keys while it is shown. Returns true while the request is
 * pending, the normal UI then does nothing.
 */
static bool _ui_fsmUsbTestAsk()
{
    if(usbTest_asking() == false)
    {
        if(usbTestAskShown)
        {
            usbTestAskShown = false;
            redraw_needed   = true;
        }

        return false;
    }

    if(usbTestAskShown == false)
    {
        usbTestAskShown = true;
        _ui_exitStandby(getTick());
        redraw_needed = true;
    }

    // The PTT declines: the radio must not start a test while transmitting
    if(platform_getPttStatus())
    {
        usbTest_answer(false);
        redraw_needed = true;
        return true;
    }

    while(evQueue_wrPos != evQueue_rdPos)
    {
        event_t event = evQueue[evQueue_rdPos];
        evQueue_rdPos = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;

        if(event.type != EVENT_KBD)
            continue;

        kbd_msg_t msg;
        msg.value = event.payload;
        if(msg.keys & KEY_ENTER)
        {
            usbTest_answer(true);
            redraw_needed = true;
            break;
        }
        else if(msg.keys & KEY_ESC)
        {
            usbTest_answer(false);
            redraw_needed = true;
            break;
        }
    }

    return true;
}
#endif


static void _ui_drawLowBatteryScreen()
{
    gfx_clearScreen();
    uint16_t bat_width = CONFIG_SCREEN_WIDTH / 2;
    uint16_t bat_height = CONFIG_SCREEN_HEIGHT / 3;
    point_t bat_pos = {CONFIG_SCREEN_WIDTH / 4, CONFIG_SCREEN_HEIGHT / 8};
    gfx_drawBattery(bat_pos, bat_width, bat_height, 10);
    point_t text_pos_1 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3};
    point_t text_pos_2 = {0, CONFIG_SCREEN_HEIGHT * 2 / 3 + 16};

    gfx_print(text_pos_1,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->forEmergencyUse);
    gfx_print(text_pos_2,
              FONT_SIZE_6PT,
              TEXT_ALIGN_CENTER,
              color_white,
              currentLanguage->pressAnyButton);
}

static freq_t _ui_freq_add_digit(freq_t freq, uint8_t pos, uint8_t number)
{
    freq_t coefficient = 100;
    for(uint8_t i=0; i < FREQ_DIGITS - pos; i++)
    {
        coefficient *= 10;
    }
    return freq += number * coefficient;
}

#ifdef CONFIG_RTC
static void _ui_timedate_add_digit(datetime_t *timedate, uint8_t pos,
                                   uint8_t number)
{
    vp_flush();
    vp_queueInteger(number);
    if (pos == 2 || pos == 4)
        vp_queuePrompt(PROMPT_SLASH);
    // just indicates separation of date and time.
    if (pos==6) // start of time.
        vp_queueString("hh:mm", vpAnnounceCommonSymbols|vpAnnounceLessCommonSymbols);
    if (pos == 8)
        vp_queuePrompt(PROMPT_COLON);
    vp_play();

    switch(pos)
    {
        // Set date
        case 1:
            timedate->date += number * 10;
            break;
        case 2:
            timedate->date += number;
            break;
        // Set month
        case 3:
            timedate->month += number * 10;
            break;
        case 4:
            timedate->month += number;
            break;
        // Set year
        case 5:
            timedate->year += number * 10;
            break;
        case 6:
            timedate->year += number;
            break;
        // Set hour
        case 7:
            timedate->hour += number * 10;
            break;
        case 8:
            timedate->hour += number;
            break;
        // Set minute
        case 9:
            timedate->minute += number * 10;
            break;
        case 10:
            timedate->minute += number;
            break;
    }
}
#endif

static bool _ui_freq_check_limits(freq_t freq)
{
    bool valid = false;
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(hwinfo->vhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->vhf_minFreq * 1000000) &&
           freq <= (hwinfo->vhf_maxFreq * 1000000))
        valid = true;
    }
    if(hwinfo->uhf_band)
    {
        // hwInfo_t frequencies are in MHz
        if(freq >= (hwinfo->uhf_minFreq * 1000000) &&
           freq <= (hwinfo->uhf_maxFreq * 1000000))
        valid = true;
    }
    return valid;
}

// Hardware band a frequency belongs to: 1 = VHF, 2 = UHF, 0 = none
static uint8_t _ui_freq_band(freq_t freq)
{
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(hwinfo->vhf_band &&
       freq >= (hwinfo->vhf_minFreq * 1000000) &&
       freq <= (hwinfo->vhf_maxFreq * 1000000))
        return 1;
    if(hwinfo->uhf_band &&
       freq >= (hwinfo->uhf_minFreq * 1000000) &&
       freq <= (hwinfo->uhf_maxFreq * 1000000))
        return 2;
    return 0;
}

// RX + offset if the result stays in the band of the RX frequency, else 0
static freq_t _ui_freq_shift(freq_t rx, int64_t offset)
{
    uint8_t band = _ui_freq_band(rx);
    int64_t tx   = (int64_t) rx + offset;

    if((band == 0) || (tx <= 0) || (tx > UINT32_MAX))
        return 0;
    if(_ui_freq_band((freq_t) tx) != band)
        return 0;

    return (freq_t) tx;
}

/**
 * TX frequency for a new VFO RX frequency.
 *
 * With an automatic shift band plan selected, a repeater output of the plan
 * gets the plan's shift and any other frequency is simplex. Otherwise the
 * repeater shift currently set (TX - RX) is kept as long as the new RX
 * frequency is in the same band as the current one and the shifted TX
 * frequency stays in that band, else the VFO falls back to simplex.
 */
static freq_t _ui_vfoShiftedTx(freq_t rx)
{
    if(state.settings.autoShift != AUTO_SHIFT_OFF)
    {
        int32_t planShift;
        if(!bandplan_getRepeaterShift(state.settings.autoShift, rx, &planShift))
            return rx;

        freq_t tx = _ui_freq_shift(rx, planShift);
        return (tx != 0) ? tx : rx;
    }

    int64_t shift = (int64_t) state.channel.tx_frequency
                  - (int64_t) state.channel.rx_frequency;
    if(shift == 0)
        return rx;

    if(_ui_freq_band(rx) != _ui_freq_band(state.channel.rx_frequency))
        return rx;

    freq_t tx = _ui_freq_shift(rx, shift);
    return (tx != 0) ? tx : rx;
}

// Set the VFO TX frequency from the band plan, if automatic shift is on
static void _ui_vfoApplyAutoShift()
{
    if(state.settings.autoShift == AUTO_SHIFT_OFF)
        return;

    state.channel.tx_frequency = _ui_vfoShiftedTx(state.channel.rx_frequency);
}

static bool _ui_channel_valid(channel_t* channel)
{
    // Only FM and M17 are operating modes: skip channels of other modes,
    // such as DMR channels of a vendor codeplug
    bool modeOk = (channel->mode == OPMODE_FM);
#ifdef CONFIG_M17
    modeOk = modeOk || (channel->mode == OPMODE_M17);
#endif

    return modeOk && _ui_freq_check_limits(channel->rx_frequency) &&
           _ui_freq_check_limits(channel->tx_frequency);
}

/*
 * Channel list menu: only the channels that can be used (FM, M17, valid
 * frequencies) are listed. The list holds their positions in the active
 * bank, or in the whole channel table when no bank is active, so that the
 * selected entry can be passed to _ui_fsm_loadChannel(). It is built when
 * the list is opened.
 */
#define CHANNEL_LIST_MAX 256
#define CHANNEL_TABLE_MAX 4096
static uint16_t chList[CHANNEL_LIST_MAX];
static uint16_t chListCount = 0;

static bool _ui_devmemActive()
{
    return state.bank_enabled && (state.bank == DEVMEM_BANK);
}

// Device memory slot of the channel in use, -1 if it is not from there
static int _ui_devmemSlot()
{
    return devmem_slotOf(state.bank_enabled, state.bank, state.channel_index);
}

// Number of the channel in use as announced: slot or position in the bank
static uint16_t _ui_channelNumber()
{
    const int slot = _ui_devmemSlot();
    return ((slot >= 0) ? slot : state.channel_index) + 1;
}

static int32_t _ui_bankToChannelIndex(int32_t pos)
{
    if(state.bank_enabled)
        return cps_readBankData(state.bank, pos);

    return pos;
}

/*
 * Read the channel at a position of the active bank: a codeplug bank, all
 * channels or the device memory. In all channels, the device memory slots are
 * at DEVMEM_INDEX, after those of the codeplug. An empty device memory slot
 * reads as an unusable (all zero) channel.
 */
static int _ui_readBankChannel(channel_t *channel, int32_t pos)
{
    if(pos < 0)
        return -1;

    if(_ui_devmemActive())
        return devmem_read(pos, channel);

    if((state.bank_enabled == false) && (pos >= DEVMEM_INDEX))
        return devmem_read(pos - DEVMEM_INDEX, channel);

    return cps_readChannel(channel, _ui_bankToChannelIndex(pos));
}

static void _ui_buildChannelList()
{
    int32_t  count   = CHANNEL_TABLE_MAX;
    uint16_t listMax = CHANNEL_LIST_MAX;
    chListCount      = 0;

    // All channels: keep room for those saved on the radio, a large codeplug
    // must not push them off the list. They wait at its end, from the last
    // slot to the first (no array of their own: the UI stack is small).
    if(state.bank_enabled == false)
    {
        for(int slot = DEVMEM_SLOTS - 1; slot >= 0; slot--)
        {
            channel_t channel;
            const int ret = devmem_read(slot, &channel);
            if(ret == -1)
                break;

            if((ret == 0) && _ui_channel_valid(&channel))
                chList[--listMax] = DEVMEM_INDEX + slot;
        }
    }

    if(_ui_devmemActive())
    {
        count = DEVMEM_SLOTS;
    }
    else if(state.bank_enabled)
    {
        bankHdr_t bank = { 0 };
        if(cps_readBankHeader(&bank, state.bank) == -1)
            return;

        count = bank.ch_count;
    }

    for(int32_t i = 0; (i < count) && (chListCount < listMax); i++)
    {
        channel_t channel;
        if(_ui_readBankChannel(&channel, i) == -1)
        {
            // The channel table ends at the first empty entry
            if(state.bank_enabled == false)
                break;

            continue;
        }

        if(_ui_channel_valid(&channel))
            chList[chListCount++] = i;
    }

    // Those saved on the radio follow the channels of the codeplug
    for(uint16_t i = listMax; i < CHANNEL_LIST_MAX; i++)
        chList[chListCount++] = chList[i];
}

/*
 * Bank list menu: "All channels", the codeplug banks and, last, the device
 * memory. The number of codeplug banks is counted when the list is opened.
 */
static uint16_t bankCount = 0;

static void _ui_countBanks()
{
    bankHdr_t bank;

    bankCount = 0;
    while((bankCount < 250) && (cps_readBankHeader(&bank, bankCount) != -1))
        bankCount++;
}

// List position of the last entry of the bank list
static uint16_t _ui_bankListLast()
{
#ifdef CONFIG_DEVMEM
    return bankCount + 1;
#else
    return bankCount;
#endif
}

int _ui_bankListName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index == 0)
    {
        sniprintf(buf, max_len, "%s", currentLanguage->allChannels);
        return 0;
    }

    if(index <= bankCount)
    {
        bankHdr_t bank;
        if(cps_readBankHeader(&bank, index - 1) == -1)
            return -1;

        sniprintf(buf, max_len, "%s", bank.name);
        return 0;
    }

#ifdef CONFIG_DEVMEM
    if(index == (bankCount + 1))
    {
        sniprintf(buf, max_len, "Device Memory");
        return 0;
    }
#endif

    return -1;
}

int _ui_channelListName(char *buf, uint8_t max_len, uint8_t index)
{
    channel_t channel;

    if(index >= chListCount)
        return -1;

    if(_ui_readBankChannel(&channel, chList[index]) == -1)
        return -1;

    // Among all channels, those saved on the radio show their slot
    if((state.bank_enabled == false) && (chList[index] >= DEVMEM_INDEX))
    {
        sniprintf(buf, max_len, "M%02d %s", chList[index] - DEVMEM_INDEX + 1,
                  channel.name);
        return 0;
    }

    sniprintf(buf, max_len, "%s", channel.name);
    return 0;
}

static bool _ui_drawDarkOverlay()
{
    color_t alpha_grey = {0, 0, 0, 255};
    point_t origin = {0, 0};
    gfx_drawRect(origin, CONFIG_SCREEN_WIDTH, CONFIG_SCREEN_HEIGHT, alpha_grey, true);
    return true;
}

#ifdef CONFIG_M17
// M17 destination of the last loaded memory channel, see _ui_m17RestoreDest()
static char m17ChannelDest[10] = "";
#endif
// Maximum number of unusable channels skipped by one channel step: enough to
// get past the DMR channels of a large codeplug
#define CHANNEL_SKIP_MAX 1024

/*
 * Load a channel of the active bank, or of all channels.
 * Returns 0 if it is in use now, 1 if it cannot be used (other mode, empty
 * slot), -1 if there is none at this position.
 */
static int _ui_fsm_loadChannel(int16_t channel_index, bool *sync_rtx)
{
    channel_t channel;
    int32_t selected_channel = channel_index;
    int result;
    if(channel_index < 0)
        return -1;

    // Device memory slots are read as such, all channels include them
    if(_ui_devmemActive() || (state.bank_enabled == false))
    {
        result = _ui_readBankChannel(&channel, channel_index);
    }
    else
    {
        // A bank is active, get index from current bank
        bankHdr_t bank = { 0 };
        cps_readBankHeader(&bank, state.bank);
        if(channel_index >= bank.ch_count)
            return -1;
        channel_index = cps_readBankData(state.bank, channel_index);

        result = cps_readChannel(&channel, channel_index);
    }
    // Read successful and channel is valid
    if((result != -1) && _ui_channel_valid(&channel))
    {
        // Set new channel index
        state.channel_index = selected_channel;
        // Codeplug channels carry no M17 meta text, keep the current one.
        // Device memory channels keep the one saved with them, if any.
        if((_ui_devmemSlot() < 0) || (channel.M17_meta_text[0] == '\0'))
            strncpy(channel.M17_meta_text, state.channel.M17_meta_text,
                    sizeof(channel.M17_meta_text));
#ifdef CONFIG_M17
        strncpy(m17ChannelDest, channel.m17_dest, sizeof(m17ChannelDest));
#endif
        // Copy channel read to state, a new channel starts without reverse
        state.channel = channel;
        state.reverse = false;
        *sync_rtx = true;
        return 0;
    }

    return (result == -1) ? -1 : 1;
}

/*
 * Load a channel, or if it cannot be used (any more) the next usable one of
 * the active bank, else the last one. A saved channel may have been cleared,
 * and a codeplug may start with channels of other modes.
 */
static bool _ui_fsm_loadNearest(uint16_t index, bool *sync_rtx)
{
    if(_ui_fsm_loadChannel(index, sync_rtx) == 0)
        return true;

    _ui_buildChannelList();
    if(chListCount == 0)
        return false;

    uint16_t pos = 0;
    while((pos < (chListCount - 1)) && (chList[pos] < index))
        pos++;

    return _ui_fsm_loadChannel(chList[pos], sync_rtx) == 0;
}

/*
 * Scan: in MEM mode through the usable channels of the active bank (or of
 * all channels), in VFO mode through the amateur band of the current
 * frequency with the current step. It stops on a channel or frequency where
 * the squelch opens (FM: carrier or CTCSS as set, M17: valid data) and goes
 * on once the signal has been gone for SCAN_RESUME_MS. Any key or the PTT
 * ends the scan, keeping the current channel or frequency.
 */
#define SCAN_DWELL_FM_MS  120   // Settle and check time per step, FM
#define SCAN_DWELL_M17_MS 400   // M17 needs time to find frame sync
#define SCAN_RESUME_MS    3000  // Wait after the signal is gone

static struct
{
    bool      active;
    bool      holding;
    bool      mem;
    uint16_t  pos;
    freq_t    lo;
    freq_t    hi;
    int32_t   shift;
    long long next;
}
scan;

bool _ui_scanStatus(bool *holding)
{
    if(holding != NULL)
        *holding = scan.holding;

    return scan.active;
}

static void _ui_scanStop()
{
    scan.active  = false;
    scan.holding = false;
}

/*
 * Amateur band around a VFO frequency for the band plan region in use, or
 * the whole radio band when the frequency is outside of them.
 */
static void _ui_scanVfoRange(freq_t freq, freq_t *lo, freq_t *hi)
{
    const bool r1 = (state.settings.autoShift == AUTO_SHIFT_R1)
                    || (state.settings.autoShift == AUTO_SHIFT_OFF);
    const bool r2 = (state.settings.autoShift == AUTO_SHIFT_R2);
    const hwInfo_t *hwinfo = platform_getHwInfo();

    const freq_t bands[][2] = {
        { 144000000, r1 ? 146000000 : 148000000 },
        { r2 ? 420000000 : 430000000, r2 ? 450000000 : 440000000 },
    };

    for(size_t i = 0; i < sizeof(bands) / sizeof(bands[0]); i++)
    {
        if((freq >= bands[i][0]) && (freq <= bands[i][1])
           && _ui_freq_check_limits(bands[i][0])
           && _ui_freq_check_limits(bands[i][1]))
        {
            *lo = bands[i][0];
            *hi = bands[i][1];
            return;
        }
    }

    if(hwinfo->vhf_band && (freq <= (hwinfo->vhf_maxFreq * 1000000)))
    {
        *lo = hwinfo->vhf_minFreq * 1000000;
        *hi = hwinfo->vhf_maxFreq * 1000000;
    }
    else
    {
        *lo = hwinfo->uhf_minFreq * 1000000;
        *hi = hwinfo->uhf_maxFreq * 1000000;
    }
}

static bool _ui_scanStart(bool *sync_rtx)
{
    scan.holding = false;
    scan.mem     = (ui_state.last_main_state == MAIN_MEM);

    if(scan.mem)
    {
        _ui_buildChannelList();
        if(chListCount < 2)
            return false;

        // Start from the current channel
        scan.pos = 0;
        for(uint16_t i = 0; i < chListCount; i++)
        {
            if(chList[i] == state.channel_index)
            {
                scan.pos = i;
                break;
            }
        }
    }
    else
    {
        _ui_scanVfoRange(state.channel.rx_frequency, &scan.lo, &scan.hi);
        scan.shift = (int32_t) (state.channel.tx_frequency
                                - state.channel.rx_frequency);
    }

    // The PTT ends the scan, so it has to work during it
    state.pttDisable = false;
    *sync_rtx        = true;
    scan.active      = true;
    scan.next        = getTick() + SCAN_DWELL_FM_MS;
    return true;
}

static void _ui_scanNext(bool *sync_rtx)
{
    if(scan.mem)
    {
        for(uint16_t tries = 0; tries < chListCount; tries++)
        {
            scan.pos = (scan.pos + 1) % chListCount;
            if(_ui_fsm_loadChannel(chList[scan.pos], sync_rtx) == 0)
                return;
        }

        _ui_scanStop();
        return;
    }

    freq_t step = freq_steps[state.step_index];
    freq_t freq = state.channel.rx_frequency + step;
    if((freq > scan.hi) || (freq < scan.lo))
        freq = scan.lo;

    freq_t tx = (freq_t) ((int32_t) freq + scan.shift);
    if(_ui_freq_check_limits(tx) == false)
        tx = freq;

    state.channel.rx_frequency = freq;
    state.channel.tx_frequency = tx;
    *sync_rtx = true;
}

static void _ui_scanTask(bool txOngoing, bool *sync_rtx)
{
    if(scan.active == false)
        return;

    if(txOngoing || ((state.ui_screen != MAIN_VFO)
                     && (state.ui_screen != MAIN_MEM)))
    {
        _ui_scanStop();
        redraw_needed = true;
        return;
    }

    long long now = getTick();
    if(now < scan.next)
        return;

    if(rtx_rxSquelchOpen())
    {
        // Signal: stay, and go on only after it has been gone a while
        if(scan.holding == false)
            redraw_needed = true;

        scan.holding = true;
        scan.next    = now + SCAN_RESUME_MS;
        return;
    }

    if(scan.holding)
        redraw_needed = true;

    scan.holding = false;
    _ui_scanNext(sync_rtx);

    if(state.channel.mode == OPMODE_M17)
        scan.next = now + SCAN_DWELL_M17_MS;
    else
        scan.next = now + SCAN_DWELL_FM_MS;
}

// Number of entries of the codeplug's channel table
static __attribute__((noinline)) int16_t _ui_codeplugChannels()
{
    channel_t channel;
    int16_t   count = 0;

    while((count < CHANNEL_TABLE_MAX)
          && (cps_readChannel(&channel, count) != -1))
        count++;

    return count;
}

/*
 * Move to the next or previous channel, skipping channels which cannot be
 * used (other modes, invalid frequencies) up to the end of the list. In all
 * channels, the ones saved on the radio follow those of the codeplug.
 */
static void _ui_fsm_stepChannel(const int8_t dir, bool *sync_rtx)
{
    int16_t index = state.channel_index;

    for (uint16_t i = 0; i < CHANNEL_SKIP_MAX; i++) {
        index += dir;

        // Down from the first slot: on from the end of the codeplug
        if ((state.bank_enabled == false) && (index == (DEVMEM_INDEX - 1)))
            index = _ui_codeplugChannels() - 1;

        int result = _ui_fsm_loadChannel(index, sync_rtx);
        if (result == 0)
            return;

        if (result == -1) {
            if (state.bank_enabled || (dir < 0) || (index >= DEVMEM_INDEX))
                return;

            // Up from the end of the codeplug: on with the first slot
            index = DEVMEM_INDEX - 1;
        }
    }
}

#ifdef CONFIG_DEVMEM
/*
 * Switch to the device memory bank, on its first stored channel. Nothing
 * changes if no channel is stored there yet.
 */
static void _ui_fsm_openDevmem(bool *sync_rtx)
{
    const bool     prevEnabled = state.bank_enabled;
    const uint16_t prevBank    = state.bank;
    const channel_t prevCh     = state.channel;

    state.bank_enabled = true;
    state.bank         = DEVMEM_BANK;

    for(int16_t slot = 0; slot < DEVMEM_SLOTS; slot++)
    {
        if(_ui_fsm_loadChannel(slot, sync_rtx) == 0)
        {
            if(ui_state.last_main_state == MAIN_VFO)
                state.vfo_channel = prevCh;

            // The menu opens on its first entry again, not on the
            // position of Device Memory in the bank list
            ui_state.menu_selected = 0;
            state.ui_screen        = MAIN_MEM;
            return;
        }
    }

    // Empty device memory: stay where we were
    state.bank_enabled  = prevEnabled;
    state.bank          = prevBank;
}

#endif

static void _ui_fsm_confirmVFOInput(bool *sync_rtx)
{
    vp_flush();
    // Switch to TX input
    if(ui_state.input_set == SET_RX)
    {
        ui_state.input_set = SET_TX;
        // Reset input position
        ui_state.input_position = 0;
        // Propose a TX frequency keeping the current repeater shift
        ui_state.new_tx_frequency = _ui_vfoShiftedTx(ui_state.new_rx_frequency);
        // announce the rx frequency just confirmed with Enter.
        vp_queueFrequency(ui_state.new_rx_frequency);
        // defer playing till the end.
        // indicate that the user has moved to the tx freq field.
        vp_announceInputReceiveOrTransmit(true, vpqDefault);
    }
    else if(ui_state.input_set == SET_TX)
    {
        // Save new frequency setting
        // If TX frequency was not set, keep the current repeater shift
        if(ui_state.new_tx_frequency == 0)
        {
            ui_state.new_tx_frequency = _ui_vfoShiftedTx(ui_state.new_rx_frequency);
        }
        // Apply new frequencies if they are valid
        if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
           _ui_freq_check_limits(ui_state.new_tx_frequency))
        {
            state.channel.rx_frequency = ui_state.new_rx_frequency;
            state.channel.tx_frequency = ui_state.new_tx_frequency;
            state.reverse = false;
            *sync_rtx = true;
            // force init to clear any prompts in progress.
            // defer play because play is called at the end of the function
            //due to above freq queuing.
            vp_announceFrequencies(state.channel.rx_frequency,
                                   state.channel.tx_frequency, vpqInit);
        }
        else
        {
            vp_announceError(vpqInit);
        }

        state.ui_screen = MAIN_VFO;
    }

    vp_play();
}

static void _ui_fsm_insertVFONumber(kbd_msg_t msg, bool *sync_rtx)
{
    // Advance input position
    ui_state.input_position += 1;
    // clear any prompts in progress.
    vp_flush();
    // Save pressed number to calculate frequency and show in GUI
    ui_state.input_number = input_getPressedNumber(msg);
    // queue the digit just pressed.
    vp_queueInteger(ui_state.input_number);
    // queue  point if user has entered three digits.
    if (ui_state.input_position == 3)
        vp_queuePrompt(PROMPT_POINT);

    if(ui_state.input_set == SET_RX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_rx_frequency = 0;
        // Calculate portion of the new RX frequency
        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {// queue the rx freq just completed.
            vp_queueFrequency(ui_state.new_rx_frequency);
            /// now queue tx as user has changed fields.
            vp_queuePrompt(PROMPT_TRANSMIT);
            // Switch to TX input
            ui_state.input_set = SET_TX;
            // Reset input position
            ui_state.input_position = 0;
            // Propose a TX frequency keeping the current repeater shift
            ui_state.new_tx_frequency = _ui_vfoShiftedTx(ui_state.new_rx_frequency);
        }
    }
    else if(ui_state.input_set == SET_TX)
    {
        if(ui_state.input_position == 1)
            ui_state.new_tx_frequency = 0;
        // Calculate portion of the new TX frequency
        ui_state.new_tx_frequency = _ui_freq_add_digit(ui_state.new_tx_frequency,
                                                       ui_state.input_position,
                                                       ui_state.input_number);
        if(ui_state.input_position >= FREQ_DIGITS)
        {
            // Save both inserted frequencies
            if(_ui_freq_check_limits(ui_state.new_rx_frequency) &&
               _ui_freq_check_limits(ui_state.new_tx_frequency))
            {
                state.channel.rx_frequency = ui_state.new_rx_frequency;
                state.channel.tx_frequency = ui_state.new_tx_frequency;
                *sync_rtx = true;
                // play is called at end.
                vp_announceFrequencies(state.channel.rx_frequency,
                                       state.channel.tx_frequency, vpqInit);
            }

            state.ui_screen = MAIN_VFO;
        }
    }

    vp_play();
}

#ifdef CONFIG_SCREEN_BRIGHTNESS
static void _ui_changeBrightness(int variation)
{
    state.settings.brightness += variation;

    // Max value for brightness is 100, min value is set to 5 to avoid complete
    //  display shutdown.
    if(state.settings.brightness > 100) state.settings.brightness = 100;
    if(state.settings.brightness < 5)   state.settings.brightness = 5;

    display_setBacklightLevel(state.settings.brightness);
}

static void _ui_changeStandbyBrightness(int variation)
{
    int level = state.settings.standbyBright + variation;

    // 0 turns the backlight off in standby, as without this setting
    if(level < 0)   level = 0;
    if(level > 100) level = 100;

    state.settings.standbyBright = level;
}
#endif

#ifdef CONFIG_SCREEN_CONTRAST
static void _ui_changeContrast(int variation)
{
    if(variation >= 0)
        state.settings.contrast =
        (255 - state.settings.contrast < variation) ? 255 : state.settings.contrast + variation;
    else
        state.settings.contrast =
        (state.settings.contrast < -variation) ? 0 : state.settings.contrast + variation;

    display_setContrast(state.settings.contrast);
}
#endif

static void _ui_changeTimer(int variation)
{
    if ((state.settings.display_timer == TIMER_OFF && variation < 0) ||
        (state.settings.display_timer == TIMER_1H && variation > 0))
    {
        return;
    }

    state.settings.display_timer += variation;
}

static void _ui_changeMacroLatch(bool newVal)
{
    state.settings.macroMenuLatch = newVal ? 1 : 0;
    vp_announceSettingsOnOffToggle(&currentLanguage->macroLatching,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.macroMenuLatch);
}

#ifdef CONFIG_M17
static inline void _ui_changeM17Can(int variation)
{
    uint8_t can = state.channel.m17_can;
    state.channel.m17_can = (can + variation) % 16;
}

#endif

static void _ui_changeVoiceLevel(int variation)
{
    if ((state.settings.vpLevel == vpNone && variation < 0) ||
        (state.settings.vpLevel == vpHigh && variation > 0))
        {
            return;
        }

    state.settings.vpLevel += variation;

    // Force these flags to ensure the changes are spoken for levels 1 through 3.
    enum vpQueueFlags flags = vpqInit
                         | vpqAddSeparatingSilence
                         | vpqPlayImmediately;

    if (!vp_isPlaying())
    {
        flags |= vpqIncludeDescriptions;
    }

    vp_announceSettingsVoiceLevel(flags);
}

static void _ui_changePhoneticSpell(bool newVal)
{
    state.settings.vpPhoneticSpell = newVal ? 1 : 0;

    vp_announceSettingsOnOffToggle(&currentLanguage->phonetic,
                                   vp_getVoiceLevelQueueFlags(),
                                   state.settings.vpPhoneticSpell);
}

bool _ui_checkStandby(long long time_since_last_event)
{
    if (standby)
    {
        return false;
    }

    switch (state.settings.display_timer)
    {
        case TIMER_OFF:
            return false;
        case TIMER_5S:
        case TIMER_10S:
        case TIMER_15S:
        case TIMER_20S:
        case TIMER_25S:
        case TIMER_30S:
            return time_since_last_event >= (5000 * state.settings.display_timer);
        case TIMER_1M:
        case TIMER_2M:
        case TIMER_3M:
        case TIMER_4M:
        case TIMER_5M:
            return time_since_last_event >=
                (60000 * (state.settings.display_timer - (TIMER_1M - 1)));
        case TIMER_15M:
        case TIMER_30M:
        case TIMER_45M:
            return time_since_last_event >=
                (60000 * 15 * (state.settings.display_timer - (TIMER_15M - 1)));
        case TIMER_1H:
            return time_since_last_event >= 60 * 60 * 1000;
    }

    // unreachable code
    return false;
}

static void _ui_enterStandby()
{
    if(standby)
        return;

    standby = true;

#ifdef CONFIG_SCREEN_BRIGHTNESS
    // With a standby backlight level the screen stays readable, keep it updated
    uint8_t level = state.settings.standbyBright;
    if(level == 0)
        redraw_needed = false;

    display_setBacklightLevel(level);
#else
    redraw_needed = false;
    display_setBacklightLevel(0);
#endif
}

static bool _ui_exitStandby(long long now)
{
    last_event_tick = now;

    if(!standby)
        return false;

    standby = false;
    redraw_needed = true;
    display_setBacklightLevel(state.settings.brightness);

    return true;
}

// TODO: find a better home for this function
int _ui_handleToneSelectScroll(bool direction_up)
{
    bool tone_tx_enable = state.channel.fm.txToneEn;
    bool tone_rx_enable = state.channel.fm.rxToneEn;
    uint8_t tone_flags = tone_tx_enable << 1 | tone_rx_enable;

    if(direction_up)
        tone_flags++;
    else
        tone_flags--;

    tone_flags %= 4;
    tone_tx_enable = tone_flags >> 1;
    tone_rx_enable = tone_flags & 1;
#ifdef CONFIG_NO_CTCSS_RX
    // No tone decoder: with an RX tone the squelch would never open
    tone_tx_enable = !state.channel.fm.txToneEn;
    tone_rx_enable = false;
#endif
    state.channel.fm.txToneEn = tone_tx_enable;
    state.channel.fm.rxToneEn = tone_rx_enable;

    return 1;
}

#ifdef CONFIG_M17
/*
 * M17 destinations. The menu "Destinations" has two tabs:
 *  - Reflectors: M17 contacts of the codeplug whose address starts with
 *    "M17-" (e.g. "M17-DEU B"), the reflector modules a hotspot links to;
 *  - Stations: the other M17 contacts of the codeplug (callsigns), followed
 *    by the stations saved on the radio from the Last Heard list.
 * The function key + channel knob shortcut steps through broadcast, the
 * reflectors and the reflector gateway commands, which is what is needed on
 * a hotspot. A station is picked from the menu: radio to radio only that
 * station opens its audio; through a hotspot the call stays addressed to the
 * station on the reflector module (M17-Project M17Gateway), but the hotspots
 * send it on as "ALL", so everyone on the module hears it.
 * The list of M17 contacts is read once, the codeplug only changes with a
 * flash restore, which is followed by a reboot.
 */
#define M17_DEST_FAV_MAX 64

enum
{
    DEST_TAB_REFLECTORS = 0,
    DEST_TAB_STATIONS   = 1
};

static const char *m17DestCommands[] = { "UNLINK", "INFO", "ECHO" };
static uint16_t m17ReflPos[M17_DEST_FAV_MAX];  // Codeplug positions
static uint16_t m17StatPos[M17_DEST_FAV_MAX];
static int16_t  m17ReflCount = -1;
static int16_t  m17StatCount = 0;
static uint8_t  destTab      = DEST_TAB_REFLECTORS;
static bool     destHashHeld = false;   // '#' pressed, tab not changed yet
static bool     lastHeardEnterHeld = false;
extern bool     lastHeardDetail;    // Last Heard: details of a station

// Short notice shown on the Destinations and Last Heard screens
static char      destNotice[32] = "";
static long long destNoticeTick = 0;
#define DEST_NOTICE_MS 2000

static bool _ui_m17IsReflector(const char *addr)
{
    return strncmp(addr, "M17-", 4) == 0;
}

static void _ui_m17LoadDestFavourites()
{
    contact_t contact;

    m17ReflCount = 0;
    m17StatCount = 0;
    // Contact positions are 0-based, the list ends at the first empty slot
    for(uint16_t pos = 0; pos < UINT16_MAX; pos++)
    {
        if(cps_readContact(&contact, pos) != 0)
            break;

        if(contact.mode != OPMODE_M17)
            continue;

        if(_ui_m17IsReflector(contact.name))
        {
            if(m17ReflCount < M17_DEST_FAV_MAX)
                m17ReflPos[m17ReflCount++] = pos;
        }
        else if(m17StatCount < M17_DEST_FAV_MAX)
        {
            m17StatPos[m17StatCount++] = pos;
        }

        if((m17ReflCount + m17StatCount) >= M17_DEST_FAV_MAX)
            break;
    }
}

static int _ui_m17CodeplugName(uint16_t pos, char *buf, size_t len)
{
    contact_t contact;

    if(cps_readContact(&contact, pos) != 0)
        return -1;

    sniprintf(buf, len, "%.9s", contact.name);
    return 0;
}

static bool _ui_m17InCodeplugStations(const char *call)
{
    char name[10];

    for(int16_t i = 0; i < m17StatCount; i++)
    {
        if((_ui_m17CodeplugName(m17StatPos[i], name, sizeof(name)) == 0)
           && (strcmp(name, call) == 0))
            return true;
    }

    return false;
}

/*
 * Stations saved on the radio which are not in the codeplug already: index
 * in the saved list of the n-th one shown, -1 if there is none.
 */
static int _ui_m17DeviceStation(uint16_t n)
{
    char call[M17STATIONS_LEN];

    for(uint8_t i = 0; i < m17stations_count(); i++)
    {
        if(m17stations_get(i, call) != 0)
            break;

        if(_ui_m17InCodeplugStations(call))
            continue;

        if(n == 0)
            return i;

        n--;
    }

    return -1;
}

static uint16_t _ui_m17DeviceStationCount()
{
    uint16_t count = 0;
    while(_ui_m17DeviceStation(count) >= 0)
        count++;

    return count;
}

/*
 * Entries of the current tab of the Destinations menu: number of entries and
 * the address of one of them.
 */
/*
 * Opened from the compose screen of a message, the Destinations menu picks
 * the recipient: the Reflectors tab then starts with broadcast, the echo
 * service and an entry to type a callsign.
 */
#ifdef CONFIG_MESSAGES
static const char *destPickExtra[] = { "ALL", "ECHO", "Enter callsign" };
#define DEST_PICK_EXTRA \
    ((ui_state.compose_picking && (destTab == DEST_TAB_REFLECTORS)) ? 3 : 0)
#else
#define DEST_PICK_EXTRA 0
#endif

void _ui_m17OpenDestPicker()
{
    destTab = DEST_TAB_REFLECTORS;
    destHashHeld = false;
    ui_state.menu_selected = 0;
    state.ui_screen = MENU_CONTACTS;
}

uint16_t _ui_m17ContactCount()
{
    if(m17ReflCount < 0)
        _ui_m17LoadDestFavourites();

    if(destTab == DEST_TAB_REFLECTORS)
        return m17ReflCount + DEST_PICK_EXTRA;

    return m17StatCount + _ui_m17DeviceStationCount();
}

int _ui_m17ContactName(uint16_t index, char *buf, size_t len)
{
    if(m17ReflCount < 0)
        _ui_m17LoadDestFavourites();

    if(destTab == DEST_TAB_REFLECTORS)
    {
#ifdef CONFIG_MESSAGES
        if(index < DEST_PICK_EXTRA)
        {
            sniprintf(buf, len, "%s", destPickExtra[index]);
            return 0;
        }
        index -= DEST_PICK_EXTRA;
#endif
        if(index >= m17ReflCount)
            return -1;

        return _ui_m17CodeplugName(m17ReflPos[index], buf, len);
    }

    if(index < m17StatCount)
        return _ui_m17CodeplugName(m17StatPos[index], buf, len);

    char call[M17STATIONS_LEN];
    int  saved = _ui_m17DeviceStation(index - m17StatCount);
    if((saved < 0) || (m17stations_get(saved, call) != 0))
        return -1;

    sniprintf(buf, len, "%s", call);
    return 0;
}

uint8_t _ui_m17DestTab()
{
    return destTab;
}

const char *_ui_m17DestNotice()
{
    if((destNotice[0] == '\0')
       || ((getTick() - destNoticeTick) > DEST_NOTICE_MS))
        return NULL;

    return destNotice;
}

static void _ui_m17SetNotice(const char *call, const char *text)
{
    sniprintf(destNotice, sizeof(destNotice), "%s\n%s", call, text);
    destNoticeTick = getTick();
}

static void _ui_m17GetDest(int16_t index, char *dest)
{
    dest[0] = '\0';

    if(index <= 0)
        return;

    if(index <= m17ReflCount)
    {
        _ui_m17CodeplugName(m17ReflPos[index - 1], dest, 10);
        dest[9] = '\0';
        return;
    }

    index -= (m17ReflCount + 1);
    if(index < (int16_t) (sizeof(m17DestCommands) / sizeof(m17DestCommands[0])))
        strcpy(dest, m17DestCommands[index]);
}

static void _ui_m17StepDest(int8_t step)
{
    if(m17ReflCount < 0)
        _ui_m17LoadDestFavourites();

    const int16_t numCmds = sizeof(m17DestCommands) / sizeof(m17DestCommands[0]);
    const int16_t total   = 1 + m17ReflCount + numCmds;

    // Locate the current destination in the list, broadcast if not found
    int16_t current = 0;
    const char *curDest = state.channel.m17_dest;
    if(strcmp(curDest, "ALL") != 0)
    {
        char dest[10];
        for(int16_t i = 1; i < total; i++)
        {
            _ui_m17GetDest(i, dest);
            if(strcmp(dest, curDest) == 0)
            {
                current = i;
                break;
            }
        }
    }

    int16_t next = (current + step + total) % total;
    char dest[10];
    _ui_m17GetDest(next, dest);
    strncpy(state.channel.m17_dest, dest, sizeof(state.channel.m17_dest));
}

static void _ui_m17SetDestFromMenu(const char *dest, bool *sync_rtx)
{
    strncpy(state.channel.m17_dest, dest, sizeof(state.channel.m17_dest));
    *sync_rtx       = true;
    state.ui_screen = ui_state.last_main_state;
    ui_state.menu_selected = 0;
    _ui_m17ShowDest();
}

/*
 * Destinations menu: knob or arrows select, the green key sets the
 * destination, '#' switches between the Reflectors and the Stations tab.
 * Holding '#' on a station saved on the radio removes it, like holding '#'
 * clears a device memory slot. The tab changes when '#' is released, so that
 * holding it does not change the tab first.
 */
static void _ui_fsmDestinations(kbd_msg_t msg, bool *sync_rtx)
{
    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
    {
        destHashHeld = false;
        if(ui_state.menu_selected > 0)
            ui_state.menu_selected -= 1;
    }
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
    {
        destHashHeld = false;
        if((ui_state.menu_selected + 1) < _ui_m17ContactCount())
            ui_state.menu_selected += 1;
    }
    else if((msg.keys & KEY_LEFT) || (msg.keys & KEY_RIGHT))
    {
        destTab = (destTab == DEST_TAB_REFLECTORS) ? DEST_TAB_STATIONS
                                                   : DEST_TAB_REFLECTORS;
        ui_state.menu_selected = 0;
    }
    else if(msg.keys & KEY_HASH)
    {
        if(msg.long_press == false)
        {
            destHashHeld = true;
            return;
        }

        destHashHeld = false;
        if(destTab != DEST_TAB_STATIONS)
            return;

        char call[10];
        if(_ui_m17ContactName(ui_state.menu_selected, call, sizeof(call)) != 0)
            return;

        int saved = m17stations_find(call);
        if((ui_state.menu_selected < m17StatCount) || (saved < 0))
        {
            // Codeplug entries are edited with the programming software
            _ui_m17SetNotice(call, "is in the codeplug");
            return;
        }

        if(m17stations_remove(saved) == 0)
        {
            _ui_m17SetNotice(call, "removed");
            vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);
            if((ui_state.menu_selected > 0)
               && (ui_state.menu_selected >= _ui_m17ContactCount()))
                ui_state.menu_selected -= 1;
        }
    }
    else if(msg.keys & KEY_ENTER)
    {
        destHashHeld = false;
#ifdef CONFIG_MESSAGES
        if(ui_state.compose_picking)
        {
            if((DEST_PICK_EXTRA > 0) && (ui_state.menu_selected == 2))
            {
                _ui_composeTypeRecipient(&ui_state);
                return;
            }

            char rcpt[16];
            if(_ui_m17ContactName(ui_state.menu_selected, rcpt,
                                  sizeof(rcpt)) == 0)
                _ui_composeSetRecipient(&ui_state, rcpt);
            return;
        }
#endif
        char dest[10];
        if(_ui_m17ContactName(ui_state.menu_selected, dest, sizeof(dest)) == 0)
            _ui_m17SetDestFromMenu(dest, sync_rtx);
    }
    else if(msg.keys & KEY_ESC)
    {
        destHashHeld = false;
#ifdef CONFIG_MESSAGES
        if(ui_state.compose_picking)
        {
            _ui_composeCancelPick(&ui_state);
            return;
        }
#endif
        _ui_menuBack(MENU_TOP);
    }
    else if((msg.keys == 0) && destHashHeld)
    {
        // '#' released before the long press
        destHashHeld = false;
        destTab = (destTab == DEST_TAB_REFLECTORS) ? DEST_TAB_STATIONS
                                                   : DEST_TAB_REFLECTORS;
        ui_state.menu_selected = 0;
    }
}

/*
 * Last Heard menu: the green key shows the details of the last transmission of
 * the station, with date and time. Pressed again there, it sets the station as
 * destination (in M17 only, FM has no destination). Holding it saves the
 * station to the Stations tab of the Destinations menu; the short press acts
 * when the key is released, so that holding it only saves. '#' shows or hides
 * the details as well.
 */
static void _ui_fsmLastHeard(kbd_msg_t msg, bool *sync_rtx)
{
    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
    {
        lastHeardEnterHeld = false;
        if(ui_state.menu_selected > 0)
            ui_state.menu_selected -= 1;
    }
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
    {
        lastHeardEnterHeld = false;
        if((ui_state.menu_selected + 1) < _ui_lastHeardCount())
            ui_state.menu_selected += 1;
    }
    else if(msg.keys & KEY_ENTER)
    {
        if(msg.long_press == false)
        {
            lastHeardEnterHeld = true;
            return;
        }

        lastHeardEnterHeld = false;
        const char *call = _ui_lastHeardCallsign(ui_state.menu_selected);
        if(call == NULL)
            return;

        if(m17ReflCount < 0)
            _ui_m17LoadDestFavourites();

        int ret = 1;
        if(_ui_m17InCodeplugStations(call) == false)
            ret = m17stations_add(call);

        if(ret == 0)
        {
            _ui_m17SetNotice(call, "saved to Stations");
            vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);
        }
        else if(ret == 1)
            _ui_m17SetNotice(call, "already in Stations");
        else if(ret == -ENOSPC)
            _ui_m17SetNotice("Stations full", "remove one first");
        else
            _ui_m17SetNotice(call, "not saved");
    }
    else if(msg.keys & KEY_HASH)
    {
        lastHeardEnterHeld = false;
        if(_ui_lastHeardCount() > 0)
            lastHeardDetail = !lastHeardDetail;
    }
    else if(msg.keys & KEY_ESC)
    {
        lastHeardEnterHeld = false;
        if(lastHeardDetail)
            lastHeardDetail = false;
        else
            _ui_menuBack(MENU_TOP);
    }
    else if((msg.keys == 0) && lastHeardEnterHeld)
    {
        // Green key released before the long press
        lastHeardEnterHeld = false;
        if(lastHeardDetail == false)
        {
            lastHeardDetail = (_ui_lastHeardCount() > 0);
            return;
        }

        if(state.channel.mode != OPMODE_M17)
            return;

        const char *call = _ui_lastHeardCallsign(ui_state.menu_selected);
        if(call != NULL)
            _ui_m17SetDestFromMenu(call, sync_rtx);
    }
}

/*
 * Gateway command shortcuts of the M17 macro menu (keys 1-3). A command only
 * applies to the next transmission: once PTT is released, the destination
 * goes back to the one in use before, unless it was changed meanwhile.
 */
static char m17RevertDest[10]  = "";  // Destination before the command
static char m17CommandDest[10] = "";  // Command currently set
static bool m17CommandPending  = false;
static bool m17CommandSent     = false;

static void _ui_m17SetCommandDest(const char *cmd)
{
    if(!m17CommandPending)
        strncpy(m17RevertDest, state.channel.m17_dest, sizeof(m17RevertDest));

    strncpy(m17CommandDest, cmd, sizeof(m17CommandDest));
    strncpy(state.channel.m17_dest, cmd, sizeof(state.channel.m17_dest));
    m17CommandPending = true;
    m17CommandSent    = false;
    _ui_m17ShowDest();
}

/*
 * Key 4 of the M17 macro menu: drop a pending command, otherwise go back to
 * the destination of the current memory channel (broadcast in VFO mode).
 */
static void _ui_m17RestoreDest()
{
    if(m17CommandPending)
        strncpy(state.channel.m17_dest, m17RevertDest, sizeof(state.channel.m17_dest));
    else if(state.ui_screen == MAIN_MEM)
        strncpy(state.channel.m17_dest, m17ChannelDest, sizeof(state.channel.m17_dest));
    else
        state.channel.m17_dest[0] = '\0';

    m17CommandPending = false;
    m17CommandSent    = false;
    _ui_m17ShowDest();
}

static void _ui_m17CheckCommandDone(bool txOngoing, bool *sync_rtx)
{
    if(!m17CommandPending)
        return;

    if(txOngoing)
    {
        if(state.channel.mode == OPMODE_M17)
            m17CommandSent = true;

        return;
    }

    if(!m17CommandSent)
        return;

    // Revert only if nobody changed the destination in the meantime
    if(strncmp(state.channel.m17_dest, m17CommandDest,
               sizeof(m17CommandDest)) == 0)
    {
        strncpy(state.channel.m17_dest, m17RevertDest,
                sizeof(state.channel.m17_dest));
        *sync_rtx = true;
    }

    m17CommandPending = false;
    m17CommandSent    = false;
}

/*
 * A reflector as destination applies to one transmission, which links the
 * gateway to it, then broadcast is set. If kept, the reflector would mute the
 * transmission on radios which only play broadcast ones, and would link the
 * repeater back after somebody else has changed the reflector.
 */
static void _ui_m17CheckReflectorDone(bool txOngoing, bool *sync_rtx)
{
    static char sentDest[10] = "";  // Reflector of the current transmission
    char *dest = state.channel.m17_dest;

    if(txOngoing)
    {
        if((sentDest[0] == '\0') && (state.channel.mode == OPMODE_M17)
           && (state.settings.m17KeepReflDest == 0)
           && (state.channel.rx_only == false) && (state.txTimeout == false)
           && (state.pttDisable == false) && _ui_m17IsReflector(dest))
        {
            strncpy(sentDest, dest, sizeof(sentDest) - 1);
        }

        return;
    }

    if(sentDest[0] == '\0')
        return;

    // Only if nobody changed the destination in the meantime
    if(strncmp(dest, sentDest, sizeof(sentDest)) == 0)
    {
        strncpy(dest, "ALL", sizeof(state.channel.m17_dest));
        *sync_rtx = true;
        _ui_m17ShowDest();
    }

    sentDest[0] = '\0';
}
#endif // CONFIG_M17

/*
 * Macro menu (function key held or latched). Numbers and arrow keys act only
 * when they are newly pressed (newKeys): the keyboard reports the held keys
 * again with every change of another key and with each long press, e.g. the
 * function key passing its long-press time while key 5 is still held. Acting
 * on those would repeat the function, toggling the mode back.
 *
 * Returns true if a key changed something.
 */
static bool _ui_fsm_menuMacro(kbd_msg_t msg, keyboard_t newKeys, bool *sync_rtx)
{
    // If there is no keyboard left and right select the menu entry to edit
#if defined(CONFIG_UI_NO_KEYBOARD)
    if (msg.keys & KNOB_LEFT)
    {
        ui_state.macro_menu_selected--;
        ui_state.macro_menu_selected += 9;
        ui_state.macro_menu_selected %= 9;
    }
    if (msg.keys & KNOB_RIGHT)
    {
        ui_state.macro_menu_selected++;
        ui_state.macro_menu_selected %= 9;
    }
    if (newKeys & KEY_ENTER)
        ui_state.input_number = ui_state.macro_menu_selected + 1;
    else
        ui_state.input_number = 0;
#else // CONFIG_UI_NO_KEYBOARD
    kbd_msg_t newMsg = { .value = 0 };
    newMsg.keys = newKeys;
    ui_state.input_number = input_getPressedNumber(newMsg);
#endif // CONFIG_UI_NO_KEYBOARD
    bool acted = (ui_state.input_number != 0);
    // CTCSS Encode/Decode Selection
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();

    switch(ui_state.input_number)
    {
        case 1:
            #ifdef CONFIG_M17
            if(state.channel.mode == OPMODE_M17)
            {
                _ui_m17SetCommandDest("UNLINK");
                *sync_rtx = true;
                vp_announceM17Info(NULL, false, queueFlags);
            }
            #endif
            if(state.channel.mode == OPMODE_FM)
            {
                _ui_handleToneSelectScroll(true);
                *sync_rtx                 = true;
                vp_announceCTCSS(
                    state.channel.fm.rxToneEn, state.channel.fm.rxTone,
                    state.channel.fm.txToneEn, state.channel.fm.txTone,
                    queueFlags | vpqIncludeDescriptions);
            }
            break;
        case 2:
            #ifdef CONFIG_M17
            if(state.channel.mode == OPMODE_M17)
            {
                _ui_m17SetCommandDest("INFO");
                *sync_rtx = true;
                vp_announceM17Info(NULL, false, queueFlags);
            }
            #endif
            if (state.channel.mode == OPMODE_FM)
            {
                if (state.channel.fm.txTone == 0)
                {
                    state.channel.fm.txTone = CTCSS_FREQ_NUM-1;
                }
                else
                {
                    state.channel.fm.txTone--;
                }

                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags);
            }
            break;

        case 3:
            #ifdef CONFIG_M17
            if(state.channel.mode == OPMODE_M17)
            {
                _ui_m17SetCommandDest("ECHO");
                *sync_rtx = true;
                vp_announceM17Info(NULL, false, queueFlags);
            }
            #endif
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.fm.txTone++;
                state.channel.fm.txTone %= CTCSS_FREQ_NUM;
                state.channel.fm.rxTone = state.channel.fm.txTone;
                *sync_rtx = true;
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags |vpqIncludeDescriptions);
            }
            break;
        case 4:
            #ifdef CONFIG_M17
            if(state.channel.mode == OPMODE_M17)
            {
                _ui_m17RestoreDest();
                *sync_rtx = true;
                vp_announceM17Info(NULL, false, queueFlags);
            }
            #endif
            if(state.channel.mode == OPMODE_FM)
            {
                state.channel.bandwidth++;
                state.channel.bandwidth %= 2;
                *sync_rtx = true;
                vp_announceBandwidth(state.channel.bandwidth, queueFlags);
            }
            break;
        case 5:
            // Cycle through radio modes
            #ifdef CONFIG_M17
            if(state.channel.mode == OPMODE_FM)
                state.channel.mode = OPMODE_M17;
            else if(state.channel.mode == OPMODE_M17)
                state.channel.mode = OPMODE_FM;
            else //catch any invalid states so they don't get locked out
            #endif
                state.channel.mode = OPMODE_FM;
            *sync_rtx = true;
            vp_announceRadioMode(state.channel.mode, queueFlags);
            break;
        case 6:
            // Step to the next higher power level, wrap around after the
            // highest one.
            _ui_changePower(1, true);
            *sync_rtx = true;
            vp_announcePower(state.channel.power, queueFlags);
            break;
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case 7:
            _ui_changeBrightness(-5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
        case 8:
            _ui_changeBrightness(+5);
            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                   state.settings.brightness);
            break;
#endif
        case 9:
            if (!ui_state.input_locked)
                ui_state.input_locked = true;
            else
                ui_state.input_locked = false;
            break;
    }

    // Knob steps are one-shot events, the other keys count when pressed
#if defined(PLATFORM_TTWRPLUS)
    if(newKeys & KEY_VOLDOWN)
#else
    if((newKeys & (KEY_LEFT | KEY_DOWN)) || (msg.keys & KNOB_LEFT))
#endif // PLATFORM_TTWRPLUS
    {
        acted = true;
#ifdef CONFIG_KNOB_ABSOLUTE // If the radio has an absolute position knob
        state.channel.sqlLevel = sqlFromIndex(platform_getChSelector() - 1);
#endif // CONFIG_KNOB_ABSOLUTE
        if(state.channel.sqlLevel > 0)
        {
            state.channel.sqlLevel = sqlStep(state.channel.sqlLevel, -1);
            *sync_rtx = true;
            vp_announceSquelch(state.channel.sqlLevel, queueFlags);
        }
    }

#if defined(PLATFORM_TTWRPLUS)
    else if(newKeys & KEY_VOLUP)
#else
    else if((newKeys & (KEY_RIGHT | KEY_UP)) || (msg.keys & KNOB_RIGHT))
#endif // PLATFORM_TTWRPLUS
    {
        acted = true;
#ifdef CONFIG_KNOB_ABSOLUTE
        state.channel.sqlLevel = sqlFromIndex(platform_getChSelector() - 1);
#endif
        uint8_t sql = sqlStep(state.channel.sqlLevel, +1);
        if(sql != state.channel.sqlLevel)
        {
            state.channel.sqlLevel = sql;
            *sync_rtx = true;
            vp_announceSquelch(state.channel.sqlLevel, queueFlags);
        }
    }

    return acted;
}

/*
 * First entry of the current menu that is shown: entries of only one
 * operating mode are hidden in the other (_ui_menuItemHidden in ui_menu.c).
 * ui_state.menu_selected always holds the item, not its position on screen.
 */
static uint8_t _ui_menuFirstShown(uint8_t menu_entries)
{
    for(uint8_t item = 0; item < menu_entries; item++)
    {
        if(_ui_menuItemHidden(state.ui_screen, item) == false)
            return item;
    }

    return 0;
}

static void _ui_menuUp(uint8_t menu_entries)
{
    uint8_t item = ui_state.menu_selected;
    for(uint8_t i = 0; i < menu_entries; i++)
    {
        item = (item > 0) ? (item - 1) : (menu_entries - 1);
        if(_ui_menuItemHidden(state.ui_screen, item) == false)
            break;
    }

    ui_state.menu_selected = item;
    vp_playMenuBeepIfNeeded(item == _ui_menuFirstShown(menu_entries));
}

static void _ui_menuDown(uint8_t menu_entries)
{
    uint8_t item = ui_state.menu_selected;
    for(uint8_t i = 0; i < menu_entries; i++)
    {
        item = (item < (menu_entries - 1)) ? (item + 1) : 0;
        if(_ui_menuItemHidden(state.ui_screen, item) == false)
            break;
    }

    ui_state.menu_selected = item;
    vp_playMenuBeepIfNeeded(item == _ui_menuFirstShown(menu_entries));
}

/*
 * Number of entries of the menus that hide entries in one operating mode or
 * on some radios, 0 for the other screens.
 */
static uint8_t _ui_menuHidingNum(uint8_t screen)
{
    switch(screen)
    {
        case MENU_TOP:              return menu_num;
        case MENU_SETTINGS:         return settings_num;
        case MENU_CHANNEL_SETUP:    return channel_setup_num;
        case MENU_INFO:             return info_num;
        case SETTINGS_DISPLAY:      return display_num;
        case SETTINGS_ACCESSIBILITY: return settings_accessibility_num;
        case SETTINGS_RADIO:        return settings_radio_num;
#ifdef CONFIG_AUDIO_MENU
        case SETTINGS_AUDIO_MIC:    return settings_audio_mic_num;
        case SETTINGS_AUDIO_SPK:    return settings_audio_spk_num;
#endif
        case MENU_TEST_PAGE:        return test_page_num;
        default:                    return 0;
    }
}

#ifdef CONFIG_M17_CHIP_MIC
// "17" and then "MIC" on the letters of the keypad
#define ABOUT_CODE_M17_MIC 17642
#define ABOUT_CODE_MODULO  100000

/*
 * Hidden setting of Info > About: typing the code switches the M17 microphone
 * between the baseband chip's codec and the ADC (hardware modification), the
 * USB setting "m17_chip_mic". The screen then shows the source in use.
 */
static void _ui_aboutCode(const uint8_t digit, bool *sync_rtx)
{
    ui_state.about_code = (ui_state.about_code * 10 + digit)
                          % ABOUT_CODE_MODULO;
    if(ui_state.about_code != ABOUT_CODE_M17_MIC)
        return;

    ui_state.about_code       = 0;
    ui_state.about_mic_shown  = true;
    state.settings.m17AdcMic ^= 1;
    *sync_rtx = true;
}
#endif

/*
 * The mode can change while a menu is open (Mode entry, channel knob, USB):
 * the cursor then moves on from an entry that has just been hidden, also when
 * a menu opens on its first entry and that one is hidden.
 */
static void _ui_menuFixSelection()
{
    uint8_t num = _ui_menuHidingNum(state.ui_screen);
    if((num == 0) || ui_state.edit_mode)
        return;

    if(ui_state.menu_selected >= num)
        ui_state.menu_selected = 0;

    uint8_t item = ui_state.menu_selected;
    for(uint8_t i = 0; i < num; i++)
    {
        if(_ui_menuItemHidden(state.ui_screen, item) == false)
            break;
        item = (item < (num - 1)) ? (item + 1) : 0;
    }

    if(item != ui_state.menu_selected)
    {
        ui_state.menu_selected = item;
        redraw_needed = true;
    }
}

/*
 * Settings lists: each entry holds a value, changed one step at a time.
 * Left/right change the value of the selected entry. On radios with a knob
 * but no left/right keys (CONFIG_UI_KNOB_VALUE) the knob does it, at once,
 * and up/down only move the cursor. Otherwise up/down and the knob change
 * the value once the entry has been selected with green (edit mode), green
 * or red end the edit.
 */

/*
 * Direction of a value change for the selected entry: +1 or -1, 0 if the
 * key does not change the value.
 */
static int8_t _ui_menuValueStep(const kbd_msg_t msg)
{
    if(msg.keys & KEY_RIGHT)
        return 1;
    if(msg.keys & KEY_LEFT)
        return -1;
#ifdef CONFIG_UI_KNOB_VALUE
    if(msg.keys & KNOB_RIGHT)
        return 1;
    if(msg.keys & KNOB_LEFT)
        return -1;
#else
    if(ui_state.edit_mode == false)
        return 0;
    if((msg.keys & KEY_UP) || (msg.keys & KNOB_RIGHT))
        return 1;
    if((msg.keys & KEY_DOWN) || (msg.keys & KNOB_LEFT))
        return -1;
#endif

    return 0;
}

/*
 * The other keys of a settings list: the cursor and, without
 * CONFIG_UI_KNOB_VALUE, the edit mode of value entries. Returns true if the
 * key was used. Green on entries without a value (text input) and red
 * outside of an edit must be handled by the caller first or after.
 */
static bool _ui_menuListKeys(const kbd_msg_t msg, uint8_t menu_entries)
{
#ifdef CONFIG_UI_KNOB_VALUE
    if(msg.keys & KEY_UP)
    {
        _ui_menuUp(menu_entries);
        return true;
    }
    if(msg.keys & KEY_DOWN)
    {
        _ui_menuDown(menu_entries);
        return true;
    }

    // The knob changes values only, also on entries that have none
    return (msg.keys & (KNOB_LEFT | KNOB_RIGHT)) != 0;
#else
    if(ui_state.edit_mode)
    {
        if((msg.keys & KEY_ENTER) || (msg.keys & KEY_ESC))
            ui_state.edit_mode = false;
        return true;
    }
    if((msg.keys & KEY_UP) || (msg.keys & KNOB_LEFT))
    {
        _ui_menuUp(menu_entries);
        return true;
    }
    if((msg.keys & KEY_DOWN) || (msg.keys & KNOB_RIGHT))
    {
        _ui_menuDown(menu_entries);
        return true;
    }
    if(msg.keys & KEY_ENTER)
    {
        ui_state.edit_mode = true;
        return true;
    }

    return false;
#endif
}

/*
 * One step of a value with n options 0 .. n-1 that wraps around at both
 * ends, for lists of choices.
 */
static uint8_t _ui_wrapStep(uint8_t val, int dir, uint8_t n)
{
    return (uint8_t) ((val + n + dir) % n);
}

#ifdef CONFIG_RTC
/*
 * Time zone step of the Time & Date screen. It is its only value, so without
 * CONFIG_UI_KNOB_VALUE up, down and the knob change it without edit mode.
 */
static int8_t _ui_timeZoneStep(const kbd_msg_t msg)
{
#ifndef CONFIG_UI_KNOB_VALUE
    if((msg.keys & KEY_UP) || (msg.keys & KNOB_RIGHT))
        return 1;
    if((msg.keys & KEY_DOWN) || (msg.keys & KNOB_LEFT))
        return -1;
#endif
    return _ui_menuValueStep(msg);
}
#endif

/*
 * Battery display in the top bar: percentage, icon, or icon with number
 * (settings showBatteryIcon, batteryPercent). A list of choices, wraps
 * around in both directions.
 */
static void _ui_changeBatteryDisplay(int8_t dir)
{
    uint8_t mode = 0;

    if(state.settings.showBatteryIcon)
        mode = state.settings.batteryPercent ? 2 : 1;

    mode = _ui_wrapStep(mode, dir, 3);
    state.settings.showBatteryIcon = (mode != 0);
    state.settings.batteryPercent  = (mode == 2);
}

#ifdef CONFIG_AUDIO_MENU
static uint8_t _ui_stepValue(uint8_t val, int dir, uint8_t min, uint8_t max)
{
    if((dir > 0) && (val < max))
        return val + 1;
    if((dir < 0) && (val > min))
        return val - 1;
    return val;
}

/*
 * Mic gain changed by one step, at most MIC_GAIN_RANGE_DB away from the default
 * and within what the radio can do. A stored gain further away goes to the
 * nearest end of the range, but never against the direction of the step: down
 * from below the range keeps the gain, it does not raise it. All values in dB,
 * the default can be out of min to max.
 */
static int _ui_stepMicGain(int gain, int dir, int def, int min, int max)
{
    int low = def - MIC_GAIN_RANGE_DB;
    int high = def + MIC_GAIN_RANGE_DB;

    if(low < min)
        low = (def < min) ? def : min;
    if(high > max)
        high = (def > max) ? def : max;

    if(((gain <= low) && (dir < 0)) || ((gain >= high) && (dir > 0)))
        return gain;

    gain += dir;
    if(gain < low)
        return low;
    if(gain > high)
        return high;
    return gain;
}

/*
 * Change a Settings > Audio entry by one step: dir > 0 is up (more gain,
 * next option), dir < 0 is down. Gains go in 1 dB steps.
 */
static void _ui_changeAudio(bool mic, uint8_t item, int dir)
{
    struct settings *st = &state.settings;

    if(mic)
    {
        switch(item)
        {
#ifdef CONFIG_DTMF
            case AM_GAIN_NFM:
                // A stored value may be above the maximum of this radio
                settings_setFmMicGain(
                    st, false,
                    _ui_stepMicGain(_ui_fmMicGain(st, false), dir,
                                    settings_fmMicGain(&default_settings,
                                                       false),
                                    -15, -(FM_MIC_ATT_NFM_MIN)));
                break;
            case AM_GAIN_FM:
                settings_setFmMicGain(
                    st, true,
                    _ui_stepMicGain(_ui_fmMicGain(st, true), dir,
                                    settings_fmMicGain(&default_settings,
                                                       true),
                                    -15, -(FM_MIC_ATT_FM_MIN)));
                break;
            case AM_PREEMPH:
                // A list of choices: wraps around
                st->fmPreEmph = FM_PREEMPH_FIRST
                              + _ui_wrapStep(settings_fmPreEmph(st)
                                                 - FM_PREEMPH_FIRST,
                                             dir, FM_PREEMPH_OFF + 1
                                                  - FM_PREEMPH_FIRST);
                break;
            case AM_COMPRESSOR:
                st->fmCompressor = !st->fmCompressor;
                break;
            case AM_COMP_POINT:
                st->fmCompPoint = _ui_stepValue(st->fmCompPoint, dir, 0, 15);
                break;
            case AM_AGC:
                st->fmMicAgc = !st->fmMicAgc;
                break;
            case AM_AGC_LEVEL:
                st->fmAgcLevel = _ui_stepValue(st->fmAgcLevel, dir, 0, 7);
                break;
#endif
#ifdef CONFIG_M17
            case AM_GAIN_M17:
            {
                // 0 = platform default: start stepping from the gain in use
                const int8_t def = codec_micGainDefaultDb();
                int8_t db = settings_m17MicDb(st);
                if(db == 0)
                    db = def;
                db = _ui_stepMicGain(db, dir, def, CODEC_MIC_GAIN_MIN_DB,
                                     CODEC_MIC_GAIN_MAX_DB);
                // Back on the default: store it as such
                settings_setM17MicDb(st, (db == def) ? 0 : db);
                break;
            }
            case AM_FILTER_M17:
                st->m17MicFilter = !st->m17MicFilter;
                break;
            case AM_BASS_M17:
                st->m17TxBass = _ui_stepValue(st->m17TxBass, dir, 0,
                                              2 * AUDIO_EQ_ZERO);
                break;
            case AM_TREBLE_M17:
                st->m17TxTreble = _ui_stepValue(st->m17TxTreble, dir, 0,
                                                2 * AUDIO_EQ_ZERO);
                break;
#endif
            default:
                break;
        }
    }
    else
    {
        switch(item)
        {
#ifdef CONFIG_M17
            case AS_LEVEL_M17:
                st->m17RxLevel = _ui_stepValue(st->m17RxLevel, dir, 0, 15);
                break;
            case AS_BASS_M17:
                st->m17RxBass = _ui_stepValue(st->m17RxBass, dir, 0,
                                              2 * AUDIO_EQ_ZERO);
                break;
            case AS_TREBLE_M17:
                st->m17RxTreble = _ui_stepValue(st->m17RxTreble, dir, 0,
                                                2 * AUDIO_EQ_ZERO);
                break;
#endif
#ifdef CONFIG_DTMF
            case AS_DEEMPH:
                st->fmDeEmphOff = !st->fmDeEmphOff;
                break;
#endif
            default:
                break;
        }
    }
}

/*
 * Settings > Audio > Microphone and Speaker lists, settings lists (see
 * _ui_menuValueStep). Red leaves the list.
 */
static void _ui_fsmAudioList(const kbd_msg_t msg, bool mic, bool *sync_rtx)
{
    const uint8_t num = mic ? settings_audio_mic_num : settings_audio_spk_num;
    int8_t dir = _ui_menuValueStep(msg);

    if(dir != 0)
    {
        _ui_changeAudio(mic, ui_state.menu_selected, dir);
        // The radio driver and codec read them at the next RX/TX start
        *sync_rtx = true;
    }
    else if(_ui_menuListKeys(msg, num))
    {
    }
    else if(msg.keys & KEY_ESC)
    {
        _ui_menuBack(SETTINGS_AUDIO);
    }
}
#endif

/*
 * Entry of the parent menu that opens a screen: leaving the screen puts the
 * cursor back on it. 0, the first entry, for screens that no entry opens.
 */
static uint8_t _ui_menuParentItem(uint8_t screen)
{
    switch(screen)
    {
        // Main menu
        case MENU_CHANNEL_SETUP:        return M_CHANNEL_SETUP;
        case MENU_CONTACTS:             return M_CONTACTS;
#ifdef CONFIG_M17
        case MENU_LAST_HEARD:           return M_LAST_HEARD;
#endif
        case MENU_CHANNEL:              return M_CHANNEL;
        case MENU_BANK:                 return M_BANK;
#ifdef CONFIG_DEVMEM
        case MENU_DEVMEM_SAVE:          return M_SAVE_MEM;
#endif
#ifdef CONFIG_GPS
        case MENU_GPS:                  return M_GPS;
#endif
        case MENU_SETTINGS:             return M_SETTINGS;
        case MENU_INFO:                 return M_INFO;

        // Settings
        case SETTINGS_DISPLAY:          return S_DISPLAY;
        case SETTINGS_RADIO:            return S_RADIO;
#ifdef CONFIG_AUDIO_MENU
        case SETTINGS_AUDIO:            return S_AUDIO;
        case SETTINGS_AUDIO_MIC:        return AU_MIC;
        case SETTINGS_AUDIO_SPK:        return AU_SPEAKER;
#endif
#ifdef CONFIG_M17
        case SETTINGS_M17:              return S_M17;
#endif
#ifdef CONFIG_DTMF
        case SETTINGS_FM:               return S_FM;
#endif
#ifdef CONFIG_GPS
        case SETTINGS_GPS:              return S_GPS;
#endif
#ifdef CONFIG_RTC
        case SETTINGS_TIMEDATE:         return S_TIMEDATE;
#endif
        case SETTINGS_ACCESSIBILITY:    return S_ACCESSIBILITY;
#ifdef CONFIG_EFLASH_BACKUP_MENU
        // Backup and Restore go back to Settings, not to their own menu
        case MENU_BACKUP_RESTORE:
        case MENU_BACKUP:
        case MENU_RESTORE:              return S_BACKUP_RESTORE;
#endif
        case SETTINGS_RESET2DEFAULTS:   return S_RESET2DEFAULTS;

        default:                        return 0;
    }
}

static void _ui_menuBack(uint8_t prev_state)
{
    if(ui_state.edit_mode)
    {
        ui_state.edit_mode = false;
    }
    else
    {
        // Return to previous menu, on the entry that was open. The main screen
        // has no cursor.
        const bool toMenu = (prev_state != MAIN_VFO)
                            && (prev_state != MAIN_MEM);
        ui_state.menu_selected = toMenu ? _ui_menuParentItem(state.ui_screen)
                                        : 0;
        state.ui_screen = prev_state;
        vp_playMenuBeepIfNeeded(ui_state.menu_selected == 0);
    }
}

void _ui_textInputReset(char *buf, size_t bufSize)
{
    ui_state.input_number = 0;
    ui_state.input_position = 0;
    ui_state.input_set = 0;
    ui_state.last_keypress = 0;
    memset(buf, 0, bufSize);
    buf[0] = '_';
}

void _ui_textInputKeypad(char *buf, uint16_t max_len, kbd_msg_t msg,
                         bool callsign)
{
    long long now = getTick();
    // Get currently pressed number key
    uint8_t num_key = input_getPressedChar(msg);

    bool key_timeout = ((now - ui_state.last_keypress) >= input_longPressTimeout);
    bool same_key = ui_state.input_number == num_key;
    // Get number of symbols related to currently pressed key
    uint8_t num_symbols = 0;
    if(callsign)
    {
        num_symbols = strlen(symbols_ITU_T_E161_callsign[num_key]);
        if(num_symbols == 0)
            return;
    }
    else
        num_symbols = strlen(symbols_ITU_T_E161[num_key]);

    // Return if max length is reached or finished editing last character
    if((ui_state.input_position >= max_len) || ((ui_state.input_position == (max_len-1)) && (key_timeout || !same_key)))
        return;

    // Skip keypad logic for first keypress
    if(ui_state.last_keypress != 0)
    {
        // Same key pressed and timeout not expired: cycle over chars of current key
        if(same_key && !key_timeout)
        {
            ui_state.input_set = (ui_state.input_set + 1) % num_symbols;
        }
        // Different key pressed: save current char and change key
        else
        {
            ui_state.input_position += 1;
            ui_state.input_set = 0;
        }
    }
    // Show current character on buffer
    if(callsign)
        buf[ui_state.input_position] = symbols_ITU_T_E161_callsign[num_key][ui_state.input_set];
    else
    {
        buf[ui_state.input_position] = symbols_ITU_T_E161[num_key][ui_state.input_set];
    }
    // Announce the character
    vp_announceInputChar(buf[ui_state.input_position]);
    // Update reference values
    ui_state.input_number = num_key;
    ui_state.last_keypress = now;
}

void _ui_textInputConfirm(char *buf)
{
    buf[ui_state.input_position + 1] = '\0';
}

void _ui_textInputDel(char *buf)
{
    // announce the char about to be backspaced.
    // Note this assumes editing callsign.
    // If we edit a different buffer which allows the underline char, we may
    // not want to exclude it, but when editing callsign, we do not want to say
    // underline since it means the field is empty.
    if(buf[ui_state.input_position]
    && buf[ui_state.input_position]!='_')
        vp_announceInputChar(buf[ui_state.input_position]);

    buf[ui_state.input_position] = '\0';
    // Move back input cursor
    if(ui_state.input_position > 0)
    {
        ui_state.input_position--;
    // If we deleted the initial character, reset starting condition
    }
    else
        ui_state.last_keypress = 0;
    ui_state.input_set = 0;
}

static void _ui_numberInputKeypad(uint32_t *num, kbd_msg_t msg)
{
    long long now = getTick();

#ifdef CONFIG_UI_NO_KEYBOARD
    // If knob is turned, increment or Decrement
    if (msg.keys & KNOB_LEFT)
    {
        *num = *num + 1;
        if (*num % 10 == 0)
            *num = *num - 10;
    }

    if (msg.keys & KNOB_RIGHT)
    {
        if (*num == 0)
            *num = 9;
        else
        {
            *num = *num - 1;
            if (*num % 10 == 9)
                *num = *num + 10;
        }
    }

    // If enter is pressed, advance to the next digit
    if (msg.keys & KEY_ENTER)
    {
        uint32_t tmp = 0;
        if (!__builtin_mul_overflow(*num, 10, &tmp))
            *num = tmp;
    }

    // Announce the character
    vp_announceInputChar('0' + *num % 10);

    // Update reference values
    ui_state.input_number = *num % 10;
#else
    // Get currently pressed number key
    uint8_t num_key = input_getPressedNumber(msg);

    uint32_t tmp = 0;

    // Add a another digit onto the offset only if
    // it won't cause an overflow
    if (__builtin_mul_overflow(*num, 10, &tmp) ||
        __builtin_add_overflow(tmp, num_key, &tmp))
        return;

    *num = tmp;

    // Announce the character
    vp_announceInputChar('0' + num_key);

    // Update reference values
    ui_state.input_number = num_key;
#endif

    ui_state.last_keypress = now;
}

static void _ui_numberInputDel(uint32_t *num)
{
    // announce the digit about to be backspaced.
    vp_announceInputChar('0' + *num % 10);

    // Remove the last digit
    *num /= 10;

    // Move back input cursor
    if(ui_state.input_position > 0)
        ui_state.input_position--;
    else
        ui_state.last_keypress = 0;

    ui_state.input_set = 0;
}

void ui_init()
{
    last_event_tick = getTick();
    redraw_needed = true;
    _ui_calculateLayout(&layout);
    layout_ready = true;
    // Initialize struct ui_state to all zeroes
    // This syntax is called compound literal
    // https://stackoverflow.com/questions/6891720/initialize-reset-struct-to-zero-null
    ui_state = (const struct ui_state_t){ 0 };
}

#include "ui/splash_custom.h" /* DB2OE fork: custom boot splash */

void ui_drawSplashScreen()
{
    gfx_clearScreen();

#ifdef UI_CUSTOM_SPLASH /* DB2OE fork: custom boot splash */
    ui_drawCustomSplash();
    vp_announceSplashScreen();
    return;
#endif

    #if CONFIG_SCREEN_HEIGHT > 64
    static const point_t    logo_orig = {0, (CONFIG_SCREEN_HEIGHT / 2) - 6};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_12PT;
    static const fontSize_t call_font = FONT_SIZE_8PT;
    #else
    static const point_t    logo_orig = {0, 19};
    static const point_t    call_orig = {0, CONFIG_SCREEN_HEIGHT - 8};
    static const fontSize_t logo_font = FONT_SIZE_8PT;
    static const fontSize_t call_font = FONT_SIZE_6PT;
    #endif

    gfx_print(logo_orig, logo_font, TEXT_ALIGN_CENTER, yellow_fab413, "O P N\nR T X");
    gfx_print(call_orig, call_font, TEXT_ALIGN_CENTER, color_white, state.settings.callsign);

    vp_announceSplashScreen();
}

void ui_restoreChannel()
{
    bool sync = false; // The first pass of the UI thread configures the radio

    if(state.memMode)
    {
        if(_ui_fsm_loadNearest(state.channel_index, &sync))
        {
            state.ui_screen = MAIN_MEM;
            ui_state.last_main_state = MAIN_MEM;
            return;
        }

        state.memMode = false;
    }
    else if(state.bank_enabled)
    {
        // The way from the VFO to the channels must not end in a bank which
        // is gone or has become empty
        _ui_buildChannelList();
        if(chListCount > 0)
            return;
    }
    else
    {
        return;
    }

    state.bank_enabled  = false;
    state.channel_index = 0;
}

void ui_saveState()
{
    // The menus belong to the mode they were opened from
    if(state.ui_screen == MAIN_MEM)
        state.memMode = true;
    else if(state.ui_screen == MAIN_VFO)
        state.memMode = false;

    last_state = state;
}

#ifdef CONFIG_GPS
static uint16_t priorGPSSpeed = 0;
static int16_t  priorGPSAltitude = 0;
static int16_t  priorGPSDirection = 500; // impossible value init.
static uint8_t  priorGPSFixQuality= 0;
static uint8_t  priorGPSFixType = 0;
static uint8_t  priorSatellitesInView = 0;
static uint32_t vpGPSLastUpdate = 0;

static enum vpGPSInfoFlags GetGPSDirectionOrSpeedChanged()
{
    if (!state.settings.gps_enabled)
        return vpGPSNone;

    uint32_t now = getTick();
    if (now - vpGPSLastUpdate < 8000)
        return vpGPSNone;

    enum vpGPSInfoFlags whatChanged = vpGPSNone;

    if (state.gps_data.fix_quality != priorGPSFixQuality)
    {
        whatChanged |= vpGPSFixQuality;
        priorGPSFixQuality= state.gps_data.fix_quality;
    }

    if (state.gps_data.fix_type != priorGPSFixType)
    {
        whatChanged |= vpGPSFixType;
        priorGPSFixType = state.gps_data.fix_type;
    }

    if (state.gps_data.speed != priorGPSSpeed)
    {
        whatChanged |= vpGPSSpeed;
        priorGPSSpeed = state.gps_data.speed;
    }

    if (state.gps_data.altitude != priorGPSAltitude)
    {
        whatChanged |= vpGPSAltitude;
        priorGPSAltitude = state.gps_data.altitude;
    }

    if (state.gps_data.tmg_true != priorGPSDirection)
    {
        whatChanged |= vpGPSDirection;
        priorGPSDirection = state.gps_data.tmg_true;
    }

    if (state.gps_data.satellites_in_view != priorSatellitesInView)
    {
        whatChanged |= vpGPSSatCount;
        priorSatellitesInView = state.gps_data.satellites_in_view;
    }

    if (whatChanged)
        vpGPSLastUpdate=now;

    return whatChanged;
}
#endif // CONFIG_GPS

// 1750 Hz tone started by the function key during a transmission
static bool f1ToneActive = false;

#ifdef CONFIG_DTMF
/*
 * DTMF digit for the keys pressed while transmitting in FM: the keypad digits,
 * '*' and '#', and A to D on green, up, down and red. Returns 0 for any other
 * key.
 */
static char _ui_dtmfKeyChar(const keyboard_t keys)
{
    static const struct {
        keyboard_t key;
        char       digit;
    } keyMap[] = {
        { KEY_0, '0' }, { KEY_1, '1' }, { KEY_2, '2' }, { KEY_3, '3' },
        { KEY_4, '4' }, { KEY_5, '5' }, { KEY_6, '6' }, { KEY_7, '7' },
        { KEY_8, '8' }, { KEY_9, '9' }, { KEY_STAR, '*' }, { KEY_HASH, '#' },
        { KEY_ENTER, 'A' }, { KEY_UP, 'B' }, { KEY_DOWN, 'C' },
        { KEY_ESC, 'D' },
    };

    for (size_t i = 0; i < ARRAY_SIZE(keyMap); i++) {
        if (keys & keyMap[i].key)
            return keyMap[i].digit;
    }

    return 0;
}

/*
 * Keys while transmitting in FM: DTMF digits as long as the key is held,
 * MONI + 1 to 4 sends a stored DTMF sequence. Returns true if the key event
 * has been used.
 */
static bool _ui_fsmDtmf(const kbd_msg_t msg, const long long now)
{
    if (msg.keys & KEY_MONI) {
        if (input_isNumberPressed(msg) && (msg.long_press == 0)) {
            uint8_t mem = input_getPressedNumber(msg);
            if ((mem >= 1) && (mem <= DTMF_MEM_NUM))
                dtmf_sendSequence(state.settings.dtmfMem[mem - 1], now);
        }

        return true;
    }

    char digit = _ui_dtmfKeyChar(msg.keys);
    if (digit == 0) {
        dtmf_keyUp();
        return false;
    }

    if (msg.long_press == 0)
        dtmf_keyDown(digit, now);

    return true;
}

/*
 * DTMF sequence editor: keypad digits, '*' and '#' are appended, up appends
 * 'A' or steps a trailing A-D to the next letter, down deletes the last
 * digit, green saves and red cancels.
 */
static void _ui_fsmDtmfEdit(const kbd_msg_t msg)
{
    char  *seq = ui_state.new_dtmf;
    size_t len = strlen(seq);
    char   add = 0;

    if (msg.keys & KEY_ENTER) {
        uint8_t mem = ui_state.menu_selected - FM_DTMF_MEM1;
        strcpy(state.settings.dtmfMem[mem], seq);
        ui_state.edit_mode = false;
    } else if (msg.keys & KEY_UP) {
        char last = (len > 0) ? seq[len - 1] : 0;
        if ((last >= 'A') && (last <= 'D'))
            seq[len - 1] = (last == 'D') ? 'A' : last + 1;
        else
            add = 'A';
    } else if (msg.keys & KEY_DOWN) {
        if (len > 0)
            seq[len - 1] = '\0';
    } else if (msg.keys & KEY_STAR) {
        add = '*';
    } else if (msg.keys & KEY_HASH) {
        add = '#';
    } else if (input_isNumberPressed(msg)) {
        add = '0' + input_getPressedNumber(msg);
    }

    if ((add != 0) && (len < DTMF_SEQ_LEN)) {
        seq[len] = add;
        seq[len + 1] = '\0';
    }
}
#endif

#ifdef CONFIG_M17
// M17 settings entered as text: callsign, locator and meta text
static bool _ui_m17TextEntry(uint8_t item)
{
    return (item == M17_CALLSIGN) || (item == M17_LOCATOR)
           || (item == M17_METATEXT);
}

/*
 * Locator input in the M17 settings: keypad letters and digits, arrows delete,
 * green stores the locator if it is empty or valid, red cancels.
 */
static void _ui_fsmLocatorEdit(const kbd_msg_t msg)
{
    if (msg.keys & KEY_ENTER) {
        int32_t lat;
        int32_t lon;

        _ui_textInputConfirm(ui_state.new_callsign);
        // An empty field holds the input placeholder
        if (strcmp(ui_state.new_callsign, "_") == 0)
            ui_state.new_callsign[0] = '\0';

        const char *loc = ui_state.new_callsign;
        bool valid = (loc[0] == '\0')
                     || (position_fromLocator(loc, &lat, &lon) == 0);
        if (valid) {
            strcpy(state.settings.locator, loc);
            ui_state.edit_mode = false;
        }
    } else if (msg.keys & KEY_ESC) {
        ui_state.edit_mode = false;
    } else if ((msg.keys & KEY_UP) || (msg.keys & KEY_DOWN)
               || (msg.keys & KEY_LEFT) || (msg.keys & KEY_RIGHT)) {
        _ui_textInputDel(ui_state.new_callsign);
    } else if (input_isCharPressed(msg)) {
        _ui_textInputKeypad(ui_state.new_callsign, POSITION_LOCATOR_LEN, msg,
                            true);
    }
}
#endif

// Transmit power levels, in mW
static const uint32_t pwrLevels[] =
{
#ifdef CONFIG_TX_PWR_SUB_1W
    100, 200, 500,
#endif
    1000, 2500, 5000
};

/*
 * Step to the next higher or lower power level. With wrap the highest level
 * is followed by the lowest one and the other way round (macro key), else
 * the level stays at the ends (menu).
 */
static void _ui_changePower(int8_t dir, bool wrap)
{
    const int8_t numLevels = sizeof(pwrLevels) / sizeof(pwrLevels[0]);
    int8_t       current   = -1;

    // Highest level not above the current power
    for(int8_t i = 0; i < numLevels; i++)
    {
        if(pwrLevels[i] <= state.channel.power)
            current = i;
    }

    int8_t next;
    if(dir > 0)
    {
        next = current + 1;
        if(next >= numLevels)
            next = wrap ? 0 : (numLevels - 1);
    }
    else if((current >= 0) && (pwrLevels[current] != state.channel.power))
    {
        // Between two levels: down to the lower one
        next = current;
    }
    else
    {
        next = current - 1;
        if(next < 0)
            next = wrap ? (numLevels - 1) : 0;
    }

    state.channel.power = pwrLevels[next];
}

/*
 * Offset input of the channel setup: typed in kHz, '#' or '*' flip its
 * direction. Applied if the TX frequency stays in the band of the RX one.
 */
static void _ui_fsmOffsetEdit(const kbd_msg_t msg, bool *sync_rtx,
                              bool *f1Handled)
{
#if defined(CONFIG_UI_NO_KEYBOARD)
    if(msg.long_press && msg.keys & KEY_ENTER)
    {
        // Long press on CONFIG_UI_NO_KEYBOARD causes digits to advance by one
        ui_state.new_offset /= 10;
#else
    if(msg.keys & KEY_ENTER)
    {
#endif
        int64_t offset = (int64_t) ui_state.new_offset * 1000;
        if(ui_state.new_offset_neg)
            offset = -offset;

        freq_t new_freq = _ui_freq_shift(state.channel.rx_frequency, offset);
        if(new_freq != 0)
        {
            state.channel.tx_frequency = new_freq;
            *sync_rtx = true;
            vp_queueStringTableEntry(&currentLanguage->offset);
            vp_queueFrequency(ui_state.new_offset * 1000);
            ui_state.edit_mode = false;
        }
    }
    else if(msg.keys & KEY_ESC)
    {
        // Announce old frequency offset
        vp_queueStringTableEntry(&currentLanguage->offset);
        vp_queueFrequency((int32_t)state.channel.tx_frequency - (int32_t)state.channel.rx_frequency);
        ui_state.edit_mode = false;
    }
    else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
            msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
    {
        _ui_numberInputDel(&ui_state.new_offset);
    }
    else if(msg.keys & KEY_HASH || msg.keys & KEY_STAR)
    {
        ui_state.new_offset_neg = !ui_state.new_offset_neg;
    }
#if defined(CONFIG_UI_NO_KEYBOARD)
    else if(msg.keys & KNOB_LEFT || msg.keys & KNOB_RIGHT || msg.keys & KEY_ENTER)
#else
    else if(input_isNumberPressed(msg))
#endif
    {
        _ui_numberInputKeypad(&ui_state.new_offset, msg);
        ui_state.input_position += 1;
    }
    else if(msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
    {
        vp_queueFrequency(ui_state.new_offset * 1000);
        *f1Handled = true;
    }
}

#ifdef CONFIG_M17
// M17 meta text input of the channel setup
static void _ui_fsmMetaTextEdit(const kbd_msg_t msg, bool *f1Handled)
{
    if(msg.keys & KEY_ENTER)
    {
        _ui_textInputConfirm(ui_state.new_meta_text);
        // An untouched field holds only the "_" input placeholder: that
        // means no text, it must not go out on the air
        if((ui_state.new_meta_text[0] == '_') &&
           (ui_state.new_meta_text[1] == '\0'))
            ui_state.new_meta_text[0] = '\0';
        // Save selected message and disable input mode
        strncpy(state.channel.M17_meta_text, ui_state.new_meta_text, 52);
        // In the VFO too: only that one is kept across a restart
        strncpy(state.vfo_channel.M17_meta_text, ui_state.new_meta_text, 52);
        ui_state.edit_meta_text = false;
        ui_state.edit_mode = false;
        vp_announceBuffer(&currentLanguage->metaText,
                          false, true, state.channel.M17_meta_text);
    }
    else if(msg.keys & KEY_ESC)
    {
        // Discard selected message and disable input mode
        ui_state.edit_meta_text = false;
        ui_state.edit_mode = false;
        vp_announceBuffer(&currentLanguage->metaText,
                          false, true, state.channel.M17_meta_text);
    }
    else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
             msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
    {
        _ui_textInputDel(ui_state.new_meta_text);
    }
    else if(input_isCharPressed(msg))
    {
        _ui_textInputKeypad(ui_state.new_meta_text, 52, msg, false);
    }
    else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
    {
        vp_announceBuffer(&currentLanguage->metaText,
                          true, true, ui_state.new_meta_text);
        *f1Handled = true;
    }
}
#endif

#ifdef CONFIG_DEVMEM
/*
 * Saving the channel in use to the device memory: list of the slots, Enter
 * asks for a name and saves, holding '#' clears a slot, Esc goes back to the
 * main menu.
 */
int _ui_devmemSlotName(char *buf, uint8_t max_len, uint8_t index)
{
    channel_t channel;

    if(index >= DEVMEM_SLOTS)
        return -1;

    if(devmem_read(index, &channel) == 0)
        sniprintf(buf, max_len, "%02d %s", index + 1, channel.name);
    else
        sniprintf(buf, max_len, "%02d -", index + 1);

    return 0;
}

static void _ui_devmemDefaultName(char *buf, size_t len)
{
    const freq_t f = state.channel.rx_frequency;
    const char *mode = (state.channel.mode == OPMODE_M17) ? "M17" : "FM";

    sniprintf(buf, len, "%lu.%04lu %s", (unsigned long) (f / 1000000),
              (unsigned long) ((f % 1000000) / 100), mode);
}

/*
 * Leaving Channel Setup on a device memory channel, opened from the device
 * memory or from all channels, stores the changes in its
 * slot, so that the channels saved on the radio can be edited there: mode,
 * power, squelch, offset, tones, bandwidth and CAN. Reverse is not part of a
 * stored channel. Nothing is written if nothing changed.
 */
static void _ui_devmemStoreChanges()
{
    channel_t stored;

    const int slot = _ui_devmemSlot();
    // Not for the VFO, the last memory channel stays selected behind it
    if((slot < 0) || (ui_state.last_main_state != MAIN_MEM))
        return;

    if(devmem_read(slot, &stored) != 0)
        return;

    // Only what Channel Setup changes
    channel_t channel    = stored;
    channel.mode         = state.channel.mode;
    channel.power        = state.channel.power;
    channel.sqlLevel     = state.channel.sqlLevel;
    channel.bandwidth    = state.channel.bandwidth;
    channel.m17_can      = state.channel.m17_can;
    channel.rx_frequency = state.channel.rx_frequency;
    channel.tx_frequency = state.channel.tx_frequency;
    if(state.reverse)
    {
        channel.rx_frequency = state.channel.tx_frequency;
        channel.tx_frequency = state.channel.rx_frequency;
    }
    // Tones (FM) or the M17 info block: the whole union, m17 is its largest
    channel.m17 = state.channel.m17;

    if(memcmp(&channel, &stored, sizeof(channel_t)) == 0)
        return;

    if(devmem_write(slot, &channel) == 0)
        vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);
}

/*
 * Open the slot list for saving the channel in use: on its slot if it is a
 * saved channel, otherwise on the first free one.
 */
// Save Channel was opened with '*' held on the main screen, not from the menu
static bool devmemFromMain = false;

static void _ui_openDevmemSave()
{
    uint8_t slot = 0;
    if((_ui_devmemSlot() >= 0) && (ui_state.last_main_state == MAIN_MEM))
    {
        slot = _ui_devmemSlot();
    }
    else
    {
        channel_t channel;
        for(slot = 0; slot < (DEVMEM_SLOTS - 1); slot++)
        {
            if(devmem_read(slot, &channel) != 0)
                break;
        }
    }

    ui_state.menu_selected = slot;
    ui_state.edit_mode     = false;
    state.ui_screen        = MENU_DEVMEM_SAVE;
}

static void _ui_fsmDevmemSave(const kbd_msg_t msg)
{
    if(ui_state.edit_mode)
    {
        if(msg.keys & KEY_ENTER)
        {
            channel_t channel = state.channel;

            _ui_textInputConfirm(ui_state.new_mem_name);
            // An empty name gives frequency and mode
            if((ui_state.new_mem_name[0] == '_')
               || (ui_state.new_mem_name[0] == '\0'))
                _ui_devmemDefaultName(ui_state.new_mem_name,
                                      sizeof(ui_state.new_mem_name));

            memset(channel.name, 0, sizeof(channel.name));
            strncpy(channel.name, ui_state.new_mem_name,
                    sizeof(ui_state.new_mem_name) - 1);
            // Reverse is not part of a stored channel
            if(state.reverse)
            {
                channel.rx_frequency = state.channel.tx_frequency;
                channel.tx_frequency = state.channel.rx_frequency;
            }

            if(devmem_write(ui_state.menu_selected, &channel) == 0)
                vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);

            ui_state.edit_mode = false;
        }
        else if(msg.keys & KEY_ESC)
        {
            ui_state.edit_mode = false;
        }
        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
        {
            _ui_textInputDel(ui_state.new_mem_name);
        }
        else if(input_isCharPressed(msg))
        {
            _ui_textInputKeypad(ui_state.new_mem_name,
                                sizeof(ui_state.new_mem_name) - 1, msg, false);
        }

        return;
    }

    if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
        _ui_menuUp(DEVMEM_SLOTS);
    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
        _ui_menuDown(DEVMEM_SLOTS);
    else if(msg.keys & KEY_ENTER)
    {
        channel_t channel;

        ui_state.edit_mode = true;
        _ui_textInputReset(ui_state.new_mem_name,
                           sizeof(ui_state.new_mem_name));

        // A used slot starts with its name: Enter keeps it, the arrows
        // delete characters, the keypad adds some
        if((devmem_read(ui_state.menu_selected, &channel) == 0)
           && (channel.name[0] != '\0'))
        {
            size_t len = strnlen(channel.name, sizeof(ui_state.new_mem_name) - 1);
            memcpy(ui_state.new_mem_name, channel.name, len);
            ui_state.new_mem_name[len] = '\0';
            ui_state.input_position = len - 1;
            ui_state.input_number   = 0xFF;  // The next key starts a new character
            ui_state.last_keypress  = 1;
        }
    }
    else if((msg.keys & KEY_HASH) && msg.long_press)
    {
        // Clearing a slot cannot be undone: only when the key is held
        if(devmem_write(ui_state.menu_selected, NULL) == 0)
            vp_beep(BEEP_KEY_GENERIC, LONG_BEEP);
    }
    else if(msg.keys & KEY_ESC)
    {
        // Opened with '*' from the main screen: back there
        _ui_menuBack(devmemFromMain ? ui_state.last_main_state : MENU_TOP);
        devmemFromMain = false;
    }

}
#endif

/*
 * Channel setup menu: settings of the channel in use, VFO or memory. Entries
 * that do not apply to the current mode are greyed out and cannot be changed.
 */
static void _ui_fsmChannelSetup(const kbd_msg_t msg, bool *sync_rtx,
                                bool *f1Handled)
{
    enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
    uint8_t selected = ui_state.menu_selected;
    bool disabled = _ui_channelSetupDisabled(&state, selected,
                                             ui_state.last_main_state == MAIN_VFO);

    // Number input of the offset
    if(ui_state.edit_mode && (selected == CH_OFFSET))
    {
        _ui_fsmOffsetEdit(msg, sync_rtx, f1Handled);
        return;
    }

    int8_t dir = _ui_menuValueStep(msg);
    if(dir != 0)
    {
        // Greyed out entries and the offset input do not change
        if(disabled || (selected == CH_OFFSET))
            return;

        switch(selected)
        {
            case CH_MODE:
#ifdef CONFIG_M17
                if(state.channel.mode == OPMODE_FM)
                    state.channel.mode = OPMODE_M17;
                else
#endif
                    state.channel.mode = OPMODE_FM;
                vp_announceRadioMode(state.channel.mode, queueFlags);
                break;
            case CH_POWER:
                _ui_changePower(dir, false);
                vp_announcePower(state.channel.power, queueFlags);
                break;
            case CH_SQUELCH:
                // Threshold in dBm steps, settings of older versions are
                // moved to the dBm grid
                state.channel.sqlLevel = sqlStep(state.channel.sqlLevel, dir);
                vp_announceSquelch(state.channel.sqlLevel, queueFlags);
                break;
            case CH_REVERSE:
                state.reverse = !state.reverse;
                break;
            case CH_TONE_MODE:
                _ui_handleToneSelectScroll(dir > 0);
                vp_announceCTCSS(state.channel.fm.rxToneEn,
                                 state.channel.fm.rxTone,
                                 state.channel.fm.txToneEn,
                                 state.channel.fm.txTone,
                                 queueFlags | vpqIncludeDescriptions);
                break;
            case CH_RX_TONE:
                state.channel.fm.rxTone = (state.channel.fm.rxTone + CTCSS_FREQ_NUM + dir)
                                        % CTCSS_FREQ_NUM;
                break;
            case CH_TX_TONE:
                state.channel.fm.txTone = (state.channel.fm.txTone + CTCSS_FREQ_NUM + dir)
                                        % CTCSS_FREQ_NUM;
                break;
            case CH_BANDWIDTH:
                state.channel.bandwidth = (state.channel.bandwidth == BW_12_5) ?
                                          BW_25 : BW_12_5;
                vp_announceBandwidth(state.channel.bandwidth, queueFlags);
                break;
#ifdef CONFIG_M17
            case CH_M17_CAN:
                _ui_changeM17Can(dir);
                break;
#endif
            default:
                break;
        }

        *sync_rtx = true;
    }
    else if((msg.keys & KEY_ENTER) && (ui_state.edit_mode == false)
            && (disabled || (selected == CH_OFFSET)))
    {
        if(disabled)
            return;

        // Offset input starts empty, with the current direction. Simplex
        // starts negative: repeater inputs are below their outputs here.
        ui_state.edit_mode      = true;
        ui_state.input_position = 0;
        ui_state.new_offset     = 0;
        ui_state.new_offset_neg = (state.channel.tx_frequency <=
                                   state.channel.rx_frequency);
    }
    else if(_ui_menuListKeys(msg, channel_setup_num))
    {
    }
    else if(msg.keys & KEY_ESC)
    {
#ifdef CONFIG_DEVMEM
        _ui_devmemStoreChanges();
#endif
        *sync_rtx = true;
        _ui_menuBack(MENU_TOP);
    }
}

/*
 * A long press reaches the menus as a second event with the same keys. Only
 * keys with a long press function of their own get it there: the function
 * key, green in Last Heard (save the station) and '#' in Destinations and
 * Save Channel (delete). Any other one would act as a second press: holding
 * green would open and close an entry, or store an empty input.
 */
static bool _ui_menuDropLongPress(const kbd_msg_t msg)
{
#if defined(CONFIG_UI_NO_KEYBOARD)
    // Long green advances the digit of the offset input
    (void) msg;
    return false;
#else
    keyboard_t own = KEY_F1;

    switch(state.ui_screen)
    {
        case MAIN_VFO:
        case MAIN_VFO_INPUT:
        case MAIN_MEM:
            return false;
#ifdef CONFIG_M17
        case MENU_LAST_HEARD:
            own |= KEY_ENTER;
            break;
#endif
        case MENU_CONTACTS:
#ifdef CONFIG_DEVMEM
        case MENU_DEVMEM_SAVE:
#endif
            if(ui_state.edit_mode == false)
                own |= KEY_HASH;
            break;
        default:
            break;
    }

    return (msg.keys & own) == 0;
#endif
}

// Transmit time limits of enum txTimeout, in seconds
static const uint16_t txTimeoutSec[] = { 0, 30, 60, 120, 180, 300, 600, 900 };
static const char *txTimeoutNames[] =
{
    "OFF", "30 s", "1 min", "2 min", "3 min", "5 min", "10 min", "15 min"
};

/*
 * Transmit time limit: once the transmission has lasted for the time set,
 * it is ended and the PTT stays blocked until it is released.
 */
static void _ui_checkTxTimeout(bool pttPressed, bool *sync_rtx)
{
    static bool      txRunning = false;
    static long long txStart   = 0;

    if(pttPressed == false)
    {
        txRunning = false;
        if(state.txTimeout)
        {
            state.txTimeout = false;
            *sync_rtx       = true;
        }

        return;
    }

    if(state.txTimeout)
        return;

    if(rtx_getStatus()->opStatus != TX)
    {
        txRunning = false;
        return;
    }

    long long now = getTick();
    if(txRunning == false)
    {
        txRunning = true;
        txStart   = now;
        return;
    }

    uint16_t limit = txTimeoutSec[state.settings.txTimeout];
    if((limit != 0) && ((now - txStart) >= ((long long) limit * 1000)))
    {
        state.txTimeout = true;
        *sync_rtx       = true;
        vp_beep(BEEP_FUNCTION_LATCH_OFF, LONG_BEEP);
    }
}

const char *_ui_getTxTimeoutName(uint8_t value)
{
    if(value >= (sizeof(txTimeoutNames) / sizeof(txTimeoutNames[0])))
        return "";

    return txTimeoutNames[value];
}

/*
 * PTT pressed while a menu is open: leave the menu for the main screen it was
 * opened from and let the transmission start right away, so that a call can be
 * answered without first stepping out of the menu. Only a new PTT press does
 * this; received signals never leave a menu.
 *
 * The menu is kept when transmitting would not be possible anyway (rx-only
 * channel, transmit time limit reached), and on the flash backup and restore
 * screens, where the PTT starts the transfer, and on the Info > Test Page
 * screen, used with a signal generator connected to the antenna socket. A
 * value being edited is
 * discarded as with the back key; changes to a Device Memory channel already
 * made in Channel Setup are saved as on leaving it with the back key.
 */
/*
 * Test signals of Info > Test Page. The selection is never saved and is
 * turned off again after one transmission, or after five minutes without
 * one, so the radio does not keep sending a test signal by mistake.
 */
static const long long TEST_SIGNAL_TIMEOUT_MS = 5 * 60 * 1000;
static long long testSignalTick = 0;

/*
 * Test signals offered on the Test Page: those of the operating mode in use,
 * the other ones would not be sent. The USB test mode sets its own.
 */
static bool _ui_testSignalAvailable(const uint8_t signal)
{
    if(signal == TEST_OFF)
        return true;
#ifdef CONFIG_FM_TEST_SIGNALS
    if(testSignalIsFm(signal))
        return state.channel.mode == OPMODE_FM;
#endif
#ifdef CONFIG_M17
    if(testSignalIsM17(signal))
        return state.channel.mode == OPMODE_M17;
#endif
    return false;
}

static void _ui_stepTestSignal(const int dir, bool *sync_rtx)
{
    uint8_t signal = state.testSignal;
    do
    {
        signal = (uint8_t) ((signal + TEST_NUM + dir) % TEST_NUM);
    }
    while(_ui_testSignalAvailable(signal) == false);

    state.testSignal = signal;
    testSignalTick   = getTick();
    *sync_rtx        = true;
}

static void _ui_testSignalTask(bool *sync_rtx)
{
    static bool wasTx = false;
    bool tx = (rtx_getStatus()->opStatus == TX);

    // The USB test mode sets the test signal itself and restores it when it
    // ends: the timeout of the test page must not turn it off meanwhile.
    if(usbTest_active())
    {
        wasTx = tx;
        return;
    }

    if(state.testSignal != TEST_OFF)
    {
        bool done    = wasTx && (tx == false);
        bool expired = (tx == false)
                    && ((getTick() - testSignalTick) > TEST_SIGNAL_TIMEOUT_MS);
        if(done || expired)
        {
            state.testSignal = TEST_OFF;
            *sync_rtx        = true;
        }
    }

    wasTx = tx;
}

static void _ui_pttLeaveMenu(bool txOngoing, bool *sync_rtx)
{
    static bool prevPtt = false;
    bool pttPressed = txOngoing && (prevPtt == false);
    prevPtt = txOngoing;

    if(pttPressed == false)
        return;

    uint8_t screen = state.ui_screen;
    if((screen == MAIN_VFO) || (screen == MAIN_MEM) || (screen == LOW_BAT))
        return;

    if((screen == MENU_BACKUP) || (screen == MENU_RESTORE)
       || state.backup_eflash || state.restore_eflash)
        return;

    if(scan.active || macro_menu)
        return;

    if(state.channel.rx_only || state.txTimeout)
        return;

    // The test page is used with a signal generator on the antenna socket,
    // e.g. to calibrate the RSSI: never transmit from there.
    if(screen == MENU_TEST_PAGE)
        return;

#ifdef CONFIG_MESSAGES
    if(screen == MESSAGES_COMPOSE)
        _ui_endCompose(&ui_state);
#endif

#ifdef CONFIG_DEVMEM
    if(screen == MENU_CHANNEL_SETUP)
        _ui_devmemStoreChanges();
#endif

    uint8_t target = ui_state.last_main_state;
    if((screen == MAIN_VFO_INPUT) || (target != MAIN_MEM))
        target = MAIN_VFO;

    state.ui_screen        = target;
    ui_state.edit_mode     = false;
    ui_state.menu_selected = 0;
    state.pttDisable       = false;
    *sync_rtx              = true;
}

/*
 * '*' on the main screen (VFO or channel), outside of text input: a short
 * press starts a scan, as Scan in the menu, holding it opens Save Channel.
 * The scan starts when the key is released, so that holding it does not
 * start one. Any key, also '*', ends a running scan (see ui_updateFSM).
 * Returns true if the event was taken.
 */
static bool starHeld = false;

static bool _ui_fsmStarKey(const kbd_msg_t msg, bool *sync_rtx)
{
    if((msg.keys & KEY_STAR) && (msg.long_press == false))
    {
        starHeld = true;
        return true;
    }

    if((msg.keys & KEY_STAR) && msg.long_press)
    {
        if(starHeld == false)
            return true;

        starHeld = false;
#ifdef CONFIG_DEVMEM
        ui_state.last_main_state = state.ui_screen;
        devmemFromMain = true;
        _ui_openDevmemSave();
#endif
        return true;
    }

    if((msg.keys == 0) && starHeld)
    {
        // '*' released before the long press
        starHeld = false;
        ui_state.last_main_state = state.ui_screen;
        _ui_scanStart(sync_rtx);
        return true;
    }

    // Another key pressed meanwhile: '*' does nothing on its release
    if(msg.keys != 0)
        starHeld = false;

    return false;
}

void ui_updateFSM(bool *sync_rtx)
{
    _ui_testSignalTask(sync_rtx);

    _ui_scanTask(platform_getPttStatus(), sync_rtx);

    // Green LED heartbeat while the radio is idle, display on or off
    rtx_setLedHeartbeat(state.settings.standbyLedOff == 0);

#if defined(BOOTLOADER_ENTRY)
    // A host tool asked to switch to the bootloader: only that is handled
    if(_ui_fsmBootloaderAsk())
        return;
#endif

#if defined(CONFIG_USB_TEST)
    // A host tool asked for the test mode: only that is handled
    if(_ui_fsmUsbTestAsk())
        return;
#endif

    // Keep the cursor on an entry shown in the current mode, also right after
    // a menu opened on its first entry and that one is hidden: the next pass
    // (25 ms later) redraws it.
    _ui_menuFixSelection();

    // Check for events
    if(evQueue_wrPos == evQueue_rdPos) return;

    // Pop an event from the queue
    uint8_t newTail = (evQueue_rdPos + 1) % MAX_NUM_EVENTS;
    event_t event   = evQueue[evQueue_rdPos];
    evQueue_rdPos   = newTail;

    // There is some event to process, we need an UI redraw.
    // UI redraw request is cancelled if we're in standby mode with the
    // backlight off.
    redraw_needed = true;
    if(standby && !_ui_standbyScreenOn()) redraw_needed = false;

    // Check if battery has enough charge to operate.
    // Check is skipped if there is an ongoing transmission, since the voltage
    // drop caused by the RF PA power absorption causes spurious triggers of
    // the low battery alert.
    bool txOngoing = platform_getPttStatus();
#if !defined(PLATFORM_TTWRPLUS)
    if ((!state.emergency) && (!txOngoing) && (state.charge <= 0))
    {
#ifdef CONFIG_MESSAGES
        /* Leaving compose for the low-battery screen must release the compose
         * draft, keeping it allocated only while ui_screen == MESSAGES_COMPOSE. */
        if ((state.ui_screen == MESSAGES_COMPOSE) || ui_state.compose_picking)
            _ui_endCompose(&ui_state);
#endif
        state.ui_screen = LOW_BAT;
        if(event.type == EVENT_KBD && event.payload)
        {
            state.ui_screen = state.memMode ? MAIN_MEM : MAIN_VFO;
            state.emergency = true;
        }
        return;
    }
#endif // PLATFORM_TTWRPLUS

    // Unlatch and exit from macro menu on PTT press. The PTT lock set while
    // the menu was open is lifted too, otherwise this PTT press would not
    // transmit and the next one only after another key press.
    if(macro_latched && txOngoing)
    {
        macro_latched = false;
        macro_menu = false;

        if(((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
           && state.pttDisable)
        {
            state.pttDisable = false;
            *sync_rtx        = true;
        }
    }

    _ui_checkTxTimeout(txOngoing, sync_rtx);
    _ui_pttLeaveMenu(txOngoing, sync_rtx);

#ifdef CONFIG_M17
    _ui_m17CheckCommandDone(txOngoing, sync_rtx);
    _ui_m17CheckReflectorDone(txOngoing, sync_rtx);
#endif

    // Monitor ends when transmitting
    if(state.monitor && txOngoing)
    {
        state.monitor = false;
        *sync_rtx     = true;
    }

    // The function key 1750 Hz tone ends with the transmission, so that it is
    // not sent again at the next PTT press.
    if(f1ToneActive && !txOngoing)
    {
        f1ToneActive       = false;
        state.tone_enabled = false;
        *sync_rtx          = true;
    }

    long long now = getTick();
    // Process pressed keys
    if(event.type == EVENT_KBD)
    {
        kbd_msg_t msg;
        msg.value = event.payload;
        bool f1Handled = false;

        // Keys pressed since the previous keyboard event (rising edges)
        keyboard_t newKeys = msg.keys & ~kbdPrevKeys;
        kbdPrevKeys = msg.keys;

        // Any key ends a scan, and does nothing else
        if(scan.active && (msg.keys != 0))
        {
            _ui_scanStop();
            _ui_exitStandby(now);
            return;
        }
        enum vpQueueFlags queueFlags = vp_getVoiceLevelQueueFlags();
        // If we get out of standby, we ignore the kdb event
        // unless is the MONI key for the MACRO functions
        if (_ui_exitStandby(now) && !(msg.keys & KEY_MONI))
            return;
#ifdef CONFIG_DTMF
        // While transmitting in FM the keypad sends DTMF tones
        if (txOngoing && (state.channel.mode == OPMODE_FM)
            && ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
            && (ui_state.edit_mode == false))
        {
            if (_ui_fsmDtmf(msg, now))
                return;
        }
#endif
#ifdef CONFIG_MESSAGES
        // A key on the arrival notice of a new message opens or closes it
        if ((macro_menu == false) && ((msg.keys & KEY_MONI) == 0)
            && _ui_fsmMessageNotice(&ui_state, msg))
            return;
#endif
        // If MONI is pressed, activate MACRO functions
        bool moniPressed = msg.keys & KEY_MONI;
        bool moniDown    = newKeys & KEY_MONI;
        if(moniDown)
            moniHoldUsed = false;

        if(moniPressed || macro_latched)
        {
            macro_menu = true;

            if(state.settings.macroMenuLatch == 1)
            {
                // A new press of MONI releases the latch. Holding MONI on its
                // own latches the menu, unless a macro key was used or the
                // latch was released during this press.
                if (moniDown && macro_latched)
                {
                    macro_latched = false;
                    moniHoldUsed  = true;
                    vp_beep(BEEP_FUNCTION_LATCH_OFF, LONG_BEEP);
                }
                else if (moniPressed && msg.long_press && !macro_latched
                         && !moniHoldUsed && ((msg.keys & ~KEY_MONI) == 0))
                {
                    macro_latched = true;
                    vp_beep(BEEP_FUNCTION_LATCH_ON, LONG_BEEP);
                }
            }

            if(_ui_fsm_menuMacro(msg, newKeys, sync_rtx) && moniPressed)
                moniHoldUsed = true;

            return;
        }
        else
        {
            macro_menu = false;
        }
#ifdef CONFIG_M17
        // In M17 mode, holding the function key while turning the channel
        // knob steps through the destination list (broadcast, M17 contacts
        // from the codeplug, UNLINK, INFO, ECHO) instead of the channel.
        if ((msg.keys & KEY_F1) && (msg.keys & (KNOB_LEFT | KNOB_RIGHT))
            && (state.channel.mode == OPMODE_M17)
            && ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
            && (ui_state.edit_mode == false) && (ui_state.input_locked == false))
        {
            _ui_m17StepDest((msg.keys & KNOB_RIGHT) ? 1 : -1);
            _ui_m17ShowDest();
            *sync_rtx = true;
            vp_announceM17Info(NULL, false, queueFlags);
            return;
        }
        // In M17 mode, while a received station covers the destination, the
        // red key or the function key put it aside until the next
        // transmission, so that the destination can be seen and changed
        // (function key + knob, macro keys). The red key then keeps its usual
        // function again.
        if ((msg.keys & (KEY_ESC | KEY_F1))
            && ((msg.keys & (KNOB_LEFT | KNOB_RIGHT)) == 0)
            && (state.channel.mode == OPMODE_M17)
            && ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
            && (ui_state.edit_mode == false) && (ui_state.input_locked == false)
            && _ui_m17RxInfoShown())
        {
            _ui_m17DismissRxInfo();
            return;
        }
#endif
        // In FM mode, pressing the function key while PTT is already held
        // sends the 1750 Hz tone burst for as long as the key is held. Outside
        // of a transmission the key keeps its other functions.
        if ((msg.keys & KEY_F1) && (state.channel.mode == OPMODE_FM)
            && txOngoing
            && ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
            && (ui_state.edit_mode == false))
        {
            if(!state.tone_enabled)
            {
                state.tone_enabled = true;
                f1ToneActive       = true;
                *sync_rtx          = true;
            }
            return;
        }
        // In FM mode, with voice prompts off, holding the function key outside
        // of a transmission opens the squelch (monitor). With voice prompts on,
        // the key keeps repeating the prompts.
        if ((msg.keys & KEY_F1) && (state.channel.mode == OPMODE_FM)
            && (txOngoing == false)
            && ((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
            && (ui_state.edit_mode == false)
            && (state.settings.vpLevel <= vpBeep))
        {
            if(!state.monitor)
            {
                state.monitor = true;
                *sync_rtx     = true;
            }
            return;
        }
        if(state.monitor)
        {
            state.monitor = false;
            *sync_rtx     = true;
        }
#if defined(PLATFORM_TTWRPLUS)
        // T-TWR Plus has no KEY_MONI, using KEY_VOLDOWN long press instead
        if ((msg.keys & KEY_VOLDOWN) && msg.long_press)
        {
            macro_menu = true;
            macro_latched = true;
        }
#endif // PLA%FORM_TTWRPLUS

        if(state.tone_enabled && !(msg.keys & KEY_HASH))
        {
            state.tone_enabled = false;
            f1ToneActive       = false;
            *sync_rtx = true;
        }

        // Holding a key sends it once more as a long press. In the menus
        // that must not count as a second press of the key
        if(msg.long_press && _ui_menuDropLongPress(msg))
            return;

        int priorUIScreen = state.ui_screen;
        switch(state.ui_screen)
        {
            // VFO screen
            case MAIN_VFO:
            {
                // Enable Tx in MAIN_VFO mode
                if (state.pttDisable)
                {
                    state.pttDisable = false;
                    *sync_rtx = true;
                }

                // Break out of the FSM if the keypad is locked but allow the
                // use of the hash key in FM mode for the 1750Hz tone.
                bool skipLock =  (state.channel.mode == OPMODE_FM)
                              && (msg.keys == KEY_HASH);

                if ((ui_state.input_locked == true) && (skipLock == false))
                    break;

                if(ui_state.edit_mode)
                {
                    #ifdef CONFIG_M17
                    if(state.channel.mode == OPMODE_M17)
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.channel.m17_dest, ui_state.new_callsign, 10);
                            _ui_m17ShowDest();
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.channel.m17_dest, "", 1);
                            _ui_m17ShowDest();
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                    #endif
                }
                else
                {
                    if(_ui_fsmStarKey(msg, sync_rtx))
                    {
                        // Scan or Save Channel, see _ui_fsmStarKey
                    }
                    else if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu, on its first entry
                        ui_state.menu_selected = 0;
                        state.ui_screen = MENU_TOP;
                        // The selected item will be announced when the item is first selected.
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Save VFO channel
                        state.vfo_channel = state.channel;
                        // Read successful and channel is valid
                        if(_ui_fsm_loadNearest(state.channel_index, sync_rtx))
                        {
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                            // anounce the active channel name.
                            vp_announceChannelName(&state.channel,
                                                   _ui_channelNumber(),
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        #ifdef CONFIG_M17
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                            vp_announceM17Info(NULL,  ui_state.edit_mode,
                                               queueFlags);
                        }
                        else
                        #endif
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        // Increment TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency + freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency + freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency += freq_steps[state.step_index];
                            state.channel.tx_frequency += freq_steps[state.step_index];
                            _ui_vfoApplyAutoShift();
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        // Decrement TX and RX frequency of 12.5KHz
                        if(_ui_freq_check_limits(state.channel.rx_frequency - freq_steps[state.step_index]) &&
                           _ui_freq_check_limits(state.channel.tx_frequency - freq_steps[state.step_index]))
                        {
                            state.channel.rx_frequency -= freq_steps[state.step_index];
                            state.channel.tx_frequency -= freq_steps[state.step_index];
                            _ui_vfoApplyAutoShift();
                            *sync_rtx = true;
                            vp_announceFrequencies(state.channel.rx_frequency,
                                                   state.channel.tx_frequency,
                                                   queueFlags);
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                                vp_announceChannelSummary(&state.channel, 0,
                                                          state.bank, vpAllInfo);
                            else
                                vp_replayLastPrompt();
                            f1Handled = true;
                        }
                    }
                    else if(input_isNumberPressed(msg))
                    {
                        // Open Frequency input screen
                        state.ui_screen = MAIN_VFO_INPUT;
                        // Reset input position and selection
                        ui_state.input_position = 1;
                        ui_state.input_set = SET_RX;
                        // do not play  because we will also announce the number just entered.
                        vp_announceInputReceiveOrTransmit(false, vpqInit);
                        vp_queueInteger(input_getPressedNumber(msg));
                        vp_play();

                        ui_state.new_rx_frequency = 0;
                        ui_state.new_tx_frequency = 0;
                        // Save pressed number to calculare frequency and show in GUI
                        ui_state.input_number = input_getPressedNumber(msg);
                        // Calculate portion of the new frequency
                        ui_state.new_rx_frequency = _ui_freq_add_digit(ui_state.new_rx_frequency,
                                                                       ui_state.input_position,
                                                                       ui_state.input_number);
                    }
                }
            }
                break;
            // VFO frequency input screen
            case MAIN_VFO_INPUT:
                if(msg.keys & KEY_ENTER)
                {
                    _ui_fsm_confirmVFOInput(sync_rtx);
                }
                else if(msg.keys & KEY_ESC)
                {
                    // Cancel frequency input, return to VFO mode
                    state.ui_screen = MAIN_VFO;
                }
                else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN)
                {
                    if(ui_state.input_set == SET_RX)
                    {
                        ui_state.input_set = SET_TX;
                        ui_state.new_tx_frequency =
                            _ui_vfoShiftedTx(ui_state.new_rx_frequency);
                        vp_announceInputReceiveOrTransmit(true, queueFlags);
                    }
                    else if(ui_state.input_set == SET_TX)
                    {
                        ui_state.input_set = SET_RX;
                        vp_announceInputReceiveOrTransmit(false, queueFlags);
                    }
                    // Reset input position
                    ui_state.input_position = 0;
                }
                else if(input_isNumberPressed(msg))
                {
                    _ui_fsm_insertVFONumber(msg, sync_rtx);
                }
                break;
            // MEM screen
            case MAIN_MEM:
                // Enable Tx in MAIN_MEM mode
                if (state.pttDisable)
                {
                    state.pttDisable = false;
                    *sync_rtx = true;
                }
                if (ui_state.input_locked)
                    break;
                // M17 Destination callsign input
                if(ui_state.edit_mode)
                {
                    {
                        if(msg.keys & KEY_ENTER)
                        {
                            _ui_textInputConfirm(ui_state.new_callsign);
                            // Save selected dst ID and disable input mode
                            strncpy(state.channel.m17_dest, ui_state.new_callsign, 10);
                            _ui_m17ShowDest();
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_HASH)
                        {
                            // Save selected dst ID and disable input mode
                            strncpy(state.channel.m17_dest, "", 1);
                            _ui_m17ShowDest();
                            ui_state.edit_mode = false;
                            *sync_rtx = true;
                        }
                        else if(msg.keys & KEY_ESC)
                            // Discard selected dst ID and disable input mode
                            ui_state.edit_mode = false;
                        else if(msg.keys & KEY_F1)
                        {
                            if (state.settings.vpLevel > vpBeep)
                            {
                                // Quick press repeat vp, long press summary.
                                if (msg.long_press)
                                {
                                    vp_announceChannelSummary(
                                            &state.channel,
                                            _ui_channelNumber(),
                                            state.bank,
                                            vpAllInfo);
                                }
                                else
                                {
                                    vp_replayLastPrompt();
                                }

                                f1Handled = true;
                            }
                        }
                        else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            _ui_textInputDel(ui_state.new_callsign);
                        else if(input_isCharPressed(msg))
                            _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                        break;
                    }
                }
                else
                {
                    if(_ui_fsmStarKey(msg, sync_rtx))
                    {
                        // Scan or Save Channel, see _ui_fsmStarKey
                    }
                    else if(msg.keys & KEY_ENTER)
                    {
                        // Save current main state
                        ui_state.last_main_state = state.ui_screen;
                        // Open Menu, on its first entry
                        ui_state.menu_selected = 0;
                        state.ui_screen = MENU_TOP;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        // Restore VFO channel
                        state.channel = state.vfo_channel;
                        state.reverse = false;
                        // Update RTX configuration
                        *sync_rtx = true;
                        // Switch to VFO screen
                        state.ui_screen = MAIN_VFO;
                    }
                    else if(msg.keys & KEY_HASH)
                    {
                        // Only enter edit mode when using M17
                        if(state.channel.mode == OPMODE_M17)
                        {
                            // Enable dst ID input
                            ui_state.edit_mode = true;
                            // Reset text input variables
                            _ui_textInputReset(ui_state.new_callsign,
                                    sizeof(ui_state.new_callsign));
                        }
                        else
                        {
                            if(!state.tone_enabled)
                            {
                                state.tone_enabled = true;
                                *sync_rtx = true;
                            }
                        }
                    }
                    else if(msg.keys & KEY_F1)
                    {
                        if (state.settings.vpLevel > vpBeep)
                        {// quick press repeat vp, long press summary.
                            if (msg.long_press)
                            {
                                vp_announceChannelSummary(&state.channel,
                                                          _ui_channelNumber(),
                                                          state.bank, vpAllInfo);
                            }
                            else
                            {
                                vp_replayLastPrompt();
                            }

                            f1Handled = true;
                        }
                    }
                    else if(msg.keys & KEY_UP || msg.keys & KNOB_RIGHT)
                    {
                        _ui_fsm_stepChannel(1, sync_rtx);
                        vp_announceChannelName(&state.channel,
                                               _ui_channelNumber(),
                                               queueFlags);
                    }
                    else if(msg.keys & KEY_DOWN || msg.keys & KNOB_LEFT)
                    {
                        _ui_fsm_stepChannel(-1, sync_rtx);
                        vp_announceChannelName(&state.channel,
                                               _ui_channelNumber(),
                                               queueFlags);
                    }
                }
                break;
            // Top menu screen
            case MENU_TOP:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(menu_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(menu_num);
                else if(msg.keys & KEY_ENTER)
                {
                    switch(ui_state.menu_selected)
                    {
                        case M_CHANNEL_SETUP:
                            state.ui_screen = MENU_CHANNEL_SETUP;
                            break;
                        case M_SCAN:
                            if(_ui_scanStart(sync_rtx))
                                state.ui_screen = ui_state.last_main_state;
                            break;
#ifdef CONFIG_M17
                        case M_LAST_HEARD:
                            state.ui_screen = MENU_LAST_HEARD;
                            lastHeardDetail = false;
                            break;
#endif
                        case M_BANK:
                            _ui_countBanks();
                            state.ui_screen = MENU_BANK;
                            break;
                        case M_CHANNEL:
                            _ui_buildChannelList();
                            state.ui_screen = MENU_CHANNEL;
                            break;
                        case M_CONTACTS:
                            state.ui_screen = MENU_CONTACTS;
                            break;
#ifdef CONFIG_DEVMEM
                        case M_SAVE_MEM:
                            // Opens on the slot in use or the first free one
                            devmemFromMain = false;
                            _ui_openDevmemSave();
                            return;
#endif
#ifdef CONFIG_GPS
                        case M_GPS:
                            state.ui_screen = MENU_GPS;
                            break;
#endif
#ifdef CONFIG_MESSAGES
                        case M_MESSAGES:
                            ui_state.msg_popup = 0; // PTT may have left one
                            state.ui_screen = MESSAGES_LIST;
                            break;
#endif
                        case M_SETTINGS:
                            state.ui_screen = MENU_SETTINGS;
                            break;
                        case M_INFO:
                            state.ui_screen = MENU_INFO;
                            break;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(ui_state.last_main_state);
                break;
            // Zone menu screen
            case MENU_BANK:
            // Channel menu screen
            case MENU_CHANNEL:
            // Contacts menu screen
            case MENU_CONTACTS:
#ifdef CONFIG_M17
                if(state.ui_screen == MENU_CONTACTS)
                {
                    _ui_fsmDestinations(msg, sync_rtx);
                    break;
                }
#endif
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    // Using 1 as parameter disables menu wrap around
                    _ui_menuUp(1);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                {
                    if(state.ui_screen == MENU_BANK)
                    {
                        // menu_selected is 0-based
                        // bank 0 means "All Channel" mode
                        // banks (1, n) are mapped to banks (0, n-1)
                        // n + 1 is the device memory
                        if(ui_state.menu_selected < _ui_bankListLast())
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CHANNEL)
                    {
                        if((ui_state.menu_selected + 1) < chListCount)
                            ui_state.menu_selected += 1;
                    }
                    else if(state.ui_screen == MENU_CONTACTS)
                    {
                        contact_t contact;
                        if(cps_readContact(&contact, ui_state.menu_selected + 1) != -1)
                            ui_state.menu_selected += 1;
                    }
                }
                else if(msg.keys & KEY_ENTER)
                {
#ifdef CONFIG_DEVMEM
                    if((state.ui_screen == MENU_BANK)
                       && (ui_state.menu_selected == (bankCount + 1)))
                    {
                        _ui_fsm_openDevmem(sync_rtx);
                    }
                    else
#endif
                    if(state.ui_screen == MENU_BANK)
                    {
                        const bool     prevEnabled = state.bank_enabled;
                        const uint16_t prevBank    = state.bank;
                        bankHdr_t newbank;
                        int result = 0;
                        // If "All channels" is selected, load default bank
                        if(ui_state.menu_selected == 0)
                            state.bank_enabled = false;
                        else
                        {
                            state.bank_enabled = true;
                            result = cps_readBankHeader(&newbank, ui_state.menu_selected - 1);
                        }
                        if(result != -1)
                        {
                            state.bank = ui_state.menu_selected - 1;
                            // If we were in VFO mode, save VFO channel
                            if(ui_state.last_main_state == MAIN_VFO)
                                state.vfo_channel = state.channel;
                            // Load the first channel that can be used and
                            // switch to MEM screen
                            if(_ui_fsm_loadNearest(0, sync_rtx))
                                state.ui_screen = MAIN_MEM;
                            else
                                result = -1;
                        }
                        // No usable channel there: stay where we were
                        if(result == -1)
                        {
                            state.bank_enabled = prevEnabled;
                            state.bank         = prevBank;
                        }
                    }
                    if(state.ui_screen == MENU_CHANNEL)
                    {
                        // If we were in VFO mode, save VFO channel
                        if(ui_state.last_main_state == MAIN_VFO)
                            state.vfo_channel = state.channel;
                        if(ui_state.menu_selected < chListCount)
                        {
                            _ui_fsm_loadChannel(chList[ui_state.menu_selected],
                                                sync_rtx);
                            // Switch to MEM screen
                            state.ui_screen = MAIN_MEM;
                        }
                    }
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#ifdef CONFIG_GPS
            // GPS menu screen
            case MENU_GPS:
                if ((msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                {// quick press repeat vp, long press summary.
                    if (msg.long_press)
                        vp_announceGPSInfo(vpGPSAll);
                    else
                        vp_replayLastPrompt();
                    f1Handled = true;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
#endif
            // Settings menu screen
            case MENU_SETTINGS:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(ui_state.menu_selected)
                    {
                        case S_DISPLAY:
                            state.ui_screen = SETTINGS_DISPLAY;
                            break;
#ifdef CONFIG_RTC
                        case S_TIMEDATE:
                            state.ui_screen = SETTINGS_TIMEDATE;
                            break;
#endif
#ifdef CONFIG_GPS
                        case S_GPS:
                            state.ui_screen = SETTINGS_GPS;
                            break;
#endif
                        case S_RADIO:
                            state.ui_screen = SETTINGS_RADIO;
                            break;
#ifdef CONFIG_AUDIO_MENU
                        case S_AUDIO:
                            state.ui_screen = SETTINGS_AUDIO;
                            break;
#endif
#ifdef CONFIG_M17
                        case S_M17:
                            state.ui_screen = SETTINGS_M17;
                            break;
#endif
#ifdef CONFIG_DTMF
                        case S_FM:
                            state.ui_screen = SETTINGS_FM;
                            break;
#endif
                        case S_ACCESSIBILITY:
                            state.ui_screen = SETTINGS_ACCESSIBILITY;
                            break;
// Backup & Restore runs from qRTX over USB; the menu entry is optional
#ifdef CONFIG_EFLASH_BACKUP_MENU
                        case S_BACKUP_RESTORE:
                            state.ui_screen = MENU_BACKUP_RESTORE;
                            break;
#endif
                        case S_RESET2DEFAULTS:
                            state.ui_screen = SETTINGS_RESET2DEFAULTS;
                            break;
                        default:
                            state.ui_screen = MENU_SETTINGS;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Flash backup and restore menu screen
            case MENU_BACKUP_RESTORE:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(backup_restore_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(backup_restore_num);
                else if(msg.keys & KEY_ENTER)
                {

                    switch(ui_state.menu_selected)
                    {
                        case BR_BACKUP:
                            state.ui_screen = MENU_BACKUP;
                            break;
                        case BR_RESTORE:
                            state.ui_screen = MENU_RESTORE;
                            break;
                        default:
                            state.ui_screen = MENU_BACKUP_RESTORE;
                    }
                    // Reset menu selection
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            case MENU_BACKUP:
            case MENU_RESTORE:
                if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            // Info menu screen
            case MENU_INFO:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(info_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(info_num);
                else if((msg.keys & KEY_ENTER)
                        && (ui_state.menu_selected == INFO_TEST_PAGE))
                {
                    state.ui_screen        = MENU_TEST_PAGE;
                    ui_state.menu_selected = 0;
                }
                else if((msg.keys & KEY_ENTER)
                        && (ui_state.menu_selected == INFO_ABOUT))
                {
                    state.ui_screen        = MENU_ABOUT;
                    ui_state.menu_selected = 0;
#ifdef CONFIG_M17_CHIP_MIC
                    ui_state.about_code      = 0;
                    ui_state.about_mic_shown = false;
#endif
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_TOP);
                break;
            // Info > Test Page, back to its entry in Info
            case MENU_TEST_PAGE:
            {
                // A settings list whose only value is the test signal
                int8_t dir = _ui_menuValueStep(msg);
#ifndef CONFIG_UI_KNOB_VALUE
                // Green steps on without edit mode, as before
                if((dir == 0) && (msg.keys & KEY_ENTER))
                    dir = 1;
#endif
                if(dir != 0)
                {
                    if(ui_state.menu_selected == TP_TEST_SIGNAL)
                        _ui_stepTestSignal(dir, sync_rtx);
                }
                else if(_ui_menuListKeys(msg, test_page_num))
                {
                }
                else if(msg.keys & KEY_ESC)
                {
                    state.ui_screen        = MENU_INFO;
                    ui_state.menu_selected = INFO_TEST_PAGE;
                }
            }
                break;
            // About screen, scroll without rollover
            case MENU_ABOUT:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                {
                    if(ui_state.menu_selected > 0)
                        ui_state.menu_selected -= 1;
                }
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    ui_state.menu_selected += 1;
                else if(msg.keys & KEY_ESC)
                {
                    // Back to its entry in Info
                    state.ui_screen        = MENU_INFO;
                    ui_state.menu_selected = INFO_ABOUT;
                    vp_playMenuBeepIfNeeded(true);
                }
#ifdef CONFIG_M17_CHIP_MIC
                else if(input_isNumberPressed(msg) && (msg.long_press == false))
                    _ui_aboutCode(input_getPressedNumber(msg), sync_rtx);
#endif
                break;
#ifdef CONFIG_RTC
            // Time&Date settings screen
            case SETTINGS_TIMEDATE:
            {
                // The time zone, in half hours, is set here: the time shown
                // follows it
                int8_t dir = _ui_timeZoneStep(msg);
                if(dir != 0)
                {
                    int tz = state.settings.utc_timezone + dir;
                    if((tz >= -24) && (tz <= 28))
                        state.settings.utc_timezone = tz;
                    vp_announceTimeZone(state.settings.utc_timezone, queueFlags);
                }
                else if(msg.keys & KEY_ENTER)
                {
                    // Switch to set Time&Date mode
                    state.ui_screen = SETTINGS_TIMEDATE_SET;
                    // Reset input position and selection
                    ui_state.input_position = 0;
                    memset(&ui_state.new_timedate, 0, sizeof(datetime_t));
                    vp_announceBuffer(&currentLanguage->timeAndDate,
                                      true, false, "dd/mm/yy");
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
            }
                break;
            // Time&Date settings screen, edit mode
            case SETTINGS_TIMEDATE_SET:
                if(msg.keys & KEY_ENTER)
                {
                    // Save time only if all digits have been inserted
                    if(ui_state.input_position < TIMEDATE_DIGITS)
                        break;
                    // Return to Time&Date menu, saving values
                    // NOTE: The user inserted a local time, we must save an UTC time
                    datetime_t utc_time = localTimeToUtc(ui_state.new_timedate,
                                                         state.settings.utc_timezone);
                    platform_setTime(utc_time);
                    state.time = utc_time;
                    state.timeValid = true;
                    vp_announceSettingsTimeDate();
                    state.ui_screen = SETTINGS_TIMEDATE;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(SETTINGS_TIMEDATE);
                else if(input_isNumberPressed(msg))
                {
                    // Discard excess digits
                    if(ui_state.input_position > TIMEDATE_DIGITS)
                        break;
                    ui_state.input_position += 1;
                    ui_state.input_number = input_getPressedNumber(msg);
                    _ui_timedate_add_digit(&ui_state.new_timedate, ui_state.input_position,
                                            ui_state.input_number);
                }
                break;
#endif
            case SETTINGS_DISPLAY:
            {
                int8_t dir = _ui_menuValueStep(msg);
                if(dir != 0)
                {
                    switch(ui_state.menu_selected)
                    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
                        case D_BRIGHTNESS:
                            _ui_changeBrightness(5 * dir);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.brightness);
                            break;
                        case D_STANDBY:
                            _ui_changeStandbyBrightness(5 * dir);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.standbyBright);
                            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
                        case D_CONTRAST:
                            _ui_changeContrast(4 * dir);
                            vp_announceSettingsInt(&currentLanguage->brightness, queueFlags,
                                                   state.settings.contrast);
                            break;
#endif
                        case D_TIMER:
                            _ui_changeTimer(dir);
                            vp_announceDisplayTimer();
                            break;
                        case D_STANDBY_LED:
                            state.settings.standbyLedOff = !state.settings.standbyLedOff;
                            break;
                        case D_BATTERY:
                            _ui_changeBatteryDisplay(dir);
                            break;
                        default:
                            break;
                    }
                }
                else if(_ui_menuListKeys(msg, display_num))
                {
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
            }
                break;
#ifdef CONFIG_GPS
            case SETTINGS_GPS:
                if(_ui_menuValueStep(msg) != 0)
                {
                    switch(ui_state.menu_selected)
                    {
                        case G_ENABLED:
                            if(state.settings.gps_enabled)
                                state.settings.gps_enabled = 0;
                            else
                                state.settings.gps_enabled = 1;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsEnabled,
                                                           queueFlags,
                                                           state.settings.gps_enabled);
                            break;
#ifdef CONFIG_RTC
                        case G_SET_TIME:
                            state.settings.gpsSetTime = !state.settings.gpsSetTime;
                            vp_announceSettingsOnOffToggle(&currentLanguage->gpsSetTime,
                                                           queueFlags,
                                                           state.settings.gpsSetTime);
                            break;
#endif
                        default:
                            break;
                    }
                }
                else if(_ui_menuListKeys(msg, settings_gps_num))
                {
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
#endif
            // Radio Settings
            case SETTINGS_RADIO:
            {
                int8_t dir = _ui_menuValueStep(msg);
                if(dir != 0)
                {
                    switch(ui_state.menu_selected)
                    {
                        case R_STEP:
                            // Cycle over the available frequency steps, the
                            // step chosen is kept over a power cycle
                            state.step_index = _ui_wrapStep(state.step_index, dir,
                                                            n_freq_steps);
                            state.settings.vfoStep = state.step_index + 1;
                            break;
                        case R_AUTO_SHIFT:
                            state.settings.autoShift = _ui_wrapStep(state.settings.autoShift, dir, 4);
                            // A newly chosen band plan applies to the VFO
                            // frequency right away
                            if(ui_state.last_main_state == MAIN_VFO)
                            {
                                _ui_vfoApplyAutoShift();
                                *sync_rtx = true;
                            }
                            break;
                        case R_TX_TIMEOUT:
                            state.settings.txTimeout = _ui_wrapStep(state.settings.txTimeout, dir, 8);
                            break;
                    }
                }
                else if(_ui_menuListKeys(msg, settings_radio_num))
                {
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
            }
                break;
            // Settings of the channel in use
            case MENU_CHANNEL_SETUP:
                _ui_fsmChannelSetup(msg, sync_rtx, &f1Handled);
                break;
#ifdef CONFIG_DEVMEM
            case MENU_DEVMEM_SAVE:
                _ui_fsmDevmemSave(msg);
                break;
#endif
#ifdef CONFIG_M17
            // Recently heard M17 stations: green key sets the destination,
            // holding it saves the station
            case MENU_LAST_HEARD:
                _ui_fsmLastHeard(msg, sync_rtx);
                break;
#endif
#ifdef CONFIG_M17
            // M17 Settings
            case SETTINGS_M17:
                // Callsign, locator and meta text are text inputs, open with
                // green; the other entries are values (settings list)
                if(ui_state.edit_mode && _ui_m17TextEntry(ui_state.menu_selected))
                {
                    switch (ui_state.menu_selected)
                    {
                        case M17_CALLSIGN:
                            // Handle text input for M17 callsign
                            if(msg.keys & KEY_ENTER)
                            {
                                _ui_textInputConfirm(ui_state.new_callsign);
                                // Save selected callsign and disable input mode
                                strncpy(state.settings.callsign, ui_state.new_callsign, 10);
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_ESC)
                            {
                                // Discard selected callsign and disable input mode
                                ui_state.edit_mode = false;
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  false, true, state.settings.callsign);
                            }
                            else if(msg.keys & KEY_UP || msg.keys & KEY_DOWN ||
                                     msg.keys & KEY_LEFT || msg.keys & KEY_RIGHT)
                            {
                                _ui_textInputDel(ui_state.new_callsign);
                            }
                            else if(input_isCharPressed(msg))
                            {
                                _ui_textInputKeypad(ui_state.new_callsign, 9, msg, true);
                            }
                            else if (msg.long_press && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
                            {
                                vp_announceBuffer(&currentLanguage->callsign,
                                                  true, true, ui_state.new_callsign);
                                f1Handled=true;
                            }
                            break;
                        case M17_LOCATOR:
                            _ui_fsmLocatorEdit(msg);
                            break;
                        case M17_METATEXT:
                            _ui_fsmMetaTextEdit(msg, &f1Handled);
                            if(ui_state.edit_mode == false)
                                *sync_rtx = true;
                            break;
                    }
                }
                else if(_ui_menuValueStep(msg) != 0)
                {
                    if(ui_state.menu_selected == M17_CAN_RX)
                        state.settings.m17_can_rx = !state.settings.m17_can_rx;
                    else if(ui_state.menu_selected == M17_SEND_LOCATOR)
                        state.settings.m17SendLocator = !state.settings.m17SendLocator;
                    else if(ui_state.menu_selected == M17_REFL_DEST)
                        state.settings.m17KeepReflDest = !state.settings.m17KeepReflDest;
                }
                else if((msg.keys & KEY_ENTER) && _ui_m17TextEntry(ui_state.menu_selected))
                {
                    // Enable edit mode
                    ui_state.edit_mode = true;

                    // If callsign input, reset text input variables
                    if(ui_state.menu_selected == M17_CALLSIGN)
                    {
                        _ui_textInputReset(ui_state.new_callsign,
                                sizeof(ui_state.new_callsign));
                        vp_announceBuffer(&currentLanguage->callsign,
                                        true, true, ui_state.new_callsign);
                    }
                    // Locator input starts empty, like the callsign
                    if(ui_state.menu_selected == M17_LOCATOR)
                    {
                        _ui_textInputReset(ui_state.new_callsign,
                                sizeof(ui_state.new_callsign));
                    }
                    if(ui_state.menu_selected == M17_METATEXT)
                    {
                        ui_state.edit_meta_text = true;
                        _ui_textInputReset(ui_state.new_meta_text,
                                           sizeof(ui_state.new_meta_text));
                        vp_announceBuffer(&currentLanguage->metaText,
                                          true, true, ui_state.new_meta_text);
                    }
                }
                else if(_ui_menuListKeys(msg, settings_m17_num))
                {
                }
                else if(msg.keys & KEY_ESC)
                {
                    *sync_rtx = true;
                    _ui_menuBack(MENU_SETTINGS);
                }
                break;
#endif
#ifdef CONFIG_DTMF
            case SETTINGS_FM:
            {
                // The DTMF memories are text inputs, open with green; the tail
                // elimination is a value (settings list)
                const bool text = (ui_state.menu_selected >= FM_DTMF_MEM1);
                if (ui_state.edit_mode && text)
                {
                    if (msg.keys & KEY_ESC)
                        ui_state.edit_mode = false;
                    else
                        _ui_fsmDtmfEdit(msg);
                    break;
                }

                int8_t dir = _ui_menuValueStep(msg);
                if (dir != 0)
                {
#ifdef CONFIG_CTCSS_TAIL
                    if (ui_state.menu_selected == FM_CTCSS_TAIL)
                    {
                        state.settings.ctcssTail =
                            _ui_wrapStep(state.settings.ctcssTail, dir, 4);
                        // RX tail detection is set up when RX starts
                        *sync_rtx = true;
                    }
#endif
                }
                else if ((msg.keys & KEY_ENTER) && text)
                {
                    uint8_t mem = ui_state.menu_selected - FM_DTMF_MEM1;
                    strcpy(ui_state.new_dtmf, state.settings.dtmfMem[mem]);
                    ui_state.edit_mode = true;
                }
                else if (_ui_menuListKeys(msg, settings_fm_num))
                {
                }
                else if (msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
            }
                break;
#endif
#ifdef CONFIG_AUDIO_MENU
            // Settings > Audio: Microphone and Speaker
            case SETTINGS_AUDIO:
                if(msg.keys & KEY_UP || msg.keys & KNOB_LEFT)
                    _ui_menuUp(settings_audio_num);
                else if(msg.keys & KEY_DOWN || msg.keys & KNOB_RIGHT)
                    _ui_menuDown(settings_audio_num);
                else if(msg.keys & KEY_ENTER)
                {
                    state.ui_screen = (ui_state.menu_selected == AU_MIC) ?
                                      SETTINGS_AUDIO_MIC : SETTINGS_AUDIO_SPK;
                    ui_state.menu_selected = 0;
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
                break;
            case SETTINGS_AUDIO_MIC:
                _ui_fsmAudioList(msg, true, sync_rtx);
                break;
            case SETTINGS_AUDIO_SPK:
                _ui_fsmAudioList(msg, false, sync_rtx);
                break;
#endif

            case SETTINGS_ACCESSIBILITY:
            {
                int8_t dir = _ui_menuValueStep(msg);
                if(dir != 0)
                {
                    switch(ui_state.menu_selected)
                    {
                        case A_MACRO_LATCH:
                            _ui_changeMacroLatch(!state.settings.macroMenuLatch);
                            break;
                        case A_LEVEL:
                            _ui_changeVoiceLevel(dir);
                            break;
                        case A_PHONETIC:
                            _ui_changePhoneticSpell(!state.settings.vpPhoneticSpell);
                            break;
                        default:
                            break;
                    }
                }
                else if(_ui_menuListKeys(msg, settings_accessibility_num))
                {
                }
                else if(msg.keys & KEY_ESC)
                    _ui_menuBack(MENU_SETTINGS);
            }
                break;
            case SETTINGS_RESET2DEFAULTS:
                if(! ui_state.edit_mode){
                    //require a confirmation ENTER, then another
                    //edit_mode is slightly misused to allow for this
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = true;
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        _ui_menuBack(MENU_SETTINGS);
                    }
                } else {
                    if(msg.keys & KEY_ENTER)
                    {
                        ui_state.edit_mode = false;
                        state_resetSettingsAndVfo();
                        _ui_menuBack(MENU_SETTINGS);
                    }
                    else if(msg.keys & KEY_ESC)
                    {
                        ui_state.edit_mode = false;
                        _ui_menuBack(MENU_SETTINGS);
                    }
                }
                break;
#ifdef CONFIG_MESSAGES
            // Messages inbox list, detail view and compose form
            case MESSAGES_LIST:
                _ui_fsmMessagesList(&ui_state, msg);
                break;
            case MESSAGES_DETAIL:
                _ui_fsmMessagesDetail(&ui_state, msg);
                break;
            case MESSAGES_COMPOSE:
                _ui_fsmMessagesCompose(&ui_state, msg);
                break;
            case MESSAGES_TEMPLATES:
                _ui_fsmMessagesTemplates(&ui_state, msg);
                break;
#endif
        }

        // Enable Tx only if in MAIN_VFO or MAIN_MEM states
        bool inMemOrVfo = (state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM);
        if ((macro_menu == true) || ((inMemOrVfo == false) && (state.pttDisable == false)))
        {
            state.pttDisable = true;
            *sync_rtx = true;
        }
        if (!f1Handled && (msg.keys & KEY_F1) && (state.settings.vpLevel > vpBeep))
        {
            vp_replayLastPrompt();
        }
        else if ((priorUIScreen!=state.ui_screen) && state.settings.vpLevel > vpLow)
        {
            // When we switch to VFO or Channel screen, we need to announce it.
            // Likewise for information screens.
            // All other cases are handled as needed.
            vp_announceScreen(state.ui_screen);
        }
        // generic beep for any keydown if beep is enabled.
        // At vp levels higher than beep, keys will generate voice so no need
        // to beep or you'll get an unwanted click.
        if ((msg.keys &0xffff) && (state.settings.vpLevel == vpBeep))
            vp_beep(BEEP_KEY_GENERIC, SHORT_BEEP);
        // If we exit and re-enter the same menu, we want to ensure it speaks.
        if (msg.keys & KEY_ESC)
            _ui_reset_menu_anouncement_tracking();
    }
    else if(event.type == EVENT_STATUS)
    {
#ifdef CONFIG_M17
        _ui_lastHeardUpdate(&ui_state);
#endif
#ifdef CONFIG_GPS
        if ((state.ui_screen == MENU_GPS) &&
            (!vp_isPlaying()) &&
            (state.settings.vpLevel > vpLow) &&
            (!txOngoing && !rtx_rxSquelchOpen()))
        {// automatically read speed and direction changes only!
            enum vpGPSInfoFlags whatChanged = GetGPSDirectionOrSpeedChanged();
            if (whatChanged != vpGPSNone)
                vp_announceGPSInfo(whatChanged);
        }
#endif //            CONFIG_GPS

        // Only a real movement of the volume knob counts as user activity:
        // the reading jitters by a few counts and would otherwise keep the
        // display from ever entering standby.
        static uint8_t activityVolume = 0;
        bool volumeMoved = abs((int) state.volume - (int) activityVolume) > 3;
        if (volumeMoved)
            activityVolume = state.volume;

        if (txOngoing || rtx_rxSquelchOpen() || volumeMoved)
        {
            _ui_exitStandby(now);
            return;
        }

        if (_ui_checkStandby(now - last_event_tick))
        {
            _ui_enterStandby();
        }
    }
}

bool ui_updateGUI()
{
    if(redraw_needed == false)
        return false;

    if(!layout_ready)
    {
        _ui_calculateLayout(&layout);
        layout_ready = true;
    }
#if defined(BOOTLOADER_ENTRY)
    uint8_t bootReqState = eflash_bootloaderRequest();
    if(bootReqState != BOOTREQ_IDLE)
    {
        _ui_drawBootloaderAsk(bootReqState);
        redraw_needed = false;
        return true;
    }
#endif
#if defined(CONFIG_USB_TEST)
    if(usbTest_asking())
    {
        _ui_drawUsbTestAsk();
        redraw_needed = false;
        return true;
    }
#endif

    // Draw current GUI page
    switch(last_state.ui_screen)
    {
        // VFO main screen
        case MAIN_VFO:
            _ui_drawMainVFO(&ui_state);
            break;
        // VFO frequency input screen
        case MAIN_VFO_INPUT:
            _ui_drawMainVFOInput(&ui_state);
            break;
        // MEM main screen
        case MAIN_MEM:
            _ui_drawMainMEM(&ui_state);
            break;
        // Top menu screen
        case MENU_TOP:
            _ui_drawMenuTop(&ui_state);
            break;
        // Settings of the channel in use
        case MENU_CHANNEL_SETUP:
            _ui_drawMenuChannelSetup(&ui_state);
            break;
#ifdef CONFIG_DEVMEM
        case MENU_DEVMEM_SAVE:
            _ui_drawMenuDevmemSave(&ui_state);
            break;
#endif
#ifdef CONFIG_M17
        // Recently heard M17 stations
        case MENU_LAST_HEARD:
            _ui_drawMenuLastHeard(&ui_state);
            break;
#endif
        // Zone menu screen
        case MENU_BANK:
            _ui_drawMenuBank(&ui_state);
            break;
        // Channel menu screen
        case MENU_CHANNEL:
            _ui_drawMenuChannel(&ui_state);
            break;
        // Contacts menu screen
        case MENU_CONTACTS:
            _ui_drawMenuContacts(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS menu screen
        case MENU_GPS:
            _ui_drawMenuGPS();
            break;
#endif
        // Settings menu screen
        case MENU_SETTINGS:
            _ui_drawMenuSettings(&ui_state);
            break;
        // Flash backup and restore screen
        case MENU_BACKUP_RESTORE:
            _ui_drawMenuBackupRestore(&ui_state);
            break;
        // Flash backup screen
        case MENU_BACKUP:
            _ui_drawMenuBackup(&ui_state);
            break;
        // Flash restore screen
        case MENU_RESTORE:
            _ui_drawMenuRestore(&ui_state);
            break;
        // Info menu screen
        case MENU_INFO:
            _ui_drawMenuInfo(&ui_state);
            break;
        // Info > Test Page
        case MENU_TEST_PAGE:
            _ui_drawMenuTestPage(&ui_state);
            break;
        // About menu screen
        case MENU_ABOUT:
            _ui_drawMenuAbout(&ui_state);
            break;
#ifdef CONFIG_RTC
        // Time&Date settings screen
        case SETTINGS_TIMEDATE:
            _ui_drawSettingsTimeDate();
            break;
        // Time&Date settings screen, edit mode
        case SETTINGS_TIMEDATE_SET:
            _ui_drawSettingsTimeDateSet(&ui_state);
            break;
#endif
        // Display settings screen
        case SETTINGS_DISPLAY:
            _ui_drawSettingsDisplay(&ui_state);
            break;
#ifdef CONFIG_GPS
        // GPS settings screen
        case SETTINGS_GPS:
            _ui_drawSettingsGPS(&ui_state);
            break;
#endif
#ifdef CONFIG_M17
        // M17 settings screen
        case SETTINGS_M17:
            _ui_drawSettingsM17(&ui_state);
            break;
#endif
#ifdef CONFIG_DTMF
        // FM settings screen
        case SETTINGS_FM:
            _ui_drawSettingsFM(&ui_state);
            break;
#endif
#ifdef CONFIG_AUDIO_MENU
        // Audio settings screens
        case SETTINGS_AUDIO:
        case SETTINGS_AUDIO_MIC:
        case SETTINGS_AUDIO_SPK:
            _ui_drawSettingsAudio(&ui_state);
            break;
#endif
        case SETTINGS_ACCESSIBILITY:
            _ui_drawSettingsAccessibility(&ui_state);
            break;
        // Screen to support resetting Settings and VFO to defaults
        case SETTINGS_RESET2DEFAULTS:
            _ui_drawSettingsReset2Defaults(&ui_state);
            break;
        // Screen to set frequency offset and step
        case SETTINGS_RADIO:
            _ui_drawSettingsRadio(&ui_state);
            break;
        // Low battery screen
        case LOW_BAT:
            _ui_drawLowBatteryScreen();
            break;
#ifdef CONFIG_MESSAGES
        // Messages inbox list view
        case MESSAGES_LIST:
            _ui_drawMessagesList(&ui_state);
            break;
        // Messages detail view
        case MESSAGES_DETAIL:
            _ui_drawMessagesDetail(&ui_state);
            break;
        // Messages compose screen
        case MESSAGES_COMPOSE:
            _ui_drawMessagesCompose(&ui_state);
            break;
        // Message template list
        case MESSAGES_TEMPLATES:
            _ui_drawMessagesTemplates(&ui_state);
            break;
#endif
    }

#ifdef CONFIG_MESSAGES
    // Arrival notice of a new message over the main screens
    if(((state.ui_screen == MAIN_VFO) || (state.ui_screen == MAIN_MEM))
       && (macro_menu == false))
        _ui_drawMessageNotice(&ui_state);
#endif

    // If MACRO menu is active draw it
    if(macro_menu)
    {
        _ui_drawDarkOverlay();
        _ui_drawMacroMenu(&ui_state);
    }

    redraw_needed = false;
    return true;
}

bool ui_pushEvent(const uint8_t type, const uint32_t data)
{
    uint8_t newHead = (evQueue_wrPos + 1) % MAX_NUM_EVENTS;

    // Queue is full
    if(newHead == evQueue_rdPos) return false;

    // Preserve atomicity when writing the new element into the queue.
    event_t event;
    event.type    = type;
    event.payload = data;

    evQueue[evQueue_wrPos] = event;
    evQueue_wrPos = newHead;

    return true;
}

void ui_terminate()
{
}
