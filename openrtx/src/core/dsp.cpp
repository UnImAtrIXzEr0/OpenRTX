/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cerrno>
#include <cmath>
#include <new>

#include "core/dsp.h"
#include "core/fir.hpp"

// Low pass decimator taps, Q15, generated with scipy.signal as
//   round(firwin(30 * ratio, 3750, window=('kaiser', 7), fs=fs) * 32768)
// and the two center taps adjusted to make the sum exactly 32768 (unity DC),
// with fs = 8000 * ratio the input rate. Flat (-0.1dB) up to 3.4kHz, -24dB at
// the 4kHz output Nyquist frequency and below -66dB from 4.2kHz on, so that
// what lies above 4kHz (sibilants, noise or RF picked up by the mic input)
// does not fold back below 4kHz, where codec2 turns it into whistles. The
// sum of the absolute values of the taps is below 65536, so the sum of
// products fits an int32 for any input.
static constexpr std::array<int16_t, 240> LOWPASS6_TAPS = {
    0,    1,    1,     1,     0,    0,   -1,  -2,   -2,    -2,    -1,   0,
    2,    3,    4,     3,     2,    0,   -2,  -5,   -6,    -6,    -5,   -2,
    2,    6,    10,    11,    10,   5,   -1,  -8,   -13,   -17,   -16,  -11,
    -3,   7,    17,    24,    25,   20,  10,  -5,   -19,   -31,   -37,  -33,
    -21,  -2,   19,    38,    50,   50,  37,  14,   -15,   -43,   -64,  -70,
    -60,  -33,  4,     44,    77,   94,  89,  61,   16,    -38,   -87,  -120,
    -125, -100, -47,   22,    92,   145, 168, 151,  94,    9,     -86,  -169,
    -217, -216, -161,  -61,   64,   185, 272, 300,  256,   143,   -17,  -191,
    -335, -412, -395,  -275,  -72,  176, 412, 576,  618,   508,   250,  -118,
    -524, -876, -1074, -1035, -706, -78, 805, 1853, 2940,  3923,  4667, 5069,
    5069, 4667, 3923,  2940,  1853, 805, -78, -706, -1035, -1074, -876, -524,
    -118, 250,  508,   618,   576,  412, 176, -72,  -275,  -395,  -412, -335,
    -191, -17,  143,   256,   300,  272, 185, 64,   -61,   -161,  -216, -217,
    -169, -86,  9,     94,    151,  168, 145, 92,   22,    -47,   -100, -125,
    -120, -87,  -38,   16,    61,   89,  94,  77,   44,    4,     -33,  -60,
    -70,  -64,  -43,   -15,   14,   37,  50,  50,   38,    19,    -2,   -21,
    -33,  -37,  -31,   -19,   -5,   10,  20,  25,   24,    17,    7,    -3,
    -11,  -16,  -17,   -13,   -8,   -1,  5,   10,   11,    10,    6,    2,
    -2,   -5,   -6,    -6,    -5,   -2,  0,   2,    3,     4,     3,    2,
    0,    -1,   -2,    -2,    -2,   -1,  0,   0,    1,     1,     1,    0,
};

static constexpr std::array<int16_t, 320> LOWPASS8_TAPS = {
    0,    0,    1,    1,    0,    0,    0,    0,    -1,   -1,   -1,   -1,
    -1,   -1,   0,    0,    1,    2,    2,    3,    3,    2,    1,    0,
    -1,   -3,   -4,   -5,   -5,   -4,   -3,   -1,   1,    4,    6,    7,
    8,    8,    6,    4,    0,    -4,   -7,   -11,  -12,  -13,  -11,  -8,
    -3,   3,    8,    14,   17,   19,   18,   15,   9,    1,    -8,   -16,
    -23,  -27,  -27,  -24,  -17,  -7,   4,    17,   27,   35,   39,   37,
    30,   18,   3,    -14,  -30,  -43,  -51,  -53,  -47,  -34,  -15,  7,
    30,   50,   64,   71,   68,   56,   35,   7,    -23,  -53,  -77,  -92,
    -95,  -85,  -62,  -30,  9,    50,   86,   113,  125,  122,  100,  64,
    16,   -38,  -90,  -133, -160, -167, -151, -113, -57,  12,   84,   149,
    198,  224,  219,  184,  120,  35,   -62,  -159, -240, -295, -313, -289,
    -222, -117, 14,   155,  289,  395,  456,  460,  398,  272,  91,   -126,
    -356, -568, -730, -813, -792, -649, -378, 15,   513,  1086, 1698, 2303,
    2858, 3318, 3647, 3816, 3816, 3647, 3318, 2858, 2303, 1698, 1086, 513,
    15,   -378, -649, -792, -813, -730, -568, -356, -126, 91,   272,  398,
    460,  456,  395,  289,  155,  14,   -117, -222, -289, -313, -295, -240,
    -159, -62,  35,   120,  184,  219,  224,  198,  149,  84,   12,   -57,
    -113, -151, -167, -160, -133, -90,  -38,  16,   64,   100,  122,  125,
    113,  86,   50,   9,    -30,  -62,  -85,  -95,  -92,  -77,  -53,  -23,
    7,    35,   56,   68,   71,   64,   50,   30,   7,    -15,  -34,  -47,
    -53,  -51,  -43,  -30,  -14,  3,    18,   30,   37,   39,   35,   27,
    17,   4,    -7,   -17,  -24,  -27,  -27,  -23,  -16,  -8,   1,    9,
    15,   18,   19,   17,   14,   8,    3,    -3,   -8,   -11,  -13,  -12,
    -11,  -7,   -4,   0,    4,    6,    8,    8,    7,    6,    4,    1,
    -1,   -3,   -4,   -5,   -5,   -4,   -3,   -1,   0,    1,    2,    3,
    3,    2,    2,    1,    0,    0,    -1,   -1,   -1,   -1,   -1,   -1,
    0,    0,    0,    0,    1,    1,    0,    0,
};

