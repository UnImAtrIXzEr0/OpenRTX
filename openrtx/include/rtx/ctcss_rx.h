/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CTCSS_RX_H
#define CTCSS_RX_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * Detector for one CTCSS tone in the sub-audio output of an FM receiver,
 * with detection of the phase shift a sending station makes before it stops
 * (squelch tail elimination, "reverse burst").
 *
 * Method: the input is decimated to about 2 kHz by a third order CIC filter,
 * freed from DC and limited to the CTCSS band by a 4th order low pass. It is
 * then mixed with the wanted tone and integrated over blocks of about 20 ms
 * (a whole number of half tone periods, so that the image cancels), which
 * gives one complex value and one energy value per block. Over the last
 * 180 ms of blocks:
 *  - the rotation from block to block is the frequency error of the tone. It
 *    is far more exact than the 5 Hz a filter of that length resolves, which
 *    is what separates neighbouring tones 2.3 Hz apart in that time;
 *  - the blocks, turned back by that rotation and added, give the energy of
 *    the tone. Its share of the energy of the whole band is the detection
 *    criterion, so no level has to be known.
 * While the tone is detected the rotation is averaged and the blocks are
 * added with the average, so that noise in a part of the window does not
 * close the detector. A phase shift shows as the newest two blocks standing
 * against the older ones.
 * This was preferred to a bank of Goertzel filters for all tones
 * (core/ctcssDetector.hpp): that tells tones apart by magnitude only, which
 * takes a window of the inverse of their distance, and has no phase for
 * the shift detection.
 *
 * Limits: mains hum on the tone (100.0 Hz) and a voice whose pitch rests on
 * the tone can not be told from it; MIN_AMPLITUDE is the only guard there.
 *
 * Needs single precision floating point only, no heap. One instance takes
 * about 310 bytes.
 */
class CtcssRx
{
public:
    /**
     * Smallest tone amplitude that is detected, in input units (ADC steps)
     * peak. Keeps the detector closed on an idle or disconnected input,
     * where the criteria relative to the band energy mean nothing.
     */
    static constexpr float MIN_AMPLITUDE = 5.0f;

    /** Share of the band energy the tone needs to open and to stay open. */
    static constexpr float OPEN_RATIO = 0.6f;
    static constexpr float HOLD_RATIO = 0.22f;

    /**
     * Accepted frequency error: this share of the tone frequency, at least
     * TOL_MIN_HZ. A sender may be 0.5 % off, the nearest standard tone is
     * 1.4 % or 2.3 Hz away.
     */
    static constexpr float TOL_REL = 0.007f;
    static constexpr float TOL_MIN_HZ = 0.8f;

    /** Good blocks in a row to open, bad blocks in a row to close. */
    static constexpr uint8_t OPEN_BLOCKS = 2;
    static constexpr uint8_t CLOSE_BLOCKS = 5;

    /** Smallest phase step counted as a shift, as its cosine (75 degrees). */
    static constexpr float SHIFT_COS = 0.2588f;

    /** Blocks the tone stays reported after a shift, to let it be read. */
    static constexpr uint8_t SHIFT_HOLD_BLOCKS = 6;

    /**
     * Constructor.
     */
    CtcssRx();

    /**
     * Destructor.
     */
    ~CtcssRx();

    /**
     * Set the sample rate and the tone, reset the detector.
     *
     * @param sampleRate: sample rate of the input, Hz, 4000 or more.
     * @param toneTenthHz: tone frequency in 0.1 Hz, 600 to 2600.
     * @return 0 on success, -EINVAL when a value is out of range; nothing is
     * detected then.
     */
    int configure(uint32_t sampleRate, uint16_t toneTenthHz);

    /**
     * Forget the signal seen so far, keep the configuration.
     */
    void reset();

    /**
     * Feed samples.
     *
     * @param samples: first sample.
     * @param stride: distance between two samples, in elements.
     * @param n: number of samples.
     */
    void process(const int16_t *samples, size_t stride, size_t n);

    /**
     * @return true while the tone is present.
     */
    bool detected() const
    {
        return open;
    }

