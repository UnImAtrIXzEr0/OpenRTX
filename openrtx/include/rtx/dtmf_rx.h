/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DTMF_RX_H
#define DTMF_RX_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <array>
#include <cstddef>
#include <cstdint>

/**
 * DTMF decoder for the voice band output of an FM receiver, sampled at
 * 8 kHz.
 *
 * Method: eight Goertzel filters run over steps of 5 ms. The results of the
 * last three steps (low group) or two steps (high group), added in phase,
 * are a filter of 15 or 10 ms per tone, which is evaluated every 5 ms:
 *  - the strongest tone of each group together need most of the energy of
 *    the whole input, which rejects speech and noise without a known level
 *    and covers the second harmonics as well;
 *  - the two may differ by MAX_TWIST, every other tone of a group has to
 *    be MIN_SEPARATION below the strongest;
 *  - the phase of each of the two against 10 ms before (5 ms for the two
 *    highest tones) gives its frequency, accepted within about 2 %. The
 *    filters alone, 67 and 100 Hz wide, could not tell 1.5 % from 3.5 %.
 * A digit is taken after CONFIRM_STEPS good steps in a row and ends after
 * RELEASE_STEPS others.
 *
 * Needs single precision floating point only, no heap. One instance takes
 * about 420 bytes.
 */
class DtmfRx
{
public:
    /** Sample rate the decoder is made for, Hz. */
    static constexpr uint32_t SAMPLE_RATE = 8000;

    /** Number of tones, four in each group. */
    static constexpr size_t NUM_TONES = 8;

    /**
     * Smallest amplitude of each of the two tones, in input units (ADC
     * steps) peak.
     */
    static constexpr float MIN_AMPLITUDE = 8.0f;

    /** Share of the input energy the two tones need. */
    static constexpr float PAIR_RATIO = 0.8f;

    /** Largest power ratio between the two tones, either way: 11 dB. */
    static constexpr float MAX_TWIST = 12.6f;

    /** Power ratio to the next tone of the same group: 6 dB. */
    static constexpr float MIN_SEPARATION = 4.0f;

    /** Steps of 5 ms to take a digit and to end it. */
    static constexpr uint8_t CONFIRM_STEPS = 3;
    static constexpr uint8_t RELEASE_STEPS = 5;

    /**
     * Steps of 5 ms digit() reports a digit for at least, from the step
     * that took it: a caller that asks every 30 ms sees it twice.
     */
    static constexpr uint8_t HOLD_STEPS = 14;

    /**
     * Constructor.
     */
    DtmfRx();

    /**
     * Destructor.
     */
    ~DtmfRx();

    /**
     * Forget the signal seen so far and the digits not yet read.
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
     * Digit being received: from the step that took it until its tones
     * end, HOLD_STEPS at least.
     *
     * @return '0'-'9', 'A'-'D', '*', '#', or 0 for none.
     */
    char digit() const
    {
        return shown;
    }

    /**
     * Take the next digit out of those received since the last call. Each
     * digit is returned once, a repeated one once per tone. Holds the last
     * four digits.
     *
     * @return the digit, or 0 when there is none.
     */
    char read();

private:
    /**
     * Finish a step of 5 ms.
     */
    void step();

    /**
     * Take the decision for the window ending with this step.
     *
     * @param power: squared filter outputs.
     * @param cur: filter outputs.
     * @param total: input energy.
     * @return the digit, or 0 for none.
     */
    char classify(const std::array<float, NUM_TONES> &power,
                  const std::array<std::array<float, 2>, NUM_TONES> &cur,
                  float total) const;

    static constexpr size_t GROUP = 4;       ///< Tones per group.
    static constexpr size_t SHORT_LEVER = 6; ///< First tone compared over 5 ms.
    static constexpr uint8_t STEP_LEN = 40;  ///< Samples per step.
    static constexpr uint8_t WINDOW = 3;     ///< Steps per decision, low group.
    static constexpr size_t QUEUE_SIZE = 4;

    /**
     * Constants of one tone at SAMPLE_RATE.
     */
    struct Tone {
        float coef;   ///< Goertzel coefficient, 2 cos(w).
        float sin;    ///< sin(w).
        float turnRe; ///< Phase over one step, turned back.
        float turnIm;
        float tolCos; ///< Cosine of the accepted phase error.
    };

    static const std::array<Tone, NUM_TONES> TONES;

    /**
     * State of one tone filter. Complex values are { real, imaginary }.
     */
    struct Filter {
        float s1;                                 ///< Goertzel state.
        float s2;
        std::array<float, 2> turn;                ///< Phase reference.
        std::array<std::array<float, 2>, 2> part; ///< Last two steps.
        std::array<std::array<float, 2>, 2> sum;  ///< Last two outputs.
    };

    std::array<Filter, NUM_TONES> filter;
    std::array<float, WINDOW> energy; ///< Input energy per step.
    float dcIn;                       ///< DC block.
    float dcOut;
    bool primed;                      ///< DC block has its first sample.
    uint8_t stepCnt;                  ///< Samples in this step.
    char candidate;                   ///< Digit of the last step.
    uint8_t candCnt;                  ///< Steps in a row with it.
    char active;                      ///< Digit whose tones are present.
    uint8_t missCnt;                  ///< Steps in a row without it.
    char shown;                       ///< What digit() returns.
    uint8_t holdCnt;                  ///< Steps left to show it at least.
    uint8_t queueLen;                 ///< Digits waiting for read().
    std::array<char, QUEUE_SIZE> queue;
};

#endif /* DTMF_RX_H */
