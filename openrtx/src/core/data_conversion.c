/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/data_conversion.h"
#include "hwconfig.h"

/*
 * Trivial implementation of Cortex M4 SIMD instructions for all the
 * targets not supporting them.
 */
#if (__CORTEX_M < 0x04)
static inline uint32_t __SADD16(uint32_t a, uint32_t b)
{
    uint16_t resHi = ((a >> 16) & 0x0000FFFF) + ((b >> 16) & 0x0000FFFF);
    uint16_t resLo = (a & 0x0000FFFF) + (b & 0x0000FFFF);
    return (resHi << 16) | resLo;
}

static inline uint32_t __UQADD16(uint32_t a, uint32_t b)
{
    uint32_t resHi = ((a >> 16) & 0x0000FFFF) + ((b >> 16) & 0x0000FFFF);
    uint32_t resLo = (a & 0x0000FFFF) + (b & 0x0000FFFF);
    if(resHi > 0xFFFF) resHi = 0xFFFF;
    if(resLo > 0xFFFF) resLo = 0xFFFF;
    return (resHi << 16) | resLo;
}
#endif


void S16toU12(int16_t *buffer, const size_t length)
{
    uint32_t *data = ((uint32_t *) buffer);
    for(size_t i = 0; i < length/2; i++)
    {
        uint32_t value = __SADD16(data[i], 0x80008000);
        data[i]        = (value >> 4) & 0x0FFF0FFF;
    }

    /* Handle last element in case of odd buffer length */
    if((length % 2) != 0)
    {
        int16_t value      = buffer[length - 1] + 32768;
        buffer[length - 1] = ((uint16_t) value) >> 4;
    }
}

void S16toU8(int16_t *buffer, const size_t length)
{
    uint32_t *data = ((uint32_t *) buffer);
    for(size_t i = 0; i < length/2; i++)
    {
        // Round to nearest instead of truncating: truncation moved the
        // output down by half a step on average, a DC offset on the
        // modulator input. Saturating add keeps the top value at 255.
        uint32_t value = __SADD16(data[i], 0x80008000);
        value          = __UQADD16(value, 0x00800080);
        data[i]        = (value >> 8) & 0x00FF00FF;
    }

    /* Handle last element in case of odd buffer length */
    if((length % 2) != 0)
    {
        uint32_t value = (uint16_t) (buffer[length - 1] + 32768) + 128U;
        if(value > 0xFFFF) value = 0xFFFF;
        buffer[length - 1] = (int16_t) (value >> 8);
    }
}
