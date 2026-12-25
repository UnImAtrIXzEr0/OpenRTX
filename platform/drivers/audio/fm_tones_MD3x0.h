/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef FM_TONES_MD3X0_H
#define FM_TONES_MD3X0_H

#include <stdint.h>

/*
 * CTCSS and DTMF reception in software for the MD-3x0, whose chips decode
 * neither: ADC2 samples the sub-audio input (PA2) and the voice band (PC3)
 * while the radio receives FM. To be used by the RTX thread only.
 */

/**
 * Start the reception or change its parameters. The decoders keep their state
 * if nothing has changed.
 *
 * @param frequency: receive frequency, Hz.
 * @param tone: CTCSS tone to look for, in 0.1 Hz, 0 for none.
 */
void fmTones_start(const uint32_t frequency, const uint16_t tone);

/**
 * Stop the reception and free the ADC.
 */
void fmTones_stop();

/**
 * Decode what was sampled since the last call. The ring holds 100 ms.
 */
void fmTones_update();

/**
 * @return true while the CTCSS tone is received.
 */
bool fmTones_ctcssDetected();

/**
 * @return number of phase shifts of the CTCSS tone, see CtcssRx::tail().
 */
uint8_t fmTones_ctcssTail();

/**
 * Set the number of phase shifts back to zero.
 */
void fmTones_rearmTail();

/**
 * @return the next DTMF digit received, 0 for none. Each one is returned once.
 */
char fmTones_readDtmf();

/**
 * Levels for the test bench.
 *
 * @param amplitude: CTCSS tone, ADC steps peak.
 * @param percent: share of the tone in the sub-audio band, 0 to 100.
 */
void fmTones_ctcssLevel(uint16_t *amplitude, uint8_t *percent);

#endif /* FM_TONES_MD3X0_H */
