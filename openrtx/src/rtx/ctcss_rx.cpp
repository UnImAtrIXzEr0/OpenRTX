/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/ctcss_rx.h"

#include <cerrno>
#include <cmath>

constexpr float CtcssRx::MIN_AMPLITUDE;
constexpr float CtcssRx::OPEN_RATIO;
constexpr float CtcssRx::HOLD_RATIO;
constexpr float CtcssRx::TOL_REL;
constexpr float CtcssRx::TOL_MIN_HZ;
constexpr uint8_t CtcssRx::OPEN_BLOCKS;
constexpr uint8_t CtcssRx::CLOSE_BLOCKS;
constexpr float CtcssRx::SHIFT_COS;
constexpr uint8_t CtcssRx::SHIFT_HOLD_BLOCKS;
constexpr uint8_t CtcssRx::MAX_BLOCKS;
constexpr uint8_t CtcssRx::NEW_BLOCKS;

static constexpr float PI_F = 3.14159265f;

// Rate after decimation, block and window length aimed at
static constexpr uint32_t DECIM_RATE = 2000;
static constexpr float BLOCK_S = 0.020f;
static constexpr float WINDOW_S = 0.180f;

// Corner of the band low pass and of the DC block, Hz
static constexpr float BAND_HZ = 290.0f;
static constexpr float DC_HZ = 20.0f;

// Share of the tone frequency the rotation may be off while open, as a
// multiple of the tolerance to open
static constexpr float HOLD_TOL = 1.5f;

// Smallest amplitude to stay open, below that to open
static constexpr float HOLD_AMPLITUDE = 0.7f * CtcssRx::MIN_AMPLITUDE;

// Weight of the past in the averaged rotation
static constexpr float AVG_KEEP = 0.9f;

// A shift needs this share of tone energy in the blocks after it and in
// those before it, of which one may have the new phase already (4 against
// 1 of 5 blocks: 0.36)
static constexpr float SHIFT_RATIO = 0.5f;
static constexpr float SHIFT_OLD_RATIO = 0.25f;

CtcssRx::CtcssRx() : decim(0), blockLen(0), numBlocks(0)
{
    reset();
}

CtcssRx::~CtcssRx()
{
}

int CtcssRx::configure(uint32_t sampleRate, uint16_t toneTenthHz)
{
    decim = 0;
    reset();

    if ((sampleRate < 4000) || (toneTenthHz < 600) || (toneTenthHz > 2600))
        return -EINVAL;

    // The CIC gain is the factor cubed: up to 32 keeps 16 bit input in 32 bit
    uint32_t factor = sampleRate / DECIM_RATE;
    if (factor > 32)
        factor = 32;

    float rate = static_cast<float>(sampleRate) / static_cast<float>(factor);
    float tone = static_cast<float>(toneTenthHz) * 0.1f;

    // Block length: of those within 20 % of BLOCK_S the one closest to a
    // whole number of half tone periods
    uint32_t minLen = static_cast<uint32_t>(rate * BLOCK_S * 0.8f);
    uint32_t maxLen = static_cast<uint32_t>(rate * BLOCK_S * 1.2f);
    uint32_t bestLen = minLen;
    float bestErr = 1.0f;
    for (uint32_t len = minLen; len <= maxLen; len++) {
        float halves = (2.0f * tone * static_cast<float>(len)) / rate;
        float err = fabsf(halves - roundf(halves));
        if (err < bestErr) {
            bestErr = err;
            bestLen = len;
        }
    }

    float blockS = static_cast<float>(bestLen) / rate;
    uint32_t count = static_cast<uint32_t>((WINDOW_S / blockS) + 0.5f);
    if (count > MAX_BLOCKS)
        count = MAX_BLOCKS;

    if ((bestLen > 255) || (count < (NEW_BLOCKS + 4)))
        return -EINVAL;

    float step = (2.0f * PI_F * tone) / rate;
    oscStepRe = cosf(step);
    oscStepIm = sinf(step);

    float tol = tone * TOL_REL;
    if (tol < TOL_MIN_HZ)
        tol = TOL_MIN_HZ;

    tolTan = tanf(2.0f * PI_F * tol * blockS);
    holdTan = tanf(2.0f * PI_F * tol * HOLD_TOL * blockS);

    // Butterworth low pass of 4th order as two sections
    static const float q[2] = { 0.54119610f, 1.30656296f };
    float k = tanf((PI_F * BAND_HZ) / rate);
    for (int i = 0; i < 2; i++) {
        float norm = 1.0f / (1.0f + (k / q[i]) + (k * k));
        lpCoef[i][0] = k * k * norm;
        lpCoef[i][1] = 2.0f * ((k * k) - 1.0f) * norm;
        lpCoef[i][2] = (1.0f - (k / q[i]) + (k * k)) * norm;
    }

    dcCoef = 1.0f - ((2.0f * PI_F * DC_HZ) / rate);

    float gain = static_cast<float>(factor * factor * factor);
    cicScale = 1.0f / gain;
    decimRate = rate;
    blockLen = static_cast<uint8_t>(bestLen);
    numBlocks = static_cast<uint8_t>(count);
    decim = static_cast<uint8_t>(factor);

    return 0;
}

