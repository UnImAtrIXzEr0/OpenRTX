/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "rtx/OpMode_FM.hpp"
#include "rtx/rtx.h"
#include "core/utils.h"
#include "core/state.h"
#include <string.h>

#if defined(PLATFORM_TTWRPLUS)
#include "drivers/baseband/AT1846S.h"
#endif

/**
 * \internal
 * On MD-UV3x0 radios the volume knob does not regulate the amplitude of the
 * analog signal towards the audio amplifier but it rather serves to provide a
 * digital value to be fed into the HR_C6000 lineout DAC gain. We thus have to
 * provide the helper function below to keep the real volume level consistent
 * with the knob position.
 */
#if defined(PLATFORM_TTWRPLUS)
void _setVolume()
{
    static uint8_t oldVolume = 0xFF;
    uint8_t volume = platform_getVolumeLevel();

    if(volume == oldVolume)
        return;

    // AT1846S volume control is 4 bit
    AT1846S::instance().setRxAudioGain(volume / 16, volume / 16);
    oldVolume = volume;
}
#endif

#ifdef CONFIG_DTMF
// Decoder read interval, a DTMF digit lasts at least 40 ms
static constexpr long long DTMF_POLL_MS   = 20;
// The decoder reports a held digit again: seen again within this time, it
// is the same digit.
static constexpr long long DTMF_REPEAT_MS = 100;
// A digit after this pause starts a new received sequence
static constexpr long long DTMF_NEW_SEQ_MS = 5000;
// A digit counts only if the decoder reports it again on the next read,
// within this time: a single report is taken as a false detection on noise.
static constexpr long long DTMF_CONFIRM_MS = 100;
#endif

#ifdef CONFIG_CTCSS_TAIL
/*
 * Duration of the phase shifted CTCSS tone at the end of a transmission.
 * Receivers need about 150 ms to see the shift and mute (HR_C6000 manual,
 * "CTCSS send": the tone is inverted for about 155 ms).
 */
static constexpr long long CTCSS_TAIL_MS = 200;

#endif

#ifdef CONFIG_FM_MIC_LEVEL
/*
 * The level at the start of a transmission is the one of a click, up to -2 dB
 * on an RT3S with the microphone cut off, and not the one of the voice.
 */
static constexpr long long FM_MIC_LEVEL_WAIT_MS = 300;
static long long           fmMicLevelStart      = 0;
#endif

// FM TX mic level, written by the RTX thread, read by the UI
static volatile int8_t fmMicLevelDb = -90;

int8_t rtx_fmMicLevelDb()
{
    return fmMicLevelDb;
}

// CTCSS decoder state, written by the RTX thread, read by the UI
static volatile int8_t fmRxToneDetected = -1;

int8_t rtx_fmRxToneDetected()
{
    return fmRxToneDetected;
}

OpMode_FM::OpMode_FM() : rfSqlOpen(false), sqlOpen(false), enterRx(true),
                         toneSeen(0)
{
    carrierDrop_reset(&rxDrop);
    #ifdef CONFIG_CTCSS_TAIL
    txTailEnd   = 0;
    ctcssTailRx_reset(&rxTail);
    #endif
    #ifdef CONFIG_DTMF
    dtmfPollTime = 0;
    dtmfLastTime = 0;
    dtmfLastCode = 0;
    dtmfCandCode = 0;
    dtmfCandTime = 0;
    #endif
}

OpMode_FM::~OpMode_FM()
{
}

void OpMode_FM::enable()
{
    // When starting, close squelch and prepare for entering in RX mode.
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = true;
    toneSeen  = 0;
    carrierDrop_reset(&rxDrop);
    #ifdef CONFIG_CTCSS_TAIL
    txTailEnd   = 0;
    ctcssTailRx_reset(&rxTail);
    #endif
}

void OpMode_FM::disable()
{
    // Clean shutdown.
    platform_ledOff(GREEN);
    platform_ledOff(RED);
    audioPath_release(rxAudioPath);
    audioPath_release(txAudioPath);
    radio_disableRtx();
    rfSqlOpen = false;
    sqlOpen   = false;
    enterRx   = false;
    fmMicLevelDb = -90;
    fmRxToneDetected = -1;
}

