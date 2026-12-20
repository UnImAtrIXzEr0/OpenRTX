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
 * Receiver side of the PRBS9 sequence: locks onto the received bits and then
 * counts the bits that differ from the sequence. The lock is taken once 18
 * bits in a row follow the sequence (9 to fill the register, 9 to confirm)
 * and dropped again when more than a quarter of the bits of a frame are
 * wrong, so a receiver can start in the middle of a transmission.
 */
class Prbs9Checker
{
public:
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
        frameBits = 0;
        frameErrors = 0;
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
        frameBits = 0;
        frameErrors = 0;

        for (size_t i = 0; i < count; i++) {
            uint8_t rx = (bits[i / 8] >> (7 - (i % 8))) & 1;
            uint8_t expected = ((state >> 8) ^ (state >> 4)) & 1;

            if (locked) {
                // Free running: the register follows the sequence, not
                // the received bits, so one error counts once
                state = ((state << 1) | expected) & 0x1FF;
                frameBits++;
                if (rx != expected)
                    frameErrors++;
            } else {
                // Self synchronising: fill the register with received bits
                matches = (rx == expected) ? matches + 1 : 0;
                state = ((state << 1) | rx) & 0x1FF;
                if (matches >= 18)
                    locked = true;
            }
        }

        if (locked && (frameErrors * 4 > frameBits)) {
            locked = false;
            matches = 0;
            frameBits = 0;
            frameErrors = 0;
        }

        totalBits += frameBits;
        totalErrors += frameErrors;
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
    uint16_t state;
    uint8_t matches;
    bool locked;
    uint32_t frameBits;
    uint32_t frameErrors;
    uint32_t totalBits;
    uint32_t totalErrors;
};

} // namespace M17

#endif // M17_PRBS9_H
