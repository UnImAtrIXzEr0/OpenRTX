/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <inttypes.h>
#include "core/utils.h"
#include "core/audio_codec.h"
#include "ui/ui_default.h"
#include "interfaces/nvmem.h"
#include "interfaces/cps_io.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "core/memory_profiling.h"
#include "ui/ui_strings.h"
#include "core/voicePromptUtils.h"
#include "core/position.h"
#include "rtx/rtx.h"
#ifdef CONFIG_RSSI_MEASURE
#include "interfaces/radio.h"
#endif
#ifdef CONFIG_DEVMEM
#include "core/devmem.h"
#endif
#include "core/lastheard.h"
#include "core/datetime.h"

#ifdef PLATFORM_TTWRPLUS
#include "drivers/baseband/SA8x8.h"
#endif

/* UI main screen helper functions, their implementation is in "ui_main.c" */
extern void _ui_drawMainBottom();
extern void _ui_formatPower(char *buf, size_t len, uint32_t mW);
extern const char* _ui_getToneEnabledString(bool tone_tx_enable,
                            bool tone_rx_enable, bool use_abbreviation);

static char priorSelectedMenuName[MAX_ENTRY_LEN] = "\0";
static char priorSelectedMenuValue[MAX_ENTRY_LEN] = "\0";
static bool priorEditMode = false;
static uint32_t lastValueUpdate=0;

const char *display_timer_values[] =
{
    "OFF",
    "5 s",
    "10 s",
    "15 s",
    "20 s",
    "25 s",
    "30 s",
    "1 min",
    "2 min",
    "3 min",
    "4 min",
    "5 min",
    "15 min",
    "30 min",
    "45 min",
    "1 hour"
};
void _ui_reset_menu_anouncement_tracking()
 {
     *priorSelectedMenuName='\0';
     *priorSelectedMenuValue='\0';
 }

static bool DidSelectedMenuItemChange(char* menuName, char* menuValue)
{
    // menu name can't be empty.
    if ((menuName == NULL) || (*menuName == '\0'))
        return false;

    // If value is supplied it can't be empty but it does not have to be supplied.
    if ((menuValue != NULL) && (*menuValue == '\0'))
        return false;

    if (strcmp(menuName, priorSelectedMenuName) != 0)
    {
        strcpy(priorSelectedMenuName, menuName);
        if (menuValue != NULL)
            strcpy(priorSelectedMenuValue, menuValue);
        else
            *priorSelectedMenuValue = '\0'; // reset it since we've changed menu item.

        return true;
    }

    if ((menuValue != NULL) && (strcmp(menuValue, priorSelectedMenuValue) != 0))
    {
        // avoid chatter when value changes rapidly!
    uint32_t now=getTick();

        uint32_t interval=now - lastValueUpdate;
        lastValueUpdate = now;
        if (interval < 1000)
            return false;
        strcpy(priorSelectedMenuValue, menuValue);
        return true;
    }

    return false;
}
/*
Normally we determine if we should say the word menu if a menu entry has no
associated value that can be changed.
There are some menus however with no associated value which are not submenus,
e.g. the entries under Channels, contacts, Info,
which are navigable but not modifyable.
*/
static bool ScreenContainsReadOnlyEntries(int menuScreen)
{
    switch (menuScreen)
    {
    case MENU_CHANNEL:
    case MENU_CONTACTS:
    case MENU_INFO:
    case MENU_TEST_PAGE:
        return true;
    }
    return false;
}

static void announceMenuItemIfNeeded(char* name, char* value, bool editMode)
{
    if (state.settings.vpLevel < vpLow)
        return;

    if ((name == NULL) || (*name == '\0'))
        return;

    if (DidSelectedMenuItemChange(name, value) == false)
        return;

    // Stop any prompt in progress and/or clear the buffer.
    vp_flush();

    vp_announceText(name, vpqDefault);
// We determine if we should say the word Menu as follows:
// The name has no  associated value ,
// i.e. does not represent a modifyable name/value pair.
// We're not in edit mode.
// The screen is navigable but entries  are readonly.
    if (!value && !editMode && !ScreenContainsReadOnlyEntries(state.ui_screen))
        vp_queueStringTableEntry(&currentLanguage->menu);

    if (editMode)
        vp_queuePrompt(PROMPT_EDIT);
    if ((value != NULL) && (*value != '\0'))
        vp_announceText(value, vpqDefault);

    vp_play();
}

/*
 * Menu colours. On colour screens the selected entry gets a dark bar with
 * yellow text instead of a bright white bar, easier on the eyes in the dark;
 * other entries are light grey. Monochrome screens keep the inverted bar.
 */
#ifdef CONFIG_PIX_FMT_RGB565
static const color_t menuText     = {200, 200, 200, 255};
static const color_t menuBar      = { 45,  45,  55, 255};
static const color_t menuSelText  = {250, 180,  19, 255};
static const color_t menuSelGrey  = {110, 110, 110, 255};
#else
#define menuText    color_white
#define menuBar     color_white
#define menuSelText color_black
#define menuSelGrey color_black
#endif

// Entries hidden in the current operating mode, see below
bool _ui_menuItemHidden(uint8_t screen, uint8_t item);
static uint8_t _ui_menuShownPos(uint8_t screen, uint8_t item);

void _ui_drawMenuList(uint8_t selected, int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index))
{
    point_t pos = layout.line1_pos;
    // Number of menu entries that fit in the screen height
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    // Entries hidden in the current mode are skipped, see _ui_menuItemHidden
    const uint8_t screen = last_state.ui_screen;
    uint8_t sel_pos = _ui_menuShownPos(screen, selected);
    uint8_t scroll  = 0;
    uint8_t shown   = 0;
    char entry_buf[MAX_ENTRY_LEN] = "";
    color_t text_color = color_white;
    // If selection is off the screen, scroll screen
    if(sel_pos >= entries_in_screen)
        scroll = sel_pos - entries_in_screen + 1;
    for(int item=0, result=0; (result == 0) && (pos.y < CONFIG_SCREEN_HEIGHT)
                              && (item < 256); item++)
    {
        if(_ui_menuItemHidden(screen, item))
            continue;
        if(shown++ < scroll)
            continue;
        // Call function pointer to get current menu entry string
        result = (*getCurrentEntry)(entry_buf, sizeof(entry_buf), item);
        if(result != -1)
        {
            text_color = menuText;
            if(item == selected)
            {
                text_color = menuSelText;
                // Draw rectangle under selected item, compensating for text height
                point_t rect_pos = {0, pos.y - layout.menu_h + 3};
                gfx_drawRect(rect_pos, CONFIG_SCREEN_WIDTH, layout.menu_h, menuBar, true);
                announceMenuItemIfNeeded(entry_buf, NULL, false);
            }
            gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, text_color, "%s",
                      entry_buf);
            pos.y += layout.menu_h;
        }
    }
}

/*
 * Make a menu value fit the room right of its label: first a smaller font,
 * then the value is shortened with "..", keeping its end while it is being
 * edited and its start otherwise. Returns the font to print it with.
 */
static fontSize_t _ui_fitMenuValue(const char *entry, char *value, size_t len,
                                   bool keepEnd)
{
    const uint16_t gap   = 6;
    uint16_t       width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    uint16_t       label = gfx_getTextWidth(layout.menu_font, entry) + gap;
    uint16_t       room  = (width > label) ? (width - label) : 0;
    fontSize_t     font  = layout.menu_font;

    if((value[0] == '\0') || (gfx_getTextWidth(font, value) <= room))
        return font;

    if(font > FONT_SIZE_6PT)
    {
        font = FONT_SIZE_6PT;
        if(gfx_getTextWidth(font, value) <= room)
            return font;
    }

    char   buf[MAX_ENTRY_LEN];
    size_t n = strlen(value);
    while(n > 0)
    {
        n--;
        if(keepEnd)
            sniprintf(buf, sizeof(buf), "..%s", value + strlen(value) - n);
        else
            sniprintf(buf, sizeof(buf), "%.*s..", (int) n, value);

        if(gfx_getTextWidth(font, buf) <= room)
            break;
    }

    sniprintf(value, len, "%s", buf);
    return font;
}

#ifdef CONFIG_UI_KNOB_VALUE
/*
 * Entries of the settings lists whose value the knob changes (see
 * _ui_menuValueStep in ui.c). Text inputs and lists without values are not.
 */
static bool _ui_knobChangesValue(uint8_t index)
{
    switch(last_state.ui_screen)
    {
        case MENU_CHANNEL_SETUP:
            return index != CH_OFFSET;
        case SETTINGS_DISPLAY:
        case SETTINGS_GPS:
        case SETTINGS_RADIO:
        case SETTINGS_AUDIO_MIC:
        case SETTINGS_AUDIO_SPK:
        case SETTINGS_ACCESSIBILITY:
            return true;
#ifdef CONFIG_M17
        case SETTINGS_M17:
            return (index == M17_SEND_LOCATOR) || (index == M17_CAN_RX)
                   || (index == M17_REFL_DEST);
#endif
        case MENU_TEST_PAGE:
            return index == TP_TEST_SIGNAL;
        default:
            return false;
    }
}
#endif

/*
 * Draw a menu list with values. Entries for which isDisabled returns true are
 * drawn in grey; isDisabled may be NULL.
 */
