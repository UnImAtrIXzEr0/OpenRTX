/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>
#include "peripherals/gpio.h"
#include "peripherals/spi.h"
#include "interfaces/delays.h"
#include "interfaces/platform.h"
#include "drivers/usb_vcom.h"
#include "drivers/SPI/spi_custom.h"
#include "drivers/baseband/HR_C5000.h"
#include "drivers/audio/stm32_adc.h"
#include "drivers/audio/rx_pair_MD3x0.h"
#include "drivers/audio/C5000_speaker.h"
#include "core/audio_path.h"
#include "core/audio_stream.h"
#include "rtx/rtx.h"
#include "core/memory_profiling.h"
#include "hwconfig.h"
#include "c5000_probe.h"

static constexpr size_t READ_MAX = 64;
static constexpr uint32_t REC_RATE = 24000; // Pairs per second
static constexpr size_t REC_PAIRS = 1024;   // Per block, 42.7 ms
static constexpr uint32_t BLOCK_US = (REC_PAIRS * 1000000ull) / REC_RATE;
static constexpr unsigned long REC_MAX_MS = 20000;
static constexpr uint32_t CH_PC3 = 13;
static constexpr uint32_t CH_PA2 = 2;

/*
 * Configuration registers that may be written: the ones the HR_C6000 driver
 * uses for its FM copy and its physical layer mode. Clock, PLL and power
 * registers (0x0A to 0x0C, 0xB9 to 0xBB) and the transmission control (0x60)
 * are left out on purpose.
 */
static constexpr uint8_t WRITABLE[] = { 0x06, 0x07, 0x08, 0x09, 0x10,
                                        0x20, 0x21, 0x22, 0x25, 0x26,
                                        0x34, 0x36, 0x39, 0x3D, 0x3E,
                                        0x40, 0x41, 0x81, 0x83, 0x87 };

struct __attribute__((packed)) BlockHeader {
    char magic[4];
    uint16_t seq;
    uint16_t lost;
    uint16_t pairs;
    uint16_t reserved;
};

static const struct gpioPin chipCs = { DMR_CS };
static volatile bool txLocked = false;
static HR_C5000 *chip = NULL;
static volatile int refOffset = 0;

static void reply(const char *msg)
{
    vcom_writeBlock(msg, strlen(msg));
    vcom_writeBlock("\r\n", 2);
}

/**
 * Read a block of a register page, with 8 or 16 bit addressing. In the 16 bit
 * case one word more is read in front and dropped, as on the HR_C6000.
 */
static void chipRead(const uint8_t page, const uint16_t addr, uint8_t *data,
                     const size_t len, const bool wide)
{
    const auto *spi = reinterpret_cast<const struct spiDevice *>(&c5000_spi);
    ScopedChipSelect cs(spi, chipCs);

    if (wide) {
        const uint16_t start = addr - 2;
        const uint8_t cmd[3] = { static_cast<uint8_t>(0xC0 | page),
                                 static_cast<uint8_t>(start & 0xFF),
                                 static_cast<uint8_t>((start >> 8) & 0x07) };
        uint8_t lead[2];
        spi_send(spi, cmd, sizeof(cmd));
        spi_receive(spi, lead, sizeof(lead));
    } else {
        const uint8_t cmd[2] = { static_cast<uint8_t>(0x80 | page),
                                 static_cast<uint8_t>(addr) };
        spi_send(spi, cmd, sizeof(cmd));
    }

    spi_receive(spi, data, len);
}

static void chipWrite(const uint8_t addr, const uint8_t value)
{
    const auto *spi = reinterpret_cast<const struct spiDevice *>(&c5000_spi);
    const uint8_t cmd[3] = { 0x00, addr, value };

    ScopedChipSelect cs(spi, chipCs);
    spi_send(spi, cmd, sizeof(cmd));
}

/**
 * Parse up to three numbers, the last one decimal if asked for.
 *
 * @return true if exactly "count" numbers were found.
 */
static bool parse(const char *arg, unsigned long *val, const size_t count,
                  const bool lastDecimal)
{
    for (size_t i = 0; i < count; i++) {
        char *end;
        const int base = (lastDecimal && (i == (count - 1))) ? 10 : 16;
        val[i] = strtoul(arg, &end, base);
        if (end == arg)
            return false;
        arg = end;
    }

    return *arg == '\0';
}

