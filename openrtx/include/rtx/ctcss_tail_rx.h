/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CTCSS_TAIL_RX_H
#define CTCSS_TAIL_RX_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Longest RX mute on a CTCSS phase shift while the tone is still received.
 * A sending station keeps the shift for about 200 ms (OpenRTX: 200 ms)
 * before its carrier ends; twice that covers it with margin and keeps a
 * false mute short.
 */
#define CTCSS_TAIL_RX_MAX_MS 400

/*
 * Shortest loss of the tone that ends a transmission. The tone detector of
 * the AT1846S drops for about 90 ms at the phase shift itself (test bench,
 * 2026-12-20), which must not end the mute.
 */
#define CTCSS_TAIL_RX_GAP_MS 150

/*
 * State of the RX squelch tail elimination: the transmitting station shifts
 * the phase of its CTCSS tone before it stops, the receiver mutes on the
 * shift until the transmission ends.
 *
 * The AT1846S keeps its shift flags set after a shift (test bench,
 * 2026-12-20: 0x1C bits 5:3 stayed 0x10 or 0x30, often until the next
 * transmission), so the flag value when the tone appears is the baseline
 * and only a change to a non-zero value during the transmission mutes. A
 * mute that lasts longer than CTCSS_TAIL_RX_MAX_MS is dropped and later
 * shifts are ignored until the transmission ends; a tone loss shorter than
 * CTCSS_TAIL_RX_GAP_MS does not end it.
 */
struct ctcssTailRx {
    bool tone;           ///< Transmission with tone (and tail on) going on.
    bool lost;           ///< Tone lost, waiting for CTCSS_TAIL_RX_GAP_MS.
    bool muted;          ///< Muted by a shift.
    bool block;          ///< Mute timed out, ignored until the end.
    uint8_t code;        ///< Last shift flag value.
    long long since;     ///< Start of the mute, ms.
    long long lostSince; ///< Start of the tone loss, ms.
};

static inline void ctcssTailRx_reset(struct ctcssTailRx *t)
{
    t->tone = false;
    t->lost = false;
    t->muted = false;
    t->block = false;
    t->code = 0;
    t->since = 0;
    t->lostSince = 0;
}

/**
 * Update the state, once per receive loop.
 *
 * @param t: state.
 * @param active: tone squelch open and tail elimination on.
 * @param code: shift flag value of the receiver, 0 for none, only read
 * while active.
 * @param now: current time, ms.
 * @return true when a transmission has just ended and the shift detection
 * of the receiver should be re-armed.
 */
static inline bool ctcssTailRx_update(struct ctcssTailRx *t, const bool active,
                                      const uint8_t code, const long long now)
{
    if (active == false) {
        if (t->tone == false)
            return false;

        if (t->lost == false) {
            t->lost = true;
            t->lostSince = now;
        }

        if ((now - t->lostSince) < CTCSS_TAIL_RX_GAP_MS)
            return false;

        ctcssTailRx_reset(t);
        return true;
    }

    t->lost = false;

    if (t->tone == false) {
        t->tone = true;
        t->code = code; // Baseline at the start of the transmission
        return false;
    }

    if ((code != t->code) && (code != 0) && (t->muted == false)
        && (t->block == false)) {
        t->muted = true;
        t->since = now;
    }

    if (t->muted && ((now - t->since) > CTCSS_TAIL_RX_MAX_MS)) {
        t->muted = false;
        t->block = true;
    }

    t->code = code;
    return false;
}

#ifdef __cplusplus
}
#endif

#endif /* CTCSS_TAIL_RX_H */
