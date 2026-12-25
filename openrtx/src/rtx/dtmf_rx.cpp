/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/dtmf_rx.h"

#include <cmath>

constexpr uint32_t DtmfRx::SAMPLE_RATE;
constexpr float DtmfRx::MIN_AMPLITUDE;
constexpr float DtmfRx::PAIR_RATIO;
constexpr float DtmfRx::MAX_TWIST;
constexpr float DtmfRx::MIN_SEPARATION;
constexpr uint8_t DtmfRx::CONFIRM_STEPS;
constexpr uint8_t DtmfRx::RELEASE_STEPS;
constexpr uint8_t DtmfRx::HOLD_STEPS;
constexpr size_t DtmfRx::NUM_TONES;
constexpr size_t DtmfRx::GROUP;
constexpr size_t DtmfRx::SHORT_LEVER;
constexpr uint8_t DtmfRx::STEP_LEN;
constexpr uint8_t DtmfRx::WINDOW;
constexpr size_t DtmfRx::QUEUE_SIZE;

// DC block corner: 1 - 2 pi 130 Hz / 8 kHz
static constexpr float DC_COEF = 0.898f;

// Share of the present output power the earlier output needs for its phase
// to be compared
static constexpr float MIN_EARLIER = 0.0625f;

/*
 * For w = 2 pi f / 8000: 2 cos(w), sin(w), cos(40 w), -sin(40 w) and
 * cos(2 pi 0.025 f T), the phase a tone 2.5 % off gains in T = 10 ms, for
 * 1477 and 1633 Hz in 5 ms as they would pass half a turn. The frequency
 * limits in the unit test depend on each of them.
 */
const std::array<DtmfRx::Tone, DtmfRx::NUM_TONES> DtmfRx::TONES = { {
    { 1.70773781f, 0.52048813f, -0.99556196f, -0.09410831f, 0.4582f },
    { 1.64528104f, 0.56856185f, 0.58778525f, 0.80901699f, 0.3535f },
    { 1.56868698f, 0.62032676f, -0.06279052f, -0.99802673f, 0.2304f },
    { 1.47820457f, 0.67359321f, -0.27899111f, 0.96029369f, 0.0925f },
    { 1.16410402f, 0.81315156f, 0.96029369f, -0.27899111f, -0.3224f },
    { 0.99637021f, 0.86707070f, -0.42577929f, 0.90482705f, -0.5036f },
    { 0.79861839f, 0.91681632f, -0.75011107f, -0.66131187f, 0.3993f },
    { 0.56853271f, 0.95874535f, 0.50904142f, -0.86074203f, 0.2843f },
} };

// Rows 697, 770, 852, 941 Hz by columns 1209, 1336, 1477, 1633 Hz
static const char DIGITS[] = "123A456B789C*0#D";

DtmfRx::DtmfRx()
{
    reset();
}

DtmfRx::~DtmfRx()
{
}

void DtmfRx::reset()
{
    for (Filter &f : filter) {
        f.s1 = 0.0f;
        f.s2 = 0.0f;
        f.turn = { { 1.0f, 0.0f } };
        f.part = {};
        f.sum = {};
    }

    energy.fill(0.0f);
    dcIn = 0.0f;
    dcOut = 0.0f;
    primed = false;
    stepCnt = 0;
    candidate = 0;
    candCnt = 0;
    active = 0;
    missCnt = 0;
    shown = 0;
    holdCnt = 0;
    queueLen = 0;
    queue.fill(0);
}

void DtmfRx::process(const int16_t *samples, size_t stride, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        float x = static_cast<float>(*samples);
        samples += stride;

        // Start at the level the input rests at
        if (primed == false) {
            primed = true;
            dcIn = x;
        }

        float y = (x - dcIn) + (DC_COEF * dcOut);
        dcIn = x;
        dcOut = y;

        energy[0] += y * y;
        for (size_t k = 0; k < NUM_TONES; k++) {
            Filter &f = filter[k];
            float s0 = y + (TONES[k].coef * f.s1) - f.s2;
            f.s2 = f.s1;
            f.s1 = s0;
        }

        if (++stepCnt >= STEP_LEN) {
            stepCnt = 0;
            step();
        }
    }
}

char DtmfRx::read()
{
    if (queueLen == 0)
        return 0;

    char code = queue[0];
    queueLen--;
    for (size_t i = 0; i < queueLen; i++)
        queue[i] = queue[i + 1];

    return code;
}