void CtcssRx::reset()
{
    for (int i = 0; i < 3; i++) {
        integ[i] = 0;
        comb[i] = 0;
    }

    decimCnt = 0;
    settle = 4; // The CIC filter is three decimated samples long
    dcIn = 0.0f;
    dcOut = 0.0f;
    for (int i = 0; i < 2; i++) {
        lpState[i][0] = 0.0f;
        lpState[i][1] = 0.0f;
    }

    oscRe = 1.0f;
    oscIm = 0.0f;
    accRe = 0.0f;
    accIm = 0.0f;
    accEn = 0.0f;
    accCnt = 0;

    for (int i = 0; i < MAX_BLOCKS; i++) {
        blkRe[i] = 0.0f;
        blkIm[i] = 0.0f;
        blkEn[i] = 0.0f;
    }

    head = 0;
    avgRe = 0.0f;
    avgIm = 0.0f;
    lastRe = 1.0f;
    lastIm = 0.0f;
    lastAmpl = 0.0f;
    lastRatio = 0.0f;
    open = false;
    goodCnt = 0;
    badCnt = 0;
    shifts = 0;
    shiftCnt = 0;
    shiftBlank = 0;
    shiftHold = 0;
}

void CtcssRx::process(const int16_t *samples, size_t stride, size_t n)
{
    if (decim == 0)
        return;

    for (size_t i = 0; i < n; i++) {
        integ[0] += static_cast<uint32_t>(static_cast<int32_t>(*samples));
        integ[1] += integ[0];
        integ[2] += integ[1];
        samples += stride;

        if (++decimCnt < decim)
            continue;

        decimCnt = 0;
        uint32_t v = integ[2];
        for (int k = 0; k < 3; k++) {
            uint32_t d = v - comb[k];
            comb[k] = v;
            v = d;
        }

        decimated(static_cast<float>(static_cast<int32_t>(v)) * cicScale);
    }
}

float CtcssRx::freqError() const
{
    if (decim == 0)
        return 0.0f;

    float blockS = static_cast<float>(blockLen) / decimRate;
    return atan2f(lastIm, lastRe) / (2.0f * PI_F * blockS);
}

void CtcssRx::decimated(float x)
{
    // Start at the level the input rests at: no step from the DC offset
    if (settle > 0) {
        settle--;
        dcIn = x;
        return;
    }

    float y = (x - dcIn) + (dcCoef * dcOut);
    dcIn = x;
    dcOut = y;

    for (int i = 0; i < 2; i++) {
        float in = y;
        y = (lpCoef[i][0] * in) + lpState[i][0];
        lpState[i][0] = (2.0f * lpCoef[i][0] * in) - (lpCoef[i][1] * y)
                      + lpState[i][1];
        lpState[i][1] = (lpCoef[i][0] * in) - (lpCoef[i][2] * y);
    }

    accRe += y * oscRe;
    accIm -= y * oscIm;
    accEn += y * y;

    float re = (oscRe * oscStepRe) - (oscIm * oscStepIm);
    oscIm = (oscRe * oscStepIm) + (oscIm * oscStepRe);
    oscRe = re;

    if (++accCnt < blockLen)
        return;

    // Keep the oscillator at unit length
    float corr = 1.5f - (0.5f * ((oscRe * oscRe) + (oscIm * oscIm)));
    oscRe *= corr;
    oscIm *= corr;

    blkRe[head] = accRe;
    blkIm[head] = accIm;
    blkEn[head] = accEn;
    head = static_cast<uint8_t>((head + 1) % numBlocks);
    accRe = 0.0f;
    accIm = 0.0f;
    accEn = 0.0f;
    accCnt = 0;

    evaluate();
}

