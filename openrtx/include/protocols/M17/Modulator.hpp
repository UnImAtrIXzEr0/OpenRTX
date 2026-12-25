/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MODULATOR_H
#define MODULATOR_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include "hwconfig.h"
#include "core/audio_stream.h"
#include "protocols/M17/PwmCompensator.hpp"
#include "protocols/M17/TxShelfEq.hpp"
#include "protocols/M17/Constants.hpp"
#include "core/audio_path.h"
#include <cstdint>
#include <memory>
#include <array>

namespace M17
{

/**
 * Modulator device for M17 protocol.
 */
class Modulator
{
public:

    /**
     * Constructor.
     */
    Modulator();

    /**
     * Destructor.
     */
    ~Modulator();

    /**
     * Allocate buffers for baseband audio generation and initialise modulator.
     */
    void init();

    /**
     * Forcefully shutdown modulator and deallocate data buffers.
     */
    void terminate();

    /**
     * Start the modulator.
     *
     * @return true if the modulator has been successfully started.
     */
    bool start();

    /**
     * Send the transmission preamble, in 40ms blocks.
     *
     * @param blocks: number of 40ms blocks, four (160ms) by default.
     * @param bert: preamble of a BERT transmission, starting with -3 instead
     * of +3, so that its last symbol is opposite the first of the syncword.
     */
    void sendPreamble(const size_t blocks = 4, const bool bert = false);

    /**
     * Generate and transmit the baseband signal obtained by 4FSK modulation of
     * a given block of data.
     *
     * @param frame: M17 frame to be sent.
     * @param isLast: flag signalling that current block is the last one being
     * transmitted.
     */
    void sendFrame(const frame_t& frame);

    /**
     * Send one frame worth (40 ms) of a repeated symbol pattern, e.g. the
     * deviation calibration pattern +3, +3, -3, -3 of the M17 specification
     * (1.2 kHz tone, 3394 Hz peak deviation). Used for measurements.
     *
     * @param pattern: symbols, each -3, -1, +1 or +3.
     * @param len: number of symbols, a divisor of the frame symbols.
     */
    void sendPattern(const int8_t *pattern, const size_t len);

    /**
     * Terminate baseband transmission.
     */
    void stop();

    /**
     * Invert baseband signal phase before output.
     *
     * @param status: if set to true signal phase is inverted.
     */
    void invertPhase(const bool status);

    /**
     * Enable the transmit low shelf correction (MD-UV3x0 only, test bench).
     *
     * @param status: true to enable.
     */
    void setTxEq(const bool status);

    /**
     * Check if the output has died, for instance because the radio's chip
     * does not ask for symbols anymore: blocks are then discarded without
     * waiting, and the caller has to end the transmission.
     *
     * @return true if the last blocks did not go out.
     */
    bool stalled() const
    {
        return failCount >= STALL_BLOCKS;
    }

    /**
     * Get the number of baseband blocks that were not ready in time, since
     * the modulator was last started. Each of them was at least partly
     * played before being fully written, corrupting the frame on air.
     *
     * @return number of late baseband blocks.
     */
    uint32_t lateBlocks() const
    {
        return lateCount;
    }

    /**
     * Send one sample per symbol, at the symbol rate, instead of the
     * RRC-filtered baseband: for radios that shape and modulate the symbols
     * themselves. Takes effect at the next start().
     *
     * @param status: if set to true symbols are sent.
     */
    void outputSymbols(const bool status);

private:

    /**
     * Generate baseband stream from symbol stream.
     */
    void symbolsToBaseband();

    /**
     * Emit the baseband stream towards the output stage, platform dependent.
     */
    void sendBaseband();

    static constexpr size_t TX_SAMPLE_RATE     = 48000;
    static constexpr size_t SAMPLES_PER_SYMBOL = TX_SAMPLE_RATE / SYMBOL_RATE;
    static constexpr size_t FRAME_SAMPLES      = FRAME_SYMBOLS * SAMPLES_PER_SYMBOL;

    static constexpr float  RRC_GAIN          = 23000.0f;
    static constexpr float  RRC_OFFSET        = 0.0f;

    std::array< int8_t, FRAME_SYMBOLS > symbols;
    std::unique_ptr< int16_t[] > baseband_buffer;  ///< Buffer for baseband audio handling.
    stream_sample_t              *idleBuffer;      ///< Half baseband buffer, free for processing.
    streamId                     outStream;        ///< Baseband output stream ID.
    pathId                       outPath;          ///< Baseband output path ID.
    bool                         txRunning;        ///< Transmission running.
    bool                         invPhase;        ///< Invert signal phase
    static constexpr uint8_t     STALL_BLOCKS = 4;
    uint8_t                      failCount = 0;    ///< Failed blocks in a row
    uint32_t                     lateCount;       ///< Blocks not ready in time
    bool                         symbolOut;       ///< Send symbols, not baseband

    #if defined(PLATFORM_MD3x0) || defined(PLATFORM_MDUV3x0)
    PwmCompensator pwmComp;
    bool           basebandCold;    ///< Output network not charged yet
    #endif
    #ifdef CONFIG_M17_TX_EQ
    TxShelfEq      txEq;            ///< Low shelf correction
    #endif
    bool           txEqOn = false;  ///< Low shelf correction enabled
};

} /* M17 */

#endif /* MODULATOR_H */