    /**
     * Number of phase shifts of 120 to 240 degrees seen since reset() or
     * rearmTail(): 0 for none, then 1 to 255 and from 255 on to 1. Fits what
     * radio_checkRxTail() returns: ctcssTailRx_update() mutes when the value
     * changes to another one that is not zero.
     *
     * The tone stays detected for SHIFT_HOLD_BLOCKS after a shift.
     */
    uint8_t tail() const
    {
        return shifts;
    }

    /**
     * Set the number of phase shifts back to zero.
     */
    void rearmTail()
    {
        shifts = 0;
    }

    /**
     * Values of the last block, for tests and tuning.
     */
    float amplitude() const ///< Tone, input units peak.
    {
        return lastAmpl;
    }

    float ratio() const ///< Share of the band energy, 0 to 1.
    {
        return lastRatio;
    }

    float freqError() const; ///< Hz, positive when the tone is high.

    /**
     * @return length of one block, in input samples.
     */
    uint32_t blockSamples() const
    {
        return static_cast<uint32_t>(blockLen) * decim;
    }

    /**
     * @return number of blocks the detector looks at.
     */
    uint8_t blocks() const
    {
        return numBlocks;
    }

private:
    /**
     * Take one sample of the decimated signal.
     */
    void decimated(float x);

    /**
     * Take the decision for the window ending with the block just finished.
     */
    void evaluate();

    /**
     * Add the blocks of the window in phase.
     *
     * @param stepRe, stepIm: rotation per block to undo, a unit vector.
     * @return squared magnitude of the sum.
     */
    float coherent(float stepRe, float stepIm) const;

    /**
     * Compare the phase of the newest blocks with that of the older ones.
     *
     * @param stepRe, stepIm: rotation per block to undo, a unit vector.
     * @return true when the phase has stepped.
     */
    bool checkShift(float stepRe, float stepIm) const;

    static constexpr uint8_t MAX_BLOCKS = 12;
    static constexpr uint8_t NEW_BLOCKS = 2; ///< Blocks after a shift.

    // Configuration
    uint8_t decim;     ///< Decimation factor.
    uint8_t blockLen;  ///< Decimated samples per block.
    uint8_t numBlocks; ///< Blocks in the window.
    float cicScale;    ///< 1 / CIC gain.
    float decimRate;   ///< Sample rate after decimation, Hz.
    float oscStepRe;   ///< Tone oscillator, step per decimated sample.
    float oscStepIm;
    float tolTan;      ///< Tangent of the accepted rotation per block.
    float holdTan;     ///< The same while open.
    float dcCoef;      ///< DC block feedback.

    /// Low pass sections: b0, a1, a2.
    std::array<std::array<float, 3>, 2> lpCoef;

    // Decimator, in modulo arithmetic
    std::array<uint32_t, 3> integ;
    std::array<uint32_t, 3> comb;
    uint8_t decimCnt;
    uint8_t settle; ///< Decimated samples to skip after a reset.

    // DC block and low pass
    float dcIn;
    float dcOut;
    std::array<std::array<float, 2>, 2> lpState;

    // Block integrator
    float oscRe;
    float oscIm;
    float accRe;
    float accIm;
    float accEn;
    uint8_t accCnt;

    // Window of blocks, a ring
    std::array<float, MAX_BLOCKS> blkRe;
    std::array<float, MAX_BLOCKS> blkIm;
    std::array<float, MAX_BLOCKS> blkEn;
    uint8_t head; ///< Oldest block.

    // Detector
    float avgRe;  ///< Rotation per block, averaged while open.
    float avgIm;
    float lastRe; ///< Rotation per block of the last evaluation.
    float lastIm;
    float lastAmpl;
    float lastRatio;
    bool open;
    uint8_t goodCnt;
    uint8_t badCnt;
    uint8_t shifts;
    uint8_t shiftCnt;   ///< Evaluations in a row that saw a shift.
    uint8_t shiftBlank; ///< Blocks until the next shift is looked for.
    uint8_t shiftHold;  ///< Blocks the tone is kept after a shift.
};

#endif /* CTCSS_RX_H */