void CtcssRx::evaluate()
{
    // Rotation from block to block, summed over the window. Those between
    // the oldest blocks, which a shift reaches last, go into the average.
    float rotRe = 0.0f;
    float rotIm = 0.0f;
    float oldRe = 0.0f;
    float oldIm = 0.0f;
    float energy = blkEn[head];
    uint8_t prev = head;
    for (uint8_t i = 1; i < numBlocks; i++) {
        uint8_t cur = static_cast<uint8_t>((prev + 1) % numBlocks);
        rotRe += (blkRe[cur] * blkRe[prev]) + (blkIm[cur] * blkIm[prev]);
        rotIm += (blkIm[cur] * blkRe[prev]) - (blkRe[cur] * blkIm[prev]);
        energy += blkEn[cur];
        if (i == (numBlocks - NEW_BLOCKS - 2)) {
            oldRe = rotRe;
            oldIm = rotIm;
        }

        prev = cur;
    }

    lastRe = rotRe;
    lastIm = rotIm;
    lastAmpl = 0.0f;
    lastRatio = 0.0f;

    const float len = static_cast<float>(numBlocks)
                    * static_cast<float>(blockLen);
    bool good = false;
    float mag = sqrtf((rotRe * rotRe) + (rotIm * rotIm));
    if ((mag > 0.0f) && (energy > 0.0f)) {
        float power = coherent(rotRe / mag, -rotIm / mag);
        lastAmpl = (2.0f * sqrtf(power)) / len;
        lastRatio = (2.0f * power) / (len * energy);

        bool inTol = (rotRe > 0.0f) && (fabsf(rotIm) <= (tolTan * rotRe));
        good = inTol && (lastRatio >= OPEN_RATIO)
            && (lastAmpl >= MIN_AMPLITUDE);
    }

    if (shiftBlank > 0)
        shiftBlank--;

    if (shiftHold > 0)
        shiftHold--;

    if (open == false) {
        goodCnt = good ? static_cast<uint8_t>(goodCnt + 1) : 0;
        if (goodCnt >= OPEN_BLOCKS) {
            open = true;
            badCnt = 0;
            shiftCnt = 0;
            shiftBlank = 0;
            // As if it had been the average for long
            float settled = static_cast<float>(numBlocks - NEW_BLOCKS - 2)
                          / (1.0f - AVG_KEEP);
            avgRe = (rotRe / mag) * settled;
            avgIm = (rotIm / mag) * settled;
        }

        return;
    }

    // While open the rotation is known: the tone is looked for with the
    // averaged one, which noise in a part of the window does not turn
    float avgMag = sqrtf((avgRe * avgRe) + (avgIm * avgIm));
    float stepRe = avgRe / avgMag;
    float stepIm = -avgIm / avgMag;
    float power = coherent(stepRe, stepIm);
    bool hold = ((2.0f * power) >= (HOLD_RATIO * len * energy))
             && ((2.0f * sqrtf(power)) >= (HOLD_AMPLITUDE * len))
             && (avgRe > 0.0f) && (fabsf(avgIm) <= (holdTan * avgRe));

    if (hold) {
        badCnt = 0;

        // Scaled by the energy: each rotation of a clean tone counts as
        // one, those of noise as less
        float scale = (2.0f * static_cast<float>(numBlocks))
                    / (static_cast<float>(blockLen) * energy);
        avgRe = (AVG_KEEP * avgRe) + (oldRe * scale);
        avgIm = (AVG_KEEP * avgIm) + (oldIm * scale);
    } else if (badCnt < 255) {
        badCnt++;
    }

    bool shift = (shiftBlank == 0) && checkShift(stepRe, stepIm);
    shiftCnt = shift ? static_cast<uint8_t>(shiftCnt + 1) : 0;
    if (shiftCnt >= 2) {
        shifts = (shifts == 255) ? 1 : static_cast<uint8_t>(shifts + 1);
        shiftCnt = 0;
        shiftBlank = numBlocks;
        shiftHold = SHIFT_HOLD_BLOCKS;
    }

    if ((badCnt >= CLOSE_BLOCKS) && (shiftHold == 0)) {
        open = false;
        goodCnt = 0;
    }
}

