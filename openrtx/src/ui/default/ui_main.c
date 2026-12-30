/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/cps_io.h"
#include "interfaces/delays.h"
#include <stdio.h>
#include <stdint.h>
#include "ui/ui_default.h"
#include "core/usb_test.h"
#include "core/devmem.h"
#include <string.h>
#include "ui/ui_strings.h"
#include "core/utils.h"
#include "core/position.h"
#include "ui/utils.h"
#include "core/messages.h"
#include "core/dtmf.h"
#include "core/audio_codec.h"

/*
 * Large colour screens use a calm main screen: white values, grey labels and
 * colour only for the RX/TX state in the top left corner.
 */
#if (CONFIG_SCREEN_HEIGHT > 127) && defined(CONFIG_PIX_FMT_RGB565)
#define UI_MAIN_CALM
static const color_t mainLabel = {140, 140, 140, 255};
static const color_t mainHeld  = {110, 110, 110, 255};
static const color_t mainLine  = { 60,  60,  60, 255};
static const color_t mainRx    = {  0, 220,   0, 255};
static const color_t mainTx    = {230,  40,  40, 255};
#endif

/*
 * TX power as text, e.g. "1 W" or "2.5 W", without floating point math.
 */
void _ui_formatPower(char *buf, size_t len, uint32_t mW)
{
    unsigned int w   = mW / 1000;
    unsigned int dec = (mW % 1000) / 100;

    #ifdef CONFIG_TX_PWR_SUB_1W_APPROX
    // Steps never measured on this radio
    if(mW < 1000)
    {
        sniprintf(buf, len, "~0.%u W", dec);
        return;
    }
    #endif

    if(dec == 0)
        sniprintf(buf, len, "%u W", w);
    else
        sniprintf(buf, len, "%u.%u W", w, dec);
}

#ifdef UI_MAIN_CALM
/*
 * One line of the calm main screen: grey label on the left, value on the
 * right.
 */
static void _ui_drawCalmRow(uint16_t y, const char *label, color_t color,
                            const char *value)
{
    point_t pos = {layout.horizontal_pad, y};
    gfx_print(pos, layout.line1_font, TEXT_ALIGN_LEFT, mainLabel, "%s", label);
    gfx_print(pos, layout.line1_font, TEXT_ALIGN_RIGHT, color, "%s", value);
}

// Lines of the calm main screen
#define CALM_NAME_Y   (layout.line1_pos.y - 3)
#define CALM_FREQ_Y   (layout.line1_pos.y + 26)
#define CALM_SEP_Y    (layout.line1_pos.y + 33)
#define CALM_INFO_Y   (layout.line1_pos.y + 53)
#define CALM_BIG_Y    (layout.line1_pos.y + 9)
#define CALM_ROW1_Y   (layout.line1_pos.y + 25)
#define CALM_ROW2_Y   (layout.line1_pos.y + 40)
#define CALM_ROW3_Y   (layout.line1_pos.y + 55)
#endif

void _ui_drawMainBackground()
{
    // Print top bar line of hline_h pixel height
    gfx_drawHLine(layout.top_h, layout.hline_h, color_grey);
    // Print bottom bar line of 1 pixel height
    gfx_drawHLine(CONFIG_SCREEN_HEIGHT - layout.bottom_h - 1, layout.hline_h, color_grey);
}

/**
 * Repeater shift label for the top bar, e.g. "-7.6M" (MHz) or "+600k" (kHz), drawn in
 * colour at the given position. Nothing is drawn for simplex.
 */
static bool _ui_formatShiftLabel(char *out, size_t outLen)
{
    freq_t rx = last_state.channel.rx_frequency;
    freq_t tx = last_state.channel.tx_frequency;
    if(tx == rx)
        return false;

    // Reverse: listening on the TX frequency, the shift is the other way
    if(last_state.reverse)
    {
        freq_t tmp = rx;
        rx = tx;
        tx = tmp;
    }

    char     sign  = (tx > rx) ? '+' : '-';
    uint32_t shift = (tx > rx) ? (tx - rx) : (rx - tx);
    char     buf[16];
    char     prefix;

    if(shift >= 1000000)
    {
        sniprintf(buf, sizeof(buf), "%c%u.%03u", sign,
                  (unsigned int) (shift / 1000000),
                  (unsigned int) ((shift % 1000000) / 1000));
        prefix = 'M';
    }
    else
    {
        sniprintf(buf, sizeof(buf), "%c%u.%03u", sign,
                  (unsigned int) (shift / 1000),
                  (unsigned int) (shift % 1000));
        prefix = 'k';
    }

    // "-7.6", "-600": no trailing zeroes and no ".0"
    stripTrailingZeroes(buf);
    size_t len = strlen(buf);
    if((len > 2) && (buf[len - 2] == '.') && (buf[len - 1] == '0'))
        buf[len - 2] = '\0';

    sniprintf(out, outLen, "%s%s%c", last_state.reverse ? "R" : "", buf,
              prefix);
    return true;
}

static void _ui_drawShiftLabel(point_t pos)
{
    char label[20];
    if(_ui_formatShiftLabel(label, sizeof(label)))
        gfx_print(pos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, yellow_fab413, "%s",
                  label);
}

extern bool _ui_scanStatus(bool *holding);

#ifdef UI_MAIN_CALM
static point_t _ui_drawStateLabel(point_t pos);
#endif

#ifdef UI_MAIN_CALM
#ifndef CONFIG_BAT_NONE
/*
 * Battery outline with the charge as a number inside, no fill bar: the top
 * bar leaves only 8 pixels inside a filled icon, too little for readable
 * digits on a coloured bar. Outline and number take the colour of the
 * battery icon (green above 60 %, yellow, red below 30 %).
 */
#define BAT_NUMBER_WIDTH 28

static void _ui_drawBatteryNumber(uint16_t right, uint8_t charge)
{
    uint16_t width  = BAT_NUMBER_WIDTH - 2;     // Body, the tip takes 2 px
    uint16_t height = layout.top_h - (layout.status_v_pad * 2);
    point_t  pos    = {right - BAT_NUMBER_WIDTH, layout.status_v_pad};

#ifdef CONFIG_PIX_FMT_RGB565
    color_t color = {250, 180, 19, 255};
    if(charge < 30)
        color = (color_t){255, 0, 0, 255};
    else if(charge > 60)
        color = (color_t){0, 255, 0, 255};
#else
    color_t color = color_white;
#endif

    gfx_drawRect(pos, width, height, color, false);
    point_t tip = {pos.x + width, pos.y + 3};
    gfx_drawRect(tip, 2, height - 6, color, true);

    char num[4];
    sniprintf(num, sizeof(num), "%d", charge);
    uint16_t textWidth = gfx_getTextWidth(FONT_SIZE_6PT, num);
    point_t  textPos   = {pos.x + ((width - textWidth) / 2) + 1,
                          pos.y + height - 3};
    gfx_print(textPos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, color, "%s", num);
}
#endif
#endif

