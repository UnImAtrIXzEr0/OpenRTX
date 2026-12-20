/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BANDPLAN_H
#define BANDPLAN_H

#include <stdbool.h>
#include <stdint.h>
#include "core/settings.h"
#include "core/datatypes.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Look up the repeater shift for a receive frequency in a band plan.
 *
 * The band plans hold the repeater output segments of the 2 m and 70 cm
 * bands and the shift from output to input (TX = RX + shift).
 *
 * @param plan: band plan to use.
 * @param rx: receive frequency, in Hz.
 * @param shift: filled with the shift in Hz when the frequency is a repeater
 * output of the band plan.
 * @return true if the frequency is a repeater output of the band plan, false
 * if it is not or the plan is AUTO_SHIFT_OFF.
 */
bool bandplan_getRepeaterShift(enum autoShift plan, freq_t rx, int32_t *shift);

#ifdef __cplusplus
}
#endif

#endif // BANDPLAN_H
