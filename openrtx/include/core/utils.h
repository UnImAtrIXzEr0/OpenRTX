/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef UTILS_H
#define UTILS_H

#include "core/datatypes.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Get the number of elements of an array.
 *
 * @param x: array.
 * @return number of elements.
 */
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))

/**
 * Perform division of two integer numbers, with rounding up of the result.
 *
 * @param n: dividend
 * @param d: divisor
 * @return ceil(n/d)
 */
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))

#define MIN(a, b) ((a) < (b) ? (a) : (b))

/**
 * This function allows to obtain the value of a given calibration parameter for
 * frequencies outside the calibration points. It works by searching the two
 * calibration points containing the target frequency and then by linearly
 * interpolating the calibration parameter among these two points.
 *
 * @param freq: target frequency for which a calibration value has to be
 * computed.
 * @param calPoints: pointer to the vector containing the frequencies of the
 * calibration points.
 * @param param: pointer to the vector containing the values for the calibration
 * parameter, it must have the same length of the one containing the frequencies
 * of calibration points.
 * @param elems: number of elements of both the vectors for calibration parameter
 * and frequencies.
 * @return value for the calibration parameter at the given frequency point.
 */
uint8_t interpCalParameter(const freq_t freq, const freq_t *calPoints,
                           const uint8_t *param, const uint8_t elems);

/**
 * Convert a 4 byte BCD number to a 32-bit unsigned integer one.
 *
 * @param bcd: BCD number
 * @return unsigned integer representation of the BCD input.
 */
uint32_t bcdToBin(uint32_t bcd);

/**
 * Given a string containing a number expressed in decimal notation, remove all
 * the unnecessary trailing zeroes. I.e. the string "123.4560000" will be trimmed
 * down to "123.456". This function requires that the input string has at least
 * one decimal point and proceeds stripping the zeroes from the end to the beginning.
 *
 * @param str: string to be processed.
 */
void stripTrailingZeroes(char *str);

/**
 * Get the S-level corresponding to a given RSSI value in dBm.
 *
 * @param rssi: RSSI in dBm
 * @return S level, from S0 to S11
 */
uint8_t rssiToSlevel(const rssi_t rssi);

/**
 * Highest S-level: S9 + 20 dB, the last mark of the S-meter.
 */
#define SLEVEL_MAX 11

/**
 * Get the lowest RSSI value of an S-level, the inverse of rssiToSlevel().
 *
 * @param slevel: S level, from S0 to SLEVEL_MAX.
 * @return RSSI in dBm; for S0, the bottom of the scale (-127 dBm).
 */
rssi_t sLevelToRssi(const uint8_t slevel);

/**
 * FM squelch setting of a channel (channel_t.sqlLevel), one byte:
 *  - 0: off;
 *  - 1 to 15: S-level of older versions, threshold sLevelToRssi() (capped
 *    at SLEVEL_MAX);
 *  - SQL_DBM_TOP to SQL_DBM_BOTTOM: threshold in dBm, as positive value
 *    (109 = -109 dBm).
 * The radio sets the dBm thresholds in SQL_DBM_STEP steps.
 */
#define SQL_DBM_TOP 55
#define SQL_DBM_BOTTOM 124
#define SQL_DBM_STEP 3

/**
 * Squelch threshold of a squelch setting.
 *
 * @param sql: squelch setting, see above.
 * @return threshold in dBm; for 0 (off) the bottom of the S-level scale.
 */
rssi_t sqlToRssi(const uint8_t sql);

/**
 * Next squelch setting one step up (dir > 0, tighter) or down (dir < 0),
 * on the dBm grid from -SQL_DBM_BOTTOM to -SQL_DBM_TOP dBm. Below the
 * bottom the squelch is off. Settings of older versions are moved to the
 * grid first.
 *
 * @param sql: current squelch setting.
 * @param dir: direction of the step.
 * @return new squelch setting.
 */
uint8_t sqlStep(const uint8_t sql, const int dir);

/**
 * Squelch setting of a knob position, for radios with an absolute knob:
 * 0 is off, then one SQL_DBM_STEP per position from -SQL_DBM_BOTTOM dBm.
 *
 * @param index: knob position, from 0.
 * @return squelch setting.
 */
uint8_t sqlFromIndex(const uint8_t index);

/**
 * RSSI of S9 on the S-meter display: -93 dBm, the IARU Region 1 value for
 * VHF and UHF (S9 = -73 dBm is the HF value). The squelch thresholds of
 * sLevelToRssi() keep their own scale, so the squelch does not change.
 */
#define SMETER_S9_DBM (-93)

/**
 * Lowest RSSI shown by the RSSI bar on the main screen. Without a signal
 * (antenna removed) the MD-UV3x0 reads -137 to -135 dBm (raw 13-15, test
 * 2026-12-17), about 10 dB below the thermal floor of the receiver (about
 * -126 dBm with 7 dB noise figure in 12.5 kHz): the calibration of PR 48
 * flattens below -110 dBm. Below -125 dBm the bar stays empty and no value
 * is shown; readings from there to about -110 dBm are only indicative.
 */
#define SMETER_FLOOR_DBM (-125)

/**
 * Number of steps of one S-unit returned by rssiToSmeter().
 */
#define SMETER_STEPS 16