#ifdef UI_MAIN_CALM
/*
 * Top bar of the calm main screen, laid out from both ends so that nothing
 * overlaps: state, status icons and repeater shift from the left, battery
 * and clock (or the scan state) from the right. The clock gives way when
 * the left side needs its room.
 *
 *   M17 -9.4M          22:44 [bat]
 */
static void _ui_drawCalmTop(ui_state_t *ui_state)
{
    // Battery, right end
    uint16_t right = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;
#ifdef CONFIG_BAT_NONE
    char volt[8];
    sniprintf(volt, sizeof(volt), "%u.%uV", last_state.v_bat / 1000,
              (last_state.v_bat % 1000) / 100);
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_RIGHT, color_white,
              "%s", volt);
    right -= gfx_getTextWidth(layout.top_font, volt);
#else
    if(last_state.settings.showBatteryIcon && last_state.settings.batteryPercent)
    {
        _ui_drawBatteryNumber(right, last_state.charge);
        right -= BAT_NUMBER_WIDTH;
    }
    else if(last_state.settings.showBatteryIcon)
    {
        uint16_t bat_width  = CONFIG_SCREEN_WIDTH / 9;
        uint16_t bat_height = layout.top_h - (layout.status_v_pad * 2);
        point_t  bat_pos    = {right - bat_width, layout.status_v_pad};
        gfx_drawBattery(bat_pos, bat_width, bat_height, last_state.charge);
        right -= bat_width;
    }
    else
    {
        char pct[8];
        sniprintf(pct, sizeof(pct), "%d%%", last_state.charge);
        point_t bat_pos = {layout.top_pos.x, layout.top_pos.y - 2};
        gfx_print(bat_pos, FONT_SIZE_6PT, TEXT_ALIGN_RIGHT, color_white, "%s",
                  pct);
        right -= gfx_getTextWidth(FONT_SIZE_6PT, pct);
    }
#endif
    right -= 6;

    // State and status icons, left end
    point_t pos = _ui_drawStateLabel(layout.top_pos);
    if(ui_state->input_locked == true)
        pos = gfx_drawSymbol(pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                             color_white, SYMBOL_LOCK);
#ifdef CONFIG_MESSAGES
    // Also loaded in FM while a host tool reads it
    if(messages_canCompose(last_state.channel.mode)
       && (messages_countUnread() > 0))
        pos = gfx_drawSymbol(pos, layout.top_symbol_size, TEXT_ALIGN_LEFT,
                             color_white, SYMBOL_MAIL);
#endif

    // Repeater shift; not while transmitting, the TX frequency is on screen
    char shift[20];
    if((rtx_getStatus()->opStatus != TX)
       && _ui_formatShiftLabel(shift, sizeof(shift)))
    {
        point_t shiftPos = {pos.x + 2, pos.y - 2};
        gfx_print(shiftPos, FONT_SIZE_6PT, TEXT_ALIGN_LEFT, yellow_fab413,
                  "%s", shift);
        pos.x = shiftPos.x + gfx_getTextWidth(FONT_SIZE_6PT, shift);
    }
    uint16_t left = pos.x + 6;

    // Scan state or clock, right-aligned before the battery, if it fits
    char    text[12] = "";
    color_t color    = color_white;
    bool    scanHold = false;
    if(usbTest_active())
    {
        // A host tool controls the radio over USB
        sniprintf(text, sizeof(text), "PC TEST");
        color = mainTx;
    }
    else if(last_state.testSignal != TEST_OFF)
    {
        // A test signal replaces the mic at the next PTT press
        sniprintf(text, sizeof(text), "TEST");
        color = mainTx;
    }
    else if(_ui_scanStatus(&scanHold))
    {
        sniprintf(text, sizeof(text), "%s", scanHold ? "Scan hold" : "Scan");
        color = yellow_fab413;
    }
#ifdef CONFIG_RTC
    else
    {
        datetime_t t = utcToLocalTime(last_state.time,
                                      last_state.settings.utc_timezone);
        sniprintf(text, sizeof(text), "%02d:%02d", t.hour, t.minute);
    }
#endif
    // A long scan label steps down to just "Scan"
    if(scanHold && (right < left + gfx_getTextWidth(layout.top_font, text)))
        sniprintf(text, sizeof(text), "Scan");

    uint16_t width = gfx_getTextWidth(layout.top_font, text);
    if((text[0] != '\0') && (right >= left + width))
    {
        point_t textPos = {right - width, layout.top_pos.y};
        gfx_print(textPos, layout.top_font, TEXT_ALIGN_LEFT, color, "%s",
                  text);
    }
}
#endif

void _ui_drawMainTop(ui_state_t * ui_state)
{
#ifdef UI_MAIN_CALM
    _ui_drawCalmTop(ui_state);
    return;
#endif

    // A running scan takes the place of the clock
    bool scanHold = false;
    if(usbTest_active() || (last_state.testSignal != TEST_OFF))
    {
        // A test signal replaces the mic at the next PTT press, or a host
        // tool controls the radio over USB
        color_t red = {255, 0, 0, 255};
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  red, usbTest_active() ? "PC TEST" : "TEST");
    }
    else if(_ui_scanStatus(&scanHold))
    {
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, scanHold ? "Scan hold" : "Scan");
    }
#ifdef CONFIG_RTC
    else
    {
        // Print clock on top bar
        datetime_t local_time = utcToLocalTime(last_state.time,
                                               last_state.settings.utc_timezone);
        gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_CENTER,
                  color_white, "%02d:%02d:%02d", local_time.hour,
                  local_time.minute, local_time.second);
    }
#endif
    // If the radio has no built-in battery, print input voltage
#ifdef CONFIG_BAT_NONE
    gfx_print(layout.top_pos, layout.top_font, TEXT_ALIGN_RIGHT,
              color_white,"%u.%uV", last_state.v_bat/1000, (last_state.v_bat % 1000) /100);