using LowPass6Fir = Fir<int16_t, LOWPASS6_TAPS.size(), int16_t, int32_t>;
using LowPass8Fir = Fir<int16_t, LOWPASS8_TAPS.size(), int16_t, int32_t>;

int16_t dsp_dcBlockFilter(struct dcBlock *dcb, int16_t sample)
{
    /*
     * Implementation of a fixed-point DC block filter with noise shaping,
     * ensuring zero DC component at the output.
     * Filter pole set at 0.995
     *
     * Code adapted from https://dspguru.com/dsp/tricks/fixed-point-dc-blocking-filter-with-noise-shaping/
     */
    int32_t in = static_cast<int32_t>(sample) * 32768;

    // Start settled on the first sample, so a DC level gives no step
    if (dcb->initialized == false) {
        dcb->prevIn = in;
        dcb->initialized = true;
    }

    dcb->accum -= dcb->prevIn;
    dcb->prevIn = in;
    dcb->accum += dcb->prevIn;
    dcb->accum -= 164 * dcb->prevOut; // 32768.0 * (1.0 - pole)
    dcb->prevOut = dcb->accum >> 15;

    return static_cast<int16_t>(dcb->prevOut);
}

/**
 * One second order section in transposed direct form II, a0 = 1.
 */
static inline float biquad(float *z, const float b[3], const float a[3],
                           float in)
{
    const float out = b[0] * in + z[0];
    z[0] = b[1] * in - a[1] * out + z[1];
    z[1] = b[2] * in - a[2] * out;
    return out;
}

int16_t dsp_micFilter(struct micFilter *mf, int16_t sample)
{
    // Butterworth, fs 8 kHz: scipy.signal.butter(2, 150, 'highpass', fs=8000)
    static const float hpB[3] = { 0.92006616f, -1.84013232f, 0.92006616f };
    static const float hpA[3] = { 1.0f, -1.83373266f, 0.84653197f };
    // scipy.signal.butter(2, 3200, 'lowpass', fs=8000)
    static const float lpB[3] = { 0.63894553f, 1.27789105f, 0.63894553f };
    static const float lpA[3] = { 1.0f, 1.14298050f, 0.41280160f };

    float out = biquad(mf->hp, hpB, hpA, static_cast<float>(sample));
    out = biquad(mf->lp, lpB, lpA, out);

    if (out > 32767.0f)
        return INT16_MAX;
    if (out < -32768.0f)
        return INT16_MIN;

    return static_cast<int16_t>(lrintf(out));
}

/*
 * Shelving filter from the RBJ audio EQ cookbook, shelf slope S = 1, for
 * 8 kHz audio. Results are normalised to a0 = 1.
 */
static void shelf(float b[3], float a[3], float f0, float gainDb, bool high)
{
    const float A = powf(10.0f, gainDb / 40.0f);
    const float w0 = 6.28318531f * f0 / 8000.0f;
    const float cw = cosf(w0);
    const float alpha = sinf(w0) / 2.0f * sqrtf(2.0f); // S = 1
    const float sa = 2.0f * sqrtf(A) * alpha;
    const float sign = high ? -1.0f : 1.0f;

    const float b0 = A * ((A + 1.0f) - sign * (A - 1.0f) * cw + sa);
    const float b1 = sign * 2.0f * A * ((A - 1.0f) - sign * (A + 1.0f) * cw);
    const float b2 = A * ((A + 1.0f) - sign * (A - 1.0f) * cw - sa);
    const float a0 = (A + 1.0f) + sign * (A - 1.0f) * cw + sa;
    const float a1 = -sign * 2.0f * ((A - 1.0f) + sign * (A + 1.0f) * cw);
    const float a2 = (A + 1.0f) + sign * (A - 1.0f) * cw - sa;

    b[0] = b0 / a0;
    b[1] = b1 / a0;
    b[2] = b2 / a0;
    a[0] = 1.0f;
    a[1] = a1 / a0;
    a[2] = a2 / a0;
}

