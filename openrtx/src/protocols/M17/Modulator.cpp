/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <new>
#include <cstddef>
#include <cstring>
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/Utils.hpp"
#include "protocols/M17/DSP.hpp"
#include "interfaces/delays.h"
#if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
#include "drivers/tones/toneGenerator_MDx.h"
#endif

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
    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    basebandCold = true;
    toneGen_holdBeepCenter(true);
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

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    toneGen_holdBeepCenter(false);
    #endif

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

    outStream = audioStream_start(outPath, baseband_buffer.get(),
                                  2*FRAME_SAMPLES, TX_SAMPLE_RATE,
                                  STREAM_OUTPUT | BUF_CIRC_DOUBLE);

    if(outStream < 0)
        return false;

    idleBuffer = outputStream_getIdleBuffer(outStream);
    #endif

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    /*
     * On MDx radios the PWM baseband output reaches the modulator through an
     * analog network ending in a coupling capacitor. If the output pin was
     * left in high impedance, the network discharges within seconds, and
     * charging it up again to the center level comes out, with the carrier
     * on, as a frequency offset of about 3kHz fading over a few hundred
     * milliseconds, followed by an undershoot of a few hundred Hz (OpenRTX
     * issues #40 and #250, measured on an RT3S with an RTL-SDR). For this
     * reason, while in M17 mode the pin is held at the center level between
     * transmissions, see init() and stop(). It still starts discharged when
     * M17 mode is entered: on the first transmission since init(), idle at
     * the center level a while more before the transmitter is keyed.
     */
    if(basebandCold)
    {
        sleepFor(0, 500);
        basebandCold = false;
    }
    #endif

    lateCount = 0;
    txRunning = true;

    return true;
}

void Modulator::sendPreamble()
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

    // Fill symbol buffer with preamble, made of alternated +3 and -3 symbols
    for(size_t i = 0; i < symbols.size(); i += 2)
    {
        symbols[i]     = +3;
        symbols[i + 1] = -3;
    }

    // Generate and transmit a 160 ms preamble (four 40 ms frames).
    for (size_t frame = 0; frame < 4; frame++)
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

void Modulator::sendCalibration()
{
    for(size_t i = 0; i < symbols.size(); i += 4)
    {
        symbols[i]     = +3;
        symbols[i + 1] = +3;
        symbols[i + 2] = -3;
        symbols[i + 3] = -3;
    }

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
    symbols.fill(0);
    symbolsToBaseband();
    sendBaseband();

    audioStream_stop(outStream);
    txRunning  = false;
    idleBuffer = baseband_buffer.get();
    audioPath_release(outPath);

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    pwmComp.reset();
    // The stream left the output pin in high impedance: drive it again
    toneGen_holdBeepCenter(true);
    #endif
}

void Modulator::invertPhase(const bool status)
{
    invPhase = status;
}


void Modulator::symbolsToBaseband()
{
    memset(idleBuffer, 0x00, FRAME_SAMPLES * sizeof(stream_sample_t));

    for(size_t i = 0; i < symbols.size(); i++)
    {
        idleBuffer[i * 10] = symbols[i];
    }

    for(size_t i = 0; i < FRAME_SAMPLES; i++)
    {
        float elem    = static_cast< float >(idleBuffer[i]);
        elem          = M17::rrc_48k(elem * RRC_GAIN) - RRC_OFFSET;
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
    if(audioPath_getStatus(outPath) != PATH_OPEN) return;

    // If the half we were given is not the idle one anymore, the output has
    // already started playing it: this block is late.
    if(outputStream_getIdleBuffer(outStream) != idleBuffer)
        lateCount += 1;

    // Transmission is ongoing, syncronise with stream end before proceeding
    outputStream_sync(outStream, true);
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