float CtcssRx::coherent(float stepRe, float stepIm) const
{
    float turnRe = 1.0f;
    float turnIm = 0.0f;
    float sumRe = 0.0f;
    float sumIm = 0.0f;
    uint8_t cur = head;
    for (uint8_t i = 0; i < numBlocks; i++) {
        sumRe += (blkRe[cur] * turnRe) - (blkIm[cur] * turnIm);
        sumIm += (blkRe[cur] * turnIm) + (blkIm[cur] * turnRe);
        float re = (turnRe * stepRe) - (turnIm * stepIm);
        turnIm = (turnRe * stepIm) + (turnIm * stepRe);
        turnRe = re;
        cur = static_cast<uint8_t>((cur + 1) % numBlocks);
    }

    return (sumRe * sumRe) + (sumIm * sumIm);
}

/*
 * Compare the phase of the newest blocks with that of the older ones, one
 * block left out between them as the shift falls into one. The blocks are
 * turned back by the averaged rotation given as a unit vector.
 */
bool CtcssRx::checkShift(float stepRe, float stepIm) const
{
    const uint8_t numOld = static_cast<uint8_t>(numBlocks - NEW_BLOCKS - 1);
    float turnRe = 1.0f;
    float turnIm = 0.0f;
    float sumRe[2] = { 0.0f, 0.0f };
    float sumIm[2] = { 0.0f, 0.0f };
    float sumEn[2] = { 0.0f, 0.0f };
    uint8_t cur = head;
    for (uint8_t i = 0; i < numBlocks; i++) {
        if (i != numOld) {
            int part = (i < numOld) ? 0 : 1;
            sumRe[part] += (blkRe[cur] * turnRe) - (blkIm[cur] * turnIm);
            sumIm[part] += (blkRe[cur] * turnIm) + (blkIm[cur] * turnRe);
            sumEn[part] += blkEn[cur];
        }

        float re = (turnRe * stepRe) - (turnIm * stepIm);
        turnIm = (turnRe * stepIm) + (turnIm * stepRe);
        turnRe = re;
        cur = static_cast<uint8_t>((cur + 1) % numBlocks);
    }

    // Both parts have to be mostly tone, of about the same level
    float len = static_cast<float>(blockLen);
    float oldLen = len * static_cast<float>(numOld);
    float newLen = len * static_cast<float>(NEW_BLOCKS);
    float oldPow = (sumRe[0] * sumRe[0]) + (sumIm[0] * sumIm[0]);
    float newPow = (sumRe[1] * sumRe[1]) + (sumIm[1] * sumIm[1]);
    if ((2.0f * oldPow) < (SHIFT_OLD_RATIO * oldLen * sumEn[0]))
        return false;

    if ((2.0f * newPow) < (SHIFT_RATIO * newLen * sumEn[1]))
        return false;

    // Amplitudes within a factor of two: powers per length squared
    float oldLvl = oldPow * newLen * newLen;
    float newLvl = newPow * oldLen * oldLen;
    if ((newLvl < (0.25f * oldLvl)) || (newLvl > (4.0f * oldLvl)))
        return false;

    if ((2.0f * sqrtf(newPow)) < (MIN_AMPLITUDE * newLen))
        return false;

    float dot = (sumRe[1] * sumRe[0]) + (sumIm[1] * sumIm[0]);
    return dot < (SHIFT_COS * sqrtf(oldPow * newPow));
}