void OpMode_FM::update(rtxStatus_t *const status, const bool newCfg)
{
    (void) newCfg;

    #if defined(PLATFORM_TTWRPLUS)
    // Set output volume by changing the HR_C6000 DAC gain
    _setVolume();
    #endif

    // RX logic
    if(status->opStatus == RX)
    {
        #ifdef CONFIG_FM_RX_VOLUME
        radio_setFmRxVolume(state.volume);
        #endif

        // RF squelch mechanism: threshold of the squelch setting, in dBm
        // (older versions: S-level)
        rssi_t squelch = sqlToRssi(status->sqlLevel);
        rssi_t rssi    = rtx_getRssi();

        // Provide a bit of hysteresis, only change state if the RSSI has
        // moved more than 1dBm on either side of the current squelch setting.
        if((rfSqlOpen == false) && (rssi > (squelch + 1))) rfSqlOpen = true;
        if((rfSqlOpen == true)  && (rssi < (squelch - 1))) rfSqlOpen = false;

        // Off means open: without a signal the RSSI reads -132 to -134 dBm,
        // below the threshold which the lowest setting stands for.
        if(status->sqlLevel == 0) rfSqlOpen = true;

        // Local flags for current RF and tone squelch status
        bool rfSql   = ((status->rxToneEn == 0) && (rfSqlOpen == true));
        bool toneSql = ((status->rxToneEn == 1) && radio_checkRxDigitalSquelch());
        fmRxToneDetected = (status->rxToneEn == 1) ? (toneSql ? 1 : 0) : -1;

        #ifdef CONFIG_CTCSS_TAIL
        // Squelch tail elimination: the transmitting station shifts the
        // phase of its CTCSS tone before it stops. Mute on the shift (rising
        // edge of the flag) and stay muted until the tone is gone.
        //
        // The receiver latches its shift flag: see rtx/ctcss_tail_rx.h.
        bool tailOn = toneSql && (state.settings.ctcssTail != CTCSS_TAIL_OFF);
        uint8_t shift = tailOn ? radio_checkRxTail() : 0;
        if(ctcssTailRx_update(&rxTail, tailOn, shift, getTick()))
            radio_rearmRxTail();

        if(rxTail.muted)
            toneSql = false;
        #endif

        // CTCSS hold: a weak or fading signal loses the tone for 100 to
        // 150 ms. Keep an open squelch open for the hold time, not after a
        // tail elimination mute.
        long long now = getTick();
        if(toneSql)
        {
            toneSeen = now;
        }
        else if(sqlOpen && (status->rxToneEn == 1)
                && ((now - toneSeen) < state.settings.ctcssHoldMs))
        {
            #ifdef CONFIG_CTCSS_TAIL
            if(rxTail.muted == false)
            #endif
                toneSql = true;
        }

        // The carrier is gone: mute now, not when the tone detector has
        // noticed. After a tail elimination mute the audio stays closed.
        toneSql = carrierDrop_update(&rxDrop, toneSql, rssi, now)
               && (status->rxToneEn == 1);
        #ifdef CONFIG_CTCSS_TAIL
        if(rxTail.muted)
            toneSql = false;
        #endif

        // Audio control
        if((sqlOpen == false) && (rfSql || toneSql))
        {
            rxAudioPath = audioPath_request(SOURCE_RTX, SINK_SPK, PRIO_RX);
            if(rxAudioPath > 0) sqlOpen = true;
        }

        if((sqlOpen == true) && (rfSql == false) && (toneSql == false))
        {
            audioPath_release(rxAudioPath);
            sqlOpen = false;
        }

        #ifdef CONFIG_DTMF
        if(sqlOpen)
            readRxDtmf(status);
        #ifdef CONFIG_DTMF_RX_QUEUE
        else
            while(radio_readRxDtmf() != 0) ;    // Not heard: drop them
        #endif
        #endif
    }
    else if((status->opStatus == OFF) && enterRx)
    {
        radio_disableRtx();

        radio_enableRx();
        status->opStatus = RX;
        enterRx = false;
    }

    // TX logic: the PTT, or a host tool in test mode, which is not stopped
    // by the UI PTT gate but by the hard lockout only
    bool ptt    = platform_getPttStatus();
    bool hostTx = rtx_hostPtt() && (status->txDisable == 0);
    bool pttAny = ptt || rtx_hostPtt();
    if((status->opStatus != TX) &&
       ((ptt && (status->pttDisable == 0)) || hostTx))
    {
        audioPath_release(rxAudioPath);
        radio_disableRtx();

        txAudioPath = audioPath_request(SOURCE_MIC, SINK_RTX, PRIO_TX);
        radio_enableTx();

        status->opStatus = TX;
        #ifdef CONFIG_FM_MIC_LEVEL
        fmMicLevelStart = getTick() + FM_MIC_LEVEL_WAIT_MS;
        #endif
    }

    #ifdef CONFIG_CTCSS_TAIL
    // Squelch tail elimination: before TX ends, mute the mic and send the
    // CTCSS tone with its phase shifted for CTCSS_TAIL_MS. Pressing the PTT
    // again during that time ends the tail at once (and TX starts again).
    if((status->opStatus == TX) && (txTailEnd == 0) &&
       (!pttAny || status->txDisable) &&
       status->txToneEn && (state.settings.ctcssTail != CTCSS_TAIL_OFF))
    {
        audioPath_release(txAudioPath);
        radio_startTxTail(state.settings.ctcssTail);
        txTailEnd = getTick() + CTCSS_TAIL_MS;
    }

    bool tailRunning = false;
    bool tailAbort   = false;
    if(txTailEnd != 0)
    {
        if(pttAny && (status->txDisable == 0))
        {
            tailAbort = true;
            txTailEnd = 0;
        }
        else if(getTick() < txTailEnd)
        {
            tailRunning = true;
        }
        else
        {
            txTailEnd = 0;
        }
    }
    #endif

    // TX ends on PTT release or on a hard lockout (transmit time limit)
    bool txEnd = !pttAny || status->txDisable;
    #ifdef CONFIG_CTCSS_TAIL
    txEnd = (txEnd && (tailRunning == false)) || tailAbort;
    #endif

    if(txEnd && (status->opStatus == TX))
    {
        audioPath_release(txAudioPath);
        radio_disableRtx();

        status->opStatus = OFF;
        enterRx = true;
        sqlOpen = false;  // Force squelch to be redetected.
        carrierDrop_reset(&rxDrop);
    }

    #ifdef CONFIG_FM_MIC_LEVEL
    fmMicLevelDb = ((status->opStatus == TX) && (getTick() >= fmMicLevelStart))
                 ? radio_getMicLevelDb() : -90;
    #endif

    // Led control logic
    switch(status->opStatus)
    {
        case RX:
            // Green LED when the squelch criterion in use is met: carrier
            // above the squelch level, or the RX tone when tone squelch is
            // on. A carrier above a set squelch level without the right
            // tone shows green and red (mixed colour): a signal is there,
            // but blocked.
            if(sqlOpen)
            {
                platform_ledOff(RED);
                platform_ledOn(GREEN);
            }
            else if(status->rxToneEn && (status->sqlLevel > 0) && rfSqlOpen)
            {
                platform_ledOn(GREEN);
                platform_ledOn(RED);
            }
            else
            {
                // Idle: only the LED heartbeat, if enabled
                platform_ledOff(RED);
                if(rtx_ledHeartbeat())
                    platform_ledOn(GREEN);
                else
                    platform_ledOff(GREEN);
            }

            break;

        case TX:
            platform_ledOff(GREEN);
            platform_ledOn(RED);
            break;

        default:
            platform_ledOff(GREEN);
            platform_ledOff(RED);
            break;
    }

    // Sleep thread for 30ms for 33Hz update rate
    sleepFor(0u, 30u);
}

