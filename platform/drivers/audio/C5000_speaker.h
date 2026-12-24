/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C5000_SPEAKER_H
#define C5000_SPEAKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "interfaces/audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Audio output driver for the speaker of the MD-3x0, through the codec of the
 * HR_C5000: the samples go to the chip over I2S and come out of its LINEOUT
 * pin, ahead of the volume knob, as DMR speech does with the vendor firmware.
 * The PWM output instead reaches the audio amplifier behind the knob.
 *
 * The chip has to be in its DMR mode for this, so it is used only while the
 * radio receives M17, which does not need the chip. In all other cases, and if
 * the chip gives no I2S clock, the stream goes to the PWM output, whose
 * configuration is the driver's one.
 *
 * Uses I2S3ext as slave transmitter and DMA1 Stream 5, channel 2.
 */
extern const struct audioDriver C5000_speaker_audio_driver;

/**
 * Select the output for the streams started from now on.
 *
 * @param on: true for the HR_C5000, false for the PWM output.
 */
void C5000speaker_enable(const bool on);

/**
 * @return true while a stream plays through the HR_C5000.
 */
bool C5000speaker_active();

/**
 * Change one register of the set-up written at the start of a stream. For
 * measurements.
 *
 * @param reg: register number.
 * @param value: value to be written.
 * @return false if the set-up is full.
 */
bool C5000speaker_changeSetup(const uint8_t reg, const uint8_t value);

/**
 * Go back to the default set-up.
 */
void C5000speaker_resetSetup();

/**
 * How samples go to the codec. For measurements.
 */
struct C5000speakerOptions {
    bool strict;    ///< Fail instead of falling back to the PWM output
    bool clockHigh; ///< I2S clock idle high instead of low
    uint8_t shift;  ///< Attenuation in steps of 6 dB
};

/**
 * Set the options for the streams started from now on.
 */
void C5000speaker_setOptions(const struct C5000speakerOptions *options);

/**
 * Give each stream longer than 3 s the next one of four variants: I2S clock
 * idle high and idle low, then both again 12 dB lower. For measurements.
 *
 * @param on: true to start with the first variant, false for the defaults.
 */
void C5000speaker_compare(const bool on);

/**
 * Counters since power-on.
 */
struct C5000speakerStats {
    uint32_t started; ///< Streams played through the HR_C5000
    uint32_t noClock; ///< Streams that found no I2S clock
    uint32_t stalled; ///< Streams whose I2S clock stopped
    uint32_t frames;  ///< Samples played, whole half buffers
};

void C5000speaker_getStats(struct C5000speakerStats *stats);

#ifdef __cplusplus
}

#include "drivers/baseband/HR_C5000.h"

/**
 * Initialise the driver. The I2S3 peripheral has to be initialised, see
 * stm32i2s_init().
 *
 * @param device: the baseband chip with the codec.
 */
void C5000speaker_init(HR_C5000 *device);
#endif

#endif /* C5000_SPEAKER_H */
