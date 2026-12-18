/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "core/utils.h"
#include <stdio.h>
#include <math.h>
#include "core/cps.h"

uint8_t interpCalParameter(const freq_t freq, const freq_t *calPoints,
                           const uint8_t *param, const uint8_t elems)
{

    if(freq <= calPoints[0])         return param[0];
    if(freq >= calPoints[elems - 1]) return param[elems - 1];

    /* Find calibration point nearest to target frequency */
    uint8_t pos = 0;
    for(; pos < elems; pos++)
    {
        if(calPoints[pos] >= freq) break;
    }

    uint8_t interpValue = 0;
    freq_t  delta = calPoints[pos] - calPoints[pos - 1];

    if(param[pos - 1] < param[pos])
    {
        interpValue = param[pos - 1] + ((freq - calPoints[pos - 1]) *
                                        (param[pos] - param[pos - 1]))/delta;
    }
    else
    {
        interpValue = param[pos - 1] - ((freq - calPoints[pos - 1]) *
                                       (param[pos - 1] - param[pos]))/delta;
    }

    return interpValue;
}

uint32_t bcdToBin(uint32_t bcd)
{
    return ((bcd >> 28) & 0x0F) * 10000000 +
           ((bcd >> 24) & 0x0F) * 1000000 +
           ((bcd >> 20) & 0x0F) * 100000 +
           ((bcd >> 16) & 0x0F) * 10000 +
           ((bcd >> 12) & 0x0F) * 1000 +
           ((bcd >> 8) & 0x0F)  * 100 +
           ((bcd >> 4) & 0x0F)  * 10 +
           (bcd & 0x0F);
}

void stripTrailingZeroes(char *str)
{
    for(size_t i = strlen(str); i > 2; i--)
    {
        if((str[i - 1] != '0') || (str[i - 2] == '.'))
        {
            str[i] = '\0';
            return;
        }
    }
}

uint8_t rssiToSlevel(const rssi_t rssi)
{
    // RSSI >= -53dB is S11 (S9 + 20 dB)
    if(rssi >= -53)
        return 11;

    // RSSI lower than -121dB is always S0
    if(rssi < -121)
        return 0;

    // For S level > 9 use 10dB steps instead of 6dB
    if (rssi >= -73)
        return (uint8_t)((163 + rssi) / 10);

    // For S1 - S9 use 6dB increase per S-Point
    return (uint8_t)(127 + rssi) / 6;
}

rssi_t sLevelToRssi(const uint8_t slevel)
{
    uint8_t level = (slevel > SLEVEL_MAX) ? SLEVEL_MAX : slevel;

    // 6 dB per S-point up to S9 (-73 dBm), then 10 dB steps
    if (level > 9)
        return -73 + (10 * (rssi_t)(level - 9));

    return -127 + (6 * (rssi_t)level);
}

rssi_t sqlToRssi(const uint8_t sql)
{
    if ((sql >= SQL_DBM_TOP) && (sql <= SQL_DBM_BOTTOM))
        return -(rssi_t)sql;

    // Off, S-levels of older versions and unknown values (as the highest
    // S-level, like older versions did with levels above it)
    return sLevelToRssi(sql);
}

uint8_t sqlStep(const uint8_t sql, const int dir)
{
    int32_t t;  // threshold, dB below 0 dBm

    if (sql == 0)
        t = SQL_DBM_BOTTOM + SQL_DBM_STEP;
    else
        t = -(int32_t)sqlToRssi(sql);

    // Onto the grid, rounded towards the bottom
    if (t < SQL_DBM_TOP)
        t = SQL_DBM_TOP;
    if (t > SQL_DBM_BOTTOM + SQL_DBM_STEP)
        t = SQL_DBM_BOTTOM + SQL_DBM_STEP;
    t = SQL_DBM_BOTTOM - (((SQL_DBM_BOTTOM - t) / SQL_DBM_STEP) * SQL_DBM_STEP);

    if (dir > 0)
        t -= SQL_DBM_STEP;
    else if (dir < 0)
        t += SQL_DBM_STEP;

    if (t > SQL_DBM_BOTTOM)
        return 0;
    if (t < SQL_DBM_TOP)
        t = SQL_DBM_TOP + ((SQL_DBM_BOTTOM - SQL_DBM_TOP) % SQL_DBM_STEP);

    return (uint8_t)t;
}