#else
    if(last_state.settings.showBatteryIcon) {
        // print battery icon on top bar, use 4 px padding
        uint16_t bat_width = CONFIG_SCREEN_WIDTH / 9;
        uint16_t bat_height = layout.top_h - (layout.status_v_pad * 2);
        point_t bat_pos = {CONFIG_SCREEN_WIDTH - bat_width - layout.horizontal_pad,
                        layout.status_v_pad};
        gfx_drawBattery(bat_pos, bat_width, bat_height, last_state.charge);
    } else {
        // print the battery percentage
        point_t bat_pos = {layout.top_pos.x, layout.top_pos.y - 2};
        gfx_print(bat_pos , FONT_SIZE_6PT, TEXT_ALIGN_RIGHT,
        color_white,"%d%%", last_state.charge);
    }
#endif
    point_t icon_pos = layout.top_pos;
    if (ui_state->input_locked == true)
      icon_pos = gfx_drawSymbol(icon_pos, layout.top_symbol_size,
                                TEXT_ALIGN_LEFT, color_white, SYMBOL_LOCK);
#ifdef CONFIG_MESSAGES
    if (messages_canCompose(last_state.channel.mode)
        && (messages_countUnread() > 0))
      icon_pos = gfx_drawSymbol(icon_pos, layout.top_symbol_size,
                                TEXT_ALIGN_LEFT, color_white, SYMBOL_MAIL);
#endif
    // Repeater shift after the status icons, left of the clock
    if (icon_pos.x != layout.top_pos.x)
        icon_pos.x += 2;
    icon_pos.y -= 2;
    _ui_drawShiftLabel(icon_pos);
}

void _ui_drawBankChannel()
{
#ifdef CONFIG_DEVMEM
    // Device memory: slot number and name
    const int slot = devmem_slotOf(last_state.bank_enabled, last_state.bank,
                                   last_state.channel_index);
    if(slot >= 0)
    {
        gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
                  color_white, "Mem %02d: %.12s",
                  slot + 1, last_state.channel.name);
        return;
    }
#endif
    // Print Bank number, channel number and Channel name
    uint16_t b = (last_state.bank_enabled) ? last_state.bank : 0;
    gfx_print(layout.line1_pos, layout.line1_font, TEXT_ALIGN_CENTER,
              color_white, "%01d-%03d: %.12s",
              b, last_state.channel_index + 1, last_state.channel.name);
}

const char* _ui_getToneEnabledString(bool tone_tx_enable, bool tone_rx_enable,
        bool use_abbreviation)
{
    const char *strings[2][4] = {
        {
            "OFF",
            "TX",
            "RX",
            "TX+RX",
        }, {
            "N",
            "T",
            "R",
            "B"
        }
    };


    uint8_t index = (tone_rx_enable << 1) | (tone_tx_enable);
    return strings[use_abbreviation][index];
}

#ifdef CONFIG_M17
/*
 * Station heard last in M17 RX. The RTX clears its LSF data as soon as the
 * demodulator loses lock, which happens right at the end of every over and
 * on short fades: keep a copy here so that the remote callsign stays
 * readable for a while after the transmission ends.
 */
#define M17_LAST_HEARD_HOLD_MS 10000
// Time the remote position and the meta text or route each stay on screen
#define M17_POSITION_TURN_MS   3000
// Below this distance, in metres, no direction is shown
#define M17_POSITION_NO_DIR_M  100

static struct
{
    char      src[10];
    char      dst[10];
    char      link[10];
    char      refl[10];
    char      meta_text[53];
    long long last_tick;
    int32_t   lat;            // Remote position, micro degrees
    int32_t   lon;
    bool      gnss_valid;     // Remote position received
    bool      valid;
}
m17LastHeard;

// Set once per redraw: RX info replaces the frequency/channel lines
static bool m17RxShown   = false;
// RX info belongs to a transmission being received right now
static bool m17RxLive    = false;
// RX info put aside by the user, until the next transmission starts
static bool m17RxDismissed = false;
// A transmission was being received at the last redraw
static bool m17RxWasLive   = false;
// Destination shown in place of the RX info until this tick
static long long m17DestShowUntil = 0;

// Time the destination stays on screen after it was changed, in ms
#define M17_DEST_SHOW_MS 10000

bool _ui_m17RxInfoShown()
{
    return m17RxShown;
}

void _ui_m17DismissRxInfo()
{
    m17RxDismissed = true;
    m17RxShown     = false;
}

void _ui_m17ShowDest()
{
    m17DestShowUntil = getTick() + M17_DEST_SHOW_MS;
    m17RxShown       = false;
}

static void _ui_m17UpdateLastHeard(ui_state_t *ui_state)
{
    rtxStatus_t status = *rtx_getStatus();
    long long   now    = getTick();

    m17RxShown = false;
    m17RxLive  = false;

    // Our own transmission or a different mode end the last heard display
    if((status.opMode != OPMODE_M17) || platform_getPttStatus())
    {
        m17LastHeard.valid = false;
        m17RxDismissed     = false;
        m17RxWasLive       = false;
        return;
    }

    // A new transmission brings the RX info back at once, also within the
    // few seconds the destination is shown after it was changed
    if(status.lsfOk && (m17RxWasLive == false))
    {
        m17RxDismissed   = false;
        m17DestShowUntil = 0;
    }

    m17RxWasLive = status.lsfOk;

    if(status.lsfOk)
    {
        // New station: restart the meta text scroll, forget its position
        if(strncmp(m17LastHeard.src, status.M17_src, 10) != 0)
        {
            ui_state->m17_meta_text_scroll_position = 0;
            m17LastHeard.gnss_valid = false;
        }

        if(status.M17_gnssValid)
        {
            m17LastHeard.lat        = status.M17_lat;
            m17LastHeard.lon        = status.M17_lon;
            m17LastHeard.gnss_valid = true;
        }

        memcpy(m17LastHeard.src,  status.M17_src,  sizeof(m17LastHeard.src));
        memcpy(m17LastHeard.dst,  status.M17_dst,  sizeof(m17LastHeard.dst));
        memcpy(m17LastHeard.link, status.M17_link, sizeof(m17LastHeard.link));
        memcpy(m17LastHeard.refl, status.M17_refl, sizeof(m17LastHeard.refl));
        memcpy(m17LastHeard.meta_text, status.M17_meta_text,
               sizeof(m17LastHeard.meta_text));

        // The RTX copies callsigns with strncpy: terminate them here
        m17LastHeard.src[9]  = '\0';
        m17LastHeard.dst[9]  = '\0';
        m17LastHeard.link[9] = '\0';
        m17LastHeard.refl[9] = '\0';
        m17LastHeard.meta_text[52] = '\0';

        m17LastHeard.last_tick = now;
        m17LastHeard.valid     = true;
        m17RxLive              = true;
    }
    else if(m17LastHeard.valid
            && ((now - m17LastHeard.last_tick) >= M17_LAST_HEARD_HOLD_MS))
    {
        m17LastHeard.valid = false;
    }

    // Callsign editing takes the screen back, and so do the red key and the
    // function key (until the next transmission) and a destination change
    // (for a few seconds), so that the destination can be seen and changed
    // while a station is received or held on screen
    m17RxShown = m17LastHeard.valid && (ui_state->edit_mode == false)
                 && (m17RxDismissed == false) && (now >= m17DestShowUntil);
}

