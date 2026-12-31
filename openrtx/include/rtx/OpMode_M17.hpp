/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef OPMODE_M17_H
#define OPMODE_M17_H

#include "protocols/M17/FrameDecoder.hpp"
#include "protocols/M17/FrameEncoder.hpp"
#include "protocols/M17/Demodulator.hpp"
#include "protocols/M17/Modulator.hpp"
#include "protocols/M17/MetaText.hpp"
#include "protocols/M17/PacketDeframer.hpp"
#include "protocols/M17/PacketFramer.hpp"
#include "protocols/M17/VoiceConcealment.hpp"
#include "core/audio_path.h"
#include "core/ringbuf.hpp"
#include "OpMode.hpp"
#include <atomic>

/**
 * Specialisation of the OpMode class for the management of M17 operating mode.
 */
class OpMode_M17 : public OpMode
{
public:
    /**
     * Constructor.
     */
    OpMode_M17();

    /**
     * Destructor.
     */
    ~OpMode_M17();

    /**
     * Enable the operating mode.
     *
     * Application must ensure this function is being called when entering the
     * new operating mode and always before the first call of "update".
     */
    virtual void enable() override;

    /**
     * Disable the operating mode. This function stops the DMA transfers
     * between the baseband, microphone and speakers. It also ensures that
     * the radio, the audio amplifier and the microphone are in OFF state.
     * Packet descriptors still pending are handed back to their owner with
     * PKT_STATUS_ERROR, as are any submitted while the mode is disabled when
     * it is next enabled.
     *
     * Application must ensure this function is being called when exiting the
     * current operating mode.
     */
    virtual void disable() override;

    /**
     * Update the internal FSM.
     * Application code has to call this function periodically, to ensure proper
     * functionality.
     *
     * @param status: pointer to the rtxStatus_t structure containing the current
     * RTX status. Internal FSM may change the current value of the opStatus flag.
     * @param newCfg: flag used inform the internal FSM that a new RTX configuration
     * has been applied.
     */
    virtual void update(rtxStatus_t *const status, const bool newCfg) override;

    /**
     * Get the mode identifier corresponding to the OpMode class.
     *
     * @return the corresponding flag from the opmode enum.
     */
    virtual opmode getID() override
    {
        return OPMODE_M17;
    }

    /**
     * Check if RX squelch is open.
     *
     * @return true if RX squelch is open.
     */
    virtual bool rxSquelchOpen() override
    {
        return dataValid;
    }

    /**
     * Submit a packet reception request.
     *
     * @param packet: pointer to packet descriptor.
     * @return zero on success, a negative error code otherwise.
     */
    virtual int addPacketRx(struct pktDesc *packet) override;

    /**
     * Submit a packet transmission request.
     *
     * @param packet: pointer to packet descriptor.
     * @return zero on success, a negative error code otherwise.
     */
    virtual int addPacketTx(struct pktDesc *packet) override;

private:
    /**
     * Function handling the OFF operating state.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void offState(rtxStatus_t *const status);

    /**
     * Function handling the RX operating state.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void rxState(rtxStatus_t *const status);

    /**
     * Check if a stream frame just decoded belongs to another transmission,
     * whose LSF was lost and which follows a stream that has ended: two
     * accepted frames in sequence after the last frame. One alone could be
     * noise.
     *
     * @param type: type of the frame.
     * @return true once, when another stream is recognized.
     */
    bool rxNewStream(const M17::FrameType type);

    /**
     * Forget the data of the transmission received last: called when the
     * lock is lost and when a new LSF starts another transmission.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void rxClearTransmission(rtxStatus_t *const status);

    /**
     * Start measuring the receive quality of a new transmission.
     */
    void rxQualityRestart();

    /**
     * Function handling the TX operating state.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void txState(rtxStatus_t *const status);

    /**
     * Function handling packet TX.
     *
     * @param status: pointer to the rtxStatus_t structure containing the
     * current RTX status.
     */
    void txPacketState(rtxStatus_t *const status);

    /**
     * Hand back every pending packet descriptor with PKT_STATUS_ERROR and
     * res set to -ECANCELED. Called on both enable() and disable(), so that
     * the mode owns descriptors only while it is enabled: one submitted to a
     * disabled mode is never completed, it is returned on the next enable().
     */
    void cancelPackets();

    /**
     * Put the next block of the meta text into an LSF, marking its meta
     * field as text.
     *
     * @param lsf: link setup frame to update.
     */
    void setMetaText(M17::LinkSetupFrame &lsf);

    /**
     * Tell whether the own position is sent: from GPS when enabled, or
     * from the locator when its sending is enabled.
     *
     * @return true if the position is sent.
     */
    bool ownPositionEnabled() const;