static bool fmReceive()
{
    const rtxStatus_t *status = rtx_getStatus();
    return (status->opMode == OPMODE_FM) && (status->opStatus == RX)
        && (platform_getPttStatus() == false);
}

static void cmdRead(const char *arg, const bool wide)
{
    unsigned long v[3];
    const unsigned long addrMin = wide ? 2 : 0;
    const unsigned long addrMax = wide ? 0x800 : 0x100;

    if ((parse(arg, v, 3, true) == false) || (v[0] > 7) || (v[1] < addrMin)
        || (v[2] == 0) || (v[2] > READ_MAX) || (v[1] >= addrMax)
        || ((v[1] + v[2]) > addrMax)) {
        reply("ERR VALUE");
        return;
    }

    uint8_t data[READ_MAX];
    chipRead(v[0], v[1], data, v[2], wide);

    char line[4 + 2 * READ_MAX];
    size_t pos = snprintf(line, sizeof(line), "OK ");
    for (size_t i = 0; i < v[2]; i++)
        pos += snprintf(line + pos, sizeof(line) - pos, "%02x", data[i]);
    reply(line);
}

static void cmdWrite(const char *arg)
{
    unsigned long v[2];
    if ((parse(arg, v, 2, false) == false) || (v[1] > 0xFF)
        || (std::find(std::begin(WRITABLE), std::end(WRITABLE), v[0])
            == std::end(WRITABLE))) {
        reply("ERR VALUE");
        return;
    }

    // Locked first: a PTT press from here on no longer transmits
    txLocked = true;
    if (fmReceive() == false) {
        reply("ERR MODE");
        return;
    }

    uint8_t before;
    uint8_t after;
    chipRead(0, v[0], &before, 1, false);
    chipWrite(v[0], v[1]);
    chipRead(0, v[0], &after, 1, false);

    char line[48];
    snprintf(line, sizeof(line), "OK wr %02lx before=%02x after=%02x", v[0],
             before, after);
    reply(line);
}

static void cmdDmrSw(const char *arg)
{
    if ((strcmp(arg, "0") != 0) && (strcmp(arg, "1") != 0)) {
        reply("ERR VALUE");
        return;
    }

    txLocked = true;
    if (fmReceive() == false) {
        reply("ERR MODE");
        return;
    }

    if (arg[0] == '1')
        gpio_setPin(DMR_SW);
    else
        gpio_clearPin(DMR_SW);

    reply((arg[0] == '1') ? "OK dmrsw 1" : "OK dmrsw 0");
}

/**
 * Record PC3 and PA2 with ADC2, which nothing else uses in FM receive: the
 * audio driver starts it for a single input, here it scans two per trigger.
 */
static void cmdRecord(const char *arg)
{
    char *end;
    const unsigned long ms = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (ms == 0) || (ms > REC_MAX_MS)) {
        reply("ERR VALUE");
        return;
    }

    if ((fmReceive() == false) || ((ADC2->CR2 & ADC_CR2_ADON) != 0)) {
        reply("ERR MODE");
        return;
    }

    // Two blocks of pairs
    std::unique_ptr<stream_sample_t[]> buf(new (std::nothrow)
                                               stream_sample_t[4 * REC_PAIRS]);
    if (buf == nullptr) {
        reply("ERR MEMORY");
        return;
    }

    gpio_setMode(GPIOA, 2, ANALOG);

    const uint32_t cr1 = ADC2->CR1;
    const uint32_t sqr1 = ADC2->SQR1;
    const uint32_t smpr1 = ADC2->SMPR1;
    ADC2->CR1 = (cr1 & ~ADC_CR1_DISCEN) | ADC_CR1_SCAN;
    ADC2->SQR1 = ADC_SQR1_L_0;               // Two conversions
    ADC2->SMPR1 = smpr1 | ADC_SMPR1_SMP13_2; // 84 cycles, as for PA2

    // Static: the interrupt at the end of the stream still uses it
    static struct streamCtx ctx;
    ctx = {};
    ctx.buffer = buf.get();
    ctx.bufSize = 4 * REC_PAIRS;
    ctx.bufMode = BUF_CIRC_DOUBLE;
    ctx.sampleRate = REC_RATE;

    const auto *config = reinterpret_cast<const void *>(CH_PC3 | (CH_PA2 << 5));

    unsigned long blocks = (ms * REC_RATE) / (1000 * REC_PAIRS);
    blocks = std::max(blocks, 1ul);

    char line[24];
    snprintf(line, sizeof(line), "OK rec %lu", blocks);
    reply(line);

    if (stm32_adc_audio_driver.start(STM32_ADC_ADC2, config, &ctx) == 0) {
        const long long start = getTick();
        struct BlockHeader hdr = { { 'P', 'R', 'B', '1' }, 0, 0, REC_PAIRS, 0 };

        for (unsigned long i = 0; i < blocks; i++) {
            stm32_adc_audio_driver.sync(&ctx, 0);

            // sync() always waits for the next block. If sending took too
            // long, more blocks have passed since the start than were sent.
            const uint32_t us = static_cast<uint32_t>(getTick() - start) * 1000;
            const uint32_t passed = (us + (BLOCK_US / 2)) / BLOCK_US;
            if (passed > (i + 1))
                hdr.lost = passed - (i + 1);

            stream_sample_t *data;
            stm32_adc_audio_driver.data(&ctx, &data);

            hdr.seq = i;
            bool ok = vcom_writeBlock(&hdr, sizeof(hdr)) > 0;
            const auto *bytes = reinterpret_cast<const uint8_t *>(data);
            for (size_t pos = 0; ok && (pos < (4 * REC_PAIRS)); pos += 1024)
                ok = vcom_writeBlock(bytes + pos, 1024) > 0;

            // Host gone, or the radio is being switched off
            if ((ok == false) || (platform_pwrButtonStatus() == false))
                break;
        }

        stm32_adc_audio_driver.terminate(&ctx);
        sleepFor(0u, 2u);
    }

    ADC2->CR1 = cr1;
    ADC2->SQR1 = sqr1;
    ADC2->SMPR1 = smpr1;
}