static void _ui_drawM17MetaText(ui_state_t *ui_state, point_t pos,
                                fontSize_t font)
{
    char msg[14];

    // Always display current position
    scrollTextPeek(m17LastHeard.meta_text, msg, sizeof(msg),
                   ui_state->m17_meta_text_scroll_position);
    // Only advance scroll every 100ms
    long long now = getTick();
    if(now - ui_state->m17_meta_text_last_scroll_tick >= 100)
    {
        scrollTextAdvance(m17LastHeard.meta_text, sizeof(msg),
                          &ui_state->m17_meta_text_scroll_position);
        ui_state->m17_meta_text_last_scroll_tick = now;
    }
    gfx_print(pos, font, TEXT_ALIGN_CENTER, color_white, "%s", msg);
}

/*
 * Own position: the GPS fix when GPS is on, otherwise the centre of the
 * locator square. Returns false if neither is available.
 */
bool _ui_m17OwnPosition(int32_t *lat, int32_t *lon, bool *approx)
{
    #ifdef CONFIG_GPS
    if(last_state.settings.gps_enabled
       && (last_state.gps_data.fix_type >= FIX_TYPE_2D))
    {
        *lat    = last_state.gps_data.latitude;
        *lon    = last_state.gps_data.longitude;
        *approx = false;
        return true;
    }
    #endif

    *approx = true;
    return position_fromLocator(last_state.settings.locator, lat, lon) == 0;
}

#if CONFIG_SCREEN_HEIGHT > 127
/*
 * Where the remote station is: distance and direction when the own position
 * is known, e.g. "23 km NE" ("~" for a locator position), otherwise its
 * locator.
 */
static void _ui_m17RemotePosition(char *buf, size_t len)
{
    int32_t lat;
    int32_t lon;
    bool    approx;

    if(_ui_m17OwnPosition(&lat, &lon, &approx) == false)
    {
        position_toLocator(m17LastHeard.lat, m17LastHeard.lon, buf, len);
        return;
    }

    uint32_t    dist  = position_distance(lat, lon, m17LastHeard.lat,
                                          m17LastHeard.lon);
    uint16_t    brg   = position_bearing(lat, lon, m17LastHeard.lat,
                                         m17LastHeard.lon);
    const char *dir   = position_compassPoint(brg);
    const char *tilde = approx ? "~" : "";

    // Closer than the position accuracy: no meaningful direction
    if(dist < M17_POSITION_NO_DIR_M)
        dir = "";

    if(dist < 10000)
        sniprintf(buf, len, "%s%u.%u km %s", tilde,
                  (unsigned int) (dist / 1000),
                  (unsigned int) ((dist % 1000) / 100), dir);
    else
        sniprintf(buf, len, "%s%u km %s", tilde,
                  (unsigned int) ((dist + 500) / 1000), dir);
}

/*
 * Print a centered single line of text, stepping down the font size until it
 * fits the screen width instead of wrapping onto the next line.
 */
static void _ui_m17PrintFit(point_t pos, fontSize_t font, color_t color,
                            const char *text)
{
    uint16_t max_x = CONFIG_SCREEN_WIDTH - layout.horizontal_pad;

    while((font > FONT_SIZE_6PT)
          && (gfx_measureText(font, text, layout.horizontal_pad, max_x, SIZE_MAX)
              > gfx_measureText(font, "", layout.horizontal_pad, max_x, 0)))
        font = (fontSize_t)(font - 1);

    gfx_print(pos, font, TEXT_ALIGN_CENTER, color, "%s", text);
}
#endif

