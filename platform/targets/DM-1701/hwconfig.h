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

// Export the HR_C6000 driver only for C++ sources
#include "drivers/baseband/HR_C6000.h"

extern HR_C6000 C6000;

extern "C" {
#endif

enum AdcChannel {
    ADC_VOL_CH = 0,
    ADC_VBAT_CH = 1,
    ADC_MIC_CH = 3,
};

extern const struct spiCustomDevice c6000_spi;
extern const struct spiDevice nvm_spi;
extern const struct Adc adc1;

/* Device has a working real time clock */
#define CONFIG_RTC

/* Screen dimensions */
#define CONFIG_SCREEN_WIDTH 160
#define CONFIG_SCREEN_HEIGHT 128

/* Screen pixel format */
#define CONFIG_PIX_FMT_RGB565

/* Battery type */
#define CONFIG_BAT_LIION
#define CONFIG_BAT_NCELLS 2

/* Device supports M17 mode */
#define CONFIG_M17

/*
 * Channel knob but no left/right keys: in settings lists the knob changes
 * the value of the selected entry, up/down move the cursor.
 */
#define CONFIG_UI_KNOB_VALUE

/*
 * Microphone audio input.
 *
 * Oversample by 6, as on the MD-UV3x0 (same MCU, same timers): the mic ADC is
 * triggered by TIM2 at 84MHz, and 84MHz / 48kHz = 1750 is exact, so the mic
 * runs on exactly the same rate as the M17 baseband output and the codec2
 * queue between them no longer drops a voice frame about once a minute.
 */
#define CONFIG_MIC_GAIN 32
#define CONFIG_MIC_OVERSAMPLE 6

/*
 * Bytes of static memory for Codec2, see codec2_mem.c: a failed allocation
 * restarts the radio, and M17 needs most of the heap.
 */
#define CONFIG_CODEC2_ARENA 28672

/* Keep one codec thread instead of one per voice stream, see audio_codec.c */
#define CONFIG_CODEC_KEEP_THREAD

/*
 * Display backlight dimming. The backlight is on PD8, as on the MD-UV3x0: the
 * PWM is generated in hardware by USART3 (PD8 is its TX pin) fed by DMA, at
 * about 24kHz (platform/drivers/backlight/backlight_MDx.c). The DM-1701 has
 * no GPS, so USART3 is free. Untested on a real DM-1701.
 */
#define CONFIG_SCREEN_BRIGHTNESS

#ifdef __cplusplus
}
#endif

/* Message inbox and M17 SMS. */
#define CONFIG_MESSAGES
#define CONFIG_M17_SMS

/*
 * External flash backup and restore over USB (XMODEM), with the host commands
 * of core/backup.h. The DM-1701 has the same 16 MB SPI flash, flash map and
 * calibration in the security registers as the MD-UV3x0. Untested on a real
 * DM-1701.
 */
#define CONFIG_EFLASH_BACKUP

/* Channels saved on the radio, message inbox and templates, M17 stations:
 * same addresses as on the MD-UV3x0, at the end of the (unused) DMR user
 * database area */
#define CONFIG_DEVMEM
#define CONFIG_DEVMEM_ADDR 0xFA0000
#define CONFIG_MESSAGES_STORE_ADDR (CONFIG_DEVMEM_ADDR + 0x5000)
#define CONFIG_MESSAGES_STORE_SIZE 0x2000
/* Second copies, written in turn with the first ones (core/nvm_ab.h):
 * inbox +0x7000 (8 kB), M17 stations +0x9000. +0xF000 is the device memory
 * journal sector (core/devmem.c). */
#define CONFIG_MESSAGES_STORE_ADDR_B (CONFIG_DEVMEM_ADDR + 0x7000)
#define CONFIG_MSG_TEMPLATES_ADDR (CONFIG_DEVMEM_ADDR + 0x4000)

/* M17 Last Heard log: 4 sectors from +0xA000 (core/lastheard.h) */
#define CONFIG_LASTHEARD_ADDR (CONFIG_DEVMEM_ADDR + 0xA000)

/*
 * Features of the AT1846S and HR_C6000 drivers shared with the MD-UV3x0
 * (platform/drivers/baseband/radio_UV3x0.cpp). Untested on a real DM-1701.
 */

/* DTMF send and receive in FM mode */
#define CONFIG_DTMF