void DtmfRx::step()
{
    std::array<float, NUM_TONES> power;
    std::array<std::array<float, 2>, NUM_TONES> cur;

    for (size_t k = 0; k < NUM_TONES; k++) {
        const Tone &t = TONES[k];
        Filter &f = filter[k];

        // Goertzel result of this step, turned to the common phase
        float re = f.s1 - (0.5f * t.coef * f.s2);
        float im = t.sin * f.s2;
        float partRe = (re * f.turn[0]) - (im * f.turn[1]);
        float partIm = (re * f.turn[1]) + (im * f.turn[0]);
        f.s1 = 0.0f;
        f.s2 = 0.0f;

        float turnRe = (f.turn[0] * t.turnRe) - (f.turn[1] * t.turnIm);
        float turnIm = (f.turn[0] * t.turnIm) + (f.turn[1] * t.turnRe);
        float corr = 1.5f - (0.5f * ((turnRe * turnRe) + (turnIm * turnIm)));
        f.turn[0] = turnRe * corr;
        f.turn[1] = turnIm * corr;

        // The high group over two steps: its tolerance is wider in Hz
        cur[k][0] = partRe + f.part[0][0];
        cur[k][1] = partIm + f.part[0][1];
        if (k < GROUP) {
            cur[k][0] += f.part[1][0];
            cur[k][1] += f.part[1][1];
        }

        power[k] = (cur[k][0] * cur[k][0]) + (cur[k][1] * cur[k][1]);
        f.part[1] = f.part[0];
        f.part[0] = { { partRe, partIm } };
    }

    char code = classify(power, cur, energy[0] + energy[1] + energy[2]);

    for (size_t k = 0; k < NUM_TONES; k++) {
        filter[k].sum[1] = filter[k].sum[0];
        filter[k].sum[0] = cur[k];
    }

    energy[2] = energy[1];
    energy[1] = energy[0];
    energy[0] = 0.0f;

    if ((code != 0) && (code == candidate)) {
        if (candCnt < 255)
            candCnt++;
    } else {
        candidate = code;
        candCnt = (code != 0) ? 1 : 0;
    }

    if (active != 0) {
        missCnt = (code == active) ? 0 : static_cast<uint8_t>(missCnt + 1);
        if (missCnt >= RELEASE_STEPS)
            active = 0;
    }

    if (holdCnt > 0)
        holdCnt--;

    if ((candCnt >= CONFIRM_STEPS) && (candidate != active)) {
        active = candidate;
        missCnt = 0;
        shown = active;
        holdCnt = HOLD_STEPS;

        // Keep the most recent digits when the queue is full
        if (queueLen == QUEUE_SIZE) {
            queueLen--;
            for (size_t i = 0; i < queueLen; i++)
                queue[i] = queue[i + 1];
        }

        queue[queueLen++] = active;
    }

    if ((active == 0) && (holdCnt == 0))
        shown = 0;
}

char DtmfRx::classify(const std::array<float, NUM_TONES> &power,
                      const std::array<std::array<float, 2>, NUM_TONES> &cur,
                      float total) const
{
    // Strongest tone of each group
    size_t best[2];
    for (size_t g = 0; g < 2; g++) {
        best[g] = g * GROUP;
        for (size_t k = (g * GROUP) + 1; k < ((g + 1) * GROUP); k++) {
            if (power[k] > power[best[g]])
                best[g] = k;
        }
    }

    // Mean power of each tone over its window, as that of a sine: half
    // the amplitude squared
    const float lowLen = static_cast<float>(STEP_LEN * WINDOW);
    const float highLen = static_cast<float>(STEP_LEN * (WINDOW - 1));
    const float minPower = 0.5f * MIN_AMPLITUDE * MIN_AMPLITUDE;
    float low = (2.0f * power[best[0]]) / (lowLen * lowLen);
    float high = (2.0f * power[best[1]]) / (highLen * highLen);

    if ((low < minPower) || (high < minPower))
        return 0;

    if ((low + high) < ((PAIR_RATIO * total) / lowLen))
        return 0;

    if ((low > (MAX_TWIST * high)) || (high > (MAX_TWIST * low)))
        return 0;

    for (size_t g = 0; g < 2; g++) {
        size_t b = best[g];
        for (size_t k = g * GROUP; k < ((g + 1) * GROUP); k++) {
            if ((k != b) && ((power[k] * MIN_SEPARATION) > power[b]))
                return 0;
        }

        // Phase against the output one or two steps before
        const std::array<float, 2> &old =
            filter[b].sum[(b < SHORT_LEVER) ? 1 : 0];
        float oldPower = (old[0] * old[0]) + (old[1] * old[1]);
        if (oldPower < (MIN_EARLIER * power[b]))
            return 0;

        float re = (cur[b][0] * old[0]) + (cur[b][1] * old[1]);
        if (re < (TONES[b].tolCos * sqrtf(oldPower * power[b])))
            return 0;
    }

    return DIGITS[(best[0] * GROUP) + (best[1] - GROUP)];
}
