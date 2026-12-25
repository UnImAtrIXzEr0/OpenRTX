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
#include "core/state.h"

static constexpr uint32_t CH_PC3 = 13;
static constexpr uint32_t CH_PA2 = 2;
static constexpr int32_t MID_SCALE = 2048;

/*
 * Filters found by least squares from recordings of M17 at -70, -90 and
 * -110 dBm on one unmodified UHF MD-380, for a baseband as sent, before the
 * receive RRC filter. Gave no errors down to -116 dBm and 0.66 % at -122 dBm
 * on that radio. Newest sample first: PC3, then PA2.
 */
static float taps[2][RX_PAIR_TAPS] = {
    { 0.602087f,  -0.721021f, -0.241528f, 0.302400f,  0.364282f,  0.096586f,
      -0.164005f, -0.219406f, -0.087078f, 0.091464f,  0.184327f,  0.149714f,
      0.035656f,  -0.072562f, -0.110254f, -0.064051f, 0.031011f,  0.116532f,
      0.142084f,  0.090319f,  -0.012882f, -0.108868f, -0.136486f, -0.070134f,
      0.056386f,  0.160562f,  0.158531f,  0.024660f,  -0.177206f, -0.320826f,
      -0.296650f, -0.096319f, 0.158452f,  0.275615f,  0.116286f,  -0.293639f,
      -0.744673f, -0.947281f, -0.707220f, -0.065660f, 0.693188f,  1.187218f,
      1.155719f,  0.618846f,  -0.127408f, -0.684486f, -0.787550f, -0.455206f,
      0.042899f,  0.376298f,  0.371105f,  0.105760f,  -0.177198f, -0.271624f,
      -0.162738f, -0.009665f, 0.034170f,  0.000083f,  0.068510f,  0.216061f,
      -0.327933f },
    { 0.997878f,  0.815384f,  0.628313f,  0.472737f,  0.355679f,  0.263653f,
      0.176636f,  0.080992f,  -0.024095f, -0.128453f, -0.218419f, -0.284870f,
      -0.327133f, -0.351185f, -0.364173f, -0.369308f, -0.364491f, -0.345261f,
      -0.309653f, -0.261344f, -0.208732f, -0.160449f, -0.120358f, -0.085501f,
      -0.048585f, -0.003492f, 0.049818f,  0.104450f,  0.150628f,  0.182201f,
      0.201297f,  0.217663f,  0.242440f,  0.279807f,  0.321677f,  0.349315f,
      0.341886f,  0.287803f,  0.192670f,  0.079046f,  -0.022596f, -0.087565f,
      -0.108495f, -0.098769f, -0.085874f, -0.097746f, -0.148786f, -0.232433f,
      -0.324010f, -0.392526f, -0.415693f, -0.390679f, -0.334916f, -0.275847f,
      -0.233739f, -0.205304f, -0.156095f, -0.026308f, 0.251042f,  0.726140f,
      1.412087f }
};
static volatile bool enabled = true;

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

    // Analog M17 paths selected: a radio with the hardware modification, whose
    // PC3 carries the unfiltered baseband
    enabled = settings_m17Chip(&state.settings);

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

const int16_t *rxPair_startRaw(const size_t frames, const uint32_t sampleRate)
{
    // ADC2 converts for the microphone, or its last stream is still stopping
    if ((pairCtx.running != 0) || ((DMA2_Stream2->CR & DMA_SxCR_EN) != 0))
        return NULL;

    pairs.reset(new (std::nothrow) stream_sample_t[2 * frames]);
    if (pairs == nullptr)
        return NULL;

    std::fill(&pairs[0], &pairs[2 * frames], MID_SCALE);

    gpio_setMode(GPIOA, 2, ANALOG);
    scanPair(true);

    pairCtx.buffer = pairs.get();
    pairCtx.bufSize = 2 * frames;
    pairCtx.bufMode = BUF_CIRC_DOUBLE;
    pairCtx.sampleRate = sampleRate;

    const auto *channels = reinterpret_cast<const void *>(CH_PC3
                                                          | (CH_PA2 << 5));
    if (stm32_adc_audio_driver.start(STM32_ADC_ADC2, channels, &pairCtx) < 0) {
        pairCtx.running = 0;
        scanPair(false);
        pairs.reset();
        return NULL;
    }

    return pairs.get();
}

size_t rxPair_rawPos()
{
    const size_t left = DMA2_Stream2->NDTR;
    return ((pairCtx.bufSize - left) / 2) % (pairCtx.bufSize / 2);
}

void rxPair_stopRaw()
{
    stm32_adc_audio_driver.terminate(&pairCtx);

    // As in pair_terminate()
    for (uint32_t i = 0; (pairCtx.running != 0) && (i < 100000); i++)
        __NOP();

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
