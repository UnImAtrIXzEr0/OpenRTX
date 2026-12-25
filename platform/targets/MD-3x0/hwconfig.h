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

/*
 * Channel knob but no left/right keys: in settings lists the knob changes
 * the value of the selected entry, up/down move the cursor.
 */
#define CONFIG_UI_KNOB_VALUE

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

/* Microphone audio input: the driver oversamples it, see audio_MDx.cpp */
#define CONFIG_MIC_GAIN 32

/* M17 decoded voice gain, as M17 audio is quite low on this radio */
#define CONFIG_M17_DECODE_GAIN 4

/*
 * Audio played by the MCU does not pass the volume knob: scale the samples
 */
#define CONFIG_SW_VOLUME

/*
 * Speech through the codec of the HR_C5000 instead, ahead of the knob. The
 * samples are divided by C5000_SPEAKER_LEVEL_DIV behind the limiter: peaks near
 * full scale overdrive the analog part, 12 dB less sounds clean (listening
 * test). Together with the decode gain, soft speech goes there at unity gain,
 * as with the vendor firmware.
 */
#define CONFIG_C5000_SPEAKER
#define C5000_SPEAKER_LEVEL_DIV 4.0f

/* Bytes of static memory for Codec2, see codec2_mem.c */
#define CONFIG_CODEC2_ARENA 12288

#ifdef __cplusplus
}
#endif

/* Message inbox and M17 SMS. */
#define CONFIG_MESSAGES
#define CONFIG_M17_SMS

/* Radio driver cannot detect a received CTCSS tone */
#define CONFIG_NO_CTCSS_RX

/* USB commands of a host tool: identification, settings, status, backup */
#define CONFIG_EFLASH_BACKUP

/* "ORTX-SMS": send an M17 SMS from a host tool over USB */
#define CONFIG_USB_SMS

/*
 * Test mode for a test bench on a PC ("ORTX-TEST" over USB, core/usb_test.h).
 * The lowest power of this radio is 1W, which is also the limit of the mode.
 */
#define CONFIG_USB_TEST

/* FM test signals for measurements, from the tone generator */
#define CONFIG_FM_TEST_SIGNALS

/*
 * Reference oscillator correction (setting "ref_trim" over USB), on top of the
 * factory calibration, for RX and TX in all modes: one step of the DAC moves
 * the 16.8 MHz VCTCXO by 0.03165 ppm (13.8 Hz at 435 MHz, measured on one UHF
 * MD-380), a third of a step on the MD-UV3x0.
 */
#define CONFIG_REF_TRIM
#define REF_TRIM_MAX 383

/* A USB bus reset ends the test mode (drivers/usb_vcom.h) */
#define CONFIG_USB_BUS_EVENTS

/*
 * Bench only, not for a release: record two ADC inputs and look into the
 * HR_C5000 ("ORTX-PROBE" over USB, drivers/baseband/c5000_probe.h).
 */
#define CONFIG_C5000_PROBE

/*
 * M17 transmission through the HR_C5000's own modem and microphone codec, which
 * needs no hardware modification: settings "m17_chip" and "m17_chip_mic" over
 * USB, default 1. Reception stays on the analog path. The microphone level is
 * measured on one unmodified UHF MD-380, for peaks at -8 to -10 dBFS.
 */
#define CONFIG_M17_CHIP_MODEM
#define CONFIG_M17_CHIP_NO_RX
#define M17_CHIP_DEFAULT 1
#define CONFIG_M17_CHIP_MIC
#define M17_CHIP_MIC_LEVEL_DB 14

#endif /* HWCONFIG_H */