static void _ui_drawM17RxInfo(ui_state_t *ui_state)
{
    if(m17LastHeard.meta_text[0] == '\0')
        ui_state->m17_meta_text_scroll_position = 0;

    #if defined(UI_MAIN_CALM)
    /*
     * Remote callsign big, in white while it is received and in grey while
     * it is held on screen afterwards. Below it the destination, then the
     * route and the remote position, the meta text taking turns with the
     * position when there is no room for both.
     *
     *            DL1ABC
     *   to             M17-DEU A
     *   via               DB0XYZ
     *   Dist            23 km NE
     */
    point_t pos = {layout.horizontal_pad, CALM_BIG_Y};
    _ui_m17PrintFit(pos, layout.line3_large_font,
                    m17RxLive ? color_white : mainHeld, m17LastHeard.src);

    _ui_drawCalmRow(CALM_ROW1_Y, "to", color_white, m17LastHeard.dst);

    bool hasRoute = (m17LastHeard.link[0] != '\0')
                    || (m17LastHeard.refl[0] != '\0');
    bool hasMeta  = (m17LastHeard.meta_text[0] != '\0');
    bool hasPos   = m17LastHeard.gnss_valid;
    bool posTurn  = ((getTick() / M17_POSITION_TURN_MS) % 2) == 0;

    char        where[16];
    const char *whereLabel = "Dist";
    if(hasPos)
    {
        int32_t lat;
        int32_t lon;
        bool    approx;
        if(_ui_m17OwnPosition(&lat, &lon, &approx) == false)
            whereLabel = "Loc";
        _ui_m17RemotePosition(where, sizeof(where));
    }

    uint16_t y = CALM_ROW2_Y;
    if(hasRoute)
    {
        // Gateway or repeater, otherwise the reflector module
        _ui_drawCalmRow(y, "via", color_white,
                        (m17LastHeard.link[0] != '\0') ? m17LastHeard.link
                                                       : m17LastHeard.refl);
        y = CALM_ROW3_Y;
    }

    // Position and meta text share the last free line when both are there
    bool showPos  = hasPos && ((hasMeta == false) || (y == CALM_ROW2_Y)
                               || posTurn);
    if(showPos)
    {
        _ui_drawCalmRow(y, whereLabel, color_white, where);
        y = (y == CALM_ROW2_Y) ? CALM_ROW3_Y : 0;
    }

    if(hasMeta && (y != 0))
    {
        point_t metaPos = {layout.horizontal_pad, y};
        _ui_drawM17MetaText(ui_state, metaPos, layout.line1_font);
    }
    #elif CONFIG_SCREEN_HEIGHT > 127
    /*
     * Large screens: the remote station gets a "FROM" label and the big
     * font used for the frequency, the destination and the route follow
     * in small font.
     *
     *   FROM                RX      <- live, or seconds since last heard
     *         DB2OE-12              <- 16 pt
     *        to ALL
     *    meta text or via link
     */
    static const color_t label = {250, 180, 19, 255};    // OpenRTX yellow
    static const color_t live  = {  0, 220,  0, 255};
    static const color_t held  = {150, 150, 150, 255};

    point_t pos = layout.line1_pos;
    gfx_print(pos, layout.line1_font, TEXT_ALIGN_LEFT, label, "FROM");


    if(m17RxLive)
    {
        gfx_print(pos, layout.line1_font, TEXT_ALIGN_RIGHT, live, "RX");
    }
    else
    {
        long long age = (getTick() - m17LastHeard.last_tick) / 1000;
        gfx_print(pos, layout.line1_font, TEXT_ALIGN_RIGHT, held,
                  "%ds ago", (int) age);
    }

    // Remote callsign, big
    pos.y = layout.line2_pos.y + 5;
    _ui_m17PrintFit(pos, layout.line3_large_font, m17RxLive ? color_white : held,
                    m17LastHeard.src);

    char line[32];
    pos.y = layout.line3_pos.y + 1;
    sniprintf(line, sizeof(line), "to %s", m17LastHeard.dst);
    _ui_m17PrintFit(pos, layout.line3_font, color_white, line);

    pos.y = layout.line4_pos.y - 3;

    // The remote position shares the last line with the meta text or the
    // route, taking turns with them
    bool hasRoute = (m17LastHeard.meta_text[0] != '\0')
                    || (m17LastHeard.link[0] != '\0')
                    || (m17LastHeard.refl[0] != '\0');
    bool posTurn  = ((getTick() / M17_POSITION_TURN_MS) % 2) == 0;
    if(m17LastHeard.gnss_valid && ((hasRoute == false) || posTurn))
    {
        char where[16];
        _ui_m17RemotePosition(where, sizeof(where));
        _ui_m17PrintFit(pos, layout.line4_font, label, where);
    }
    else if(m17LastHeard.meta_text[0] != '\0')
    {
        _ui_drawM17MetaText(ui_state, pos, layout.line4_font);
    }
    else if((m17LastHeard.link[0] != '\0') || (m17LastHeard.refl[0] != '\0'))
    {
        sniprintf(line, sizeof(line), "via %s %s", m17LastHeard.link,
                  m17LastHeard.refl);
        _ui_m17PrintFit(pos, layout.line4_font, color_white, line);
    }
    #else
    // Small screens: same lines as before, now kept after the over ends
    gfx_drawSymbol(layout.line2_pos, layout.line2_symbol_size, TEXT_ALIGN_LEFT,
                   color_white, SYMBOL_CALL_RECEIVED);
    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
              color_white, "%s", m17LastHeard.dst);

    gfx_drawSymbol(layout.line1_pos, layout.line1_symbol_size, TEXT_ALIGN_LEFT,
                   color_white, SYMBOL_CALL_MADE);
    gfx_print(layout.line1_pos, layout.line2_font, TEXT_ALIGN_CENTER,
              color_white, "%s", m17LastHeard.src);

    if(m17LastHeard.link[0] != '\0')
    {
        gfx_drawSymbol(layout.line4_pos, layout.line3_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_ACCESS_POINT);
        gfx_print(layout.line4_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  color_white, "%s", m17LastHeard.link);
    }

    if(m17LastHeard.meta_text[0] != '\0')
    {
        _ui_drawM17MetaText(ui_state, layout.line3_pos, layout.line2_font);
    }
    else if(m17LastHeard.refl[0] != '\0')
    {
        gfx_drawSymbol(layout.line3_pos, layout.line4_symbol_size, TEXT_ALIGN_LEFT,
                       color_white, SYMBOL_NETWORK);
        gfx_print(layout.line3_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  color_white, "%s", m17LastHeard.refl);
    }
    #endif
}
#endif

#ifdef CONFIG_DTMF
// Time received DTMF digits are shown after the last one, in ms
#define DTMF_RX_SHOW_MS 10000

/*
 * Show the DTMF digits received in FM in place of the mode information for
 * a while after the last one. Returns true if they are shown.
 */
static bool _ui_drawDtmfRx(ui_state_t *ui_state)
{
    const char *rx = rtx_getStatus()->dtmfRx;
    long long now = getTick();

    if (strncmp(rx, ui_state->dtmf_rx_shown,
                sizeof(ui_state->dtmf_rx_shown)) != 0) {
        strncpy(ui_state->dtmf_rx_shown, rx,
                sizeof(ui_state->dtmf_rx_shown) - 1);
        ui_state->dtmf_rx_tick = now;
    }

    if ((ui_state->dtmf_rx_shown[0] == '\0')
        || ((now - ui_state->dtmf_rx_tick) > DTMF_RX_SHOW_MS))
        return false;

    gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
              yellow_fab413, "DTMF %s", ui_state->dtmf_rx_shown);
    return true;
}
#endif

#ifdef UI_MAIN_CALM
// Start of the current transmission, see _ui_txSeconds()
static long long txStart = 0;
static bool      txWas   = false;

/*
 * Seconds since the current transmission started, 0 when not transmitting.
 */
static unsigned int _ui_txSeconds()
{
    bool      tx  = (rtx_getStatus()->opStatus == TX);
    long long now = getTick();

    if(tx && (txWas == false))
        txStart = now;
    txWas = tx;

    return tx ? (unsigned int) ((now - txStart) / 1000) : 0;
}

/*
 * State in the top left corner: "TX" in red while transmitting, "RX" in
 * green while a signal is received, the seconds since an M17 station was
 * last heard while it is held on screen, otherwise the mode in grey.
 * Returns the position right of the label.
 */
