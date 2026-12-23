/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#include <at32f423.h>
#include "pinmap.h"

enum adcChannel {
    ADC_VBAT_CH = 20,
};

extern const struct spiCustomDevice display_spi;
extern const struct spiCustomDevice flash_spi;
extern const struct Adc adc1;

/* Screen dimensions */
#define CONFIG_SCREEN_WIDTH 128
#define CONFIG_SCREEN_HEIGHT 64

#define CONFIG_SCREEN_CONTRAST
#define CONFIG_DEFAULT_CONTRAST 91

/* Screen has adjustable brightness */
#define CONFIG_SCREEN_BRIGHTNESS

/* Screen pixel format */
#define CONFIG_PIX_FMT_BW

/* Battery type */
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

/* Hardware version is not known: Info > Hw Version would always show 0 */
#define CONFIG_NO_HW_VERSION

/* No driver yet for beeps and for audio from the MCU to the speaker */
#define CONFIG_NO_VOICE_OUTPUT

/* Radio driver cannot detect a received CTCSS tone */
#define CONFIG_NO_CTCSS_RX

#endif
