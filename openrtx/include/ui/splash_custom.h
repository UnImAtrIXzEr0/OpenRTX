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
 * Colour targets with at least 160x128 pixels show the M17 logo at the top,
 * the OpenRTX logo below it, a small "by DB2OE" line and the callsign at the
 * bottom. Other targets keep the stock splash screen.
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
 * Draw the custom splash screen into the framebuffer. The caller clears the
 * screen before and announces the splash screen after.
 */
static void ui_drawCustomSplash(void)
{
    static const point_t m17_orig = {
        (CONFIG_SCREEN_WIDTH - M17_LOGO_WIDTH) / 2, 2
    };
    static const point_t logo_orig = { 0, 78 };
    static const point_t by_orig = { 0, 111 };
    static const point_t call_orig = { 0, CONFIG_SCREEN_HEIGHT - 2 };
    static const color_t logo_color = { 250, 180, 19, 255 };
    static const color_t by_color = { 150, 150, 150, 255 };
    static const color_t call_color = { 255, 255, 255, 255 };

    ui_drawM17Logo(m17_orig);
    gfx_print(logo_orig, FONT_SIZE_9PT, TEXT_ALIGN_CENTER, logo_color,
              "O P N\nR T X");
    gfx_print(by_orig, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, by_color, "by DB2OE");
    gfx_print(call_orig, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, call_color,
              state.settings.callsign);
}

#endif

#endif /* SPLASH_CUSTOM_H */
