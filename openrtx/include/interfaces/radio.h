/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stdint.h>
#include "rtx/rtx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * This file provides a common interface for the platform-dependent low-level
 * rtx driver. Top level application code normally does not have to call directly
 * the API functions provided here, since all the transceiver managment, comprised
 * the handling of digital protocols is done by the 'rtx' module.
 *
 * The radio functionalities are controlled by means of an rtxStatus_t data
 * structure containing all the parameters required to define a given operating
 * configuration for the RF stage such as TX and RX frequencies, ...
 * The data structure is internally accessed by each of the API functions and is
 * guaranteed that the access is performed in read only mode.
 */

/**
 * Initialise low-level radio transceiver.
 *
 * @param rtxState: pointer to an rtxStatus_t structure used to describe the
 * operating configuration of the radio module.
 */
void radio_init(const rtxStatus_t *rtxState);

/**
 * Shut down low-level radio transceiver.
 */
void radio_terminate();

/**
 * Set current operating mode.
 *
 * @param mode: new operating mode.
 */
void radio_setOpmode(const enum opmode mode);

/**
 * Check if digital squelch is opened, that is if a CTC/DCS code is being
 * detected.
 *
 * @return true if RX digital squelch is enabled and if the configured CTC/DCS
 * code is present alongside the carrier.
 */
bool radio_checkRxDigitalSquelch();

/**
 * Read a DTMF digit decoded during FM reception. Only available on targets
 * defining CONFIG_DTMF.
 *
 * @return the DTMF character ('0'-'9', 'A'-'D', '*', '#') or 0 if no new
 * digit has been decoded since the last call.
 */
char radio_readRxDtmf();

/**
 * Cancel the drift of the carrier after the start of a transmission, only on
 * targets defining CONFIG_TX_DRIFT_TRIM. To be called periodically.
 */
void radio_trackTxDrift();

/**
 * CTCSS squelch tail elimination, only on targets defining CONFIG_CTCSS_TAIL.
 * Shift the phase of the transmitted CTCSS tone, to be called right before
 * transmission ends.
 *
 * @param shift: phase shift, see enum ctcssTail.
 */
void radio_startTxTail(const uint8_t shift);

/**
 * CTCSS squelch tail elimination, only on targets defining CONFIG_CTCSS_TAIL.
 *
 * @return phase shift state of the received CTCSS tone as reported by the
 * baseband chip, 0 for none; a change of the value means a new shift.
 */
uint8_t radio_checkRxTail();

/**
 * CTCSS squelch tail elimination, only on targets defining CONFIG_CTCSS_TAIL:
 * re-arm the detection of a phase shift after the received tone is gone.
 */
void radio_rearmRxTail();

/**
 * CTCSS squelch tail elimination, only on targets defining CONFIG_CTCSS_TAIL:
 * raw CTCSS flags of the baseband chip as last read by radio_checkRxTail(),
 * for diagnostics.
 *
 * @return raw flag register value.
 */
uint16_t radio_rxTailFlags();

/**
 * FM RX volume, only on targets defining CONFIG_FM_RX_VOLUME: extend the
 * volume range downwards by lowering the receiver audio gain of the baseband
 * chip in the low part of the volume knob travel. Called by the FM mode while
 * receiving, writes to the chip only when the value changes.
 *
 * @param volume: volume level, 0 - 255 as in state.volume.
 */
void radio_setFmRxVolume(const uint8_t volume);

/**
 * FM TX mic level, only on targets defining CONFIG_FM_MIC_LEVEL: the level
 * of the audio entering the modulator, in dB below full scale (0 = maximum),
 * down to -90. Returns -90 when not transmitting.
 *
 * @return mic level in dB.
 */
int8_t radio_getMicLevelDb();

/**
 * Raw RSSI and noise values of the last RSSI reading, only on targets
 * defining CONFIG_RSSI_MEASURE. Both are in 1 dB steps, without a fixed
 * reference: they are shown to calibrate the RSSI against a signal of known
 * level. Does not access the radio, so it can be called from any thread.
 *
 * @param rssi: raw RSSI value.
 * @param noise: raw noise value.
 */
void radio_getRssiNoiseRaw(uint8_t *rssi, uint8_t *noise);

/**
 * PLL lock state at the last RSSI reading (in RX), only on targets defining
 * CONFIG_RSSI_MEASURE. Does not access the radio.
 *
 * @return true if the PLL was locked.
 */
bool radio_pllLocked();

/**
 * Enable AF output towards the speakers.
 */
void radio_enableAfOutput();

/**
 * Disable AF output towards the speakers.
 */
void radio_disableAfOutput();

/**
 * Enable the RX stage.
 */
void radio_enableRx();

/**
 * Enable the TX stage.
 */
void radio_enableTx();

/**
 * Disable both the RX and TX stages, as long as transmission of CTC/DCS code
 * and digital squelch.
 */
void radio_disableRtx();

/**
 * Update configuration of the radio module to match the one currently described
 * by the rtxStatus_t configuration data structure.
 * This function has to be called whenever the configuration data structure has
 * been updated, to ensure all the operating parameters of the radio driver are
 * correctly configured.
 */
void radio_updateConfiguration();

/**
 * Get the current RSSI level in dBm.
 *
 * @return RSSI level in dBm.
 */
rssi_t radio_getRssi();

/**
 * Get the current operating status of the radio module.
 *
 * @return current operating status.
 */
enum opstatus radio_getStatus();

#ifdef __cplusplus
}
#endif

#endif /* RADIO_H */