static void _ui_drawMenuListGreyed(ui_state_t* ui_state, uint8_t selected,
                                   int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index),
                                   int (*getCurrentValue)(char *buf, uint8_t max_len, uint8_t index),
                                   bool (*isDisabled)(uint8_t index))
{
    point_t pos = layout.line1_pos;
    // Number of menu entries that fit in the screen height
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    // Entries hidden in the current mode are skipped, see _ui_menuItemHidden
    const uint8_t screen = last_state.ui_screen;
    uint8_t sel_pos = _ui_menuShownPos(screen, selected);
    uint8_t scroll  = 0;
    uint8_t shown   = 0;
    char entry_buf[MAX_ENTRY_LEN] = "";
    char value_buf[MAX_ENTRY_LEN] = "";
    color_t text_color = color_white;
    // If selection is off the screen, scroll screen
    if(sel_pos >= entries_in_screen)
        scroll = sel_pos - entries_in_screen + 1;
    for(int index=0, result=0; (result == 0) && (pos.y < CONFIG_SCREEN_HEIGHT)
                               && (index < 256); index++)
    {
        if(_ui_menuItemHidden(screen, index))
            continue;
        if(shown++ < scroll)
            continue;
        // Call function pointer to get current menu entry string
        result = (*getCurrentEntry)(entry_buf, sizeof(entry_buf), index);
        // Call function pointer to get current entry value string
        result = (*getCurrentValue)(value_buf, sizeof(value_buf), index);
        if(result != -1)
        {
            const bool disabled = (isDisabled != NULL) && isDisabled(index);
            text_color = disabled ? color_grey : menuText;
            if(index == selected)
            {
                // Draw rectangle under selected item, compensating for text height
                // If we are in edit mode, draw a hollow rectangle
                text_color = disabled ? menuSelGrey : menuSelText;
                bool full_rect = true;
                color_t rect_color = menuBar;
                if(ui_state->edit_mode)
                {
                    text_color = color_white;
                    full_rect = false;
#ifdef CONFIG_PIX_FMT_RGB565
                    rect_color = menuSelText;
#endif
                }
                point_t rect_pos = {0, pos.y - layout.menu_h + 3};
                gfx_drawRect(rect_pos, CONFIG_SCREEN_WIDTH, layout.menu_h, rect_color, full_rect);
                bool editModeChanged = priorEditMode != ui_state->edit_mode;
                priorEditMode = ui_state->edit_mode;
                // force the menu item to be spoken  when the edit mode changes.
                // E.g. when pressing Enter on Display Brightness etc.
                if (editModeChanged)
                    priorSelectedMenuName[0]='\0';
                if (!ui_state->edit_mode || editModeChanged)
                {// If in edit mode, only want to speak the char being entered,,
            //not repeat the entire display.
                    announceMenuItemIfNeeded(entry_buf, value_buf,
                                             ui_state->edit_mode);
                }
            }
            bool editing = (index == selected) && ui_state->edit_mode;
#ifdef CONFIG_UI_KNOB_VALUE
            // The selected value turns with the knob: "<value>"
            if((index == selected) && !editing && !disabled
               && (value_buf[0] != '\0') && _ui_knobChangesValue(selected))
            {
                char knob_buf[MAX_ENTRY_LEN];
                sniprintf(knob_buf, sizeof(knob_buf), "<%.*s>",
                          (int) (sizeof(knob_buf) - 3), value_buf);
                sniprintf(value_buf, sizeof(value_buf), "%s", knob_buf);
            }
#endif
            fontSize_t value_font = _ui_fitMenuValue(entry_buf, value_buf,
                                                     sizeof(value_buf),
                                                     editing);
            gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, text_color, "%s",
                      entry_buf);
            gfx_print(pos, value_font, TEXT_ALIGN_RIGHT, text_color, "%s",
                      value_buf);
            pos.y += layout.menu_h;
        }
    }
}

void _ui_drawMenuListValue(ui_state_t* ui_state, uint8_t selected,
                           int (*getCurrentEntry)(char *buf, uint8_t max_len, uint8_t index),
                           int (*getCurrentValue)(char *buf, uint8_t max_len, uint8_t index))
{
    _ui_drawMenuListGreyed(ui_state, selected, getCurrentEntry,
                           getCurrentValue, NULL);
}

/*
 * Menu entries hidden at runtime: the GPS menus on radios built with GPS
 * support whose GPS module is not fitted, and the entries that only work in
 * one operating mode (FM or M17) while the other one is in use, and entries
 * without any effect on the radio (CONFIG_NO_* in its hwconfig.h). Hidden
 * entries are skipped when drawing and by the cursor; ui_state.menu_selected
 * always holds the item of the menu enum, not its position on screen.
 *
 * An entry is only hidden when it has no effect in the current mode. Entries
 * that work in both modes stay, e.g. Power, Offset, Scan, Channels. The level of
 * a function that is switched off (compressor, mic AGC) is hidden as well.
 */
bool _ui_menuItemHidden(uint8_t screen, uint8_t item)
{
#ifdef CONFIG_M17
    const bool m17 = (state.channel.mode == OPMODE_M17);
#else
    const bool m17 = false;
#endif
    const bool fm  = !m17;
    (void) fm;      // Only used with CONFIG_M17

    switch(screen)
    {
        case MENU_TOP:
            switch(item)
            {
#ifdef CONFIG_GPS
                case M_GPS:
                    return state.gpsDetected == false;
#endif
#ifdef CONFIG_NO_CODEPLUG
                case M_BANK:
                case M_CHANNEL:
                    return true;
#endif
#ifndef CONFIG_M17
                // DMR contacts of the vendor codeplug, nothing uses them
                case M_CONTACTS:
                    return true;
#else
                // Destinations and M17 SMS. The stations heard stay in FM:
                // the log is kept there too, and is only read
                case M_CONTACTS:
#ifdef CONFIG_MESSAGES
                case M_MESSAGES:
#endif
                    return fm;
#endif
                default:
                    return false;
            }

        case MENU_SETTINGS:
            switch(item)
            {
#ifdef CONFIG_GPS
                case S_GPS:
                    return state.gpsDetected == false;
#endif
                // M17 stays in FM: the callsign has to be set before the first
                // M17 transmission, and is looked for in this menu
#ifdef CONFIG_DTMF
                case S_FM:          // Tail elimination, DTMF memories
                    return m17;
#endif
                default:
                    return false;
            }

        case MENU_CHANNEL_SETUP:
            switch(item)
            {
#ifndef CONFIG_M17
                case CH_MODE:       // FM is the only mode
                    return true;
#endif
#ifdef CONFIG_NO_CTCSS_RX
                case CH_RX_TONE:
                    return true;
#endif
                case CH_SQUELCH:    // M17 opens on valid data, not on level
                case CH_TONE_MODE:
#ifndef CONFIG_NO_CTCSS_RX
                case CH_RX_TONE:
#endif
                case CH_TX_TONE:
                case CH_BANDWIDTH:  // M17 uses its own fixed filter setting
                    return m17;
#ifdef CONFIG_M17
                case CH_M17_CAN:
                    return fm;
#endif
                default:
                    return false;
            }

        case MENU_INFO:             // Items as in _ui_getInfoValueName
            switch(item)
            {
                case 5:             // VHF range
                    return platform_getHwInfo()->vhf_band == 0;
                case 6:             // UHF range
                    return platform_getHwInfo()->uhf_band == 0;
#ifdef CONFIG_NO_HW_VERSION
                case 7:             // Hw Version
                    return true;
#endif
                default:
                    return false;
            }

        case SETTINGS_DISPLAY:
#ifdef CONFIG_NO_LED
            if(item == D_STANDBY_LED)
                return true;
#endif
#ifdef CONFIG_BAT_NONE
            // The top bar shows the supply voltage
            if(item == D_BATTERY)
                return true;
#endif
            return false;

#ifdef CONFIG_NO_VOICE_OUTPUT
        case SETTINGS_ACCESSIBILITY:
            return (item == A_LEVEL) || (item == A_PHONETIC);
#endif

#ifdef CONFIG_AUDIO_MENU
#ifdef CONFIG_NO_FM_DEEMPH_SWITCH
        case SETTINGS_AUDIO:        // Nothing for FM in the speaker list
            return (item == AU_SPEAKER) && fm;
#endif

        case SETTINGS_AUDIO_MIC:
#ifdef CONFIG_NO_FM_MIC_AGC
            if((item == AM_AGC) || (item == AM_AGC_LEVEL))
                return true;
#endif
            switch(item)
            {
#ifdef CONFIG_M17
                case AM_GAIN_M17:
                case AM_FILTER_M17:
                case AM_BASS_M17:
                case AM_TREBLE_M17:
                    return fm;
#endif
#ifdef CONFIG_DTMF
                case AM_GAIN_NFM:
                case AM_GAIN_FM:
                case AM_PREEMPH:
                case AM_COMPRESSOR:
                case AM_AGC:
                    return m17;
                // Without effect while the function itself is off
                case AM_COMP_POINT:
                    return m17 || (state.settings.fmCompressor == 0);
                case AM_AGC_LEVEL:
                    return m17 || (state.settings.fmMicAgc == 0);
#endif
                default:
                    return false;
            }

        case SETTINGS_AUDIO_SPK:
#ifdef CONFIG_NO_FM_DEEMPH_SWITCH
            if(item == AS_DEEMPH)
                return true;
#endif
            switch(item)
            {
#ifdef CONFIG_M17
                case AS_LEVEL_M17:
                case AS_BASS_M17:
                case AS_TREBLE_M17:
                    return fm;
#endif
#ifdef CONFIG_DTMF
                case AS_DEEMPH:
                    return m17;
#endif
                default:
                    return false;
            }
#endif

        case MENU_TEST_PAGE:
            switch(item)
            {
#if !defined(CONFIG_M17) && !defined(CONFIG_FM_TEST_SIGNALS)
                case TP_TEST_SIGNAL:
                    return true;
#endif
                case TP_CTCSS:
#ifdef CONFIG_NO_CTCSS_RX
                    return true;
#else
                    return m17;
#endif
#ifdef CONFIG_M17
                case TP_M17_SYNC:
                case TP_M17_BER:
                case TP_M17_FRAMES:
                case TP_M17_BERT:
                    return fm;
#endif
                default:
                    return false;
            }

        default:
            return false;
    }
}

/*
 * Position on screen of an item, counting only the entries shown before it.
 */
static uint8_t _ui_menuShownPos(uint8_t screen, uint8_t item)
{
    uint8_t pos = 0;
    for(uint8_t i = 0; i < item; i++)
    {
        if(_ui_menuItemHidden(screen, i) == false)
            pos++;
    }

    return pos;
}

int _ui_getMenuTopEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= menu_num) return -1;
    sniprintf(buf, max_len, "%s", menu_items[index]);
    return 0;
}

int _ui_getSettingsEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_num) return -1;
    sniprintf(buf, max_len, "%s", settings_items[index]);
    return 0;
}

int _ui_getDisplayEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    sniprintf(buf, max_len, "%s", display_items[index]);
    return 0;
}

int _ui_getDisplayValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= display_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case D_BRIGHTNESS:
            value = last_state.settings.brightness;
            break;
#endif
#ifdef CONFIG_SCREEN_CONTRAST
        case D_CONTRAST:
            value = last_state.settings.contrast;
            break;
#endif
        case D_TIMER:
            sniprintf(buf, max_len, "%s",
                     display_timer_values[last_state.settings.display_timer]);
            return 0;
#ifdef CONFIG_SCREEN_BRIGHTNESS
        case D_STANDBY:
            if(last_state.settings.standbyBright == 0)
            {
                sniprintf(buf, max_len, "%s", currentLanguage->off);
                return 0;
            }
            value = last_state.settings.standbyBright;
            break;
#endif
        case D_STANDBY_LED:
            sniprintf(buf, max_len, "%s",
                     (last_state.settings.standbyLedOff) ?
                     currentLanguage->off :
                     currentLanguage->on);
            return 0;
        case D_BATTERY:
            if(!last_state.settings.showBatteryIcon)
                sniprintf(buf, max_len, "Percent");
            else if(last_state.settings.batteryPercent)
                sniprintf(buf, max_len, "Icon + No.");
            else
                sniprintf(buf, max_len, "Icon");
            return 0;
    }
    sniprintf(buf, max_len, "%d", value);
    return 0;
}

#ifdef CONFIG_GPS
int _ui_getSettingsGPSEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    sniprintf(buf, max_len, "%s", settings_gps_items[index]);
    return 0;
}