void dsp_eqInit(struct audioEq *eq, int8_t bassDb, int8_t trebleDb)
{
    dsp_resetState(*eq);

    eq->bassOn = (bassDb != 0);
    eq->trebleOn = (trebleDb != 0);

    if (eq->bassOn)
        shelf(eq->bassB, eq->bassA, 300.0f, bassDb, false);

    if (eq->trebleOn)
        shelf(eq->trebleB, eq->trebleA, 2000.0f, trebleDb, true);
}

float dsp_eqProcess(struct audioEq *eq, float sample)
{
    if (eq->bassOn)
        sample = biquad(eq->bassZ, eq->bassB, eq->bassA, sample);

    if (eq->trebleOn)
        sample = biquad(eq->trebleZ, eq->trebleB, eq->trebleA, sample);

    return sample;
}

int16_t dsp_saturate(float sample)
{
    if (sample > 32767.0f)
        return INT16_MAX;
    if (sample < -32768.0f)
        return INT16_MIN;

    return static_cast<int16_t>(lrintf(sample));
}

int16_t dsp_softLimit(float sample, bool *limited)
{
    // Knee at half of full scale: above it the excess is mapped through
    // tanh, which approaches the remaining headroom without a hard edge
    static constexpr float knee = 16384.0f;
    static constexpr float room = 32767.0f - knee;

    float mag = fabsf(sample);
    if (mag <= knee)
        return static_cast<int16_t>(lrintf(sample));

    *limited = true;
    float out = knee + room * tanhf((mag - knee) / room);
    return static_cast<int16_t>(lrintf((sample < 0.0f) ? -out : out));
}

bool dsp_decimator(struct decimatorState *state, int16_t *sample,
                   uint16_t ratio)
{
    state->accumulator += *sample;
    state->count++;
    if (state->count >= ratio) {
        // Integer division truncates toward zero; this is intentional as
        // rounding is unnecessary for audio signal averaging.
        *sample = state->accumulator / ratio;
        state->accumulator = 0;
        state->count = 0;
        return true;
    }

    return false;
}

/**
 * \internal
 * Run a single step of a low pass decimator with a filter of type F.
 *
 * @param state: pointer to the decimator state.
 * @param sample: pointer to the input sample, the output when returning true.
 * @return true when a decimated sample is ready.
 */
template <typename F>
static bool lowPassStep(struct lowPassDecimator *state, int16_t *sample)
{
    F *fir = static_cast<F *>(state->fir);

    // Start settled on the first sample, so a DC level gives no step
    if (state->initialized == false) {
        fir->reset(*sample);
        state->initialized = true;
    }

    fir->sample(*sample);
    state->count++;
    if (state->count < state->ratio)
        return false;

    state->count = 0;
    *sample = (*fir)();

    return true;
}

int dsp_lowPassInit(struct lowPassDecimator *state, uint16_t ratio)
{
    dsp_resetState(*state);

    switch (ratio) {
        case 6:
            state->fir = new (std::nothrow) LowPass6Fir(LOWPASS6_TAPS);
            break;

        case 8:
            state->fir = new (std::nothrow) LowPass8Fir(LOWPASS8_TAPS);
            break;

        default:
            return -ENOTSUP;
    }

    if (state->fir == nullptr)
        return -ENOMEM;

    state->ratio = ratio;

    return 0;
}

bool dsp_lowPassDecimate(struct lowPassDecimator *state, int16_t *sample)
{
    switch (state->ratio) {
        case 6:
            return lowPassStep<LowPass6Fir>(state, sample);

        case 8:
            return lowPassStep<LowPass8Fir>(state, sample);

        default:
            return false;
    }
}

void dsp_lowPassTerminate(struct lowPassDecimator *state)
{
    switch (state->ratio) {
        case 6:
            delete static_cast<LowPass6Fir *>(state->fir);
            break;

        case 8:
            delete static_cast<LowPass8Fir *>(state->fir);
            break;

        default:
            break;
    }

    state->fir = nullptr;
    state->ratio = 0;
}
