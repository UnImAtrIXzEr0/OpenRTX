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

extern const struct gpsDevice gps;
extern const struct spiCustomDevice c6000_spi;
extern const struct spiDevice nvm_spi;
extern const struct Adc adc1;

/* Device has a working real time clock */
#define CONFIG_RTC

/* Device supports an optional GPS chip */
#define CONFIG_GPS
#define CONFIG_GPS_STM32_USART1
#define CONFIG_NMEA_RBUF_SIZE 128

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

/* TX power can be set below 1W (APC set point extrapolated below the 1W cal) */
#define CONFIG_TX_PWR_SUB_1W

/*
 * Microphone audio input.
 *
 * The mic ADC is oversampled by 6 and decimated in the mic driver (see
 * micPaths in audio_MDx.cpp), so the codec gets 8 kHz from both mic paths.
 * By 6, not 8: the mic ADC is triggered by TIM2, clocked at 84MHz,
 * and 84MHz / 48kHz = 1750 is exact, while 84MHz / 64kHz = 1312.5 is not and
 * truncates to 64.024kHz. At 48kHz the mic runs on exactly the same rate as
 * the M17 baseband output (TIM7, also 84MHz / 1750), so the codec2 queue
 * between them no longer fills up and drops a 20ms voice frame about once a
 * minute during a transmission.
 *
 * M17 mic gain 32 (30 dB), as on the MD-3x0 and the DM-1701. 36 dB gave +4 dB
 * at Codec2 without clipping on the bench (one speaker, soft limiter), but on
 * the air an MD-380 heard the RT3S overdriven; 30 dB sounded clean there.
 */
#define CONFIG_MIC_GAIN 32

/*
 * FM mic gain on 12.5 kHz channels -1 dB. The pre-emphasis in the HR_C6000 is 4
 * to 5 dB quieter in a receiver than the one of the AT1846S was at -4 dB. Loud
 * speech on one RT3S, one speaker, compressor off: highest peak 2.13 kHz, held
 * by the limiter. 25 kHz channels -3 dB: loud speech at 0 dB had 4.56 kHz.
 */
#define FM_MIC_ATT_NFM_DEFAULT 1
#define FM_MIC_ATT_FM_DEFAULT 3

/* Highest FM mic gains, 6 dB above the default: +5 and +3 dB */
#define FM_MIC_ATT_NFM_MIN (-5)
#define FM_MIC_ATT_FM_MIN (-3)

/*
 * Bytes of static memory for Codec2, see codec2_mem.c: a failed allocation
 * restarts the radio, and M17 needs most of the heap.
 */
#define CONFIG_CODEC2_ARENA 28672

/* Keep one codec thread instead of one per voice stream, see audio_codec.c */
#define CONFIG_CODEC_KEEP_THREAD

/*
 * Display backlight dimming.
 *
 * The backlight is on PD8, which has no timer output compare channel. The PWM
 * is generated in hardware by TIM1 and two DMA streams that set and clear the
 * pin, at about 1kHz: see platform/drivers/backlight/backlight_MDx.c. At 100% brightness
 * the pin is driven as a plain GPIO, exactly as without dimming support.
 */
#define CONFIG_SCREEN_BRIGHTNESS

#ifdef __cplusplus
}
#endif

/* Message inbox and M17 SMS. */
#define CONFIG_MESSAGES

/* External flash backup and restore over USB (XMODEM) */
#define CONFIG_EFLASH_BACKUP
#define CONFIG_M17_SMS

/* DTMF send and receive in FM mode */
#define CONFIG_DTMF

/*
 * FM pre-emphasis is on or off only. "double" (HR_C6000 and AT1846S) is gone: no
 * receiver takes back two stages, and the AT1846S one comes after the
 * limiter of the HR_C6000, so that the deviation would not be held.
 */
#define CONFIG_FM_PREEMPH_ONE_STAGE

/* CTCSS squelch tail elimination (phase shift at the end of TX) */
#define CONFIG_CTCSS_TAIL

/*
 * No CONFIG_FM_MIC_LEVEL: the mic level of the AT1846S does not see the voice.
 * It reads -46 dB on an RT3S, for loud speech as well as with the microphone
 * cut off, and only a click at the start of the transmission.
 */

/* Volume knob also lowers the AT1846S RX audio gain at the low end in FM */
#define CONFIG_FM_RX_VOLUME

/* Raw RSSI and noise of the AT1846S in the Info menu, for calibration */
#define CONFIG_RSSI_MEASURE

/* MCU die temperature on the Info > Test Page */
#define CONFIG_MCU_TEMP

/* FM test signals from the AT1846S tone generator (Info > Test Page) */
#define CONFIG_FM_TEST_SIGNALS

/*
 * Test mode for a test bench on a PC ("ORTX-TEST" over USB, core/usb_test.h):
 * frequency, mode, power, test signal and transmissions of limited length.
 */
#define CONFIG_USB_TEST

// A USB bus reset ends the test mode (drivers/usb_vcom.h)
#define CONFIG_USB_BUS_EVENTS

/* "ORTX-SMS": send an M17 SMS from a host tool over USB */
#define CONFIG_USB_SMS

/*
 * M17 TX carrier correction (setting "m17_dc" over USB, 10 Hz steps): moves
 * the reference oscillator during M17 transmissions to cancel the offset of
 * about +300 Hz against FM that comes from the HR_C6000 line input path.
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

/*
 * Drift of the carrier after the start of a transmission: the modulation output
 * of the HR_C6000 steps when it is switched to TX and pulls the 26 MHz VCXO
 * through its coupling capacitors, which then settle with this time constant.
 * Start values in ppb. Measured on one RT3S against a GPSDO, the same for FM
 * and M17 and all power levels. In the pauses it comes back a little faster.
 */