int _ui_getSettingsGPSValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_gps_num) return -1;
    switch(index)
    {
        case G_ENABLED:
            sniprintf(buf, max_len, "%s", (last_state.settings.gps_enabled) ?
                                                      currentLanguage->on  :
                                                      currentLanguage->off);
            break;
#ifdef CONFIG_RTC
        case G_SET_TIME:
            sniprintf(buf, max_len, "%s", (last_state.settings.gpsSetTime) ?
                                               currentLanguage->on :
                                               currentLanguage->off);
            break;
#endif
    }
    return 0;
}
#endif

int _ui_getRadioEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_radio_num) return -1;
    sniprintf(buf, max_len, "%s", settings_radio_items[index]);
    return 0;
}

/*
 * Frequency as an x.y string with unit, e.g. "12.5kHz" or "7.6MHz", with an
 * optional leading sign.
 */
static void _ui_printFreqValue(char *buf, uint8_t max_len, uint32_t value,
                               const char *sign)
{
    uint32_t div    = 1;
    char     prefix = ' ';

    if(value >= 1000000)
    {
        prefix = 'M';
        div    = 1000000;
    }
    else if(value >= 1000)
    {
        prefix = 'k';
        div    = 1000;
    }

    // NOTE: casts are there only to squelch -Wformat warnings on the
    // sniprintf.
    // The fractional part is zero padded to the width of the divider, so
    // that e.g. 7.05MHz is not printed as 7.5MHz.
    int  fracDigits = (div == 1000000) ? 6 : ((div == 1000) ? 3 : 1);
    char str[16];
    sniprintf(str, sizeof(str), "%u.%0*u", (unsigned int)(value / div),
                                          fracDigits,
                                          (unsigned int)(value % div));
    stripTrailingZeroes(str);

    sniprintf(buf, max_len, "%s%s%cHz", sign, str, prefix);
}

extern const char *_ui_getTxTimeoutName(uint8_t value);

int _ui_getRadioValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_radio_num)
        return -1;

    switch(index)
    {
        case R_STEP:
            _ui_printFreqValue(buf, max_len, freq_steps[last_state.step_index], "");
            break;
        case R_AUTO_SHIFT:
        {
            static const char *plans[] = { "R1 EU", "R2 US", "R3 VK", "OFF" };
            sniprintf(buf, max_len, "%s", plans[last_state.settings.autoShift]);
            break;
        }
        case R_TX_TIMEOUT:
            if(last_state.settings.txTimeout == TX_TIMEOUT_OFF)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%s",
                          _ui_getTxTimeoutName(last_state.settings.txTimeout));
            break;
    }

    return 0;
}

int _ui_getChannelSetupEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= channel_setup_num) return -1;
    sniprintf(buf, max_len, "%s", channel_setup_items[index]);
    return 0;
}

static void _ui_printTone(char *buf, uint8_t max_len, uint8_t index)
{
    uint16_t tone = ctcss_tone[index % CTCSS_FREQ_NUM];
    sniprintf(buf, max_len, "%d.%d", (tone / 10), (tone % 10));
}

int _ui_getChannelSetupValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= channel_setup_num)
        return -1;

    const channel_t *ch = &last_state.channel;

    switch(index)
    {
        case CH_MODE:
            sniprintf(buf, max_len, "%s", (ch->mode == OPMODE_M17) ? "M17" : "FM");
            break;
        case CH_POWER:
            _ui_formatPower(buf, max_len, ch->power);
            break;
        case CH_SQUELCH:
            // Threshold in dBm, also for settings of older versions
            if(ch->sqlLevel == 0)
                sniprintf(buf, max_len, "OFF");
            else
                sniprintf(buf, max_len, "%d dBm", (int) sqlToRssi(ch->sqlLevel));
            break;
        case CH_OFFSET:
        {
            freq_t   tx    = ch->tx_frequency;
            freq_t   rx    = ch->rx_frequency;
            uint32_t value = (tx > rx) ? (tx - rx) : (rx - tx);
            if(value == 0)
            {
                sniprintf(buf, max_len, "Simplex");
                break;
            }
            _ui_printFreqValue(buf, max_len, value, (tx > rx) ? "+" : "-");
            break;
        }
        case CH_REVERSE:
            sniprintf(buf, max_len, "%s", last_state.reverse ?
                      currentLanguage->on : currentLanguage->off);
            break;
        case CH_TONE_MODE:
            sniprintf(buf, max_len, "%s",
                      _ui_getToneEnabledString(ch->fm.txToneEn, ch->fm.rxToneEn,
                                               false));
            break;
        case CH_RX_TONE:
            _ui_printTone(buf, max_len, ch->fm.rxTone);
            break;
        case CH_TX_TONE:
            _ui_printTone(buf, max_len, ch->fm.txTone);
            break;
        case CH_BANDWIDTH:
            sniprintf(buf, max_len, "%s", (ch->bandwidth == BW_12_5) ?
                      "12.5 kHz" : "25 kHz");
            break;
#ifdef CONFIG_M17
        case CH_M17_CAN:
            sniprintf(buf, max_len, "%d", ch->m17_can);
            break;
#endif
    }

    return 0;
}

/*
 * Channel setup entries which do not apply to the current mode, or to the
 * VFO while the band plan sets the repeater shift.
 */
bool _ui_channelSetupDisabled(const state_t *st, uint8_t index, bool vfo)
{
    bool fm = (st->channel.mode == OPMODE_FM);

    switch(index)
    {
        case CH_SQUELCH:
        case CH_TONE_MODE:
        case CH_RX_TONE:
        case CH_TX_TONE:
        case CH_BANDWIDTH:
            return !fm;
        case CH_OFFSET:
            return vfo && (st->settings.autoShift != AUTO_SHIFT_OFF);
#ifdef CONFIG_M17
        case CH_M17_CAN:
            return fm;
#endif
        default:
            break;
    }

    return false;
}

// Channel setup drawn for the VFO, see _ui_drawMenuChannelSetup()
static bool channelSetupVfo = false;

static bool _ui_channelSetupEntryDisabled(uint8_t index)
{
    return _ui_channelSetupDisabled(&last_state, index, channelSetupVfo);
}

#ifdef CONFIG_M17
int _ui_getM17EntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num) return -1;
    sniprintf(buf, max_len, "%s", settings_m17_items[index]);
    return 0;
}

int _ui_getM17ValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_m17_num)
        return -1;

    switch(index)
    {
        case M17_CALLSIGN:
            sniprintf(buf, max_len, "%s", last_state.settings.callsign);
            break;
        case M17_CAN_RX:
            sniprintf(buf, max_len, "%s", (last_state.settings.m17_can_rx) ?
                                                           currentLanguage->on :
                                                           currentLanguage->off);
            break;
        case M17_METATEXT:
            // limit display to 8 characters
            if (strlen(last_state.channel.M17_meta_text) > 7)
            {
                char tmp[8];
                memcpy(tmp, last_state.channel.M17_meta_text, 7);
                tmp[7] = 0;
                // append asterisk to indicate more characters than displayed
                sniprintf(buf, max_len, "%s*", tmp);
            }
            else
                sniprintf(buf, max_len, "%s",
                          (last_state.channel.M17_meta_text[0] != '\0') ? last_state.channel.M17_meta_text : "-");
            break;
        case M17_LOCATOR:
            sniprintf(buf, max_len, "%s",
                      (last_state.settings.locator[0] != '\0') ?
                      last_state.settings.locator : "-");
            break;
        case M17_SEND_LOCATOR:
            sniprintf(buf, max_len, "%s", (last_state.settings.m17SendLocator) ?
                                                           currentLanguage->on :
                                                           currentLanguage->off);
            break;
        case M17_REFL_DEST:
            sniprintf(buf, max_len, "%s",
                      last_state.settings.m17KeepReflDest ? "Keep" : "1 Over");
            break;
    }

    return 0;
}
#endif

#ifdef CONFIG_DTMF
int _ui_getFMEntryName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    sniprintf(buf, max_len, "%s", settings_fm_items[index]);
    return 0;
}

int _ui_getFMValueName(char* buf, uint8_t max_len, uint8_t index)
{
    if (index >= settings_fm_num)
        return -1;

    switch (index) {
#ifdef CONFIG_CTCSS_TAIL
        case FM_CTCSS_TAIL:
        {
            static const char *shift[] = { "", "120", "180", "240" };
            if(last_state.settings.ctcssTail == CTCSS_TAIL_OFF)
                sniprintf(buf, max_len, "%s", currentLanguage->off);
            else
                sniprintf(buf, max_len, "%s", shift[last_state.settings.ctcssTail]);
            break;
        }
#endif
        case FM_DTMF_MEM1:
        case FM_DTMF_MEM2:
        case FM_DTMF_MEM3:
        case FM_DTMF_MEM4: {
            const char *seq = last_state.settings.dtmfMem[index - FM_DTMF_MEM1];
            sniprintf(buf, max_len, "%s", (seq[0] != '\0') ? seq : "-");
            break;
        }
    }

    return 0;
}
#endif

int _ui_getAccessibilityEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    sniprintf(buf, max_len, "%s", settings_accessibility_items[index]);
    return 0;
}

int _ui_getAccessibilityValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_accessibility_num) return -1;
    uint8_t value = 0;
    switch(index)
    {
        case A_LEVEL:
        {
            value = last_state.settings.vpLevel;
            switch (value)
            {
                case vpNone:
                    sniprintf(buf, max_len, "%s", currentLanguage->off);
                    break;
                case vpBeep:
                    sniprintf(buf, max_len, "%s", currentLanguage->beep);
                    break;
                default:
                                    sniprintf(buf, max_len, "%d", (value-vpBeep));
                    break;
            }
            break;
        }
        case A_PHONETIC:
            sniprintf(buf, max_len, "%s", last_state.settings.vpPhoneticSpell ? currentLanguage->on : currentLanguage->off);
            break;
        case A_MACRO_LATCH:
            sniprintf(buf, max_len, "%s", last_state.settings.macroMenuLatch ? currentLanguage->on : currentLanguage->off);
            break;
    }
    return 0;
}

int _ui_getBackupRestoreEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= backup_restore_num) return -1;
    sniprintf(buf, max_len, "%s", backup_restore_items[index]);
    return 0;
}

int _ui_getInfoEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= info_num) return -1;
    sniprintf(buf, max_len, "%s", info_items[index]);
    return 0;
}