uint8_t sqlFromIndex(const uint8_t index)
{
    if (index == 0)
        return 0;

    int32_t t = SQL_DBM_BOTTOM - ((int32_t)(index - 1) * SQL_DBM_STEP);
    if (t < SQL_DBM_TOP)
        t = SQL_DBM_TOP + ((SQL_DBM_BOTTOM - SQL_DBM_TOP) % SQL_DBM_STEP);

    return (uint8_t)t;
}

uint16_t rssiToSmeter(const rssi_t rssi)
{
    const int32_t s9 = 9 * SMETER_STEPS;

    if (rssi >= SMETER_S9_DBM + 20)
        return SLEVEL_MAX * SMETER_STEPS;

    // Above S9 one mark is 10 dB
    if (rssi >= SMETER_S9_DBM)
        return (uint16_t)(s9 + ((rssi - SMETER_S9_DBM) * SMETER_STEPS) / 10);

    // Up to S9 one S-unit is 6 dB
    int32_t pos = s9 + (((int32_t)rssi - SMETER_S9_DBM) * SMETER_STEPS) / 6;
    if (pos < 0)
        return 0;

    return (uint16_t)pos;
}

uint16_t rssiToBarPos(const rssi_t rssi, const uint16_t width)
{
    if ((width == 0) || (rssi <= RSSI_BAR_MIN_DBM))
        return 0;

    if (rssi >= RSSI_BAR_MAX_DBM)
        return width - 1;

    return (uint16_t)(((int32_t)(rssi - RSSI_BAR_MIN_DBM) * (width - 1))
                      / (RSSI_BAR_MAX_DBM - RSSI_BAR_MIN_DBM));
}

void rssiSmooth_reset(rssiSmooth_t *s)
{
    memset(s, 0, sizeof(rssiSmooth_t));
}

void rssiSmooth_update(rssiSmooth_t *s, const rssi_t rssi,
                       const long long now)
{
    if (s->valid && ((now - s->lastSample) < RSSI_SMOOTH_SAMPLE_MS))
        return;

    s->lastSample = now;

    // First sample: start bar and value at it
    if (s->valid == false) {
        s->valid = true;
        s->bar16 = (int32_t)rssi * 16;
        s->bar = rssi;
        s->value = rssi;
        s->lastValue = now;
        s->sum = 0;
        s->count = 0;
        s->pending = 0;
        return;
    }

    // Bar: half of the difference per sample
    s->bar16 += (((int32_t)rssi * 16) - s->bar16) / 2;
    s->bar = (rssi_t)((s->bar16 >= 0) ? ((s->bar16 + 8) / 16)
                                       : -((-s->bar16 + 8) / 16));

    s->sum += rssi;
    s->count++;

    if ((now - s->lastValue) < RSSI_SMOOTH_VALUE_MS)
        return;

    // Value: mean of the last samples, rounded, with hysteresis
    int32_t mean = (s->sum >= 0) ? ((s->sum + s->count / 2) / s->count)
                                 : -((-s->sum + s->count / 2) / s->count);
    int32_t diff = mean - s->value;
    if ((diff >= RSSI_SMOOTH_VALUE_HYST) || (diff <= -RSSI_SMOOTH_VALUE_HYST)) {
        s->value = (rssi_t)mean;
        s->pending = 0;
    } else if ((diff != 0) && (diff == s->pending)) {
        // Second 1 dB step in the same direction: a real change
        s->value = (rssi_t)mean;
        s->pending = 0;
    } else {
        s->pending = (int8_t)diff;
    }

    s->lastValue = now;
    s->sum = 0;
    s->count = 0;
}

uint8_t ctcssFreqToIndex(const uint16_t freq)
{
    for(uint8_t idx = 0; idx < CTCSS_FREQ_NUM; idx += 1)
    {
        if(ctcss_tone[idx] == freq)
            return idx;
    }

    return 255;
}