/**
 * Registers that the symbol set-up may not contain: reset, clock and PLL, and
 * the transmission control of the analog and protocol modes.
 */
static bool symbolRegAllowed(const uint8_t reg, const uint8_t value)
{
    // System clock: only the values of the vendor's DMR and FM modes
    if (reg == 0xB9)
        return (value == 0x32) || (value == 0x33);

    static constexpr uint8_t DENIED[] = { 0x00, 0x0A, 0x0B, 0x0C,
                                          0x60, 0xBA, 0xBB };
    return std::find(std::begin(DENIED), std::end(DENIED), reg)
        == std::end(DENIED);
}

static void cmdSymbols(const char *arg)
{
    if (chip == NULL) {
        reply("ERR MODE");
        return;
    }

    unsigned long v[2];
    if (strcmp(arg, "reset") == 0) {
        chip->resetSymbolSetup();
        chip->useOneSymbolHalf(false);
    } else if (strcmp(arg, "half 0") == 0) {
        chip->useOneSymbolHalf(false);
    } else if (strcmp(arg, "half 1") == 0) {
        chip->useOneSymbolHalf(true);
    } else if ((parse(arg, v, 2, false) == false) || (v[0] > 0xFF)
               || (v[1] > 0xFF) || (symbolRegAllowed(v[0], v[1]) == false)
               || (chip->changeSymbolSetup(v[0], v[1]) == false)) {
        reply("ERR VALUE");
        return;
    }

    reply("OK sym");
}

static void replySpeaker(const char *what, const unsigned ms)
{
    struct C5000speakerStats st;
    C5000speaker_getStats(&st);

    char line[112];
    snprintf(line, sizeof(line),
             "OK spk %s ms=%u started=%lu noclock=%lu stalled=%lu frames=%lu",
             what, ms, st.started, st.noClock, st.stalled, st.frames);
    reply(line);
}

static constexpr int16_t SINE[8] = {
    0, 5793, 8192, 5793, 0, -5793, -8192, -5793
};

static bool m17Receive()
{
    const rtxStatus_t *status = rtx_getStatus();
    return (status->opMode == OPMODE_M17) && (status->opStatus != TX);
}

/**
 * Play 1 kHz to the speaker, through whichever output is selected. Blocks the
 * calling thread, which also serves USB.
 *
 * @param ms: duration.
 * @param shift: attenuation in steps of 6 dB, 0 for -12 dBFS.
 * @param took: time it took, in ms.
 * @return false if the tone did not play or did not play to its end.
 */