int _ui_getInfoValueName(char *buf, uint8_t max_len, uint8_t index)
{
    const hwInfo_t* hwinfo = platform_getHwInfo();
    if(index >= info_num) return -1;

    // Last two entries: the Test Page and About submenus, no value
    if(index >= info_num - 2)
    {
        buf[0] = '\0';
        return 0;
    }
    switch(index)
    {
        case 0: // Git Version
            sniprintf(buf, max_len, "%s", GIT_VERSION);
            break;
        case 1: // Commit, 8 characters
            #ifdef GIT_COMMIT
            sniprintf(buf, max_len, "%s", GIT_COMMIT);
            #else
            sniprintf(buf, max_len, "-");
            #endif
            break;
        case 2: // Time of the built commit, German local time
            #ifdef BUILD_TIME
            sniprintf(buf, max_len, "%s", BUILD_TIME);
            #else
            sniprintf(buf, max_len, "-");
            #endif
            break;
        case 3: // Heap usage
            sniprintf(buf, max_len, "%dB", getHeapSize() - getCurrentFreeHeap());
            break;
        case 4: // Band
            sniprintf(buf, max_len, "%s %s", hwinfo->vhf_band ? currentLanguage->VHF : "", hwinfo->uhf_band ? currentLanguage->UHF : "");
            break;
        case 5: // VHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->vhf_minFreq, hwinfo->vhf_maxFreq);
            break;
        case 6: // UHF
            sniprintf(buf, max_len, "%d - %d", hwinfo->uhf_minFreq, hwinfo->uhf_maxFreq);
            break;
        case 7: // LCD Type
            sniprintf(buf, max_len, "%d", hwinfo->hw_version);
            break;
        #ifdef PLATFORM_TTWRPLUS
        case 8: // Radio model
            strncpy(buf, sa8x8_getModel(), max_len);
            break;
        case 9: // Radio firmware version
        {
            // Get FW version string, skip the first nine chars ("sa8x8-fw/")
            uint8_t major, minor, patch, release;
            const char *fwVer = sa8x8_getFwVersion();

            sscanf(fwVer, "sa8x8-fw/v%hhu.%hhu.%hhu.r%hhu", &major, &minor, &patch, &release);
            sniprintf(buf, max_len,"v%hhu.%hhu.%hhu.r%hhu", major, minor, patch, release);
        }
            break;
        #endif
    }
    return 0;
}

// Bank list with the device memory as last entry, see ui.c
extern int _ui_bankListName(char *buf, uint8_t max_len, uint8_t index);

// Channel list without unusable (e.g. DMR) channels, see ui.c
extern int _ui_channelListName(char *buf, uint8_t max_len, uint8_t index);

#ifdef CONFIG_M17
extern int _ui_m17ContactName(uint16_t index, char *buf, size_t len);
extern uint16_t _ui_m17ContactCount();
extern uint8_t _ui_m17DestTab();
extern const char *_ui_m17DestNotice();

/*
 * Short notice over a list, e.g. "DL1ABC" / "saved to Stations": two lines
 * separated by a newline.
 */
static void _ui_drawDestNotice()
{
    const char *notice = _ui_m17DestNotice();
    if(notice == NULL)
        return;

    char line1[16];
    const char *nl  = strchr(notice, '\n');
    const char *line2 = "";
    size_t len = strlen(notice);
    if(nl != NULL)
    {
        len   = nl - notice;
        line2 = nl + 1;
    }
    if(len >= sizeof(line1))
        len = sizeof(line1) - 1;
    memcpy(line1, notice, len);
    line1[len] = '\0';

    const uint16_t boxW = CONFIG_SCREEN_WIDTH - 16;
    const uint16_t boxH = CONFIG_SCREEN_HEIGHT / 3;
    point_t box = {8, (CONFIG_SCREEN_HEIGHT - boxH) / 2};
    gfx_drawRect(box, boxW, boxH, color_black, true);
    gfx_drawRect(box, boxW, boxH, color_white, false);
    point_t p1 = {0, box.y + boxH / 2 - 3};
    point_t p2 = {0, box.y + boxH - 7};
    gfx_print(p1, layout.menu_font, TEXT_ALIGN_CENTER, color_white, "%s", line1);
    gfx_print(p2, layout.menu_font, TEXT_ALIGN_CENTER, color_white, "%s", line2);
}
#endif

int _ui_getContactName(char *buf, uint8_t max_len, uint8_t index)
{
#ifdef CONFIG_M17
    // Only M17 contacts are listed: they can be set as destination
    return _ui_m17ContactName(index, buf, max_len);
#else
    contact_t contact;
    int result = cps_readContact(&contact, index);
    if(result != -1)
        sniprintf(buf, max_len, "%s", contact.name);
    return result;
#endif
}

void _ui_drawMenuTop(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Menu" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->menu);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getMenuTopEntryName);
}

void _ui_drawMenuBank(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Bank" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "Memory Banks");
    // Print bank entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_bankListName);
}

void _ui_drawMenuChannel(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Channel" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->channels);
    // Print channel entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_channelListName);
}

void _ui_drawMenuContacts(ui_state_t* ui_state)
{
    gfx_clearScreen();
#ifdef CONFIG_M17
    // Top bar: the two tabs of the M17 destinations, '#' switches between them
    const uint8_t  tab  = _ui_m17DestTab();
    const uint16_t half = CONFIG_SCREEN_WIDTH / 2;
    point_t tabPos   = {(tab == 0) ? 0 : half, 0};
    point_t linePos  = {tabPos.x, layout.top_h - 2};
    gfx_drawRect(tabPos, half, layout.top_h, menuBar, true);
    gfx_drawRect(linePos, half, 2, menuSelText, true);

    // Each label centred in its half of the top bar
    const char *labels[2] = {"Reflectors", "Stations"};
    for(uint8_t i = 0; i < 2; i++)
    {
        int16_t width = gfx_getTextWidth(FONT_SIZE_6PT, labels[i]);
        int16_t x = (i * half) + ((int16_t) half - width) / 2;
        if(x < 0)
            x = 0;
        point_t pos = {x, (int16_t) (layout.top_h - 4)};
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
                  (i == tab) ? menuSelText : menuSelGrey, "%s", labels[i]);
    }

    if(_ui_m17ContactCount() == 0)
    {
        gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_CENTER, color_white,
                      (tab == 0) ? "No reflectors" : "No stations");
    }
    else
    {
        _ui_drawMenuList(ui_state->menu_selected, _ui_getContactName);
    }

    _ui_drawDestNotice();
    return;
#else
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->contacts);
#endif
    // Print contact entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getContactName);
}

#ifdef CONFIG_GPS
void _ui_drawMenuGPS()
{
    char *fix_buf, *type_buf;
    gfx_clearScreen();
    // Print "GPS" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->gps);
    point_t fix_pos = {layout.line2_pos.x, CONFIG_SCREEN_HEIGHT * 2 / 5};
    // Print GPS status, if no fix, hide details
    if(!last_state.gpsDetected)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noGps);
    else if(!last_state.settings.gps_enabled)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->gpsOff);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_NO_FIX)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->noFix);
    else if (last_state.gps_data.fix_quality == FIX_QUALITY_ESTIMATED)
        gfx_print(fix_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  color_white, currentLanguage->fixLost);
    else
    {
        switch(last_state.gps_data.fix_quality)
        {
            case FIX_QUALITY_GPS:
                fix_buf = "GPS";
                break;
            case FIX_QUALITY_DGPS:
                fix_buf = "DGPS";
                break;
            case FIX_QUALITY_PPS:
                fix_buf = "PPS";
                break;
            case FIX_QUALITY_RTK:
            case FIX_QUALITY_RTK_FLOAT:
                fix_buf = "RTK";
                break;
            default:
                fix_buf = (char*)currentLanguage->error;
                break;
        }

        switch(last_state.gps_data.fix_type)
        {
            case FIX_TYPE_NOT_AVAIL:
                type_buf = "";
                break;
            case FIX_TYPE_2D:
                type_buf = "2D";
                break;
            case FIX_TYPE_3D:
                type_buf = "3D";
                break;
            default:
                type_buf = (char*)currentLanguage->error;
                break;
        }
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, fix_buf);

        // Convert from signed longitude, to unsigned + direction
        int32_t latitude     = abs(last_state.gps_data.latitude);
        uint8_t latitude_int = latitude / 1000000;
        int32_t latitude_dec = latitude % 1000000;
        char *direction_lat  = (last_state.gps_data.latitude < 0) ? "S     " : "N     ";

        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, direction_lat);
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%.6d", latitude_int, latitude_dec);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, type_buf);

        // Convert from signed longitude, to unsigned + direction
        int32_t longitude     = abs(last_state.gps_data.longitude);
        uint8_t longitude_int = longitude / 1000000;
        int32_t longitude_dec = longitude % 1000000;
        char *direction_lon   = (last_state.gps_data.longitude < 0) ? "W     " : "E     ";

        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, direction_lon);
        gfx_print(layout.line2_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%.6d", longitude_int, longitude_dec);
        gfx_print(layout.bottom_pos, layout.bottom_font, TEXT_ALIGN_CENTER,
                  color_white, "S %dkm/h  A %dm",
                  last_state.gps_data.speed,
                  last_state.gps_data.altitude);
    }
    // Draw compass
    point_t compass_pos = {layout.horizontal_pad * 2, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPScompass(compass_pos,
                       CONFIG_SCREEN_WIDTH / 9 + 2,
                       last_state.gps_data.tmg_true,
                       last_state.gps_data.fix_quality != 0 &&
                       last_state.gps_data.fix_quality != 6);
    // Draw satellites bar graph
    point_t bar_pos = {layout.line3_large_pos.x + CONFIG_SCREEN_WIDTH * 1 / 3, CONFIG_SCREEN_HEIGHT / 2};
    gfx_drawGPSgraph(bar_pos,
                     (CONFIG_SCREEN_WIDTH * 2 / 3) - layout.horizontal_pad,
                     CONFIG_SCREEN_HEIGHT / 3,
                     last_state.gps_data.satellites,
                     last_state.gps_data.active_sats);
}
#endif

void _ui_drawMenuSettings(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->settings);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getSettingsEntryName);
}

void _ui_drawMenuBackupRestore(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Backup & Restore" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->backupAndRestore);
    // Print menu entries
    _ui_drawMenuList(ui_state->menu_selected, _ui_getBackupRestoreEntryName);
}

void _ui_drawMenuBackup(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Backup" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->flashBackup);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->toBackupFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->pressPTTToStart);

   if (!platform_getPttStatus())
        return;

    state.devStatus     = DATATRANSFER;
    state.backup_eflash = true;
}

void _ui_drawMenuRestore(ui_state_t* ui_state)
{
    (void) ui_state;

    gfx_clearScreen();
    // Print "Flash Restore" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->flashRestore);
    // Print backup message
    point_t line = layout.line2_pos;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->connectToRTXTool);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->toRestoreFlashAnd);
    line.y += 18;
    gfx_print(line, FONT_SIZE_8PT, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->pressPTTToStart);

    if (!platform_getPttStatus())
        return;

    state.devStatus      = DATATRANSFER;
    state.restore_eflash = true;
}

void _ui_drawMenuInfo(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Info" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->info);
    // Print menu entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getInfoEntryName,
                           _ui_getInfoValueName);
}

int _ui_getTestPageEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= test_page_num) return -1;
    sniprintf(buf, max_len, "%s", test_page_items[index]);
    return 0;
}