/**
 * Position of an RSSI value on the S-meter display, with VHF/UHF scale:
 * 6 dB per S-unit up to S9 (SMETER_S9_DBM), 10 dB per mark above, up to
 * S9 + 20 dB.
 *
 * @param rssi: RSSI in dBm.
 * @return position in 1/SMETER_STEPS S-units, from 0 (S0 or below) to
 * SLEVEL_MAX * SMETER_STEPS (S9 + 20 dB or above).
 */
uint16_t rssiToSmeter(const rssi_t rssi);

/**
 * Bottom and top of the dBm scale of the RSSI bar on the main screen. The
 * bottom is the display floor (SMETER_FLOOR_DBM), so the bar starts right
 * where a value shows, the top is the highest squelch threshold of the
 * radio (-55 dBm). The lowest squelch threshold (-124 dBm) sits about
 * two pixels into the bar.
 */
#define RSSI_BAR_MIN_DBM SMETER_FLOOR_DBM
#define RSSI_BAR_MAX_DBM (-55)

/**
 * Labels of the RSSI bar: 1 for S-units of the IARU Region 1 VHF/UHF scale
 * (S5, S7, S9, S9 + 20 dB) at their place on the dBm scale, 0 for dBm values.
 */
#ifndef RSSI_SCALE_S_MARKS
#define RSSI_SCALE_S_MARKS 1
#endif

/**
 * Position of an RSSI value on the linear dBm scale of the RSSI bar.
 *
 * @param rssi: RSSI in dBm.
 * @param width: width of the bar in pixels.
 * @return position from 0 (RSSI_BAR_MIN_DBM or below) to width - 1
 * (RSSI_BAR_MAX_DBM or above).
 */
uint16_t rssiToBarPos(const rssi_t rssi, const uint16_t width);

/**
 * Display smoothing of the RSSI on the main screen. Only for the display:
 * the squelch keeps using the RSSI of the RTX, which is only lightly
 * filtered (about 45 ms) and read at about 30 Hz.
 *
 * The bar follows an average with a time constant of about 150 ms (half
 * of the difference per 100 ms sample), so it moves smoothly but still
 * shows a station coming up within a few tenths of a second. The value
 * is the mean of the samples of the last 300 ms and changes at most about
 * three times a second: at once by 2 dB or more, by 1 dB only when two
 * means in a row agree (one step of the AT1846S RSSI is about 1.1-1.2 dB,
 * so a single 1 dB change is mostly the last digit toggling).
 */
#define RSSI_SMOOTH_SAMPLE_MS 100
#define RSSI_SMOOTH_VALUE_MS 300
#define RSSI_SMOOTH_VALUE_HYST 2

typedef struct {
    long long lastSample; ///< Time of the last sample, ms
    long long lastValue;  ///< Time of the last value update, ms
    int32_t bar16;        ///< Bar RSSI, dBm x16
    int32_t sum;          ///< Sum of the samples since the last value
    uint8_t count;        ///< Number of samples in sum
    int8_t pending;       ///< Last 1 dB change waiting to be confirmed
    bool valid;           ///< Bar and value hold data
    rssi_t bar;           ///< Smoothed RSSI for the bar, dBm
    rssi_t value;         ///< RSSI value to print, dBm
} rssiSmooth_t;

/**
 * Restart the display smoothing, e.g. after transmitting.
 *
 * @param s: smoothing state.
 */
void rssiSmooth_reset(rssiSmooth_t *s);

/**
 * Feed the RSSI into the display smoothing. Can be called as often as the
 * screen is drawn: a sample is taken every RSSI_SMOOTH_SAMPLE_MS.
 *
 * @param s: smoothing state.
 * @param rssi: current RSSI in dBm.
 * @param now: current time in ms.
 */
void rssiSmooth_update(rssiSmooth_t *s, const rssi_t rssi, const long long now);

/**
 * Retrieve the CTCSS tone index given its frequency in tenths of Hz.
 *
 * @param freq: CTCSS frequency
 * @return tone index or 255 if the tone has not been found
 */
uint8_t ctcssFreqToIndex(const uint16_t freq);

/**
 * Convert coordinates from decimal value to Q1.23 representation.
 * The input value should be in decimal degrees multiplied by 1000000
 *
 * @param coord: coordinate in decimal degrees
 * @param unit: value, in degrees, corresponding to 1.0
 * @return coordinate in Q1.23 format
 */
static inline int32_t coordToFixedPoint(const int32_t coord, const uint8_t unit)
{
    int64_t tmp = (int64_t)coord;
    tmp *= ((1 << 23) - 1);
    tmp /= (unit * 1000000);

    return tmp;
}

/**
 * Convert coordinates from Q1.23 representation to decimal value.
 *
 * @param value: coordinate in Q1.23 format
 * @param unit: value, in degrees, corresponding to 1.0
 * @return coordinate in decimal degrees
 */
static inline int32_t fixedPointToCoord(const int32_t value, const uint8_t unit)
{
    int64_t tmp = (int64_t)value;
    tmp *= (unit * 1000000);
    tmp /= ((1 << 23) - 1);

    return tmp;
}

/**
 * Multiply two signed 16-bit values without wrap around.
 *
 * @param a: first value
 * @param b: second value
 * @return product of input parameters
 */
static inline int16_t s16_mulSat(int16_t a, int16_t b)
{
    int32_t result = (int32_t)a * (int32_t)b;

    if (result > INT16_MAX)
        return INT16_MAX;
    if (result < INT16_MIN)
        return INT16_MIN;

    return (int16_t)result;
}
#ifdef __cplusplus
}
#endif

#endif /* CALIB_UTILS_H */