    /**
     * Put the own position into an LSF: the GPS fix if there is one,
     * otherwise the locator if its sending is enabled.
     *
     * @param lsf: link setup frame to update.
     */
    void setOwnPosition(M17::LinkSetupFrame &lsf);

    // GPS update interval in superframes. Each superframe is 6 LICH frames
    // (~240 ms), so 25 superframes ≈ 6 seconds.
    static constexpr uint16_t GPS_UPDATE_TICKS = 25;

    // Time the data of a packet stays in the status after its end: longer
    // than two looks of the UI.
    static constexpr long long PKT_SHOWN_MS = 250;

    bool startRx;                    ///< Flag for RX management.
    bool startTx;                    ///< Flag for TX management.
    bool txFailed = false;           ///< Output died, PTT not yet released.
    bool locked;                     ///< Demodulator locked on data stream.
    bool chipModem = false;          ///< M17 through the baseband chip.
    bool dataValid;                  ///< Demodulated data is valid
    bool extendedCall;               ///< Extended callsign data received
    bool rxFrameSeen;                ///< A frame was decoded in this lock
    bool pktShown = false;           ///< Data of a packet kept in the status
    bool pktShownOld = false;        ///< It is from before the current lock
    long long pktShownTick = 0;      ///< End of that packet
    bool streamEnded;                ///< Last stream frame received
    int32_t nextFrameNum = -1;       ///< Continues a stream after the ended one
    M17::FrameType lastRxType;       ///< Last frame type in this lock
    M17::VoiceConcealment rxConceal; ///< Lost voice frame handling
    bool invertTxPhase;              ///< TX signal phase inversion setting.
    bool invertRxPhase;              ///< RX signal phase inversion setting.
    pathId rxAudioPath;              ///< Audio path ID for RX
    pathId txAudioPath;              ///< Audio path ID for TX
    M17::Modulator modulator;        ///< M17 modulator.
    M17::Demodulator demodulator;    ///< M17 demodulator.
    M17::FrameDecoder decoder;       ///< M17 frame decoder
    M17::FrameEncoder encoder;       ///< M17 frame encoder
    uint16_t gpsTimer;               ///< GPS data transmission interval timer
    uint32_t txLateBlocks;           ///< Late baseband blocks seen so far
    uint32_t txDroppedFrames;        ///< Dropped voice frames seen so far
    uint32_t txOverdrivenFrames;     ///< Overdriven mic frames seen so far
    uint8_t txClipTicks;             ///< Frames left to show mic overdrive
    uint32_t rxUnderruns;            ///< Decoder underruns seen so far
    uint32_t rxDroppedFrames;        ///< Frames dropped on a full queue
    uint8_t rxGlitchTicks;           ///< Updates left to show an RX glitch
    M17::MetaText metaText;          ///< M17 metatext accumulator
    M17::PacketDeframer pktDeframer; ///< Data Link Layer packet deframer
    M17::PacketFramer pktFramer;     ///< Data Link Layer packet framer

    NbRingBuffer<struct pktDesc *, 1>
        rxPktQueue;            ///< Pending RX descriptor (single-slot)
    struct pktDesc *currRxPkt; ///< Descriptor being filled

    std::atomic<struct pktDesc *>
        currTxPkt;      ///< Pending TX descriptor (single-slot)
    bool pktTxStarted;  ///< Phase flag: preamble+LSF sent
    bool pktTxLastSent; ///< Phase flag: last packet frame sent

    /**
     * Channel access for a pending packet: p-persistent CSMA as given in the
     * M17 specification (p = 0.25, slot time 40 ms). A transmission being
     * received (demodulator locked) counts as a busy channel.
     *
     * @param busy: true if the channel is busy now.
     * @return true if the packet may be sent now.
     */
    bool pktChannelAccess(const bool busy);

    /**
     * Give up on the pending TX packet, reporting the error to its owner.
     *
     * @param error: negative error code.
     */
    void pktTxAbort(const int error);

    static constexpr long long CSMA_SLOT_MS = 40;       ///< CSMA slot time
    static constexpr long long CSMA_TIMEOUT_MS = 10000; ///< Busy channel limit
    /// Preamble before a packet, in 40ms blocks: 480ms of settling time
    static constexpr size_t PKT_PREAMBLE_BLOCKS = 12;
    long long csmaStart; ///< Time the pending packet started waiting, 0 if none
    long long csmaSlot;  ///< Start of the next CSMA slot
    uint32_t csmaRand;   ///< State of the CSMA pseudo-random generator
};

#endif /* OPMODE_M17_H */
