/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <kernel/scheduler/scheduler.h>
#include <miosix.h>
#include <algorithm>
#include <array>
#include <errno.h>
#include <memory>
#include <new>
#include <pthread.h>
#include "peripherals/gpio.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/rtx.h"
#include "DmaStream.hpp"
#include "hwconfig.h"
#include "stm32_pwm.h"
#include "C5000_speaker.h"

/*
 * The DMA plays a buffer of interleaved left and right halfwords, twice the
 * size of the stream's: sync() copies the half that the caller has filled into
 * both channels of it.
 */

static constexpr uint32_t WS_POLLS = 200000;    // About 10 ms
static constexpr uint32_t WS_EDGE_POLLS = 2500; // About 125 us, a frame
static constexpr uint32_t SYNC_TIMEOUT_MS = 100;

/*
 * Registers of the chip's DMR mode that differ from its FM mode, as the vendor
 * firmware has them while it plays received speech (DL4YHF,
 * https://qsl.net/dl4yhf/RT3/md380_fw.html): the codec is connected to I2S
 * instead of the FM modem, and 0x0E enables LINEOUT. Without 0x36 the chip gives
 * no I2S clock in FM mode (measured on an MD-380). Bit 4 of 0x0D closes the
 * switch K2 of the codec, without it LINEOUT stays silent: the vendor firmware
 * sets it only while speech plays (registers read over USB, confirmed by ear).
 */
static constexpr struct HR_C5000::RegValue SETUP_DEFAULT[] = {
    { 0xB9, 0x32 }, { 0x07, 0x0B }, { 0x08, 0xB8 }, { 0x10, 0x4F },
    { 0x40, 0x43 }, { 0x41, 0x40 }, { 0x06, 0x21 }, { 0x37, 0xC2 },
    { 0x36, 0x00 }, { 0x0D, 0x9C }, { 0x0E, 0x4C }
};
static constexpr size_t SETUP_LEN = sizeof(SETUP_DEFAULT)
                                  / sizeof(SETUP_DEFAULT[0]);

using Dma1_Stream5 = DmaStream<DMA1_BASE, 5, 2, 2>; // I2S3_EXT_TX, high prio.

static StreamHandler stream = Dma1_Stream5::init(10, DataSize::_16BIT, true);
static std::unique_ptr<int16_t[]> stereo;
static size_t stereoSize;
static struct streamCtx *volatile streamCtx;
static void *lastIdle;
static stream_sample_t *filling; // Half handed out since the last sync

static HR_C5000 *chip;
static std::array<struct HR_C5000::RegValue, 20> setup;
static size_t setupLen;
static std::array<struct HR_C5000::RegValue, 20> saved;
static size_t savedLen;

static volatile bool enabled = true;
static volatile bool active;
static volatile bool stopping; // Stop requested, end of the stream pending
static struct C5000speakerStats stats;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t startMutex = PTHREAD_MUTEX_INITIALIZER; // Taken first

/**
 * Stop the I2S peripheral at the end of a transfer.
 */
static void stopTransfer()
{
    I2S3ext->I2SCFGR &= ~SPI_I2SCFGR_I2SE;
    SPI3->I2SCFGR &= ~SPI_I2SCFGR_I2SE;
    if (streamCtx != NULL)
        streamCtx->running = 0;
}

/**
 * DMA1 Stream 5 interrupt body.
 */
void __attribute__((used)) I2S_OUT_DMA_Handler()
{
    Dma1_Stream5::IRQhandleInterrupt(&stream);
}

// DMA 1, Stream 5: I2S3_EXT_TX
void __attribute__((naked)) DMA1_Stream5_IRQHandler()
{
    saveContext();
    asm volatile("bl _Z19I2S_OUT_DMA_Handlerv");
    restoreContext();
}

/**
 * Wait for a level on the WS line, polling it a limited number of times.
 */
static bool wsWait(const uint8_t level, const uint32_t polls)
{
    for (uint32_t i = 0; i < polls; i++) {
        if (gpio_readPin(I2S3_WS) == level)
            return true;
    }

    return false;
}

/**
 * Connect the chip's codec to I2S and to the speaker.
 */
static void chipStart()
{
    savedLen = setupLen;
    for (size_t i = 0; i < setupLen; i++)
        saved[i] = { setup[i].reg, chip->writtenCfgRegister(setup[i].reg) };

    gpio_setPin(DMR_SW); // Also powers the amplifier at LINEOUT
    for (size_t i = 0; i < setupLen; i++)
        chip->writeCfgRegister(setup[i].reg, setup[i].value);
}