static point_t _ui_drawStateLabel(point_t pos)
{
    char    label[12];
    color_t color = mainLabel;

    if(rtx_getStatus()->opStatus == TX)
    {
        sniprintf(label, sizeof(label), "TX");
        color = mainTx;
    }
    #ifdef CONFIG_M17
    else if(m17RxLive)
    {
        sniprintf(label, sizeof(label), "RX");
        color = mainRx;
    }
    else if(m17RxShown)
    {
        unsigned int age = (unsigned int) ((getTick() - m17LastHeard.last_tick)
                                           / 1000);
        sniprintf(label, sizeof(label), "%us", age);
    }
    #endif
    else if((last_state.channel.mode == OPMODE_FM) && rtx_rxSquelchOpen())
    {
        sniprintf(label, sizeof(label), "RX");
        color = mainRx;
    }
    else
    {
        switch(last_state.channel.mode)
        {
            case OPMODE_FM:
                sniprintf(label, sizeof(label), "%s",
                          (last_state.channel.bandwidth == BW_12_5) ? "NFM"
                                                                    : "FM");
                break;
            case OPMODE_DMR:
                sniprintf(label, sizeof(label), "DMR");
                break;
            default:
                sniprintf(label, sizeof(label), "M17");
                break;
        }
    }

    gfx_print(pos, layout.top_font, TEXT_ALIGN_LEFT, color, "%s", label);
    pos.x += gfx_getTextWidth(layout.top_font, label) + 4;
    return pos;
}

#endif

void _ui_drawModeInfo(ui_state_t* ui_state)
{
    char bw_str[8] = { 0 };

    // Transmit time limit reached: shown until the PTT is released
    if(last_state.txTimeout)
    {
        gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                  yellow_fab413, "TX Timeout");
        return;
    }

    switch(last_state.channel.mode)
    {
        case OPMODE_FM:

            #ifdef CONFIG_DTMF
            if (_ui_drawDtmfRx(ui_state))
                break;
            #endif

            // Get Bandwidth string
            if(last_state.channel.bandwidth == BW_12_5)
                sniprintf(bw_str, 8, "NFM");
            else if(last_state.channel.bandwidth == BW_25)
                sniprintf(bw_str, 8, "FM");

            // Get encdec string
            bool tone_tx_enable = last_state.channel.fm.txToneEn;
            bool tone_rx_enable = last_state.channel.fm.rxToneEn;
            // Print Bandwidth, Tone and encdec info
            if (tone_tx_enable || tone_rx_enable)
            {
                uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          color_white, "%s %d.%d %s", bw_str, (tone / 10),
                          (tone % 10), _ui_getToneEnabledString(tone_tx_enable, tone_rx_enable, true));
            }
            else
            {
                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          color_white, "%s", bw_str );
            }
            break;

        case OPMODE_DMR:
            // Print talkgroup
            gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                    color_white, "DMR TG%s", "");
            break;

        #ifdef CONFIG_M17
        case OPMODE_M17:
        {
            rtxStatus_t rtxStatus = *rtx_getStatus();

            if(m17RxShown)
            {
                _ui_drawM17RxInfo(ui_state);
            }
            else
            {
                const char *dst = NULL;
                if(ui_state->edit_mode)
                {
                    dst = ui_state->new_callsign;
                }
                else
                {
                    if(strnlen(rtxStatus.destination_address, 10) == 0)
                        dst = currentLanguage->broadcast;
                    else
                        dst = rtxStatus.destination_address;
                }

                gfx_print(layout.line2_pos, layout.line2_font, TEXT_ALIGN_CENTER,
                          color_white, "M17 #%s", dst);
            }
            break;
        }
        #endif
    }
}

static void _ui_drawFrequencyAt(uint16_t y);

void _ui_drawFrequency()
{
    _ui_drawFrequencyAt(layout.line3_large_pos.y);
}

static void _ui_drawFrequencyAt(uint16_t y)
{
    freq_t rx = last_state.channel.rx_frequency;
    freq_t tx = last_state.channel.tx_frequency;
    if(last_state.reverse)
    {
        rx = last_state.channel.tx_frequency;
        tx = last_state.channel.rx_frequency;
    }

    freq_t freq = platform_getPttStatus() ? tx : rx;

    char freq_str[16] = {0};
    sniprintf(freq_str, sizeof(freq_str), "%03lu.%05lu",
              (freq / 1000000lu), (freq % 1000000lu) / 10);

    size_t len = strlen(freq_str);
    char main_str[16] = {0};
    char small_str[3] = {0};
    strncpy(main_str, freq_str, len - 2);
    strncpy(small_str, freq_str + len - 2, 2);

    fontSize_t small_font = FONT_SIZE_5PT;
    if (layout.line3_large_font > FONT_SIZE_6PT)
    {
        small_font = (fontSize_t)(layout.line3_large_font - 2);
    }

    uint16_t main_width = gfx_getTextWidth(layout.line3_large_font, main_str);
    uint16_t small_width = gfx_getTextWidth(small_font, small_str);
    uint16_t total_width = main_width + small_width;
    int16_t start_x = (CONFIG_SCREEN_WIDTH - total_width) / 2;

    point_t main_pos = { (uint16_t)start_x, y };
    gfx_print(main_pos, layout.line3_large_font, TEXT_ALIGN_LEFT,
              color_white, "%s", main_str);

    point_t small_pos = { (uint16_t)(start_x + main_width), y };
    gfx_print(small_pos, small_font, TEXT_ALIGN_LEFT,
              color_white, "%s", small_str);

}

void _ui_drawVFOMiddleInput(ui_state_t* ui_state)
{
    // Add inserted number to string, skipping "Rx: "/"Tx: " and "."
    uint8_t insert_pos = ui_state->input_position + 3;
    if(ui_state->input_position > 3) insert_pos += 1;
    char input_char = ui_state->input_number + '0';

    if(ui_state->input_set == SET_RX)
    {
        if(ui_state->input_position == 0)
        {
            gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      color_white, ">Rx:%03lu.%04lu",
                      (unsigned long)ui_state->new_rx_frequency/1000000,
                      (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        }
        else
        {
            // Replace Rx frequency with underscorses
            if(ui_state->input_position == 1)
                strcpy(ui_state->new_rx_freq_buf, ">Rx:___.____");
            ui_state->new_rx_freq_buf[insert_pos] = input_char;
            gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      color_white, ui_state->new_rx_freq_buf);
        }
        gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                  color_white, " Tx:%03lu.%04lu",
                  (unsigned long)last_state.channel.tx_frequency/1000000,
                  (unsigned long)(last_state.channel.tx_frequency%1000000)/100);
    }
    else if(ui_state->input_set == SET_TX)
    {
        gfx_print(layout.line2_pos, layout.input_font, TEXT_ALIGN_CENTER,
                  color_white, " Rx:%03lu.%04lu",
                  (unsigned long)ui_state->new_rx_frequency/1000000,
                  (unsigned long)(ui_state->new_rx_frequency%1000000)/100);
        // Replace Rx frequency with underscorses
        if(ui_state->input_position == 0)
        {
            // TX frequency proposed with the current repeater shift
            freq_t tx = ui_state->new_tx_frequency;
            if(tx == 0)
                tx = ui_state->new_rx_frequency;

            gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      color_white, ">Tx:%03lu.%04lu",
                      (unsigned long)tx/1000000,
                      (unsigned long)(tx%1000000)/100);
        }
        else
        {
            if(ui_state->input_position == 1)
                strcpy(ui_state->new_tx_freq_buf, ">Tx:___.____");
            ui_state->new_tx_freq_buf[insert_pos] = input_char;
            gfx_print(layout.line3_large_pos, layout.input_font, TEXT_ALIGN_CENTER,
                      color_white, ui_state->new_tx_freq_buf);
        }
    }
}

