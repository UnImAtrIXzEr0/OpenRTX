/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <new>
#include <cstddef>
#include <algorithm>
#include <cstring>
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/M17/DSP.hpp"
#include "interfaces/delays.h"

#if defined(PLATFORM_LINUX)
#include <stdio.h>
#endif

using namespace M17;


Modulator::Modulator()
{

}

Modulator::~Modulator()
{
    terminate();
}

void Modulator::init()
{
    /*
     * Allocate a chunk of memory to contain two complete buffers for baseband
     * audio.
     */

    baseband_buffer = std::make_unique< int16_t[] >(2 * FRAME_SAMPLES);
    idleBuffer      = baseband_buffer.get();
    txRunning       = false;
    symbolOut       = false;
    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    basebandCold = true;
    #endif
    #ifdef CONFIG_M17_TX_EQ
    txEq.reset();
    #endif
}

void Modulator::terminate()
{
    // Terminate an ongoing stream, if present
    if(txRunning)
    {
        audioStream_terminate(outStream);
        txRunning = false;
    }

    // Always ensure that outgoing audio path is closed
    audioPath_release(outPath);

    // Deallocate memory.
    baseband_buffer.reset();
}

bool Modulator::start()
{
    if(txRunning)
        return true;

    #ifndef PLATFORM_LINUX
    outPath = audioPath_request(SOURCE_MCU, SINK_RTX, PRIO_TX);
    if(outPath < 0)
        return false;

    const size_t   frame = symbolOut ? FRAME_SYMBOLS : FRAME_SAMPLES;
    const uint32_t rate  = symbolOut ? SYMBOL_RATE : TX_SAMPLE_RATE;
    outStream = audioStream_start(outPath, baseband_buffer.get(), 2 * frame,
                                  rate, STREAM_OUTPUT | BUF_CIRC_DOUBLE);

    if(outStream < 0)
    {
        audioPath_release(outPath);
        return false;
    }

    idleBuffer = outputStream_getIdleBuffer(outStream);
    #endif

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    /*
     * On MDx radios the PWM baseband output reaches the modulator through an
     * analog network that keeps its charge while the output pin is idle and
     * high impedance between transmissions, but that starts discharged after
     * power on or after the radio was used in another mode. Charging it up
     * to the center level then takes a few hundred milliseconds and, if done
     * with the carrier on, comes out as a frequency offset of up to about
     * one outer symbol (2.4kHz) fading over the first ~400ms of the first
     * transmission (OpenRTX issues #40 and #250). On the first transmission
     * since init(), idle at the center level long enough for this to settle
     * before the transmitter is keyed.
     */
    if(basebandCold && (symbolOut == false))
    {
        sleepFor(0, 500);
        basebandCold = false;
    }
    #endif

    lateCount = 0;
    failCount = 0;
    txRunning = true;

    return true;
}

void Modulator::sendPreamble(const size_t blocks, const bool bert)
{
    #ifndef PLATFORM_LINUX
    /*
     * The output stream may have been running for a while since start(), for
     * instance while the transmitter was being keyed, so the half returned by
     * start() may be the one being played by now. Wait for the next half
     * boundary, while the output keeps idling at its center value, to get a
     * full 40ms to write the first block of the preamble.
     */
    if(txRunning)
    {
        outputStream_sync(outStream, false);
        idleBuffer = outputStream_getIdleBuffer(outStream);
    }
    #endif

    // Fill symbol buffer with preamble, made of alternated +3 and -3 symbols,
    // -3 first before a BERT frame
    const int8_t first = bert ? -3 : +3;
    for(size_t i = 0; i < symbols.size(); i += 2)
    {
        symbols[i]     = first;
        symbols[i + 1] = -first;
    }

    // Generate and transmit the preamble, 40 ms per block
    for (size_t frame = 0; frame < blocks; frame++)
    {
        symbolsToBaseband();
        sendBaseband();
    }
}