int _ui_getTestPageValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= test_page_num) return -1;
    rssi_t rssi = last_state.rssi;

    switch(index)
    {
        case TP_TEST_SIGNAL:
        {
            static const char *names[TEST_NUM] =
            {
                "Off", "FM 1kHz", "FM 2-Tone", "FM Carrier", "M17 Cal",
                "M17 Mute", "M17 Outer", "M17 Inner", "M17 BERT"
            };
            uint8_t signal = last_state.testSignal;
            sniprintf(buf, max_len, "%s", (signal < TEST_NUM) ? names[signal]
                                                              : "?");
        }
            break;
        case TP_RSSI:
            sniprintf(buf, max_len, "%"PRIi32"dBm", rssi);
            break;
        case TP_SMETER:     // VHF/UHF scale, as on the bar
            if(rssi > SMETER_S9_DBM)
                sniprintf(buf, max_len, "S9+%"PRIi32, rssi - SMETER_S9_DBM);
            else
                sniprintf(buf, max_len, "S%d", rssiToSmeter(rssi) / SMETER_STEPS);
            break;
        case TP_SQUELCH:
            sniprintf(buf, max_len, "%s", rtx_rxSquelchOpen() ? "Open" : "Closed");
            break;
        case TP_CTCSS:      // Set RX tone received in FM
        {
            int8_t tone = rtx_fmRxToneDetected();
            sniprintf(buf, max_len, "%s", (tone < 0) ? "-" : (tone ? "Yes" : "No"));
        }
            break;
        #ifdef CONFIG_M17
        case TP_M17_SYNC:
        case TP_M17_BER:
        case TP_M17_FRAMES:
        case TP_M17_BERT:
        {
            struct m17RxQuality q;
            rtx_m17RxQuality(&q);
            if(index == TP_M17_SYNC)
                sniprintf(buf, max_len, "%s", q.locked ? "Yes" : "No");
            else if(index == TP_M17_FRAMES)
                sniprintf(buf, max_len, "%d / %d bad", q.frames, q.badFrames);
            else if(index == TP_M17_BERT)
            {
                // Bits wrong after error correction / bits checked
                if(q.bertBits == 0)
                    sniprintf(buf, max_len, "%s", q.bertLocked ? "0 / 0" : "-");
                else
                    sniprintf(buf, max_len, "%"PRIu32" / %"PRIu32,
                              q.bertErrors, q.bertBits);
            }
            else if(q.berPermille < 0)
                sniprintf(buf, max_len, "-");
            else
                sniprintf(buf, max_len, "%d.%d%%", q.berPermille / 10,
                          q.berPermille % 10);
        }
            break;
        #endif
        #ifdef CONFIG_RSSI_MEASURE
        case TP_RSSI_RAW:   // Raw values of the radio, for calibration
        case TP_NOISE_RAW:
        {
            uint8_t raw;
            uint8_t noise;
            radio_getRssiNoiseRaw(&raw, &noise);
            sniprintf(buf, max_len, "%d", (index == TP_RSSI_RAW) ? raw : noise);
        }
            break;
        case TP_PLL:
            sniprintf(buf, max_len, "%s", radio_pllLocked() ? "Locked" : "Unlocked");
            break;
        #endif
        case TP_BATTERY:
        {
            uint16_t volt  = (last_state.v_bat + 5) / 1000;
            uint16_t cvolt = ((last_state.v_bat - volt * 1000) + 5) / 10;
#ifdef CONFIG_BAT_NONE
            sniprintf(buf, max_len, "%d.%02dV", volt, cvolt);
#else
            sniprintf(buf, max_len, "%d.%02dV %d%%", volt, cvolt,
                      last_state.charge);
#endif
        }
            break;
        #ifdef CONFIG_MCU_TEMP
        case TP_MCU_TEMP:
            sniprintf(buf, max_len, "%dC", platform_getMcuTemp());
            break;
        #endif
        case TP_VOLUME:
            sniprintf(buf, max_len, "%d", last_state.volume);
            break;
        case TP_UPTIME:
        {
            uint32_t sec = (uint32_t)(getTick() / 1000);
            sniprintf(buf, max_len, "%"PRIu32":%02"PRIu32":%02"PRIu32,
                      sec / 3600, (sec / 60) % 60, sec % 60);
        }
            break;
    }
    return 0;
}

void _ui_drawMenuTestPage(ui_state_t* ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "Test Page");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getTestPageEntryName, _ui_getTestPageValueName);
}

#include "ui/about_custom.h" /* DB2OE fork: custom About screen */

void _ui_drawMenuAbout(ui_state_t* ui_state)
{
#ifdef UI_CUSTOM_ABOUT /* DB2OE fork: custom About screen */
    ui_drawCustomAbout(ui_state);
    return;
#endif

    gfx_clearScreen();

    point_t logo_pos;
    if(CONFIG_SCREEN_HEIGHT >= 100)
    {
        logo_pos.x = 0;
        logo_pos.y = CONFIG_SCREEN_HEIGHT / 5;
        gfx_print(logo_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "O P N\nR T X");
    }
    else
    {
        logo_pos.x = layout.horizontal_pad;
        logo_pos.y = layout.line3_large_h;
        gfx_print(logo_pos, layout.line3_large_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, currentLanguage->openRTX);
    }

    point_t pos = {CONFIG_SCREEN_WIDTH / 7, CONFIG_SCREEN_HEIGHT - (layout.menu_h * 3) - 5};
    uint8_t entries_in_screen = (CONFIG_SCREEN_HEIGHT - 1 - pos.y) / layout.menu_h + 1;
    uint8_t max_scroll = author_num - entries_in_screen;

    if(ui_state->menu_selected >= max_scroll)
        ui_state->menu_selected = max_scroll;

    for(uint8_t item = 0; item < entries_in_screen; item++)
    {
        uint8_t elem = ui_state->menu_selected + item;
        gfx_print(pos, layout.menu_font, TEXT_ALIGN_LEFT, color_white, authors[elem]);
        pos.y += layout.menu_h;
    }
}

void _ui_drawSettingsDisplay(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Display" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->display);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getDisplayEntryName,
                           _ui_getDisplayValueName);
}

#ifdef CONFIG_GPS
void _ui_drawSettingsGPS(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "GPS Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->gpsSettings);
    // Print display settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getSettingsGPSEntryName,
                          _ui_getSettingsGPSValueName);
}
#endif

#ifdef CONFIG_RTC
void _ui_drawSettingsTimeDate()
{
    gfx_clearScreen();
    datetime_t local_time = utcToLocalTime(last_state.time,
                                           last_state.settings.utc_timezone);
    // Print "Time&Date" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->timeAndDate);
    // Print current time and date
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, "%02d/%02d/%02d",
              local_time.date, local_time.month, local_time.year);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, "%02d:%02d:%02d",
              local_time.hour, local_time.minute, local_time.second);

    // Time zone, set on this screen with the knob (CONFIG_UI_KNOB_VALUE,
    // shown as "<UTC+1:00>") or with up and down. Half hour units, shown as
    // hours and minutes: "UTC+5:30"
    int8_t tz   = last_state.settings.utc_timezone;
    char   sign = (tz < 0) ? '-' : '+';

    if(tz < 0)
        tz = -tz;

#ifdef CONFIG_UI_KNOB_VALUE
    gfx_print(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              color_white, "<UTC%c%d:%02d>", sign, tz / 2, (tz % 2) * 30);
#else
    gfx_print(layout.line1_pos, layout.menu_font, TEXT_ALIGN_CENTER,
              color_white, "UTC%c%d:%02d", sign, tz / 2, (tz % 2) * 30);
#endif
}

void _ui_drawSettingsTimeDateSet(ui_state_t* ui_state)
{
    (void) last_state;

    gfx_clearScreen();
    // Print "Time&Date" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->timeAndDate);
    if(ui_state->input_position <= 0)
    {
        strcpy(ui_state->new_date_buf, "__/__/__");
        strcpy(ui_state->new_time_buf, "__:__:00");
    }
    else
    {
        char input_char = ui_state->input_number + '0';
        // Insert date digit
        if(ui_state->input_position <= 6)
        {
            uint8_t pos = ui_state->input_position -1;
            // Skip "/"
            if(ui_state->input_position > 2) pos += 1;
            if(ui_state->input_position > 4) pos += 1;
            ui_state->new_date_buf[pos] = input_char;
        }
        // Insert time digit
        else
        {
            uint8_t pos = ui_state->input_position -7;
            // Skip ":"
            if(ui_state->input_position > 8) pos += 1;
            ui_state->new_time_buf[pos] = input_char;
        }
    }
    gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, ui_state->new_date_buf);
    gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
              color_white, ui_state->new_time_buf);
}
#endif

#ifdef CONFIG_M17
static void _ui_drawMetaTextInput(ui_state_t *ui_state);

void _ui_drawSettingsM17(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "M17 Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->m17settings);
    if((ui_state->edit_mode) && ((ui_state->menu_selected == M17_CALLSIGN)
                                 || (ui_state->menu_selected == M17_LOCATOR)))
    {
        const char *label = (ui_state->menu_selected == M17_LOCATOR) ?
                            "Locator" : currentLanguage->callsign;
        uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                               (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                    layout.horizontal_pad, layout.menu_font,
                    TEXT_ALIGN_LEFT, color_white, label);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        // Print M17 callsign or locator being typed
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.input_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_callsign);
    }
    else if((ui_state->menu_selected == M17_METATEXT) && ui_state->edit_meta_text)
    {
        _ui_drawMetaTextInput(ui_state);
    }
    else
    {
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getM17EntryName,
                              _ui_getM17ValueName);
    }
}
#endif

#ifdef CONFIG_AUDIO_MENU
int _ui_getAudioEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_audio_num) return -1;
    sniprintf(buf, max_len, "%s", settings_audio_items[index]);
    return 0;
}

int _ui_getAudioMicEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_audio_mic_num) return -1;
    sniprintf(buf, max_len, "%s", settings_audio_mic_items[index]);
    return 0;
}

int _ui_getAudioSpkEntryName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_audio_spk_num) return -1;
    sniprintf(buf, max_len, "%s", settings_audio_spk_items[index]);
    return 0;
}

static void _ui_printOnOff(char *buf, uint8_t max_len, bool on)
{
    sniprintf(buf, max_len, "%s", on ? currentLanguage->on
                                     : currentLanguage->off);
}

// Value with its sign
static void _ui_printDb(char *buf, uint8_t max_len, int db)
{
    if(db > 0)
        sniprintf(buf, max_len, "+%d dB", db);
    else
        sniprintf(buf, max_len, "%d dB", db);
}

// Equalizer value, stored as dB + AUDIO_EQ_ZERO
static void _ui_printEq(char *buf, uint8_t max_len, uint8_t value)
{
    _ui_printDb(buf, max_len, (int) value - AUDIO_EQ_ZERO);
}

// Appended to a value which is the default of the firmware
static const char *_ui_defaultMark(bool isDefault)
{
    return isDefault ? " (Std)" : "";
}