void _ui_drawMainBottom()
{
    // Squelch bar
    // Smoothed for the display only, the squelch uses the RTX value. Below
    // SMETER_FLOOR_DBM the meter keeps the bar empty and shows no value: the
    // receiver only measures its own noise there.
    static rssiSmooth_t rssiDisp;
    rssi_t   rssi = last_state.rssi;
    uint8_t  squelch = last_state.channel.sqlLevel;
    uint8_t  volume = last_state.volume;
    uint16_t meter_width = CONFIG_SCREEN_WIDTH - 2 * layout.horizontal_pad;
    uint16_t meter_height = layout.bottom_h;
    point_t meter_pos = { layout.horizontal_pad,
                          CONFIG_SCREEN_HEIGHT - meter_height - layout.bottom_pad};
    // While transmitting, the level bar shows the mic level: peak in dB
    // below full scale over the top 40 dB (full bar = clipping). FM uses the
    // level measured by the radio, M17 the one of the voice encoder.
    bool    tx     = (rtx_getStatus()->opStatus == TX);
    if(tx)
        rssiSmooth_reset(&rssiDisp);
    else
        rssiSmooth_update(&rssiDisp, rssi, getTick());
    rssi_t  rssi_val = rssiDisp.valid ? rssiDisp.value : rssi;
    if(rssiDisp.valid)
        rssi = rssiDisp.bar;
    int8_t  mic_db = -90;
    if(tx && (last_state.channel.mode == OPMODE_FM))
    {
        #ifdef CONFIG_FM_MIC_LEVEL
        mic_db = rtx_fmMicLevelDb();
        #endif
    }
    else if(tx)
    {
        mic_db = codec_micLevelDb();
    }

    uint8_t mic_level = 0;
    if(mic_db > -40)
        mic_level = (uint8_t)(((int) mic_db + 40) * 255 / 40);

    // Same layout in every mode: the squelch bar only in FM receive. While
    // transmitting the RSSI is not measured: empty bar, no value.
    if((last_state.channel.mode != OPMODE_FM) || tx)
        squelch = 0;
    if(tx)
    {
        rssi     = SMETER_FLOOR_DBM - 60;
        rssi_val = SMETER_FLOOR_DBM - 60;
    }

    gfx_drawSmeter(meter_pos, meter_width, meter_height, rssi, rssi_val,
                   squelch, tx, mic_level, volume, true);
}

#ifdef UI_MAIN_CALM
/*
 * CTCSS tone of the channel as text, e.g. "88.5 TX+RX" or "OFF".
 */
static void _ui_calmToneText(char *buf, size_t len)
{
    bool txEn = last_state.channel.fm.txToneEn;
    bool rxEn = last_state.channel.fm.rxToneEn;

    if(txEn || rxEn)
    {
        uint16_t tone = ctcss_tone[last_state.channel.fm.txTone];
        sniprintf(buf, len, "%d.%d %s", tone / 10, tone % 10,
                  (txEn && rxEn) ? "TX+RX" : (txEn ? "TX" : "RX"));
    }
    else
    {
        sniprintf(buf, len, "OFF");
    }
}

/*
 * M17 destination as shown on the main screen. Returns true while it is
 * being edited.
 */
#ifdef CONFIG_M17
static bool _ui_calmDest(ui_state_t *ui_state, char *buf, size_t len)
{
    const char *dst = rtx_getStatus()->destination_address;
    bool        editing = ui_state->edit_mode;

    if(editing)
        dst = ui_state->new_callsign;
    else if(strnlen(dst, 10) == 0)
        dst = currentLanguage->broadcast;

    sniprintf(buf, len, "%.10s", dst);
    return editing;
}
#endif

/*
 * Mode line of the calm main screen, below the frequency: the CTCSS tone or
 * received DTMF digits in FM, the destination in M17.
 */
static void _ui_drawCalmModeInfo(ui_state_t *ui_state)
{
    char value[24];

    if(last_state.txTimeout)
    {
        point_t pos = {layout.horizontal_pad, CALM_INFO_Y};
        gfx_print(pos, layout.line1_font, TEXT_ALIGN_CENTER, yellow_fab413,
                  "TX Timeout");
        return;
    }

    switch(last_state.channel.mode)
    {
        case OPMODE_FM:
        {
            #ifdef CONFIG_DTMF
            const char *rx = rtx_getStatus()->dtmfRx;
            long long now  = getTick();
            if(strncmp(rx, ui_state->dtmf_rx_shown,
                       sizeof(ui_state->dtmf_rx_shown)) != 0)
            {
                strncpy(ui_state->dtmf_rx_shown, rx,
                        sizeof(ui_state->dtmf_rx_shown) - 1);
                ui_state->dtmf_rx_tick = now;
            }

            if((ui_state->dtmf_rx_shown[0] != '\0')
               && ((now - ui_state->dtmf_rx_tick) <= DTMF_RX_SHOW_MS))
            {
                _ui_drawCalmRow(CALM_INFO_Y, "DTMF", yellow_fab413,
                                ui_state->dtmf_rx_shown);
                break;
            }
            #endif

            _ui_calmToneText(value, sizeof(value));
            _ui_drawCalmRow(CALM_INFO_Y, "CTCSS", color_white, value);
            break;
        }

        #ifdef CONFIG_M17
        case OPMODE_M17:
        {
            bool editing = _ui_calmDest(ui_state, value, sizeof(value));
            _ui_drawCalmRow(CALM_INFO_Y, "Dest",
                            editing ? yellow_fab413 : color_white, value);
            break;
        }
        #endif

        default:
            break;
    }
}

/*
 * Transmit screen: time on air big, below it the destination or the CTCSS
 * tone, the power and the TX frequency.
 *
 *              0:12
 *   to             M17-DEU A
 *   Power                1 W
 *   Freq           433.4750
 */