/**
 * Put the chip back into the state chipStart() found, from a thread.
 */
static void chipStop()
{
    pthread_mutex_lock(&mutex);

    if (active) {
        for (size_t i = savedLen; i > 0; i--)
            chip->writeCfgRegister(saved[i - 1].reg, saved[i - 1].value);

        gpio_clearPin(DMR_SW);
        active = false;
    }

    pthread_mutex_unlock(&mutex);
}

/**
 * Copy a block of the stream into both channels of the DMA buffer.
 */
static void copyToDma(const struct streamCtx *ctx, const stream_sample_t *in,
                      const size_t len)
{
    int16_t *out = stereo.get() + 2 * (in - ctx->buffer);
    for (size_t i = 0; i < len; i++) {
        out[2 * i] = in[i];
        out[2 * i + 1] = in[i];
    }
}

/**
 * Start a stream on the I2S output. The chip is left as it was in case of
 * failure.
 */
static int i2sStart(struct streamCtx *ctx)
{
    if ((ctx->sampleRate != 8000) || (ctx->bufMode != BUF_CIRC_DOUBLE))
        return -EINVAL;

    // Still stopping, or the microphone uses the peripheral
    if (active || stream.running() || ((SPI3->I2SCFGR & SPI_I2SCFGR_I2SE) != 0))
        return -EBUSY;

    // DMA can't reach the CCM, where .bss lives: the buffer is on the heap
    const size_t size = 2 * ctx->bufSize;
    if (size != stereoSize) {
        stereo.reset(new (std::nothrow) int16_t[size]);
        stereoSize = (stereo != nullptr) ? size : 0;
    }

    if (stereo == nullptr)
        return -ENOMEM;

    copyToDma(ctx, ctx->buffer, ctx->bufSize);

    pthread_mutex_lock(&mutex);
    chipStart();
    active = true;
    pthread_mutex_unlock(&mutex);

    gpio_setMode(I2S3EXT_SD, ALTERNATE | ALTERNATE_FUNC(5));

    // Philips standard, 16-bit data in a 32-bit channel, slave transmit. Clock
    // idle low as the vendor firmware has it, unlike I2S3 here: speech sounds
    // slightly worse with it idle high.
    I2S3ext->I2SCFGR = 0;
    I2S3ext->I2SPR = 2;
    I2S3ext->I2SCFGR = SPI_I2SCFGR_I2SMOD | SPI_I2SCFGR_CHLEN;
    I2S3ext->CR2 = SPI_CR2_TXDMAEN;

    ctx->running = 1;
    streamCtx = ctx;
    stopping = false;
    filling = NULL;
    stream.start(&I2S3ext->DR, stereo.get(), size, true);
    lastIdle = stream.idleBuf();

    // Enable just after a WS rising edge, for the first frame to start with
    // the left channel. WS toggling first says the codec clocks, so that
    // interrupts stay off for one frame at most.
    bool ok = wsWait(0, WS_POLLS) && wsWait(1, WS_POLLS);
    if (ok) {
        miosix::FastInterruptDisableLock dLock;
        ok = wsWait(0, WS_EDGE_POLLS) && wsWait(1, WS_EDGE_POLLS);
        if (ok) {
            // The extension takes its clocks from I2S3, whose own receiver is
            // not read here
            I2S3ext->I2SCFGR |= SPI_I2SCFGR_I2SE;
            SPI3->I2SCFGR |= SPI_I2SCFGR_I2SE;
        }
    }

    if (ok == false) {
        stats.noClock += 1;
        stream.halt();
        ctx->running = 0;
        streamCtx = NULL;
        chipStop();
        return -EIO;
    }

    stats.started += 1;
    return 0;
}

/**
 * @return true if the chip is free to play a stream.
 */
static bool chipIsFree()
{
    return enabled && (chip != NULL) && (radio_getStatus() != TX)
        && (chip->symbolTxActive() == false)
        && (rtx_getStatus()->opMode == OPMODE_M17);
}

void C5000speaker_release()
{
    pthread_mutex_lock(&startMutex);

    if (active) {
        if (streamCtx->running != 0)
            stream.halt();

        chipStop();
    }

    pthread_mutex_unlock(&startMutex);
}

void C5000speaker_resetSetup()
{
    pthread_mutex_lock(&mutex);
    std::copy(std::begin(SETUP_DEFAULT), std::end(SETUP_DEFAULT),
              setup.begin());
    setupLen = SETUP_LEN;
    pthread_mutex_unlock(&mutex);
}

