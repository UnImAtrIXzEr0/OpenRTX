/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <kernel/scheduler/scheduler.h>
#include "core/data_conversion.h"
#include "DmaStream.hpp"
#include "Timer.hpp"
#include <miosix.h>
#include <errno.h>
#include "stm32_pwm.h"


using Dma1_Stream2 = DmaStream< DMA1_BASE, 2, 1, 3 >; // DMA 1, Stream 2, channel 1, very high priority


static const struct PwmChannelCfg *config;                                          // Config
static struct streamCtx     *context;                                               // Current stream context
static StreamHandler         stream(Dma1_Stream2::init(10, DataSize::_16BIT, 1));   // DMA stream handler
static Timer                 tim(TIM7_BASE);                                        // Trigger timebase
static int16_t              *lastIdle;                                              // Idle half last handed out


/**
 * \internal
 * Stop an ongoing transfer, deactivating timers and DMA stream.
 */
static void stopTransfer()
{
    tim.stop();
    config->stopCbk();
    context->running = 0;
}

/**
 * \internal
 * Actual implementation of DMA interrupt handler.
 */
void __attribute__((used)) DMA_Handler()
{
    Dma1_Stream2::IRQhandleInterrupt(&stream);
}

void __attribute__((naked)) DMA1_Stream2_IRQHandler()
{
    saveContext();
    asm volatile("bl _Z11DMA_Handlerv");
    restoreContext();
}



/**
 * \internal
 * Convert samples, in place, to the duty cycle values of the current channel.
 */
static void convert(int16_t *buffer, const size_t length)
{
    if(config->wide == false)
    {
        S16toU8(buffer, length);
        return;
    }

    for(size_t i = 0; i < length; i++)
    {
        // Rounded to nearest, as S16toU8() does
        const int32_t value = (buffer[i] + 32768 + 32) >> 6;
        buffer[i] = (value > 1023) ? 1023 : value;
    }
}

void stm32pwm_init()
{
    // Enable peripherals
    RCC->APB1ENR |= RCC_APB1ENR_TIM7EN;
    __DSB();

    // Init DMA stream
    stream.setEndTransferCallback(stopTransfer);
}

void stm32pwm_terminate()
{
    if(stream.running())
        stream.halt();

    RCC->APB1ENR &= ~RCC_APB1ENR_TIM7EN;
    __DSB();
}

static int stm32pwm_start(const uint8_t instance, const void *cfg,
                          struct streamCtx *ctx)
{
    (void) instance;

    if(ctx == NULL)
        return -EINVAL;

    if((ctx->running != 0) || stream.running())
        return -EBUSY;

    __disable_irq();
    ctx->running = 1;
    __enable_irq();

    context = ctx;
    config  = reinterpret_cast< const struct PwmChannelCfg *>(cfg);

    /*
     * Convert buffer elements from int16_t to unsigned 12 bit values as required
     * by the DAC. Processing can be done in-place because the API mandates that
     * the function caller does not modify the buffer content once this function
     * has been called.
     */
    convert(ctx->buffer, ctx->bufSize);

    bool circ = false;
    if(ctx->bufMode == BUF_CIRC_DOUBLE)
        circ = true;

    lastIdle = NULL;
    stream.start(config->pwmReg, ctx->buffer, ctx->bufSize, circ);
    config->startCbk();

    // Configure trigger
    tim.setUpdateFrequency(ctx->sampleRate);
    tim.enableDmaTrigger(true);
    tim.start();

    return 0;
}

static int stm32pwm_idleBuf(struct streamCtx *ctx, stream_sample_t **buf)
{
    *buf = reinterpret_cast< stream_sample_t *>(stream.idleBuf());

    // Keep the first half handed out since the last sync: it is the one the
    // caller is filling, even if it asks again later to check whether it is
    // still idle.
    if(lastIdle == NULL)
        lastIdle = *buf;

    return ctx->bufSize/2;
}

static int stm32pwm_sync(struct streamCtx *ctx, uint8_t dirty)
{
    if((ctx->bufMode == BUF_CIRC_DOUBLE) && (dirty != 0))
    {
        /*
         * Convert the half the caller was given and has just filled, not the
         * half that is idle now: if the caller was late and the DMA already
         * moved on, these are not the same, and converting the idle half
         * would leave raw int16_t samples in the half being played (full
         * scale pulses on the PWM output) while converting the previous,
         * already converted, block a second time.
         */
        int16_t *ptr = lastIdle;
        if(ptr == NULL)
            ptr = reinterpret_cast< int16_t *>(stream.idleBuf());

        convert(ptr, ctx->bufSize/2);
    }

    lastIdle = NULL;

   bool ok = stream.sync();
   if(ok) return 0;

   return -1;
}

static void stm32pwm_stop(struct streamCtx *ctx)
{
    if(ctx->running == 0)
        return;

    stream.stop();
}

static void stm32pwm_halt(struct streamCtx *ctx)
{
    if(ctx->running == 0)
        return;

    stream.halt();
}

#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver stm32_pwm_audio_driver =
{
    .start     = stm32pwm_start,
    .data      = stm32pwm_idleBuf,
    .sync      = stm32pwm_sync,
    .stop      = stm32pwm_stop,
    .terminate = stm32pwm_halt
};
#pragma GCC diagnostic pop
