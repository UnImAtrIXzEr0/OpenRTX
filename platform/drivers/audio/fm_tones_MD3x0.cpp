/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "rtx/ctcss_rx.h"
#include "rtx/dtmf_rx.h"
#include "fm_tones_MD3x0.h"
#include "rx_pair_MD3x0.h"

// The RTX thread comes by every 30 ms
static constexpr size_t RING_FRAMES = DtmfRx::SAMPLE_RATE / 10;

static CtcssRx ctcss;
static DtmfRx dtmf;
static const int16_t *ring = nullptr;
static size_t readPos;
static bool wanted = false;
static uint32_t rxFreq;
static uint16_t rxTone;

/**
 * Forget what was received so far.
 */
static void resetDecoders()
{
    ctcss.reset();
    dtmf.reset();
    readPos = (ring != nullptr) ? rxPair_rawPos() : 0;
}

/**
 * Feed a part of the ring to the decoders.
 */
static void decode(const size_t first, const size_t count)
{
    const int16_t *in = &ring[2 * first];
    dtmf.process(in, 2, count);
    if (rxTone != 0)
        ctcss.process(in + 1, 2, count);
}

void fmTones_start(const uint32_t frequency, const uint16_t tone)
{
    const bool changed = (wanted == false) || (frequency != rxFreq)
                      || (tone != rxTone);

    if (tone != rxTone)
        ctcss.configure(DtmfRx::SAMPLE_RATE, tone);

    wanted = true;
    rxFreq = frequency;
    rxTone = tone;

    if (changed)
        resetDecoders();

    fmTones_update();
}

void fmTones_stop()
{
    wanted = false;
    if (ring == nullptr)
        return;

    ring = nullptr;
    rxPair_stopRaw();
    resetDecoders();
}

void fmTones_update()
{
    if (wanted == false)
        return;

    if (ring == nullptr) {
        // Fails while the last stream on the ADC is stopping: the next call
        // tries again
        ring = rxPair_startRaw(RING_FRAMES, DtmfRx::SAMPLE_RATE);
        readPos = 0;
        return;
    }

    const size_t end = rxPair_rawPos();
    if (end < readPos) {
        decode(readPos, RING_FRAMES - readPos);
        readPos = 0;
    }

    decode(readPos, end - readPos);
    readPos = end;
}

bool fmTones_ctcssDetected()
{
    return (rxTone != 0) && ctcss.detected();
}

uint8_t fmTones_ctcssTail()
{
    return ctcss.tail();
}

void fmTones_rearmTail()
{
    ctcss.rearmTail();
}

char fmTones_readDtmf()
{
    return dtmf.read();
}

void fmTones_ctcssLevel(uint16_t *amplitude, uint8_t *percent)
{
    *amplitude = static_cast<uint16_t>(ctcss.amplitude());
    *percent = static_cast<uint8_t>(100.0f * ctcss.ratio());
}