static void _ui_drawCalmTx(ui_state_t *ui_state, unsigned int secs)
{
    char    value[24];
    point_t pos = {layout.horizontal_pad, CALM_BIG_Y};

    gfx_print(pos, layout.line3_large_font, TEXT_ALIGN_CENTER, color_white,
              "%u:%02u", secs / 60, secs % 60);

    #ifdef CONFIG_DTMF
    // DTMF digits sent in this transmission, the latest ones if many
    const char *dtmf = dtmf_txDigits();
    size_t      dtmfLen = strlen(dtmf);
    #endif

    if(last_state.txTimeout)
    {
        pos.y = CALM_ROW1_Y;
        gfx_print(pos, layout.line1_font, TEXT_ALIGN_CENTER, yellow_fab413,
                  "TX Timeout");
    }
    #ifdef CONFIG_M17
    else if(last_state.channel.mode == OPMODE_M17)
    {
        _ui_calmDest(ui_state, value, sizeof(value));
        _ui_drawCalmRow(CALM_ROW1_Y, "to", color_white, value);
    }
    #endif
    #ifdef CONFIG_DTMF
    else if((last_state.channel.mode == OPMODE_FM) && (dtmfLen > 0))
    {
        sniprintf(value, sizeof(value), "%s",
                  (dtmfLen > 11) ? (dtmf + dtmfLen - 11) : dtmf);
        _ui_drawCalmRow(CALM_ROW1_Y, "DTMF", yellow_fab413, value);
    }
    #endif
    else if(last_state.channel.mode == OPMODE_FM)
    {
        _ui_calmToneText(value, sizeof(value));
        _ui_drawCalmRow(CALM_ROW1_Y, "CTCSS", color_white, value);
    }

    _ui_formatPower(value, sizeof(value), last_state.channel.power);
    _ui_drawCalmRow(CALM_ROW2_Y, "Power", color_white, value);

    freq_t tx = last_state.reverse ? last_state.channel.rx_frequency
                                   : last_state.channel.tx_frequency;
    sniprintf(value, sizeof(value), "%lu.%04lu", (unsigned long) (tx / 1000000),
              (unsigned long) ((tx % 1000000) / 100));
    _ui_drawCalmRow(CALM_ROW3_Y, "Freq", color_white, value);
}

/*
 * Calm main screen for VFO and memory mode:
 *
 *   NFM   -7.6M    21:05    [bat]
 *   Hotspot                  1 W
 *          433.47500
 *   ---------------------------
 *   Dest             M17-DEU A
 *   [S-meter]
 *
 * While an M17 station is received or held, it takes the place of all lines
 * but the top bar and the S-meter, and so does the transmit screen.
 */
static void _ui_drawMainCalm(ui_state_t *ui_state, bool mem)
{
    gfx_clearScreen();
    #ifdef CONFIG_M17
    _ui_m17UpdateLastHeard(ui_state);
    #endif
    unsigned int txSecs = _ui_txSeconds();
    _ui_drawMainTop(ui_state);

    if(rtx_getStatus()->opStatus == TX)
    {
        _ui_drawCalmTx(ui_state, txSecs);
        _ui_drawMainBottom();
        return;
    }

    #ifdef CONFIG_M17
    if(m17RxShown)
    {
        _ui_drawM17RxInfo(ui_state);
        _ui_drawMainBottom();
        return;
    }
    #endif

    char    name[24];
    char    power[12];
    #ifdef CONFIG_DEVMEM
    const int slot = devmem_slotOf(last_state.bank_enabled, last_state.bank,
                                   last_state.channel_index);
    #endif
    point_t pos = {layout.horizontal_pad, CALM_NAME_Y};

    if(mem == false)
    {
        sniprintf(name, sizeof(name), "VFO");
    }
    #ifdef CONFIG_DEVMEM
    else if(slot >= 0)
    {
        sniprintf(name, sizeof(name), "M%02d %.12s",
                  slot + 1, last_state.channel.name);
    }
    #endif
    else if(last_state.channel.name[0] == '\0')
    {
        sniprintf(name, sizeof(name), "Ch %03d", last_state.channel_index + 1);
    }
    else
    {
        sniprintf(name, sizeof(name), "%.12s", last_state.channel.name);
    }

    _ui_formatPower(power, sizeof(power), last_state.channel.power);

    // Shorten a long name instead of writing it over the power
    const uint16_t avail = CONFIG_SCREEN_WIDTH - (2 * layout.horizontal_pad)
                         - gfx_getTextWidth(layout.line1_font, power) - 6;
    size_t len = strlen(name);
    while((len > 1) && (gfx_getTextWidth(layout.line1_font, name) > avail))
        name[--len] = '\0';

    gfx_print(pos, layout.line1_font, TEXT_ALIGN_LEFT, color_white, "%s",
              name);
    gfx_print(pos, layout.line1_font, TEXT_ALIGN_RIGHT, mainLabel, "%s",
              power);

    _ui_drawFrequencyAt(CALM_FREQ_Y);
    gfx_drawHLine(CALM_SEP_Y, 1, mainLine);
    _ui_drawCalmModeInfo(ui_state);
    _ui_drawMainBottom();
}
#endif

void _ui_drawMainVFO(ui_state_t* ui_state)
{
#ifdef UI_MAIN_CALM
    _ui_drawMainCalm(ui_state, false);
    return;
#endif
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    #ifdef CONFIG_M17
    _ui_m17UpdateLastHeard(ui_state);
    #endif
    _ui_drawModeInfo(ui_state);

    #ifdef CONFIG_M17
    // Show VFO frequency unless the last heard M17 station is on screen
    if(m17RxShown == false)
    #endif
        _ui_drawFrequency();

    _ui_drawMainBottom();
}

void _ui_drawMainVFOInput(ui_state_t* ui_state)
{
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    _ui_drawVFOMiddleInput(ui_state);
    _ui_drawMainBottom();
}

void _ui_drawMainMEM(ui_state_t* ui_state)
{
#ifdef UI_MAIN_CALM
    _ui_drawMainCalm(ui_state, true);
    return;
#endif
    gfx_clearScreen();
    _ui_drawMainTop(ui_state);
    #ifdef CONFIG_M17
    _ui_m17UpdateLastHeard(ui_state);
    #endif
    _ui_drawModeInfo(ui_state);

    #ifdef CONFIG_M17
    // Show channel data unless the last heard M17 station is on screen
    if(m17RxShown == false)
    #endif
    {
        _ui_drawBankChannel();
        _ui_drawFrequency();
    }

    _ui_drawMainBottom();
}
