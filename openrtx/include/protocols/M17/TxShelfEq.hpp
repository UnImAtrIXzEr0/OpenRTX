/***************************************************************************
 *   Copyright (C) 2026 by OpenRTX Contributors                            *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 3 of the License, or     *
 *   (at your option) any later version.                                   *
 ***************************************************************************/

#ifndef M17_TXSHELFEQ_H
#define M17_TXSHELFEQ_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

namespace M17
{

/**
 * First order correction of the low shelf measured in the MD-UV3x0 M17
 * transmit path: below about 20 Hz the modulation comes out 3.3 dB too
 * strong (zero 68.3 Hz, pole 46.8 Hz, both bands, one radio). This filter
 * is the inverse, H(s) = (s + 2pi 46.8) / (s + 2pi 68.3), at 48 kHz: gain
 * 0.685 at DC, 1.0 above a few hundred Hz.
 */
class TxShelfEq
{
public:
    TxShelfEq()
    {
        reset();
    }

    float operator()(const float input)
    {
        float out = (B0 * input) + (B1 * x1) + (A1 * y1);
        x1 = input;
        y1 = out;
        return out;
    }

    void reset()
    {
        x1 = 0.0f;
        y1 = 0.0f;
    }

private:
    static constexpr float B0 = 0.99859647f;
    static constexpr float B1 = -0.99250104f;
    static constexpr float A1 = 0.99109751f;

    float x1; ///< Previous input
    float y1; ///< Previous output
};

} // namespace M17

#endif /* M17_TXSHELFEQ_H */