#define CONFIG_TX_DRIFT_TRIM
#define TX_DRIFT_TAU_MS 720
#define TX_DRIFT_BACK_MS 600
#define TX_DRIFT_PPB_UHF 350
#define TX_DRIFT_PPB_VHF 215

/*
 * Default M17 TX carrier correction, in 10 Hz units. Measured on a single
 * MD-UV380 (RT3S) with m17_cal against the FM carrier: +377 Hz at 435 MHz
 * and +329 Hz at 145.5 MHz uncorrected, +13 Hz on both bands with -33. That was
 * the analog baseband at the start of a transmission. With the chip's modem and
 * after the carrier has settled, -33 was 71 and 45 Hz too low against FM, -27
 * is within about 15 Hz (GPSDO).
 */
#define M17_DC_TRIM_DEFAULT -27

/*
 * M17 TX low shelf correction (setting "m17_tx_eq" over USB, 0 = off): the
 * M17 transmit path of one MD-UV380 (RT3S) put out about 3.3 dB too much
 * modulation below 20 Hz on 2 m and 70 cm (zero 68.3 Hz, pole 46.8 Hz). With
 * the inverse filter the symbol EVM went from 9-10 % to 5-6 %, deviation,
 * adjacent channel power and FM unchanged. Values from that one radio only.
 */
#define CONFIG_M17_TX_EQ
#define M17_TX_EQ_DEFAULT 1

/*
 * M17 also through the HR_C6000's own modem instead of the analog baseband
 * paths: setting "m17_chip" over USB, default 1, 0 = analog, or for a test
 * ("ORTX-TEST m17chip") until power-off.
 */
#define CONFIG_M17_CHIP_MODEM
#define M17_CHIP_DEFAULT 1

/*
 * With the chip's modem, take the M17 microphone from the HR_C6000's codec
 * over I2S instead of the ADC, which needs the mic hardware mod. Setting
 * "m17_chip_mic" over USB, default 1, 0 = ADC; the code 17642 ("17", "MIC")
 * typed on Info > About switches it on the radio, and "ORTX-TEST m17mic" for a
 * test until power-off. The codec's samples are this many dB above the ADC's:
 * 31.7 dB on an MD-UV390 (upstream PR 596), 30.9 and 32.5 dB measured on one
 * RT3S.
 */
#define CONFIG_M17_CHIP_MIC
#define M17_CHIP_MIC_LEVEL_DB 32

/*
 * FM pre-emphasis "single" in the HR_C6000 instead of the AT1846S. Tones on an
 * RT3S, 2.5 against 1 kHz: the stage of the HR_C6000 lifts by 10.2 dB (6.7 dB
 * in an earlier run at higher level), the one of the AT1846S only by 3.2 to
 * 3.7 dB. 750 us would be 8 dB.
 */
#define CONFIG_FM_PREEMPH_C6000

/*
 * FM deviation limiter of the HR_C6000 while transmitting FM (register 0x3F),
 * for 12.5 and 25 kHz channels. The pre-emphasis comes behind it. Loud speech
 * with the highest gain and CONFIG_FM_PREEMPH_C6000 on an RT3S, highest peak:
 * 12.5 kHz 3.05 kHz with 3 and 2.07 kHz with 2, 25 kHz 5.7 kHz with 6 and
 * 4.56 kHz with 5. "ORTX-TEST fmlimit" changes them for a test until power-off.
 */
#define CONFIG_FM_LIMITER
#define FM_LIMITER_12P5 2
#define FM_LIMITER_25 5

/*
 * RX frequency correction per band (settings "rx_trim_vhf", "rx_trim_uhf"
 * over USB, Hz, default 0), and the CTCSS hold time over USB ("ctcss_hold",
 * ms). One RT3S had its NFM receive filter centred about 0.7 kHz above its
 * own carrier on 70 cm; -700 Hz there made 2 m worse, so each band has its
 * own value.
 */
#define CONFIG_RX_TRIM

/* Channels saved on the radio: 64 slots in 3 flash sectors from this address,
 * at the end of the (unused) DMR user database area */
#define CONFIG_DEVMEM
#define CONFIG_DEVMEM_ADDR 0xFA0000

/* Message inbox saved in the device memory area (8 kB from +0x5000), message
 * templates at +0x4000, M17 stations at +0x3000 */
#define CONFIG_MESSAGES_STORE_ADDR (CONFIG_DEVMEM_ADDR + 0x5000)
#define CONFIG_MESSAGES_STORE_SIZE 0x2000
/* Second copies, written in turn with the first ones (core/nvm_ab.h):
 * inbox +0x7000 (8 kB), M17 stations +0x9000. +0xF000 is the device memory
 * journal sector (core/devmem.c). */
#define CONFIG_MESSAGES_STORE_ADDR_B (CONFIG_DEVMEM_ADDR + 0x7000)
#define CONFIG_MSG_TEMPLATES_ADDR (CONFIG_DEVMEM_ADDR + 0x4000)

/* M17 Last Heard log: 4 sectors from +0xA000 (core/lastheard.h) */
#define CONFIG_LASTHEARD_ADDR (CONFIG_DEVMEM_ADDR + 0xA000)

#endif /* HWCONFIG_H */
