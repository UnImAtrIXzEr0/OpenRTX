/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/bandplan.h"
#include "core/utils.h"

/**
 * Repeater output segment of a band plan, both edges are channel centres.
 */
struct repeaterSegment {
    freq_t outMin; ///< Lowest repeater output, Hz
    freq_t outMax; ///< Highest repeater output, Hz
    int32_t shift; ///< Input minus output, Hz
};

/*
 * IARU Region 1, as used in Germany.
 * DARC VHF band plan (2 m, Aug. 2017): repeater outputs RV46-RV63
 * 145.575-145.7875 MHz, inputs 144.975-145.1875 MHz.
 * https://www.darc.de/fileadmin/filemounts/distrikte/h/ortsverbaende/02/Nuetzliches/Bandplan_2_m_August_2017.pdf
 * IARU R1 UHF band plan (Dec. 2020): repeater outputs 438.650-439.425 MHz,
 * 7.6 MHz shift; digital repeater channels 438.200-438.525 MHz with inputs
 * 430.600-430.925 MHz.
 * https://www.iaru-r1.org/wp-content/uploads/2021/03/UHF-Bandplan.pdf
 * DARC UHF band plan (70 cm, May 2025): digital outputs 438.1875-438.5375
 * and 439.450-439.5875 MHz with -7.6 MHz, 439.800-439.975 MHz with -9.4 MHz
 * (national, as summarised by 12db.de/lexikon/dmr).
 * https://www.darc.de/fileadmin/filemounts/referate/vus/bandplaene/UHF_Bandplan_70_cm_Mai_2025.pdf
 */
static const struct repeaterSegment region1[] = {
    { .outMin = 145575000, .outMax = 145787500, .shift = -600000 },
    { .outMin = 438187500, .outMax = 439587500, .shift = -7600000 },
    { .outMin = 439800000, .outMax = 439987500, .shift = -9400000 },
};

/*
 * IARU Region 2, USA.
 * ARRL 2 m band plan: outputs 145.20-145.50 and 146.61-146.97 MHz with
 * -600 kHz, outputs 147.00-147.39 MHz with +600 kHz.
 * https://www.arrl.org/band-plan
 * 70 cm: the ARRL plan leaves repeater pairs to local coordinators
 * ("local option"). The common US convention is used: outputs 442-445 MHz
 * with +5 MHz, 447-450 MHz with -5 MHz. Check the local band plan.
 */
static const struct repeaterSegment region2[] = {
    { .outMin = 145200000, .outMax = 145500000, .shift = -600000 },
    { .outMin = 146610000, .outMax = 146970000, .shift = -600000 },
    { .outMin = 147000000, .outMax = 147390000, .shift = +600000 },
    { .outMin = 442000000, .outMax = 444975000, .shift = +5000000 },
    { .outMin = 447000000, .outMax = 449975000, .shift = -5000000 },
};

/*
 * IARU Region 3, Australia (band plans differ a lot across Region 3).
 * WIA Australian band plans (2010): 2 m outputs 146.625-147.000 MHz with
 * -600 kHz, 147.025-147.375 MHz with +600 kHz; 70 cm outputs 439.275-439.975
 * MHz with -5 MHz.
 * https://www.wia.org.au/members/bandplans/data/documents/Australian%20Band%20Plans%20100404.pdf
 * The 438 MHz outputs are left out: newer plans moved them from a 5 MHz to
 * a 7 MHz shift, legacy repeaters keep 5 or 5.4 MHz.
 */
static const struct repeaterSegment region3[] = {
    { .outMin = 146625000, .outMax = 147000000, .shift = -600000 },
    { .outMin = 147025000, .outMax = 147375000, .shift = +600000 },
    { .outMin = 439275000, .outMax = 439975000, .shift = -5000000 },
};

static bool findShift(const struct repeaterSegment *plan, size_t len, freq_t rx,
                      int32_t *shift)
{
    for (size_t i = 0; i < len; i++) {
        if ((rx >= plan[i].outMin) && (rx <= plan[i].outMax)) {
            *shift = plan[i].shift;
            return true;
        }
    }

    return false;
}

bool bandplan_getRepeaterShift(enum autoShift plan, freq_t rx, int32_t *shift)
{
    switch (plan) {
        case AUTO_SHIFT_R1:
            return findShift(region1, ARRAY_SIZE(region1), rx, shift);
        case AUTO_SHIFT_R2:
            return findShift(region2, ARRAY_SIZE(region2), rx, shift);
        case AUTO_SHIFT_R3:
            return findShift(region3, ARRAY_SIZE(region3), rx, shift);
        default:
            return false;
    }
}
