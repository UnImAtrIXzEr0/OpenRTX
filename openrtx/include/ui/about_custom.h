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
    static const point_t edition_pos = { 0, 38 };
    static const point_t repo_pos = { 0, 52 };
    static const int16_t list_y = 70;

    gfx_clearScreen();

    gfx_print(name_pos, FONT_SIZE_12PT, TEXT_ALIGN_CENTER, yellow_fab413,
              "OpenRTX");
    gfx_print(edition_pos, FONT_SIZE_8PT, TEXT_ALIGN_CENTER, color_white,
              ABOUT_EDITION);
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
