/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef TEST_SIGNAL_H
#define TEST_SIGNAL_H

/**
 * Test signals sent instead of the microphone, selected on Info > Test Page.
 * The selection is never saved: it is off after every power-on, and the UI
 * turns it off after one transmission or five minutes without one. FM
 * signals only act in FM mode, M17 signals only in M17 mode.
 */
enum testSignal
{
    TEST_OFF = 0,
    TEST_FM_1K,       ///< FM: 1 kHz tone from the radio's tone generator
    TEST_FM_2TONE,    ///< FM: 700 Hz + 1900 Hz tones
    TEST_FM_CARRIER,  ///< FM: carrier without voice, CTCSS kept
    TEST_M17_CAL,     ///< M17: +3 +3 -3 -3 symbols, 1.2 kHz, 3394 Hz dev.
    TEST_M17_MUTE,    ///< M17: voice frames of silence
    TEST_M17_OUTER,   ///< M17: +3 -3 symbols, 2.4 kHz tone
    TEST_M17_INNER,   ///< M17: +1 -1 symbols, 2.4 kHz tone
    TEST_M17_BERT,    ///< M17: BERT frames with the PRBS9 sequence
    TEST_NUM
};

/**
 * @param signal: test signal.
 * @return true for a test signal sent in FM mode.
 */
static inline bool testSignalIsFm(const unsigned signal)
{
    return (signal >= TEST_FM_1K) && (signal <= TEST_FM_CARRIER);
}

/**
 * @param signal: test signal.
 * @return true for a test signal sent in M17 mode.
 */
static inline bool testSignalIsM17(const unsigned signal)
{
    return (signal >= TEST_M17_CAL) && (signal <= TEST_M17_BERT);
}

#endif /* TEST_SIGNAL_H */
