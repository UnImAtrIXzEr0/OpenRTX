/*
 * SPDX-FileCopyrightText: Copyright 2026 DB2OE
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Fork-local boot splash screen (DB2OE build).
 *
 * This file does not exist upstream. It is included by ui/default/ui.c
 * through a two line hook, so upstream changes to ui.c merge without
 * touching the splash itself. To go back to the stock splash, remove the
 * hook or make UI_CUSTOM_SPLASH undefined.
 *
 * Colour targets with at least 160x128 pixels show the M17 logo on a grey
 * vignette background at the top, the OpenRTX logo below it, a small
 * "DB2OE Edition" line and the callsign at the bottom. Other targets keep the
 * stock splash screen.
 */

#ifndef SPLASH_CUSTOM_H
#define SPLASH_CUSTOM_H

#include "hwconfig.h"

#if defined(CONFIG_PIX_FMT_RGB565) && (CONFIG_SCREEN_WIDTH >= 160) \
    && (CONFIG_SCREEN_HEIGHT >= 128)

#define UI_CUSTOM_SPLASH

#include <stddef.h>
#include <stdint.h>
#include "core/graphics.h"
#include "core/state.h"
#include "ui/m17_logo.h"

/* Height of the area above the OpenRTX logo, the M17 logo is centred in it */
#define SPLASH_LOGO_AREA_HEIGHT 66

/**
 * Fill the whole screen with a grey radial vignette, light behind the M17
 * logo and dark towards the edges, like the background of the M17 logo.
 */
static void ui_drawSplashBackground(void)
{
    static const int32_t cx = CONFIG_SCREEN_WIDTH / 2;
    static const int32_t cy = CONFIG_SCREEN_HEIGHT / 2;
    static const int32_t rx = (CONFIG_SCREEN_WIDTH * 7) / 10;
    static const int32_t ry = (CONFIG_SCREEN_HEIGHT * 7) / 10;

    for (int16_t y = 0; y < CONFIG_SCREEN_HEIGHT; y++) {
        for (int16_t x = 0; x < CONFIG_SCREEN_WIDTH; x++) {
            int32_t dx = x - cx;
            int32_t dy = y - cy;
            /* Squared elliptical distance from the centre, 0 to 256 */
            int32_t d = ((dx * dx * 256) / (rx * rx))
                      + ((dy * dy * 256) / (ry * ry));
            if (d > 256)
                d = 256;

            uint8_t v = 125 - ((85 * d) / 256);
            point_t pos = { x, y };
            color_t col = { v, v, v, 255 };
            gfx_setPixel(pos, col);
        }
    }
}

/**
 * Draw the run-length encoded M17 logo with its top left corner at orig.
 * Background pixels (palette index 0) are left untouched.
 */
static void ui_drawM17Logo(point_t orig)
{
    uint16_t pix = 0;

    for (size_t i = 0; i < sizeof(m17_logo_rle); i++) {
        uint8_t idx = m17_logo_rle[i] & 0x0F;
        uint8_t run = (m17_logo_rle[i] >> 4) + 1;

        for (uint8_t j = 0; j < run; j++, pix++) {
            if (idx == 0)
                continue;

            point_t pos = { orig.x + (pix % M17_LOGO_WIDTH),
                            orig.y + (pix / M17_LOGO_WIDTH) };
            gfx_setPixel(pos, m17_logo_palette[idx]);
        }
    }
}

/**
 * Print text left aligned at orig with a drop shadow one pixel to the bottom
 * right, in the style of the M17 logo.
 */
static void ui_printShadowed(point_t orig, fontSize_t size, color_t color,
                             const char *text)
{
    static const color_t shadow = { 153, 152, 152, 255 };
    point_t shadow_orig = { orig.x + 1, orig.y + 1 };

    gfx_print(shadow_orig, size, TEXT_ALIGN_LEFT, shadow, "%s", text);
    gfx_print(orig, size, TEXT_ALIGN_LEFT, color, "%s", text);
}

/**
 * Draw the custom splash screen into the framebuffer. The caller clears the
 * screen before and announces the splash screen after.
 */
static void ui_drawCustomSplash(void)
{
    static const point_t m17_orig = {
        (CONFIG_SCREEN_WIDTH - M17_LOGO_WIDTH) / 2,
        (SPLASH_LOGO_AREA_HEIGHT - M17_LOGO_HEIGHT) / 2
    };
    /* Colours of the M17 logo: black "M", red "17" */
    static const color_t m17_black = { 0, 0, 0, 255 };
    static const color_t m17_red = { 255, 0, 0, 255 };
    static const int16_t name_y = SPLASH_LOGO_AREA_HEIGHT + 16;
    static const point_t by_orig = { 0, 106 };
    static const point_t call_orig = { 0, CONFIG_SCREEN_HEIGHT - 4 };
    static const color_t by_color = { 40, 40, 40, 255 };
    static const color_t call_color = { 255, 255, 255, 255 };

    ui_drawSplashBackground();
    ui_drawM17Logo(m17_orig);

    /* "OpenRTX" in the M17 logo colours, centred right below the logo */
    uint16_t open_w = gfx_getTextWidth(FONT_SIZE_12PT, "Open");
    uint16_t rtx_w = gfx_getTextWidth(FONT_SIZE_12PT, "RTX");
    point_t open_orig = { (CONFIG_SCREEN_WIDTH - open_w - rtx_w) / 2, name_y };
    point_t rtx_orig = { open_orig.x + open_w, name_y };
    ui_printShadowed(open_orig, FONT_SIZE_12PT, m17_black, "Open");
    ui_printShadowed(rtx_orig, FONT_SIZE_12PT, m17_red, "RTX");

    gfx_print(by_orig, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, by_color,
              "DB2OE Edition");
    gfx_print(call_orig, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, call_color, "%s",
              state.settings.callsign);
}

#endif

#endif /* SPLASH_CUSTOM_H */
