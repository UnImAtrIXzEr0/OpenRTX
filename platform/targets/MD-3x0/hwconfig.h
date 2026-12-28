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

/*
 * FM mic gain on 12.5 kHz channels -4 dB, as on the MD-UV3x0: 2.3 kHz of peak
 * deviation, held by the limiter, for normal and loud speech. 4.5 dB above the
 * TYT firmware, see fmMicGain() in radio_MD3x0.cpp. 25 kHz channels -3 dB, as on
 * the MD-UV3x0: between the measured 3.1 kHz at -6 dB and 4.5 kHz at 0 dB.
 */
#define FM_MIC_ATT_NFM_DEFAULT 4
#define FM_MIC_ATT_FM_DEFAULT 3

/* M17 decoded voice gain, as M17 audio is quite low on this radio */
#define CONFIG_M17_DECODE_GAIN 4

/*
 * The highest FM mic gain on 12.5 kHz channels is -3 dB: it stands for +9 dB in
 * the HR_C5000, which mutes the microphone with more, see setInputGain().
 */
#define FM_MIC_ATT_NFM_MIN 3

/*
 * Audio played by the MCU does not pass the volume knob: scale the samples
 */
#define CONFIG_SW_VOLUME

/*
 * Speech through the codec of the HR_C5000 instead, ahead of the knob. The
 * samples are divided by C5000_SPEAKER_LEVEL_DIV behind the limiter: peaks near
 * full scale overdrive the analog part, 12 dB less sounds clean (listening
 * test). The decode gain is divided by C5000_SPEAKER_GAIN_DIV ahead of the
 * limiter: speech peaks are at -12 to -5 dBFS, and with the full decode gain
 * the limiter acts on everything above -18 dBFS, which is heard as distortion.
 */
#define CONFIG_C5000_SPEAKER
#define C5000_SPEAKER_GAIN_DIV 2.0f
#define C5000_SPEAKER_LEVEL_DIV 4.0f

/* Bytes of static memory for Codec2, see codec2_mem.c */
#define CONFIG_CODEC2_ARENA 28672

/* Keep one codec thread instead of one per voice stream, see audio_codec.c */
#define CONFIG_CODEC_KEEP_THREAD

#ifdef __cplusplus
}
#endif

/* Message inbox and M17 SMS. */
#define CONFIG_MESSAGES
#define CONFIG_M17_SMS

/*
 * CTCSS squelch tail elimination. The tone is sent by the tone generator and
 * detected in software (drivers/audio/fm_tones_MD3x0.h).
 */
#define CONFIG_CTCSS_TAIL

/*
 * DTMF, also turns on the FM audio settings. Their place in the stored settings
 * is the end, as they came later than on other radios. The software decoder
 * returns each digit once.
 */
#define CONFIG_DTMF
#define CONFIG_DTMF_SETTINGS_LAST
#define CONFIG_DTMF_RX_QUEUE

/* FM audio settings without a counterpart in the hardware */
#define CONFIG_FM_PREEMPH_ONE_STAGE
#define CONFIG_NO_FM_MIC_AGC
#define CONFIG_NO_FM_DEEMPH_SWITCH

/* TX power can be set below 1W, see apcValue() in radio_MD3x0.cpp */
#define CONFIG_TX_PWR_SUB_1W

/* Temperature sensor of the MCU, for the test page */
#define CONFIG_MCU_TEMP

/*
 * Channels, M17 stations, messages and the Last Heard log stored by the radio
 * itself, at the same place of the external flash as on the MD-UV3x0.
 */
#define CONFIG_DEVMEM
#define CONFIG_DEVMEM_ADDR 0xFA0000
#define CONFIG_MESSAGES_STORE_ADDR (CONFIG_DEVMEM_ADDR + 0x5000)
#define CONFIG_MESSAGES_STORE_SIZE 0x2000
#define CONFIG_MESSAGES_STORE_ADDR_B (CONFIG_DEVMEM_ADDR + 0x7000)
#define CONFIG_MSG_TEMPLATES_ADDR (CONFIG_DEVMEM_ADDR + 0x4000)
#define CONFIG_LASTHEARD_ADDR (CONFIG_DEVMEM_ADDR + 0xA000)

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
