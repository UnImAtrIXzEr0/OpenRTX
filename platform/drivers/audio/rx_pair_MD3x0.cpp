/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <new>
#include "peripherals/gpio.h"
#include "drivers/audio/stm32_adc.h"
#include "rx_pair_MD3x0.h"
#include "hwconfig.h"

static constexpr uint32_t CH_PC3 = 13;
static constexpr uint32_t CH_PA2 = 2;
static constexpr int32_t MID_SCALE = 2048;

static float taps[2][RX_PAIR_TAPS];
static volatile bool enabled = false;

// Delay lines, written twice so that the last samples are always in one piece
static float delay[2][2 * RX_PAIR_TAPS];
static size_t delayPos;

// Pairs of samples, on the heap for the DMA to reach them
static std::unique_ptr<stream_sample_t[]> pairs;
static struct streamCtx pairCtx;

bool rxPair_setTap(const size_t index, const float value)
{
    if (index >= (2 * RX_PAIR_TAPS))
        return false;

    taps[index / RX_PAIR_TAPS][index % RX_PAIR_TAPS] = value;
    return true;
}

void rxPair_enable(const bool enable)
{
    enabled = enable;
}

/**
 * Scan two inputs per trigger, or one as the ADC driver's init sets it up.
 */
static void scanPair(const bool pair)
{
    if (pair) {
        ADC2->CR1 = (ADC2->CR1 & ~ADC_CR1_DISCEN) | ADC_CR1_SCAN;
        ADC2->SQR1 = ADC_SQR1_L_0;
        ADC2->SMPR1 |= ADC_SMPR1_SMP13_2; // 84 cycles, as for PA2
    } else {
        ADC2->CR1 = (ADC2->CR1 & ~ADC_CR1_SCAN) | ADC_CR1_DISCEN;
        ADC2->SQR1 = 0;
        ADC2->SMPR1 &= ~ADC_SMPR1_SMP13;
    }
}

static float filter(const float in, const size_t line)
{
    float *hist = delay[line];
    hist[delayPos] = in;
    hist[delayPos + RX_PAIR_TAPS] = in;

    // The newest sample is the last one of the window
    const float *x = &hist[delayPos + RX_PAIR_TAPS];
    const float *h = taps[line];
    float acc = 0.0f;
    for (size_t i = 0; i < RX_PAIR_TAPS; i++)
        acc += h[i] * *x--;

    return acc;
}

static int pair_start(const uint8_t instance, const void *config,
                      struct streamCtx *ctx)
{
    (void)config;

    if ((ctx == NULL) || (instance != STM32_ADC_ADC2)
        || (ctx->bufMode != BUF_CIRC_DOUBLE))
        return -EINVAL;

    // The last stream may still be stopping: keep its buffer
    if (pairCtx.running != 0)
        return -EBUSY;

    pairs.reset(new (std::nothrow) stream_sample_t[2 * ctx->bufSize]);
    if (pairs == nullptr)
        return -ENOMEM;

    std::fill(&delay[0][0], &delay[0][0] + (4 * RX_PAIR_TAPS), 0.0f);
    delayPos = 0;

    gpio_setMode(GPIOA, 2, ANALOG);
    scanPair(true);

    pairCtx.buffer = pairs.get();
    pairCtx.bufSize = 2 * ctx->bufSize;
    pairCtx.bufMode = ctx->bufMode;
    pairCtx.sampleRate = ctx->sampleRate;

    const auto *channels = reinterpret_cast<const void *>(CH_PC3
                                                          | (CH_PA2 << 5));
    const int ret = stm32_adc_audio_driver.start(instance, channels, &pairCtx);
    ctx->running = pairCtx.running;
    if (ret < 0)
        scanPair(false);

    return ret;
}

static int pair_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    stream_sample_t *in;
    const int len = stm32_adc_audio_driver.data(&pairCtx, &in);
    if (len < 0)
        return len;

    stream_sample_t *out = &ctx->buffer[(in - pairCtx.buffer) / 2];
    const bool filtered = enabled;

    for (int i = 0; i < (len / 2); i++) {
        if (filtered == false) {
            out[i] = in[2 * i];
            continue;
        }

        const float sum = filter(in[2 * i] - MID_SCALE, 0)
                        + filter(in[(2 * i) + 1] - MID_SCALE, 1);
        delayPos = (delayPos + 1) % RX_PAIR_TAPS;
        out[i] = std::max(-32768.0f, std::min(32767.0f, roundf(sum)));
    }

    *buf = out;
    return len / 2;
}

static int pair_sync(struct streamCtx *ctx, uint8_t dirty)
{
    const int ret = stm32_adc_audio_driver.sync(&pairCtx, dirty);
    ctx->running = pairCtx.running;
    return ret;
}

static void pair_stop(struct streamCtx *ctx)
{
    (void)ctx;
    stm32_adc_audio_driver.stop(&pairCtx);
}

static void pair_terminate(struct streamCtx *ctx)
{
    stm32_adc_audio_driver.terminate(&pairCtx);
    ctx->running = 0;

    // Stopped by the DMA interrupt, which comes at once
    for (uint32_t i = 0; (pairCtx.running != 0) && (i < 100000); i++)
        __NOP();

    // The microphone uses the same ADC, with a single input. The buffer is
    // given back too: transmission needs the memory.
    if (pairCtx.running == 0) {
        scanPair(false);
        pairs.reset();
    }
}

#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver MD3x0_rx_pair_audio_driver = {
    .start = pair_start,
    .data = pair_data,
    .sync = pair_sync,
    .stop = pair_stop,
    .terminate = pair_terminate,
};
#pragma GCC diagnostic pop