static bool playTone(const unsigned long ms, const uint8_t shift,
                     unsigned *took)
{
    static constexpr size_t LEN = 320;

    *took = 0;
    std::unique_ptr<stream_sample_t[]> buf(new (std::nothrow)
                                               stream_sample_t[LEN]);
    if (buf == nullptr)
        return false;

    for (size_t i = 0; i < LEN; i++)
        buf[i] = SINE[i % 8] / (1 << shift);

    const pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);
    const streamId id = audioStream_start(path, buf.get(), LEN, 8000,
                                          STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (id < 0) {
        audioPath_release(path);
        return false;
    }

    // The first half ends within its time, count from there
    bool ok = outputStream_sync(id, false);
    const long long start = getTick();
    for (unsigned long t = 0; ok && (t < ms); t += 20) {
        stream_sample_t *half = outputStream_getIdleBuffer(id);
        if (half == NULL)
            break;

        // The PWM output converts its buffer in place: fill it each time
        for (size_t i = 0; i < (LEN / 2); i++)
            half[i] = SINE[i % 8] / (1 << shift);

        ok = outputStream_sync(id, true);
    }

    *took = getTick() - start;
    audioStream_stop(id);
    audioPath_release(path);
    return ok;
}

static void cmdSpeakerTest(const char *arg)
{
    char *end;
    const unsigned long ms = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (ms < 40) || (ms > 10000)) {
        reply("ERR VALUE");
        return;
    }

    if (m17Receive() == false) {
        reply("ERR MODE");
        return;
    }

    unsigned took;
    const bool ok = playTone(ms, 0, &took);
    replySpeaker(ok ? "test" : "aborted", took);
}

/*
 * Set-ups of the speaker path to try, as changes to the default one of the
 * speaker driver. No I2S clock comes without 0x36 = 00.
 */
enum class ToneSource : uint8_t {
    I2S,       // Samples over I2S
    FIFO,      // 32 samples every 4 ms over SPI, as on the HR_C6000
    WORDS,     // One sample at a time over SPI, as in the HR_C5000 datasheet
    FM_RECEIVE // None: noise of the chip's own FM receiver
};

struct SpeakerTrial {
    ToneSource source;
    bool dmrMode;
    bool restart;
    uint8_t count;
    struct HR_C5000::RegValue regs[7];
};

static constexpr struct SpeakerTrial TRIALS[] = {
    // 1: does LINEOUT reach the speaker at all? FM mode, output enabled
    { ToneSource::FM_RECEIVE,
      false,
      false,
      7,
      { { 0xB9, 0x33 },
        { 0x07, 0x0E },
        { 0x08, 0x10 },
        { 0x10, 0x80 },
        { 0x06, 0x00 },
        { 0x36, 0xF0 },
        { 0x41, 0x00 } } },
    // 2 to 6: I2S, with the interface reset after the change of mode
    { ToneSource::I2S, false, true, 0, {} },
    { ToneSource::I2S, true, false, 0, {} },
    { ToneSource::I2S, true, true, 1, { { 0x22, 0x26 } } },
    { ToneSource::I2S, true, true, 1, { { 0x06, 0x22 } } },
    { ToneSource::I2S, true, true, 1, { { 0x06, 0x20 } } },
    // 7 to 10: "OpenMusic", samples over SPI
    { ToneSource::FIFO, false, false, 1, { { 0x06, 0x22 } } },
    { ToneSource::FIFO, true, true, 1, { { 0x06, 0x22 } } },
    { ToneSource::WORDS, true, true, 1, { { 0x06, 0x22 } } },
    { ToneSource::WORDS,
      false,
      false,
      5,
      { { 0xB9, 0x33 },
        { 0x07, 0x0E },
        { 0x08, 0x10 },
        { 0x10, 0x80 },
        { 0x06, 0x02 } } },
};
static constexpr size_t TRIAL_COUNT = sizeof(TRIALS) / sizeof(TRIALS[0]);

/**
 * Send samples to the chip's codec over SPI, big endian.
 */
static void sendWords(const int16_t *samples, const size_t count)
{
    const auto *spi = reinterpret_cast<const struct spiDevice *>(&c5000_spi);
    uint8_t data[2 + 2 * 32] = { 0x03, 0x00 };
    for (size_t i = 0; i < count; i++) {
        data[2 + 2 * i] = static_cast<uint16_t>(samples[i]) >> 8;
        data[3 + 2 * i] = static_cast<uint16_t>(samples[i]) & 0xFF;
    }

    ScopedChipSelect cs(spi, chipCs);
    spi_send(spi, data, 2 + 2 * count);
}

/**
 * Connect the codec and feed it over SPI, or not at all, for a while.
 */