void C5000speaker_init(HR_C5000 *device)
{
    C5000speaker_resetSetup();
    stream.setEndTransferCallback(stopTransfer);
    chip = device;
}

void C5000speaker_enable(const bool on)
{
    enabled = on;
}

bool C5000speaker_active()
{
    return active;
}

bool C5000speaker_changeSetup(const uint8_t reg, const uint8_t value)
{
    bool done = true;
    pthread_mutex_lock(&mutex);

    size_t i = 0;
    while ((i < setupLen) && (setup[i].reg != reg))
        i++;

    if (i < setup.size()) {
        setup[i] = { reg, value };
        if (i == setupLen)
            setupLen += 1;
    } else {
        done = false;
    }

    pthread_mutex_unlock(&mutex);
    return done;
}

void C5000speaker_getStats(struct C5000speakerStats *out)
{
    *out = stats;
}

static int speaker_start(const uint8_t instance, const void *config,
                         struct streamCtx *ctx)
{
    if (ctx == NULL)
        return -EINVAL;

    if (ctx->running != 0)
        return -EBUSY;

    pthread_mutex_lock(&startMutex);
    const bool started = chipIsFree() && (i2sStart(ctx) == 0);
    if ((started == false) && (ctx == streamCtx))
        streamCtx = NULL;

    pthread_mutex_unlock(&startMutex);
    if (started)
        return 0;

    return stm32_pwm_audio_driver.start(instance, config, ctx);
}

/**
 * @return true if a stream was started on the I2S output, also after it has
 * lost the chip: the PWM driver knows nothing about it then.
 */
static bool isI2s(const struct streamCtx *ctx)
{
    return ctx == streamCtx;
}

static int speaker_data(struct streamCtx *ctx, stream_sample_t **buf)
{
    if (isI2s(ctx) == false)
        return stm32_pwm_audio_driver.data(ctx, buf);

    const auto *idle = reinterpret_cast<const int16_t *>(stream.idleBuf());
    *buf = ctx->buffer + (idle - stereo.get()) / 2;

    // Keep the first half handed out since the last sync: it is the one the
    // caller is filling, even if it asks again later
    if (filling == NULL)
        filling = *buf;

    return ctx->bufSize / 2;
}

static int speaker_sync(struct streamCtx *ctx, uint8_t dirty)
{
    if (isI2s(ctx) == false)
        return stm32_pwm_audio_driver.sync(ctx, dirty);

    if ((dirty != 0) && (filling != NULL))
        copyToDma(ctx, filling, ctx->bufSize / 2);

    filling = NULL;

    // The chip was taken away or its clock has failed: keep the caller at its
    // pace, it runs at a high priority and waits for nothing else
    if ((active == false) && (stopping == false)) {
        sleepFor(0, (500 * ctx->bufSize) / ctx->sampleRate);
        return -1;
    }

    // The codec clocks the transfer and may stop: poll for the next half of
    // the buffer and give up after a while
    for (uint32_t i = 0; i < SYNC_TIMEOUT_MS; i++) {
        if (ctx->running == 0) {
            chipStop();
            return 0;
        }

        // The last sync of a stream has to see its end, to free the chip
        void *idle = stream.idleBuf();
        if ((stopping == false) && (idle != lastIdle)) {
            lastIdle = idle;
            stats.frames += ctx->bufSize / 2;
            return 0;
        }

        sleepFor(0, 1);
    }

    stats.stalled += 1;
    stream.halt();
    chipStop();
    return -1;
}

static void speaker_stop(struct streamCtx *ctx)
{
    if (isI2s(ctx) == false) {
        stm32_pwm_audio_driver.stop(ctx);
        return;
    }

    if (ctx->running != 0) {
        stopping = true;
        stream.stop();
    }
}

static void speaker_halt(struct streamCtx *ctx)
{
    if (isI2s(ctx) == false) {
        stm32_pwm_audio_driver.terminate(ctx);
        return;
    }

    if (ctx->running != 0)
        stream.halt();

    chipStop();
}

#pragma GCC diagnostic ignored "-Wpedantic"
const struct audioDriver C5000_speaker_audio_driver = {
    .start = speaker_start,
    .data = speaker_data,
    .sync = speaker_sync,
    .stop = speaker_stop,
    .terminate = speaker_halt,
};
#pragma GCC diagnostic pop
