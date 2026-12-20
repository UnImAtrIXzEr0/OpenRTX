/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_PRBS9_H
#define M17_PRBS9_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>
#include <cstddef>

namespace M17
{

/**
 * Number of PRBS9 bits carried by a BERT frame (M17 specification).
 */
static constexpr size_t BERT_BITS = 197;

/**
 * Bytes holding the BERT_BITS payload bits.
 */
static constexpr size_t BERT_PAYLOAD_BYTES = (BERT_BITS + 7) / 8;

/**
 * PRBS9 sequence of the M17 BERT frames: polynomial x^9 + x^5 + 1, all ones
 * seed, carried on from one frame to the next.
 */
class Prbs9Generator
{
public:
    Prbs9Generator() : state(0x1FF)
    {
    }

    /**
     * Restart the sequence from its seed.
     */
    void reset()
    {
        state = 0x1FF;
    }

    /**
     * Next bit of the sequence.
     *
     * @return the bit, 0 or 1.
     */
    uint8_t next()
    {
        uint8_t bit = ((state >> 8) ^ (state >> 4)) & 1;
        state = ((state << 1) | bit) & 0x1FF;
        return bit;
    }

private:
    uint16_t state;
};

/**
 * Receiver side of the PRBS9 sequence, as the M17 spec describes it: locks
 * onto the received bits once 18 bits in a row follow the sequence (9 to fill
 * the register, 9 to confirm), then counts the bits that differ from the
 * free running sequence. It synchronises again when 25 of the last 128 bits
 * compared since the lock are wrong, as after a missed frame, so a receiver
 * can also start in the middle of a transmission. Bits received while
 * synchronising are not counted.
 */
class Prbs9Checker
{
public:
    /** Bits of the sliding window watched for a loss of synchronisation. */
    static constexpr uint8_t WINDOW_BITS = 128;

    /** Errors in the window that start a new synchronisation. */
    static constexpr uint8_t RESYNC_ERRORS = 25;

    Prbs9Checker()
    {
        reset();
    }

    /**
     * Forget the lock and the counters.
     */
    void reset()
    {
        state = 0;
        matches = 0;
        locked = false;
        clearWindow();
        totalBits = 0;
        totalErrors = 0;
    }

    /**
     * Check the decoded bits of one BERT frame.
     *
     * @param bits: frame payload, MSB first.
     * @param count: number of bits.
     */
    void checkFrame(const uint8_t *bits, const size_t count)
    {
        for (size_t i = 0; i < count; i++) {
            uint8_t rx = (bits[i / 8] >> (7 - (i % 8))) & 1;
            uint8_t expected = ((state >> 8) ^ (state >> 4)) & 1;

            if (locked) {
                // Free running: the register follows the sequence, not
                // the received bits, so one error counts once
                state = ((state << 1) | expected) & 0x1FF;
                bool error = (rx != expected);
                totalBits++;
                if (error)
                    totalErrors++;

                if (windowAdd(error) >= RESYNC_ERRORS) {
                    locked = false;
                    matches = 0;
                }
            } else {
                // Self synchronising: fill the register with received bits
                matches = (rx == expected) ? matches + 1 : 0;
                state = ((state << 1) | rx) & 0x1FF;
                if (matches >= 18) {
                    locked = true;
                    clearWindow();
                }
            }
        }
    }

    /**
     * @return true while locked onto the sequence.
     */
    bool isLocked() const
    {
        return locked;
    }

    /**
     * @return bits checked since the last reset.
     */
    uint32_t bits() const
    {
        return totalBits;
    }

    /**
     * @return bits differing from the sequence since the last reset.
     */
    uint32_t errors() const
    {
        return totalErrors;
    }

private:
    /**
     * Empty the error window.
     */
    void clearWindow()
    {
        window[0] = 0;
        window[1] = 0;
        windowErrors = 0;
    }

    /**
     * Shift one compared bit into the error window.
     *
     * @param error: the bit was wrong.
     * @return errors among the last WINDOW_BITS bits.
     */
    uint8_t windowAdd(const bool error)
    {
        if ((window[1] >> 63) & 1)
            windowErrors--;

        window[1] = (window[1] << 1) | (window[0] >> 63);
        window[0] = (window[0] << 1) | (error ? 1 : 0);
        if (error)
            windowErrors++;

        return windowErrors;
    }

    uint16_t state;
    uint8_t matches;
    bool locked;
    uint64_t window[2];   ///< Last WINDOW_BITS compared bits, 1 = error.
    uint8_t windowErrors; ///< Errors in the window.
    uint32_t totalBits;
    uint32_t totalErrors;
};

} // namespace M17

#endif // M17_PRBS9_H
