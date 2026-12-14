/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DTMF_H
#define DTMF_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * DTMF sender for FM transmissions: plays digits from the keypad as long as
 * a key is held, or a stored sequence with fixed tone and pause durations.
 * The tone pair to transmit is read with dtmf_getTones() and handed to the
 * radio through the rtx configuration. The digits sent in a transmission
 * are shown on screen, see dtmf_txDigits(); there is no sidetone, the
 * speaker path is not heard while transmitting.
 */

#define DTMF_SEQ_LEN 16 ///< Maximum length of a stored DTMF sequence
#define DTMF_MEM_NUM 4  ///< Number of stored DTMF sequences

/**
 * Check if a character is a DTMF digit: '0'-'9', 'A'-'D', '*' or '#'.
 *
 * @param c: character to check.
 * @return true if c is a DTMF digit.
 */
bool dtmf_isDigit(const char c);

/**
 * Start sending a DTMF digit for as long as its key is held. Any sequence
 * being sent is stopped.
 *
 * @param c: DTMF digit.
 * @param now: current time, in ms.
 */
void dtmf_keyDown(const char c, const long long now);

/**
 * The key of the digit being sent was released: the tone stops once it has
 * lasted the minimum digit duration.
 */
void dtmf_keyUp();

/**
 * Send a sequence of DTMF digits. Characters which are not DTMF digits are
 * skipped.
 *
 * @param seq: DTMF sequence, NUL terminated.
 * @param now: current time, in ms.
 * @return 0 on success, -EINVAL if the sequence holds no DTMF digit.
 */
int dtmf_sendSequence(const char *seq, const long long now);

/**
 * Stop sending DTMF tones immediately.
 */
void dtmf_stop();

/**
 * Advance the DTMF sender. Has to be called periodically from the UI thread
 * with the state mutex held.
 *
 * @param txOngoing: true if the radio is transmitting, sending stops when
 * the transmission ends.
 * @param now: current time, in ms.
 * @return true if the tone to transmit has changed.
 */
bool dtmf_task(const bool txOngoing, const long long now);

/**
 * Get the tone pair currently to be transmitted.
 *
 * @param low: low tone frequency in Hz, 0 if no tone is to be sent.
 * @param high: high tone frequency in Hz, 0 if no tone is to be sent.
 */
void dtmf_getTones(uint16_t *low, uint16_t *high);

/**
 * Digits sent in the current transmission, oldest first, for the display.
 * Emptied when a new transmission starts.
 *
 * @return a NUL-terminated string of at most DTMF_SEQ_LEN digits.
 */
const char *dtmf_txDigits();

#ifdef __cplusplus
}
#endif

#endif // DTMF_H