static bool playDirect(const ToneSource source, const unsigned ms)
{
    const pathId path = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);
    if (path < 0)
        return false;

    const bool ok = C5000speaker_connect(true);
    if (ok) {
        int16_t block[32];
        for (size_t i = 0; i < 32; i++)
            block[i] = SINE[i % 8];

        const long long end = getTick() + ms;
        for (long long next = getTick(); next < end;) {
            if (source == ToneSource::FM_RECEIVE) {
                next = end;
            } else if (source == ToneSource::FIFO) {
                sendWords(block, 32);
                next += 4;
            } else {
                for (size_t i = 0; i < 8; i++) {
                    sendWords(&block[i], 1);
                    delayUs(60);
                }
                next += 1;
            }

            sleepUntil(next);
        }

        C5000speaker_connect(false);
    }

    audioPath_release(path);
    return ok;
}

static bool playTrial(const size_t index, unsigned *took)
{
    static constexpr unsigned TRIAL_MS = 1500;
    const struct SpeakerTrial &trial = TRIALS[index];
    const struct C5000speakerOptions options = { true, trial.dmrMode,
                                                 trial.restart };
    const struct C5000speakerOptions none = { false, false, false };

    C5000speaker_resetSetup();
    for (size_t i = 0; i < trial.count; i++)
        C5000speaker_changeSetup(trial.regs[i].reg, trial.regs[i].value);

    C5000speaker_setOptions(&options);
    C5000speaker_enable(true);

    bool ok;
    if (trial.source == ToneSource::I2S) {
        ok = playTone(TRIAL_MS, 0, took);
    } else {
        ok = playDirect(trial.source, TRIAL_MS);
        *took = TRIAL_MS;
    }

    // The end of a stream frees the chip some ms later
    sleepFor(0, 100);
    C5000speaker_enable(false);
    C5000speaker_setOptions(&none);
    C5000speaker_resetSetup();
    return ok;
}

static void cmdSpeakerSweep(const char *arg)
{
    char *end;
    const unsigned long delay = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (delay > 120)) {
        reply("ERR VALUE");
        return;
    }

    if ((txLocked == false) || (m17Receive() == false)) {
        reply("ERR MODE");
        return;
    }

    reply("OK spk sweep");
    sleepFor(delay, 0);

    unsigned took;
    for (size_t i = 0; (i < TRIAL_COUNT) && m17Receive(); i++) {
        // The PWM output bypasses the volume knob: 12 dB below the tone
        C5000speaker_enable(false);
        for (size_t beep = 0; beep <= i; beep++) {
            playTone(60, 2, &took);
            sleepFor(0, ((beep % 5) == 4) ? 500 : 180);
        }

        sleepFor(0, 500);
        playTrial(i, &took);
        sleepFor(1, 0);
    }
}

static void cmdSpeakerOne(const char *arg)
{
    char *end;
    const unsigned long number = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (number < 1)
        || (number > TRIAL_COUNT)) {
        reply("ERR VALUE");
        return;
    }

    if ((txLocked == false) || (m17Receive() == false)) {
        reply("ERR MODE");
        return;
    }

    unsigned took;
    const bool ok = playTrial(number - 1, &took);
    replySpeaker(ok ? "one" : "failed", took);
}

static void cmdSpeaker(const char *arg)
{
    unsigned long v[2];
    if ((strcmp(arg, "0") == 0) || (strcmp(arg, "1") == 0)) {
        C5000speaker_enable(arg[0] == '1');
        replySpeaker((arg[0] == '1') ? "on" : "off", 0);
    } else if (strcmp(arg, "stat") == 0) {
        replySpeaker("stat", 0);
    } else if (strncmp(arg, "test ", 5) == 0) {
        cmdSpeakerTest(arg + 5);
    } else if (strncmp(arg, "sweep ", 6) == 0) {
        cmdSpeakerSweep(arg + 6);
    } else if (strncmp(arg, "one ", 4) == 0) {
        cmdSpeakerOne(arg + 4);
    } else if (parse(arg, v, 2, false) && (v[0] <= 0xFF) && (v[1] <= 0xFF)
               && symbolRegAllowed(v[0], v[1])
               && C5000speaker_changeSetup(v[0], v[1])) {
        reply("OK spk set");
    } else {
        reply("ERR VALUE");
    }
}

/**
 * Count the level changes of the lines between the chip and the MCU, by
 * polling them for 100 ms.
 */
