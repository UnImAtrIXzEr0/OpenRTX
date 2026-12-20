/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CTCSS_TAIL_RX_H
#define CTCSS_TAIL_RX_H

#include <stdbool.h>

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
 * State of the RX squelch tail elimination: the transmitting station shifts
 * the phase of its CTCSS tone before it stops, the receiver mutes on the
 * shift until the tone is gone.
 *
 * The AT1846S keeps its shift flag set after a shift (test bench, 2026-12-20:
 * 0x1C stayed 0x2f11/0x2f31), so the flag state when the tone appears is
 * the baseline and only a change during the transmission mutes. A mute that
 * lasts longer than CTCSS_TAIL_RX_MAX_MS is dropped and the shift ignored
 * until the tone is gone.
 */
struct ctcssTailRx {
    bool tone;       ///< Tone received (and tail on) in the last update.
    bool flag;       ///< Last shift flag.
    bool muted;      ///< Muted by a shift.
    bool block;      ///< Mute timed out, ignored until the tone is gone.
    long long since; ///< Start of the mute, ms.
};

static inline void ctcssTailRx_reset(struct ctcssTailRx *t)
{
    t->tone = false;
    t->flag = false;
    t->muted = false;
    t->block = false;
    t->since = 0;
}

/**
 * Update the state, once per receive loop.
 *
 * @param t: state.
 * @param active: tone squelch open and tail elimination on.
 * @param shift: shift flag of the receiver, only read while active.
 * @param now: current time, ms.
 * @return true when the tone has just gone and the shift detection of the
 * receiver should be re-armed.
 */
static inline bool ctcssTailRx_update(struct ctcssTailRx *t, const bool active,
                                      const bool shift, const long long now)
{
    if (active == false) {
        bool rearm = t->tone;
        ctcssTailRx_reset(t);
        return rearm;
    }

    if (t->tone == false) {
        t->flag = shift; // Baseline at tone start
    } else if (shift && (t->flag == false) && (t->block == false)) {
        t->muted = true;
        t->since = now;
    }

    if (t->muted && ((now - t->since) > CTCSS_TAIL_RX_MAX_MS)) {
        t->muted = false;
        t->block = true;
    }

    t->flag = shift;
    t->tone = true;
    return false;
}

#ifdef __cplusplus
}
#endif

#endif /* CTCSS_TAIL_RX_H */