/*
 * FM voice as on the MD-UV3x0 (see its hwconfig.h): pre-emphasis in the HR_C6000
 * instead of the AT1846S, on or off only, with the deviation limiter of the
 * HR_C6000 for 12.5 and 25 kHz channels, and mic gains up to 6 dB above the
 * default. The values are those of the MD-UV3x0, not measured here yet. IQ
 * recordings of one DM-1701 before this change (firmware beta.4) show the same
 * speech deviation as on an RT3S at the same gain, within the spread of the
 * recordings (about 1 dB less, spread 2 dB, one voice each), so the defaults
 * need no offset.
 */
#define CONFIG_FM_PREEMPH_C6000
#define CONFIG_FM_PREEMPH_ONE_STAGE
#define CONFIG_FM_LIMITER
#define FM_LIMITER_12P5 2
#define FM_LIMITER_25 5
#define FM_MIC_ATT_NFM_DEFAULT 1
#define FM_MIC_ATT_FM_DEFAULT 3
#define FM_MIC_ATT_NFM_MIN (-5)
#define FM_MIC_ATT_FM_MIN (-3)

/* CTCSS squelch tail elimination (phase shift at the end of TX) */
#define CONFIG_CTCSS_TAIL

/* FM TX mic level from the AT1846S, for the level bar */
#define CONFIG_FM_MIC_LEVEL

/* Volume knob also lowers the AT1846S RX audio gain at the low end in FM */
#define CONFIG_FM_RX_VOLUME

/* Raw RSSI and noise of the AT1846S in the Info menu, for calibration */
#define CONFIG_RSSI_MEASURE

/* FM test signals from the AT1846S tone generator (Info > Test Page) */
#define CONFIG_FM_TEST_SIGNALS

/* MCU die temperature on the Info > Test Page */
#define CONFIG_MCU_TEMP

/*
 * M17 TX carrier correction (setting "m17_dc" over USB, 10 Hz steps). The
 * default comes from a single DM-1701 at 430 MHz: without a correction its M17
 * signal is about 275 Hz low (spectrum analyzer with a GPSDO reference) while
 * its FM carrier is on frequency, and +350 Hz gave the lowest bit error rate on
 * a hotspot. The offset has the opposite sign of the one of the MD-UV3x0 (-33).
 */
#define CONFIG_M17_DC_TRIM

/*
 * Reference oscillator correction (setting "ref_trim" over USB), on top of the
 * factory calibration, for RX and TX in all modes: one step moves the 26 MHz
 * VCXO by about 0.0966 ppm (42 Hz at 435 MHz, measured on an MD-UV380). For
 * radios whose calibration no longer fits, e.g. after a hardware mod.
 */
#define CONFIG_REF_TRIM
#define REF_TRIM_MAX 383
#define M17_DC_TRIM_DEFAULT 35

/* "ORTX-SMS": send an M17 SMS from a host tool over USB */
#define CONFIG_USB_SMS

/*
 * Test mode for a test bench on a PC ("ORTX-TEST" over USB, core/usb_test.h).
 * It starts only after ENTER on the radio, sends at most 1W and 30s at a time.
 */
#define CONFIG_USB_TEST

// A USB bus reset ends the test mode (drivers/usb_vcom.h)
#define CONFIG_USB_BUS_EVENTS

/*
 * TX power can be set below 1W. The steps come from measurements on an RT3S
 * and were never measured on a DM-1701, so the display marks them with "~".
 * They cannot exceed 1W: the APC never goes above the radio's own factory 1W
 * point there, only the drive level or the set point is lowered.
 */
#define CONFIG_TX_PWR_SUB_1W
#define CONFIG_TX_PWR_SUB_1W_APPROX

/*
 * M17 TX low shelf correction (setting "m17_tx_eq" over USB). Off by default:
 * the filter was fitted to the analog M17 path of an RT3S.
 */
#define CONFIG_M17_TX_EQ
#define M17_TX_EQ_DEFAULT 0

/*
 * RX frequency correction per band (settings "rx_trim_vhf", "rx_trim_uhf"
 * over USB, Hz, default 0) and the CTCSS hold time ("ctcss_hold", ms).
 */
#define CONFIG_RX_TRIM

/*
 * M17 also through the HR_C6000's own modem: setting "m17_chip" over USB.
 * Unlike on the MD-UV3x0 the analog paths stay the default: the deviation of
 * the chip's modem was never measured on a DM-1701.
 */
#define CONFIG_M17_CHIP_MODEM
#define M17_CHIP_DEFAULT 0

/* Hardware version is not known: Info > Hw Version would always show 0 */
#define CONFIG_NO_HW_VERSION

/* Left out on purpose: GPS (none fitted). */

#endif