static void cmdPins()
{
    // PC0 timeslot, PC1 system and PC2 RF interrupt, PC10 I2S bit clock, PC11
    // and PC12 I2S data, PA15 I2S frame clock
    static constexpr uint8_t LINES[] = { 0, 1, 2, 10, 11, 12, 15 };
    static constexpr size_t COUNT = sizeof(LINES);
    static constexpr uint32_t MASK_C = 0x1C07;
    static constexpr uint32_t MASK_A = 0x8000;

    uint32_t edges[COUNT] = {};
    uint32_t polls = 0;
    uint32_t last = (GPIOC->IDR & MASK_C) | (GPIOA->IDR & MASK_A);
    const long long start = getTick();
    long long now = start;

    while ((now - start) < 100) {
        for (size_t i = 0; i < 500; i++) {
            const uint32_t state = (GPIOC->IDR & MASK_C)
                                 | (GPIOA->IDR & MASK_A);
            const uint32_t changed = state ^ last;
            last = state;
            for (size_t k = 0; (changed != 0) && (k < COUNT); k++)
                edges[k] += (changed >> LINES[k]) & 1;
        }

        polls += 500;
        now = getTick();
    }

    char line[128];
    snprintf(line, sizeof(line),
             "OK pins ms=%u polls=%lu ts=%lu sys=%lu rf=%lu ck=%lu rx=%lu "
             "tx=%lu ws=%lu level=%04lx",
             (unsigned)(now - start), polls, edges[0], edges[1], edges[2],
             edges[3], edges[4], edges[5], edges[6], last);
    reply(line);
}

static void cmdEqualiser(const char *arg)
{
    if ((strcmp(arg, "0") == 0) || (strcmp(arg, "1") == 0)) {
        rxPair_enable(arg[0] == '1');
        reply("OK eq");
        return;
    }

    char *end;
    const unsigned long index = strtoul(arg, &end, 10);
    if ((end != arg) && (*end == ' ')) {
        const char *num = end;
        const long millionths = strtol(num, &end, 10);
        if ((end != num) && (*end == '\0')
            && rxPair_setTap(index, static_cast<float>(millionths) * 1e-6f)) {
            reply("OK eq");
            return;
        }
    }

    reply("ERR VALUE");
}

static void cmdReference(const char *arg)
{
    char *end;
    const long steps = strtol(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (steps < -1000) || (steps > 1000)) {
        reply("ERR VALUE");
        return;
    }

    char line[48];
    snprintf(line, sizeof(line), "OK ref %ld dac=%lu", steps, DAC->DOR2);
    refOffset = steps;
    reply(line);
}

void c5000Probe_command(const char *arg)
{
    if (strncmp(arg, "rd ", 3) == 0) {
        cmdRead(arg + 3, false);
    } else if (strncmp(arg, "rx ", 3) == 0) {
        cmdRead(arg + 3, true);
    } else if (strncmp(arg, "wr ", 3) == 0) {
        cmdWrite(arg + 3);
    } else if (strncmp(arg, "dmrsw ", 6) == 0) {
        cmdDmrSw(arg + 6);
    } else if (strncmp(arg, "rec ", 4) == 0) {
        cmdRecord(arg + 4);
    } else if (strncmp(arg, "sym ", 4) == 0) {
        cmdSymbols(arg + 4);
    } else if (strncmp(arg, "spk ", 4) == 0) {
        cmdSpeaker(arg + 4);
    } else if (strncmp(arg, "ref ", 4) == 0) {
        cmdReference(arg + 4);
    } else if (strncmp(arg, "eq ", 3) == 0) {
        cmdEqualiser(arg + 3);
    } else if (strcmp(arg, "pins") == 0) {
        cmdPins();
    } else if (strcmp(arg, "state") == 0) {
        const rtxStatus_t *status = rtx_getStatus();
        char line[80];
        snprintf(line, sizeof(line),
                 "OK state txlock=%d mode=%u op=%u heap=%u min=%u",
                 txLocked ? 1 : 0, (unsigned)status->opMode,
                 (unsigned)status->opStatus, getCurrentFreeHeap(),
                 getAbsoluteFreeHeap());
        reply(line);
    } else {
        reply("ERR SYNTAX");
    }
}

bool c5000Probe_txLocked()
{
    return txLocked;
}

int c5000Probe_refOffset()
{
    return refOffset;
}

void c5000Probe_init(HR_C5000 *device)
{
    chip = device;
}
