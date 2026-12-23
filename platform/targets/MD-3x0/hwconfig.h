/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef HWCONFIG_H
#define HWCONFIG_H

#include "stm32f4xx.h"
#include "pinmap.h"

#ifdef __cplusplus
extern "C" {
#endif

enum adcChannel {
    ADC_VOL_CH = 0,
    ADC_VBAT_CH = 1,
    ADC_VOX_CH = 3,
    ADC_RSSI_CH = 8
};

extern const struct gpsDevice gps;
extern const struct spiDevice nvm_spi;
extern const struct spiCustomDevice pll_spi;
extern const struct spiCustomDevice c5000_spi;
extern const struct sky73210 pll;
extern const struct Adc adc1;

/* Device has a working real time clock */
#define CONFIG_RTC

/* Device supports an optional GPS chip */
#define CONFIG_GPS
#define CONFIG_GPS_STM32_USART3
#define CONFIG_NMEA_RBUF_SIZE 128

/* Device has a channel selection knob */
#define CONFIG_KNOB_ABSOLUTE

/* Screen dimensions */
#define CONFIG_SCREEN_WIDTH 160
#define CONFIG_SCREEN_HEIGHT 128

/* Screen pixel format */
#define CONFIG_PIX_FMT_RGB565

/* Screen has adjustable brightness */
#define CONFIG_SCREEN_BRIGHTNESS

/* Battery type */
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

/* Device supports M17 mode */
#define CONFIG_M17

/* Microphone audio input */
#define CONFIG_MIC_GAIN 32
#define CONFIG_MIC_OVERSAMPLE 8

/* M17 decoded voice gain, as M17 audio is quite low on this radio */
#define CONFIG_M17_DECODE_GAIN 2

#ifdef __cplusplus
}
#endif

/* Message inbox and M17 SMS. */
#define CONFIG_MESSAGES
#define CONFIG_M17_SMS

/* Radio driver cannot detect a received CTCSS tone */
#define CONFIG_NO_CTCSS_RX

/*
 * CTCSS tone level. Full scale gave 2.2kHz of deviation on a UHF MD-380 at
 * 435MHz; this is meant to give about 650Hz, not measured yet.
 */
#define CONFIG_CTCSS_PWM_LEVEL 75

/* USB commands of a host tool: identification, settings, status, backup */
#define CONFIG_EFLASH_BACKUP

/* "ORTX-SMS": send an M17 SMS from a host tool over USB */
#define CONFIG_USB_SMS

/*
 * Test mode for a test bench on a PC ("ORTX-TEST" over USB, core/usb_test.h).
 * The lowest power of this radio is 1W, which is also the limit of the mode.
 */
#define CONFIG_USB_TEST

/* A USB bus reset ends the test mode (drivers/usb_vcom.h) */
#define CONFIG_USB_BUS_EVENTS

/*
 * Bench only, not for a release: record two ADC inputs and look into the
 * HR_C5000 ("ORTX-PROBE" over USB, drivers/baseband/c5000_probe.h).
 */
#define CONFIG_C5000_PROBE

#endif /* HWCONFIG_H */