void Modulator::sendFrame(const frame_t& frame)
{
    auto it = symbols.begin();
    for(size_t i = 0; i < frame.size(); i++)
    {
        auto sym = byteToSymbols(frame[i]);
        it       = std::copy(sym.begin(), sym.end(), it);
    }

    symbolsToBaseband();
    sendBaseband();
}

void Modulator::sendPattern(const int8_t *pattern, const size_t len)
{
    for(size_t i = 0; i < symbols.size(); i++)
        symbols[i] = pattern[i % len];

    symbolsToBaseband();
    sendBaseband();
}

void Modulator::stop()
{
    if(txRunning == false)
        return;

    /*
     * Send one more block with no symbols in it before stopping: it carries
     * the tail of the filters on the last symbols and then the center level.
     * The stream stops at the end of the block being played, and the
     * transmitter is switched off right after that, but the RF output lags
     * the baseband: without this, the transmission was cut about 8ms before
     * the end of the last frame (OpenRTX issue #251, on the MD-UV380).
     */
    // With symbol output the radio's driver ends the transmission itself.
    if(symbolOut == false)
    {
        symbols.fill(0);
        symbolsToBaseband();
        sendBaseband();
    }

    audioStream_stop(outStream);
    txRunning  = false;
    idleBuffer = baseband_buffer.get();
    audioPath_release(outPath);

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    #endif
    #ifdef CONFIG_M17_TX_EQ
    txEq.reset();
    #endif
}

void Modulator::invertPhase(const bool status)
{
    invPhase = status;
}

void Modulator::setTxEq(const bool status)
{
    txEqOn = status;
}

void Modulator::outputSymbols(const bool status)
{
    symbolOut = status;
}


void Modulator::symbolsToBaseband()
{
    if(symbolOut)
    {
        // One sample per symbol: the radio shapes the pulses
        const int8_t sign = invPhase ? -1 : 1;
        std::transform(symbols.begin(), symbols.end(), idleBuffer,
                       [sign](const int8_t sym) { return sign * sym; });
        return;
    }

    memset(idleBuffer, 0x00, FRAME_SAMPLES * sizeof(stream_sample_t));

    for(size_t i = 0; i < symbols.size(); i++)
    {
        idleBuffer[i * 10] = symbols[i];
    }

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        float elem    = static_cast< float >(idleBuffer[i]);
        elem          = M17::rrc_48k(elem * RRC_GAIN);
        #ifdef CONFIG_M17_TX_EQ
        // Before the offset, which the correction would scale at DC
        if(txEqOn) elem = txEq(elem);
        #endif
        elem          = elem - RRC_OFFSET;
        #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
        elem          = pwmComp(elem);
        #endif
        if(invPhase) elem = 0.0f - elem;    // Invert signal phase
        idleBuffer[i] = static_cast< int16_t >(elem);
    }
}

#ifndef PLATFORM_LINUX
void Modulator::sendBaseband()
{
    if(txRunning == false) return;
    if(audioPath_getStatus(outPath) != PATH_OPEN)
    {
        if(failCount < STALL_BLOCKS) failCount += 1;
        return;
    }

    // If the half we were given is not the idle one anymore, the output has
    // already started playing it: this block is late.
    if(outputStream_getIdleBuffer(outStream) != idleBuffer)
        lateCount += 1;

    // Transmission is ongoing, syncronise with stream end before proceeding
    // A late block fails once, a dead output every time
    if(outputStream_sync(outStream, true))
        failCount = 0;
    else if(failCount < STALL_BLOCKS)
        failCount += 1;

    idleBuffer = outputStream_getIdleBuffer(outStream);
}
#else
void Modulator::sendBaseband()
{
    FILE *outfile = fopen("/tmp/m17_output.raw", "ab");

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        auto s = idleBuffer[i];
        fwrite(&s, sizeof(s), 1, outfile);
    }

    fclose(outfile);
}
#endif
