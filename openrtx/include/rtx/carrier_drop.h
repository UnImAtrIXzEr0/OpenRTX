/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CARRIER_DROP_H
#define CARRIER_DROP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * The carrier counts as gone when the RSSI falls by this much below its recent
 * level, dB, to a value which is close to the noise of a receiver, dBm.
 */
#define CARRIER_DROP_DB 15
#define CARRIER_DROP_MAX_DBM -105

/*
 * It is back when the RSSI returns to this distance from the level before, dB.
 */
#define CARRIER_BACK_DB 8

/*
 * A carrier that returns within this time after the drop was a fade: the audio
 * opens at once, for the time below, in which the tone detector finds the tone
 * again.
 */
#define CARRIER_FADE_MAX_MS 500
#define CARRIER_FADE_OPEN_MS 300

/*
 * Muting on the end of the carrier, for the tone squelch in FM: the detectors
 * need 100 ms and more to see that the CTCSS tone is gone, and until then a
 * station which ends without a phase shift of its tone leaves loud noise.
 */
struct carrierDrop {
    bool running;        ///< Reception with open audio going on.
    bool dropped;        ///< Carrier gone, mute.
    int32_t level;       ///< Recent peak of the RSSI, dBm.
    long long decay;     ///< Last time the peak was lowered, ms.
    long long since;     ///< Time of the drop, ms.
    long long openUntil; ///< Open without a tone after a fade, ms.
};

static inline void carrierDrop_reset(struct carrierDrop *c)
{
    c->running = false;
    c->dropped = false;
    c->level = 0;
    c->decay = 0;
    c->since = 0;
    c->openUntil = 0;
}

/**
 * Update the state, once per receive loop.
 *
 * @param c: state.
 * @param open: the tone squelch would have the audio open.
 * @param rssi: current RSSI, dBm.
 * @param now: current time, ms.
 * @return true if the audio should be open.
 */
static inline bool carrierDrop_update(struct carrierDrop *c, const bool open,
                                      const int32_t rssi, const long long now)
{
    if (c->dropped) {
        if (rssi >= (c->level - CARRIER_BACK_DB)) {
            const bool fade = (now - c->since) <= CARRIER_FADE_MAX_MS;
            c->dropped = false;
            c->running = fade;
            c->level = rssi;
            c->decay = now;
            c->openUntil = fade ? (now + CARRIER_FADE_OPEN_MS) : 0;
            return fade || open;
        }

        // The tone has ended as well and no fade lasts that long: done
        if ((open == false) && ((now - c->since) > CARRIER_FADE_MAX_MS))
            carrierDrop_reset(c);

        return false;
    }

    const bool on = open || (c->running && (now < c->openUntil));
    if (on == false) {
        carrierDrop_reset(c);
        return false;
    }

    // Peak which follows a slowly falling signal with 20 dB per second
    if ((c->running == false) || (rssi >= c->level)) {
        c->running = true;
        c->level = rssi;
        c->decay = now;
    } else if ((now - c->decay) >= 50) {
        c->level -= 1;
        c->decay = now;
    }

    if ((rssi <= CARRIER_DROP_MAX_DBM)
        && (rssi <= (c->level - CARRIER_DROP_DB))) {
        c->dropped = true;
        c->since = now;
        return false;
    }

    return on;
}

#ifdef __cplusplus
}
#endif

#endif /* CARRIER_DROP_H */