int _ui_getAudioMicValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_audio_mic_num) return -1;

    const struct settings *st = &last_state.settings;
    switch(index)
    {
#ifdef CONFIG_DTMF
        case AM_GAIN_NFM:
            // Mic gains relative to the default, see MIC_GAIN_RANGE_DB
            _ui_printDb(buf, max_len,
                        _ui_fmMicGain(st, false)
                            - settings_fmMicGain(&default_settings, false));
            break;
        case AM_GAIN_FM:
            _ui_printDb(buf, max_len,
                        _ui_fmMicGain(st, true)
                            - settings_fmMicGain(&default_settings, true));
            break;
        case AM_PREEMPH:
        {
#ifdef CONFIG_FM_PREEMPH_ONE_STAGE
            static const char *preEmph[] = {"ON", "ON", "OFF"};
#else
            static const char *preEmph[] = {"double", "single", "OFF"};
#endif
            uint8_t val = st->fmPreEmph;
            sniprintf(buf, max_len, "%s", (val < 3) ? preEmph[val] : "?");
            break;
        }
        case AM_COMPRESSOR:
            sniprintf(buf, max_len, "%s%s",
                      st->fmCompressor ? currentLanguage->on
                                       : currentLanguage->off,
                      _ui_defaultMark(st->fmCompressor
                                      == default_settings.fmCompressor));
            break;
        case AM_COMP_POINT:
            sniprintf(buf, max_len, "%d", st->fmCompPoint);
            break;
        case AM_AGC:
            _ui_printOnOff(buf, max_len, st->fmMicAgc);
            break;
        case AM_AGC_LEVEL:
            sniprintf(buf, max_len, "%d", st->fmAgcLevel + 1);
            break;
#endif
#ifdef CONFIG_M17
        case AM_GAIN_M17:
        {
            // Stored as 0 for the default
            const int db = settings_m17MicDb(st);
            _ui_printDb(buf, max_len,
                        (db == 0) ? 0 : (db - codec_micGainDefaultDb()));
            break;
        }
        case AM_FILTER_M17:
            _ui_printOnOff(buf, max_len, st->m17MicFilter);
            break;
        case AM_BASS_M17:
            _ui_printEq(buf, max_len, st->m17TxBass);
            break;
        case AM_TREBLE_M17:
            _ui_printEq(buf, max_len, st->m17TxTreble);
            break;
#endif
        default:
            buf[0] = '\0';
            break;
    }

    return 0;
}

int _ui_getAudioSpkValueName(char *buf, uint8_t max_len, uint8_t index)
{
    if(index >= settings_audio_spk_num) return -1;

    const struct settings *st = &last_state.settings;
    switch(index)
    {
#ifdef CONFIG_M17
        case AS_LEVEL_M17:
            sniprintf(buf, max_len, "+%d dB", st->m17RxLevel);
            break;
        case AS_BASS_M17:
            _ui_printEq(buf, max_len, st->m17RxBass);
            break;
        case AS_TREBLE_M17:
            _ui_printEq(buf, max_len, st->m17RxTreble);
            break;
#endif
#ifdef CONFIG_DTMF
        case AS_DEEMPH:
            _ui_printOnOff(buf, max_len, st->fmDeEmphOff == 0);
            break;
#endif
        default:
            buf[0] = '\0';
            break;
    }

    return 0;
}

void _ui_drawSettingsAudio(ui_state_t* ui_state)
{
    gfx_clearScreen();

    const char *title = "Audio";
    if(state.ui_screen == SETTINGS_AUDIO_MIC)
        title = "Microphone";
    else if(state.ui_screen == SETTINGS_AUDIO_SPK)
        title = "Speaker";

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, title);

    if(state.ui_screen == SETTINGS_AUDIO_MIC)
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                              _ui_getAudioMicEntryName,
                              _ui_getAudioMicValueName);
    else if(state.ui_screen == SETTINGS_AUDIO_SPK)
        _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                              _ui_getAudioSpkEntryName,
                              _ui_getAudioSpkValueName);
    else
        _ui_drawMenuList(ui_state->menu_selected, _ui_getAudioEntryName);
}
#endif

#ifdef CONFIG_DTMF
void _ui_drawSettingsFM(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "FM Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              currentLanguage->fm);
    // DTMF sequence editor
    if ((ui_state->edit_mode) && (ui_state->menu_selected >= FM_DTMF_MEM1))
    {
        uint16_t rect_width  = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin  = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                                (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font, TEXT_ALIGN_LEFT,
                      color_white, settings_fm_items[ui_state->menu_selected]);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_dtmf);
        gfx_printLine(4, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.bottom_font,
                      TEXT_ALIGN_CENTER, color_white, "Up: A-D  Down: del");
        return;
    }
    // Print FM settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getFMEntryName,
                          _ui_getFMValueName);
}
#endif

void _ui_drawSettingsAccessibility(ui_state_t* ui_state)
{
    gfx_clearScreen();
    // Print "Sound & Keys" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->accessibility);
    // Print accessibility settings entries
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected, _ui_getAccessibilityEntryName,
                           _ui_getAccessibilityValueName);
}

void _ui_drawSettingsReset2Defaults(ui_state_t* ui_state)
{
    (void) ui_state;

    static int drawcnt = 0;
    static long long lastDraw = 0;

    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->resetToDefaults);

    // Make text flash yellow once every 1s
    color_t textcolor = drawcnt % 2 == 0 ? color_white : yellow_fab413;
    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->toReset);
    gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.top_font,
                  TEXT_ALIGN_CENTER, textcolor, currentLanguage->pressEnterTwice);

    if((getTick() - lastDraw) > 1000)
    {
        drawcnt++;
        lastDraw = getTick();
    }

    drawcnt++;
}

void _ui_drawSettingsRadio(ui_state_t* ui_state)
{
    gfx_clearScreen();

    // Print "Radio Settings" on top bar
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, currentLanguage->radioSettings);

    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getRadioEntryName, _ui_getRadioValueName);
}

// Popup of the repeater offset being typed
static void _ui_drawOffsetInput(ui_state_t *ui_state)
{
    char buf[17] = { 0 };
    uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
    uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
    point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                           (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.menu_font,
                  TEXT_ALIGN_LEFT, color_white, "Offset kHz");
    gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
    gfx_printLine(4, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.bottom_font,
                  TEXT_ALIGN_CENTER, color_white, "# or *: + / -");

    // The offset is typed in kHz, print it with the most sensible unit
    // and its direction
    char     prefix = 'k';
    uint32_t div    = 1;
    if(ui_state->new_offset >= 1000)
    {
        prefix = 'M';
        div    = 1000;
    }

    // NOTE: casts are there only to squelch -Wformat warnings on the
    // sniprintf.
    sniprintf(buf, sizeof(buf), "%c%u.%03u", ui_state->new_offset_neg ? '-' : '+',
                                         (unsigned int)(ui_state->new_offset / div),
                                         (unsigned int)(ui_state->new_offset % div));
    if(div == 1)
        buf[strlen(buf) - 4] = '\0';   // Drop the ".000" of a kHz value
    else
        stripTrailingZeroes(buf);

    gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                  layout.horizontal_pad, layout.input_font,
                  TEXT_ALIGN_CENTER, color_white, "%s%cHz", buf, prefix);
}

#ifdef CONFIG_M17
// Popup of the M17 meta text being typed
static void _ui_drawMetaTextInput(ui_state_t *ui_state)
{
    const uint8_t BOX_PAD = 2;
    uint16_t rect_width = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
    uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
    point_t rect_origin = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
        (CONFIG_SCREEN_HEIGHT - rect_height) / 2};

    gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                layout.horizontal_pad, layout.menu_font,
                TEXT_ALIGN_LEFT, color_white, currentLanguage->metaText);
    gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);

    // Print the M17 meta text being typed inside the box, shifted up so
    // that the character being edited stays visible once the text grows
    // past the bottom of the box. Left alignment is required: the scroll
    // offset is computed from the same wrap decisions gfx_measureText()
    // makes, and those only match the rendered layout for left-aligned
    // text.
    uint8_t font_h    = gfx_getFontHeight(layout.message_font);
    int16_t text_x    = rect_origin.x + BOX_PAD;
    uint16_t max_x    = rect_origin.x + rect_width - BOX_PAD;
    int16_t clip_top  = rect_origin.y + 1;
    int16_t clip_bot  = rect_origin.y + rect_height - 1;
    int16_t scroll    = gfx_scrollOffsetForCursor(layout.message_font,
                            ui_state->new_meta_text,
                            ui_state->input_position, text_x, max_x,
                            clip_bot - clip_top);
    point_t text_start = {text_x, clip_top + font_h - scroll};

    gfx_printBufferClipped(text_start, layout.message_font, TEXT_ALIGN_LEFT,
                           color_white, ui_state->new_meta_text, max_x,
                           clip_top, clip_bot);
}
#endif

#ifdef CONFIG_DEVMEM
extern int _ui_devmemSlotName(char *buf, uint8_t max_len, uint8_t index);

/*
 * Device memory slots for saving the channel in use, and the name input of
 * the selected one.
 */
void _ui_drawMenuDevmemSave(ui_state_t *ui_state)
{
    gfx_clearScreen();
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "Save Channel");

    if(ui_state->edit_mode)
    {
        uint16_t rect_width  = CONFIG_SCREEN_WIDTH - (layout.horizontal_pad * 2);
        uint16_t rect_height = (CONFIG_SCREEN_HEIGHT - (layout.top_h + layout.bottom_h))/2;
        point_t rect_origin  = {(CONFIG_SCREEN_WIDTH - rect_width) / 2,
                                (CONFIG_SCREEN_HEIGHT - rect_height) / 2};
        char title[16];

        sniprintf(title, sizeof(title), "Name, slot %02d",
                  ui_state->menu_selected + 1);
        gfx_printLine(1, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font, TEXT_ALIGN_LEFT,
                      color_white, title);
        gfx_drawRect(rect_origin, rect_width, rect_height, color_white, false);
        gfx_printLine(1, 1, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_CENTER, color_white, ui_state->new_mem_name);
        gfx_printLine(4, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.bottom_font,
                      TEXT_ALIGN_CENTER, color_white, "Empty: freq + mode");
        return;
    }

    _ui_drawMenuList(ui_state->menu_selected, _ui_devmemSlotName);
}
#endif

void _ui_drawMenuChannelSetup(ui_state_t* ui_state)
{
    gfx_clearScreen();
#ifdef CONFIG_DEVMEM
    // A device memory channel keeps the changes made here (see ui.c): the
    // title names its slot
    const int slot = devmem_slotOf(last_state.bank_enabled, last_state.bank,
                                   last_state.channel_index);
    if((ui_state->last_main_state == MAIN_MEM) && (slot >= 0))
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, "Device Mem %02d", slot + 1);
    else
