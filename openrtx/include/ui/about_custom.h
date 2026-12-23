/*
 * SPDX-FileCopyrightText: Copyright 2026 DB2OE
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Fork-local "About" screen (DB2OE build).
 *
 * This file does not exist upstream. It is included by ui/default/ui_menu.c
 * through a short hook, so upstream changes to the About screen merge
 * without touching this file. To go back to the stock screen, remove the
 * hook or make UI_CUSTOM_ABOUT undefined.
 *
 * Targets with at least 160x128 pixels show the OpenRTX name, the edition
 * and the repository, followed by a scrolling credits list: the fork
 * maintainer first, then all the OpenRTX authors, which stay listed as
 * required by the GPL and as credit for their work. Other targets keep the
 * stock screen.
 */

#ifndef ABOUT_CUSTOM_H
#define ABOUT_CUSTOM_H

#include "hwconfig.h"

#if (CONFIG_SCREEN_WIDTH >= 160) && (CONFIG_SCREEN_HEIGHT >= 128)

#define UI_CUSTOM_ABOUT

#include <stdint.h>
#include "core/graphics.h"
#include "ui/ui_default.h"

#define ABOUT_EDITION "DB2OE Edition"
#define ABOUT_REPO "github.com/UnImAtrIXzEr0"

/* Fork version ("1.0.0-beta.1"), empty for a build without a version tag,
 * and the commit it was built from (see meson.build). */
#ifndef FORK_VERSION
#define FORK_VERSION ""
#endif
#ifndef GIT_SHA
#define GIT_SHA ""
#endif

/* Credit lines shown before the OpenRTX authors */
static const char *const about_fork_lines[] = {
    "Fork: Dennis DB2OE",
    "OpenRTX authors:",
};

#define ABOUT_FORK_LINES \
    (sizeof(about_fork_lines) / sizeof(about_fork_lines[0]))

/**
 * Draw the custom About screen. The credits list scrolls with
 * ui_state->menu_selected, which is clamped to the end of the list.
 */
static void ui_drawCustomAbout(ui_state_t *ui_state)
{
    static const color_t grey = { 150, 150, 150, 255 };
    static const point_t name_pos = { 0, 22 };
    // With a version, the version line goes between edition and repository
    // and the credits list starts a few pixels lower
    const bool has_version = (FORK_VERSION[0] != '\0');
    const point_t edition_pos = { 0, has_version ? 36 : 38 };
    const point_t version_pos = { 0, 47 };
    const point_t repo_pos = { 0, has_version ? 57 : 52 };
    const int16_t list_y = has_version ? 75 : 70;

    gfx_clearScreen();

    gfx_print(name_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
              "OpenRTX");
    gfx_print(edition_pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
              ABOUT_EDITION);
    if (has_version)
        gfx_print(version_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, color_white,
                  "%s (%s)", FORK_VERSION, GIT_SHA);
#ifdef CONFIG_M17_CHIP_MIC
    if (ui_state->about_mic_shown)
        gfx_print(repo_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, yellow_fab413,
                  "M17 mic: %s",
                  last_state.settings.m17AdcMic ? "ADC (mod)" : "HR_C6000");
    else
#endif
        gfx_print(repo_pos, FONT_SIZE_6PT, TEXT_ALIGN_CENTER, grey, ABOUT_REPO);

    uint8_t total = ABOUT_FORK_LINES + author_num;
    uint8_t in_screen = (CONFIG_SCREEN_HEIGHT - 1 - list_y) / layout.menu_h + 1;
    uint8_t max_scroll = (total > in_screen) ? (total - in_screen) : 0;

    if (ui_state->menu_selected > max_scroll)
        ui_state->menu_selected = max_scroll;

    point_t pos = { 0, list_y };
    for (uint8_t item = 0; item < in_screen; item++) {
        uint8_t elem = ui_state->menu_selected + item;
        if (elem >= total)
            break;

        if (elem < ABOUT_FORK_LINES) {
            gfx_print(pos, layout.menu_font, TEXT_ALIGN_CENTER, yellow_fab413,
                      "%s", about_fork_lines[elem]);
        } else {
            gfx_print(pos, layout.menu_font, TEXT_ALIGN_CENTER, color_white,
                      "%s", authors[elem - ABOUT_FORK_LINES]);
        }

        pos.y += layout.menu_h;
    }
}

#endif

#endif /* ABOUT_CUSTOM_H */
