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
 * from full charge, stays almost flat between 3.66 V and 3.54 V per cell and
 * drops steeply below 3.45 V. A straight line between empty and full shows
 * far too little in the middle, so the charge is read from this table of
 * cell voltage (mV, under the load of a radio in receive) against charge,
 * with linear interpolation between the points.
 *
 * Measured 2026-12-17/18 on an MD-UV380 (RT3S) with its original 2S pack:
 * full charge to 3.33 V per cell in receive took 23.25 h at a constant load,
 * so the charge is the fraction of that time left. Voltages are at the
 * battery contacts (multimeter), see platform_getVbat() of MD-UV3x0 for the
 * ADC correction. One pack at room temperature: cold or aged packs sit lower.
 *
 * The top is compressed: 100 % from 4.13 V per cell (measured 95 %), so that
 * a freshly charged pack shows 100 % also when its voltage at the radio is a
 * few 10 mV lower than the measured one (a second pack read 45 mV lower).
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
    { 3330,   0 },
    { 3400,   3 },
    { 3430,   6 },
    { 3470,  10 },
    { 3510,  15 },
    { 3540,  20 },
    { 3585,  30 },
    { 3615,  40 },
    { 3660,  50 },
    { 3740,  60 },
    { 3845,  70 },
    { 3945,  80 },
    { 4055,  90 },
    { 4090,  95 },
    { 4130, 100 },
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