#endif
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "Channel Setup");

    // In VFO mode the band plan sets the repeater shift when automatic shift
    // is on: the manual offset has no effect there.
    channelSetupVfo = (ui_state->last_main_state == MAIN_VFO);

    if((ui_state->menu_selected == CH_OFFSET) && (ui_state->edit_mode))
    {
        _ui_drawOffsetInput(ui_state);
        return;
    }
    _ui_drawMenuListGreyed(ui_state, ui_state->menu_selected,
                           _ui_getChannelSetupEntryName,
                           _ui_getChannelSetupValueName,
                           _ui_channelSetupEntryDisabled);
}

void _ui_drawMacroTop()
{
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                color_white, currentLanguage->macroMenu);
    if (macro_latched)
    {
        gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_ALPHA_M_BOX_OUTLINE);
    }
    // The setting may be on without a GPS, e.g. from another radio's backup
    if(last_state.gpsDetected && last_state.settings.gps_enabled)
    {
        if(last_state.gps_data.fix_quality > 0)
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           color_white, SYMBOL_CROSSHAIRS_GPS);
        }
        else
        {
            gfx_drawSymbol(layout.top_pos, layout.top_symbol_size, TEXT_ALIGN_RIGHT,
                           color_white, SYMBOL_CROSSHAIRS);
        }
    }
}

#ifdef CONFIG_M17
/*
 * Draw one "<key> <label>" entry of the macro menu. Key and label are placed
 * from the width of the whole entry, so that they never overlap the entries
 * next to them, whatever the font.
 */
static void _ui_drawMacroItem(ui_state_t *ui_state, uint8_t index, point_t pos,
                              textAlign_t align, const char *key,
                              const char *label)
{
    const uint16_t keyWidth   = gfx_getTextWidth(layout.top_font, key);
    const uint16_t spaceWidth = gfx_getTextWidth(layout.top_font, " ");
    const uint16_t labelWidth = gfx_getTextWidth(layout.top_font, label);
    const uint16_t width      = keyWidth + spaceWidth + labelWidth;

    point_t start = pos;
    if (align == TEXT_ALIGN_CENTER)
        start.x = (CONFIG_SCREEN_WIDTH - width) / 2;
    else if (align == TEXT_ALIGN_RIGHT)
        start.x = CONFIG_SCREEN_WIDTH - width - pos.x;

#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == index)
#else
    (void) ui_state;
    (void) index;
#endif // CONFIG_UI_NO_KEYBOARD
        gfx_print(start, layout.top_font, TEXT_ALIGN_LEFT, yellow_fab413, key);

    start.x += keyWidth + spaceWidth;
    gfx_print(start, layout.top_font, TEXT_ALIGN_LEFT, color_white, label);
}
#endif // CONFIG_M17

#if CONFIG_SCREEN_HEIGHT > 127
/*
 * One tile of the macro menu on large screens: key number and function in
 * small font at the top, the current value below it. Without a value the
 * function name is shown in the normal font instead.
 */
static void _ui_drawMacroTile(ui_state_t *ui_state, uint8_t index,
                              const char *label, const char *value)
{
    static const color_t tileLine  = { 60,  60,  60, 255};
    static const color_t tileLabel = {140, 140, 140, 255};

    const uint16_t w = 51;
    const uint16_t h = 26;
    uint16_t       x = 2 + (index % 3) * 53;
    uint16_t       y = layout.top_h + 2 + (index / 3) * 27;
    color_t        frame = tileLine;

#if defined(CONFIG_UI_NO_KEYBOARD)
    if (ui_state->macro_menu_selected == index)
        frame = yellow_fab413;
#else
    (void) ui_state;
#endif

    gfx_drawRect((point_t){x, y}, w, h, frame, false);

    char key[2] = {(char) ('1' + index), '\0'};
    gfx_print((point_t){x + 3, y + 8}, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
              yellow_fab413, key);

    if ((label == NULL) || (label[0] == '\0'))
        return;

    if ((value == NULL) || (value[0] == '\0')) {
        uint16_t tw = gfx_getTextWidth(layout.top_font, label);
        gfx_print((point_t){x + (w - tw) / 2, y + 21}, layout.top_font,
                  TEXT_ALIGN_LEFT, color_white, label);
        return;
    }

    gfx_print((point_t){x + 11, y + 8}, FONT_SIZE_6PT, TEXT_ALIGN_LEFT,
              tileLabel, label);

    // Step the font down for values too wide for the tile
    fontSize_t font = layout.top_font;
    while ((font > FONT_SIZE_6PT) && (gfx_getTextWidth(font, value) > w - 4))
        font = (fontSize_t)(font - 1);

    uint16_t tw = gfx_getTextWidth(font, value);
    gfx_print((point_t){x + (w - tw) / 2, y + 22}, font, TEXT_ALIGN_LEFT,
              color_white, value);
}

/*
 * Macro menu on large screens: a 3x3 grid of tiles matching the keypad, each
 * with its function and current value, above the S-meter.
 */
static void _ui_drawMacroTiles(ui_state_t *ui_state)
{
    char v[9][12];
    memset(v, 0, sizeof(v));
    const char *l[9] = {"", "", "", "", "Mode", "Power", "", "", "Lock"};

    switch (last_state.channel.mode) {
        case OPMODE_FM: {
            uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
            l[0] = "CTCSS";
            l[1] = "Tone-";
            l[2] = "Tone+";
            l[3] = "BW";
            bool txEn = last_state.channel.fm.txToneEn;
            bool rxEn = last_state.channel.fm.rxToneEn;
            sniprintf(v[0], sizeof(v[0]), "%s",
                      (txEn && rxEn) ? "TX+RX"
                                     : (txEn ? "TX" : (rxEn ? "RX" : "OFF")));
            sniprintf(v[1], sizeof(v[1]), "%d.%d", tone / 10, tone % 10);
            memcpy(v[2], v[1], sizeof(v[2]));
            sniprintf(v[3], sizeof(v[3]), "%s",
                      (last_state.channel.bandwidth == BW_12_5) ? "12.5"
                                                                : "25");
            sniprintf(v[4], sizeof(v[4]), "FM");
            break;
        }
#ifdef CONFIG_M17
        case OPMODE_M17:
            // Gateway commands, valid for the next transmission only
            l[0] = "Unlink";
            l[1] = "Info";
            l[2] = "Echo";
            l[3] = "Dest";
            sniprintf(v[3], sizeof(v[3]), "back");
            sniprintf(v[4], sizeof(v[4]), "M17");
            break;
#endif
        default:
            sniprintf(v[4], sizeof(v[4]), "DMR");
            break;
    }

    _ui_formatPower(v[5], sizeof(v[5]), last_state.channel.power);

#ifdef CONFIG_SCREEN_BRIGHTNESS
    l[6] = "Bri-";
    l[7] = "Bri+";
    sniprintf(v[6], sizeof(v[6]), "%d", state.settings.brightness);
    memcpy(v[7], v[6], sizeof(v[7]));
#endif

    sniprintf(v[8], sizeof(v[8]), "%s", ui_state->input_locked ? "ON" : "OFF");

    for (uint8_t i = 0; i < 9; i++)
        _ui_drawMacroTile(ui_state, i, l[i], v[i]);
}
#endif // CONFIG_SCREEN_HEIGHT > 127

bool _ui_drawMacroMenu(ui_state_t* ui_state)
{
    // Header
    _ui_drawMacroTop();
#if CONFIG_SCREEN_HEIGHT > 127
    _ui_drawMacroTiles(ui_state);
    _ui_drawMainBottom();
    return true;
#endif
    // First row
    if (last_state.channel.mode == OPMODE_FM)
    {
/*
 * If we have a keyboard installed draw all numbers, otherwise draw only the
 * currently selected number.
 */
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 0)
#endif  // CONFIG_UI_NO_KEYBOARD
            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                      yellow_fab413, "1");
        if (last_state.channel.mode == OPMODE_FM)
        {
            char encdec_str[9]  = {0};
            sniprintf(encdec_str, 9, "  %s",
                    _ui_getToneEnabledString(last_state.channel.fm.txToneEn,
                                             last_state.channel.fm.rxToneEn,
                                             true));

            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                      color_white, encdec_str);
            uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                      color_white, "       %d.%d", (tone / 10), (tone % 10));
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 1)
#endif // CONFIG_UI_NO_KEYBOARD
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, "2");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white,   "       T-");
    }
#ifdef CONFIG_M17
    else if (last_state.channel.mode == OPMODE_M17)
    {
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  yellow_fab413, "1");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, "          ");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, "2");
    }
#endif
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 2)
#endif  // CONFIG_UI_NO_KEYBOARD
            gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                      yellow_fab413, "3        ");
        gfx_print(layout.line1_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, " T+");
    }
#ifdef CONFIG_M17
    else if (last_state.channel.mode == OPMODE_M17)
    {
        // Gateway commands, valid for the next transmission only
        _ui_drawMacroItem(ui_state, 0, layout.line1_pos, TEXT_ALIGN_LEFT, "1", "Unl");
        _ui_drawMacroItem(ui_state, 1, layout.line1_pos, TEXT_ALIGN_CENTER, "2", "Info");
        _ui_drawMacroItem(ui_state, 2, layout.line1_pos, TEXT_ALIGN_RIGHT, "3", "Echo");
    }
#endif

    // Second row
    // Calculate symmetric second row position, line2_pos is asymmetric like main screen
    point_t pos_2 = {layout.line1_pos.x, layout.line1_pos.y +
                    (layout.line3_large_pos.y - layout.line1_pos.y)/2};

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 3)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_LEFT,
              yellow_fab413, "4");

    if (last_state.channel.mode == OPMODE_FM)
    {
        char bw_str[12] = { 0 };
        switch (last_state.channel.bandwidth)
        {
            case BW_12_5:
                sniprintf(bw_str, 12, "  BW12.5");
                break;
            case BW_25:
                sniprintf(bw_str, 12, "  BW   25");
                break;
        }

        gfx_print(pos_2, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, bw_str);
    }
#ifdef CONFIG_M17
    else if (last_state.channel.mode == OPMODE_M17)
    {
        // Back to the previous / channel destination
        gfx_print(pos_2, layout.top_font, TEXT_ALIGN_LEFT,
                  color_white, "   Back");
    }
#endif

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 4)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER,
              yellow_fab413, "5");

    char mode_str[12] = "";
    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "         FM");
            break;
        case OPMODE_DMR:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "          DMR");
            break;
#ifdef CONFIG_M17
        case OPMODE_M17:
            gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER, color_white, "          M17");
            break;
#endif
    }

    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, mode_str);

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 5)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(pos_2, layout.top_font, TEXT_ALIGN_RIGHT,
              yellow_fab413, "6        ");

    // Compute x.y format for TX power avoiding to pull in floating point math.
    // Remember that power is expressed in mW!
    unsigned int power_int = (last_state.channel.power / 1000);
    unsigned int power_dec = (last_state.channel.power % 1000) / 100;

    if (power_dec == 0)
    {
        // Print power output as an integer without a decimal (i.e "5W")
        gfx_print(pos_2, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "%dW", power_int);
    }
    else
    {
        // Smaller font to fit larger strings on screen (i.e "2.5W")
        gfx_print(pos_2, layout.top_font - 1, TEXT_ALIGN_RIGHT,
                  color_white, "%d.%dW", power_int, power_dec);
    }

    // Third row
