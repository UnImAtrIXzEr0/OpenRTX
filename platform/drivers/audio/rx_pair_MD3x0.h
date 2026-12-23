/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RX_PAIR_MD3X0_H
#define RX_PAIR_MD3X0_H

#include <stdbool.h>
#include <stddef.h>
#include "interfaces/audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Received M17 baseband of an MD-3x0 without the hardware modification.
 *
 * The radio splits the discriminator output into a voice band (PC3, about 300
 * to 3000 Hz) and a sub-audio band (PA2, below about 300 Hz). This input driver
 * samples both with ADC2, runs a FIR filter over each and adds the results,
 * which gives back the whole baseband. The filters are found by measurement.
 *
 * Circular double buffer mode only.
 */
extern const struct audioDriver MD3x0_rx_pair_audio_driver;

#define RX_PAIR_TAPS 61 ///< Length of each filter, at the stream's sample rate

/**
 * Set one coefficient, starting from all zeros after power-on. The newest
 * sample has index 0.
 *
 * @param index: 0 to RX_PAIR_TAPS - 1 for PC3, then the same number for PA2.
 * @param value: coefficient.
 * @return false if there is no such coefficient.
 */
bool rxPair_setTap(const size_t index, const float value);

/**
 * Use the filters, or pass on PC3 alone (after power-on), as needed with the
 * hardware modification.
 */
void rxPair_enable(const bool enable);

#ifdef __cplusplus
}
#endif

#endif /* RX_PAIR_MD3X0_H */