bool OpMode_FM::rxSquelchOpen()
{
    return sqlOpen;
}

#ifdef CONFIG_DTMF
void OpMode_FM::readRxDtmf(rtxStatus_t *const status)
{
    long long now = getTick();
    if(now < dtmfPollTime)
        return;

    dtmfPollTime = now + DTMF_POLL_MS;

    char code = radio_readRxDtmf();
    if(code == 0)
    {
        dtmfCandCode = 0;
        return;
    }

    #ifndef CONFIG_DTMF_RX_QUEUE
    // The decoder flags a digit for as long as the tone lasts (40 ms or
    // more): take it only when two reads in a row agree.
    bool confirmed = (code == dtmfCandCode)
                  && ((now - dtmfCandTime) <= DTMF_CONFIRM_MS);
    dtmfCandCode = code;
    dtmfCandTime = now;
    if(confirmed == false)
        return;

    bool repeat = (code == dtmfLastCode)
               && ((now - dtmfLastTime) < DTMF_REPEAT_MS);
    #else
    // The decoder has checked the digit and returns it once per tone
    const bool repeat = false;
    #endif
    bool newSeq = (now - dtmfLastTime) >= DTMF_NEW_SEQ_MS;

    dtmfLastCode = code;
    dtmfLastTime = now;

    if(repeat)
        return;

    char  *rx   = status->dtmfRx;
    size_t size = sizeof(status->dtmfRx);
    size_t len  = newSeq ? 0 : strnlen(rx, size - 1);

    // Keep the most recent digits when the string is full
    if(len == (size - 1))
    {
        memmove(rx, rx + 1, len - 1);
        len--;
    }

    rx[len]     = code;
    rx[len + 1] = '\0';
}
#endif