#ifdef CONFIG_SCREEN_BRIGHTNESS
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 6)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_LEFT,
              yellow_fab413, "7");
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_LEFT,
              color_white, "  B-");
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_LEFT,
              color_white, "       %5d",
              state.settings.brightness);
#endif

#ifdef CONFIG_SCREEN_BRIGHTNESS
#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 7)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_CENTER,
              yellow_fab413, "8");
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "        B+");
#endif

#if defined(CONFIG_UI_NO_KEYBOARD)
        if (ui_state->macro_menu_selected == 8)
#endif // CONFIG_UI_NO_KEYBOARD
    gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              yellow_fab413, "9        ");
    if( ui_state->input_locked == true )
        gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                  color_white, "Unlk");
    else
        gfx_print(layout.line3_large_pos, layout.top_font, TEXT_ALIGN_RIGHT,
                    color_white, "Lck");

    // Draw S-meter bar
    _ui_drawMainBottom();
    return true;
}

#ifdef CONFIG_M17
/*
 * Recently heard M17 stations, newest first, from the Last Heard log
 * (core/lastheard.h). The green key or '#' shows the last transmission of the
 * selected station.
 */
bool lastHeardDetail = false;

extern bool _ui_m17OwnPosition(int32_t *lat, int32_t *lon, bool *approx);

static bool _ui_timeValid()
{
#ifdef CONFIG_RTC
    return state.timeValid;
#else
    return false;
#endif
}

void _ui_lastHeardUpdate(ui_state_t *ui_state)
{
    const rtxStatus_t *status = rtx_getStatus();
    struct lastheardRx rx = {
        .receiving = (status->opMode == OPMODE_M17) && status->lsfOk
                  && (platform_getPttStatus() == false),
        .src = status->M17_src,
        .dst = status->M17_dst,
        .refl = status->M17_refl,
        .link = status->M17_link,
        .rssi = state.rssi,
        .posValid = status->M17_gnssValid,
        .lat = status->M17_lat,
        .lon = status->M17_lon,
    };

    // The details stay on their station when another one is received and moves
    // to the top of the list
    struct lastheardEntry entry;
    char shown[LASTHEARD_CALL_LEN] = "";
    if ((state.ui_screen == MENU_LAST_HEARD) && lastHeardDetail
        && (lastheard_station(ui_state->menu_selected, &entry, NULL, NULL) == 0))
        memcpy(shown, entry.src, sizeof(shown));

    lastheard_update(&rx, getTick(), state.time, _ui_timeValid());

    if (shown[0] == '\0')
        return;

    for (uint8_t i = ui_state->menu_selected, n = 0;
         n < lastheard_stationCount(); n++) {
        if ((lastheard_station(i, &entry, NULL, NULL) == 0)
            && (strncmp(entry.src, shown, sizeof(shown)) == 0)) {
            ui_state->menu_selected = i;
            return;
        }
        i = (i + 1) % lastheard_stationCount();
    }

    // Dropped from the log with its oldest sector
    lastHeardDetail = false;
    ui_state->menu_selected = 0;
}

uint8_t _ui_lastHeardCount()
{
    return lastheard_stationCount();
}

const char *_ui_lastHeardCallsign(uint8_t index)
{
    static struct lastheardEntry entry;

    if (lastheard_station(index, &entry, NULL, NULL) < 0)
        return NULL;

    return entry.src;
}

static int _ui_getLastHeardName(char *buf, uint8_t max_len, uint8_t index)
{
    struct lastheardEntry entry;

    if (lastheard_station(index, &entry, NULL, NULL) < 0)
        return -1;

    sniprintf(buf, max_len, "%s", entry.src);
    return 0;
}

// Age as "45s", "12m", "3h", "5d"
static void _ui_formatAge(char *buf, size_t max_len, uint32_t age)
{
    if (age < 60)
        sniprintf(buf, max_len, "%us", (unsigned int)age);
    else if (age < 3600)
        sniprintf(buf, max_len, "%um", (unsigned int)(age / 60));
    else if (age < 86400)
        sniprintf(buf, max_len, "%uh", (unsigned int)(age / 3600));
    else
        sniprintf(buf, max_len, "%ud", (unsigned int)(age / 86400));
}

/*
 * When the station was heard: its age if known, else the local date of the
 * transmission, else "--" (heard before the last power on, without time).
 */
static void _ui_lastHeardWhen(char *buf, size_t max_len, uint8_t index,
                              const struct lastheardEntry *entry)
{
    uint32_t age;

    if (lastheard_age(index, getTick(), state.time, _ui_timeValid(), &age)
        == 0) {
        _ui_formatAge(buf, max_len, age);
    } else if (entry->flags & LASTHEARD_TIME_VALID) {
        datetime_t t = utcToLocalTime(datetime_fromSeconds(entry->time),
                                      state.settings.utc_timezone);
        sniprintf(buf, max_len, "%02d.%02d.", t.date, t.month);
    } else {
        sniprintf(buf, max_len, "--");
    }
}

/*
 * UTC time of the start of the transmission, in seconds. A station heard
 * before the clock was set has no time in the log: it is worked out from the
 * age, once the clock is set. Returns false if the time is not known.
 */
static bool _ui_lastHeardTime(uint32_t *time, uint8_t index,
                              const struct lastheardEntry *entry)
{
    uint32_t age;

    if (entry->flags & LASTHEARD_TIME_VALID) {
        *time = entry->time;
        return true;
    }

    if ((_ui_timeValid() == false)
        || (lastheard_age(index, getTick(), state.time, true, &age) < 0))
        return false;

    *time = datetime_toSeconds(state.time) - age - (entry->duration / 10);
    return true;
}

// Distance to the station, false if a position is missing
static bool _ui_lastHeardDistance(char *buf, size_t max_len,
                                  const struct lastheardEntry *entry)
{
    int32_t lat;
    int32_t lon;
    bool approx;

    if (((entry->flags & LASTHEARD_POS_VALID) == 0)
        || (_ui_m17OwnPosition(&lat, &lon, &approx) == false))
        return false;

    uint32_t dist = position_distance(lat, lon, entry->lat, entry->lon);
    if (dist < 10000)
        sniprintf(buf, max_len, "%u.%ukm", (unsigned int)(dist / 1000),
                  (unsigned int)((dist % 1000) / 100));
    else
        sniprintf(buf, max_len, "%ukm", (unsigned int)((dist + 500) / 1000));

    return true;
}

// Time since the station was heard and its distance, e.g. "5m 23km"
static int _ui_getLastHeardValue(char *buf, uint8_t max_len, uint8_t index)
{
    struct lastheardEntry entry;
    char when[12];
    char dist[12];

    if (lastheard_station(index, &entry, NULL, NULL) < 0)
        return -1;

    _ui_lastHeardWhen(when, sizeof(when), index, &entry);
    if (_ui_lastHeardDistance(dist, sizeof(dist), &entry))
        sniprintf(buf, max_len, "%s %s", when, dist);
    else
        sniprintf(buf, max_len, "%s", when);

    return 0;
}

/*
 * Last transmission of the selected station: time, duration and level,
 * destination, reflector or relaying station, distance, transmissions in the
 * log.
 */
static void _ui_drawLastHeardDetail(ui_state_t *ui_state)
{
    struct lastheardEntry e;
    uint16_t count;
    bool live;
    uint32_t time;
    char line[6][32];

    if (lastheard_station(ui_state->menu_selected, &e, &count, &live) < 0) {
        lastHeardDetail = false;
        return;
    }

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER, color_white,
              e.src);

    if (live) {
        sniprintf(line[0], sizeof(line[0]), "Receiving now");
    } else if (_ui_lastHeardTime(&time, ui_state->menu_selected, &e)) {
        datetime_t t = utcToLocalTime(datetime_fromSeconds(time),
                                      state.settings.utc_timezone);
        sniprintf(line[0], sizeof(line[0]), "%02d.%02d.%02d %02d:%02d:%02d",
                  t.date, t.month, t.year, t.hour, t.minute, t.second);
    } else {
        char when[12];
        _ui_lastHeardWhen(when, sizeof(when), ui_state->menu_selected, &e);
        if (strcmp(when, "--") == 0)
            sniprintf(line[0], sizeof(line[0]), "Time unknown");
        else
            sniprintf(line[0], sizeof(line[0]), "%s ago", when);
    }

    sniprintf(line[1], sizeof(line[1]), "%u.%us  %ddBm",
              (unsigned int)(e.duration / 10), (unsigned int)(e.duration % 10),
              e.rssi);
    sniprintf(line[2], sizeof(line[2]), "To %s", e.dst);

    if (e.refl[0] != '\0')
        sniprintf(line[3], sizeof(line[3]), "Via %s", e.refl);
    else if (e.link[0] != '\0')
        sniprintf(line[3], sizeof(line[3]), "Via %s", e.link);
    else
        sniprintf(line[3], sizeof(line[3]), "Direct");

    // Locator of the station, and its distance if the own position is known
    char dist[12];
    char loc[8];
    if ((e.flags & LASTHEARD_POS_VALID) == 0) {
        sniprintf(line[4], sizeof(line[4]), "No position");
    } else {
        position_toLocator(e.lat, e.lon, loc, sizeof(loc));
        if (_ui_lastHeardDistance(dist, sizeof(dist), &e))
            sniprintf(line[4], sizeof(line[4]), "%s %s", loc, dist);
        else
            sniprintf(line[4], sizeof(line[4]), "%s", loc);
    }

    sniprintf(line[5], sizeof(line[5]), "Heard %ux", (unsigned int)count);

    for (uint8_t i = 0; i < 6; i++)
        gfx_printLine(i + 1, 6, layout.top_h,
                      CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_LEFT, color_white, line[i]);
}

void _ui_drawMenuLastHeard(ui_state_t* ui_state)
{
    gfx_clearScreen();

    if (lastheard_stationCount() == 0) {
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, "Last Heard");
        gfx_printLine(2, 4, layout.top_h, CONFIG_SCREEN_HEIGHT - layout.bottom_h,
                      layout.horizontal_pad, layout.menu_font,
                      TEXT_ALIGN_CENTER, color_white, "No station heard");
        return;
    }

    if (lastHeardDetail) {
        _ui_drawLastHeardDetail(ui_state);
        if (lastHeardDetail) {
            _ui_drawDestNotice();
            return;
        }
    }

    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
              color_white, "Last Heard");
    _ui_drawMenuListValue(ui_state, ui_state->menu_selected,
                          _ui_getLastHeardName, _ui_getLastHeardValue);
    _ui_drawDestNotice();
}
#endif
