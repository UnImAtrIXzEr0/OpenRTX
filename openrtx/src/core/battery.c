/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/battery.h"
#include "hwconfig.h"
#include <math.h>
#include <stddef.h>

/*
 * Minimum and maximum battery voltages expressed in fixed point Q8.8 format.
 * Obtained by multiplying the values in volt by 256.
 */

#if defined(CONFIG_BAT_LIION)
/*
 * Li-ion cells: the voltage is not linear in the charge. It falls quickly
 * from full charge, stays almost flat between 3.9 V and 3.7 V and drops
 * steeply below 3.65 V. A straight line between empty and full shows about
 * 50 % when only 15 to 20 % are left, so the charge is read from this table
 * of cell voltage (mV, under the light load of a radio in receive) against
 * charge, with linear interpolation between the points.
 *
 * PROVISIONAL: typical Li-ion values. To be replaced by the discharge curve
 * measured on the MD-UV3x0 with its original 2S battery pack.
 *
 * The 0 % point is where the low battery screen comes up (ui.c), keep it
 * above the voltage at which the radio switches off.
 */
static const struct
{
    uint16_t mv;
    uint8_t  pct;
}
cellCurve[] =
{
    { 3300,   0 },
    { 3500,   2 },
    { 3620,   6 },
    { 3690,  12 },
    { 3730,  20 },
    { 3760,  30 },
    { 3790,  40 },
    { 3830,  50 },
    { 3870,  60 },
    { 3920,  70 },
    { 3980,  80 },
    { 4060,  90 },
    { 4150, 100 },
};

#define CURVE_POINTS (sizeof(cellCurve) / sizeof(cellCurve[0]))
#elif defined(CONFIG_BAT_LIPO)
static const uint16_t vcell_max = 0x0414;   // 4.08V
static const uint16_t vcell_min = 0x039C;   // 3.61V
#elif defined(CONFIG_BAT_NONE)
#else
#error Please define a battery type into platform/targets/.../hwconfig.h
#endif

uint8_t battery_getCharge(uint16_t vbat)
{
    #if defined(CONFIG_BAT_NONE)
    /* Return full charge if no battery is present. */
    (void) vbat;
    return 100;
    #elif defined(CONFIG_BAT_LIION)

    uint16_t cell = vbat / CONFIG_BAT_NCELLS;

    if(cell <= cellCurve[0].mv)
        return 0;

    if(cell >= cellCurve[CURVE_POINTS - 1].mv)
        return 100;

    size_t i = 1;
    while(cell > cellCurve[i].mv)
        i++;

    // Interpolate between point i - 1 and point i, rounded to nearest
    uint32_t dv   = cellCurve[i].mv  - cellCurve[i - 1].mv;
    uint32_t dp   = cellCurve[i].pct - cellCurve[i - 1].pct;
    uint32_t part = (cell - cellCurve[i - 1].mv) * dp;

    return cellCurve[i - 1].pct + (uint8_t) ((part + (dv / 2)) / dv);

    #else
    /*
     * Compute battery percentage by linear interpolation between zero and full
     * charge voltage values using Q8.8 fixed-point math to avoid using both
     * floating point and 64 bit variables, for maximum portability.
     *
     * Given that battery voltage parameter is an unsigned 16 bit value expressing
     * the voltage in mV, we first have to convert it to Q8.8 before computing
     * the charge percentage.
     *
     * Comparison between battery percentage computed using fixed point and
     * floating point routines on a voltage range from 10.83V to 12.45V with
     * increments of 1mV resulted in an average error of -0.015%, maximum error
     * of 0.79% and minimum error of -0.78%
     */

    const uint32_t vbat_max = vcell_max * CONFIG_BAT_NCELLS;
    const uint32_t vbat_min = vcell_min * CONFIG_BAT_NCELLS;

    uint32_t vb = vbat << 16;
    vb          = vb / 1000;
    vb          = (vb + 256) >> 8;

    /*
     * If the voltage is below minimum we return 0 to prevent an underflow in
     * the following calculation
     */
    if (vb < vbat_min) return 0;

    uint32_t diff   = vb - vbat_min;
    uint32_t range  = vbat_max - vbat_min;
    uint32_t result = ((diff << 8) / range) * 100;
    result         += 128;
    result         >>= 8;
    if(result > 100) result = 100;

    return result;

    #endif
}
