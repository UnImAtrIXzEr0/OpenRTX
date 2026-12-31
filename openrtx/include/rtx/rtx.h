/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef RTX_H
#define RTX_H

#include "core/datatypes.h"
#include <stdint.h>
#include "core/cps.h"
#include "core/test_signal.h"
#include "hwconfig.h"
#include <pthread.h>
#include <sys/types.h>
#include <stdbool.h>

/**
 * Heartbeat of the green LED while the radio is idle: one flash of
 * RTX_HEARTBEAT_ON_MS every RTX_HEARTBEAT_PERIOD_MS, at a steady interval.
 * Kept short so it cannot be mistaken for a received signal, which lights the
 * LED for as long as the signal lasts. A flash starts only within the first
 * RTX_HEARTBEAT_START_WINDOW_MS of a period, otherwise that one is skipped.
 */
#define RTX_HEARTBEAT_PERIOD_MS 4000
#define RTX_HEARTBEAT_ON_MS 60
#define RTX_HEARTBEAT_START_WINDOW_MS 200

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Configuration and status of the rtx driver. The fields from lsfOk to M17_lon
 * hold received data and are written by the rtx thread only: a configuration
 * passed to rtx_configure() does not change them, see applyConfig() in rtx.cpp.
 * Keep them together.
 */
typedef struct {
    uint8_t opMode;         /**< Operating mode (FM, DMR, ...) */

    uint8_t bandwidth  : 2; /**< Channel bandwidth              */
    uint8_t txDisable  : 1; /**< Hard channel TX lockout        */
    uint8_t pttDisable : 1; /**< PTT/voice TX gate              */
    uint8_t scan       : 1; /**< Scan enabled                   */
    uint8_t opStatus   : 2; /**< Operating status (OFF, ...)    */
    uint8_t            : 1; /**< Padding to 8 bits              */

    freq_t rxFrequency;     /**< RX frequency, in Hz           */
    freq_t txFrequency;     /**< TX frequency, in Hz           */

    uint32_t txPower;       /**< TX power, in mW               */
    uint8_t sqlLevel;       /**< Squelch opening level         */

    uint16_t rxToneEn : 1;  /**< RX CTC/DCS tone enable        */
    uint16_t rxTone   : 15; /**< RX CTC/DCS tone               */

    uint16_t txToneEn : 1;  /**< TX CTC/DCS tone enable        */
    uint16_t txTone   : 15; /**< TX CTC/DCS tone               */

    bool toneEn;

    uint8_t m17_can : 4;          /**< M17 Channel Access Number     */
    bool canRxEn;                 /**< M17 Check CAN on RX           */
    bool m17Chip;                 /**< M17 by the baseband chip      */
    bool m17ChipMic;              /**< M17 mic by the baseband chip  */

    char source_address[10];      /**< M17 call source address    */
    char destination_address[10]; /**< M17 call routing address   */
    bool invertRxPhase;           /**< M17 RX phase inversion     */
    bool lsfOk;                   /**  M17 LSF is valid           */
    char M17_dst[10];             /**  M17 LSF destination        */
    char M17_src[10];             /**  M17 LSF source             */
    char M17_link[10];            /**  M17 LSF traffic originator */
    char M17_refl[10];            /**  M17 LSF reflector module   */
    char M17_meta_text[53];       /**< M17 Meta Text              */
    bool M17_gnssValid;           /**< M17 remote position received */
    int32_t M17_lat;              /**< M17 remote latitude, udeg    */
    int32_t M17_lon;              /**< M17 remote longitude, udeg   */
    uint8_t testSignal;           /**< Test signal sent, enum testSignal */
#ifdef CONFIG_DTMF
    uint16_t dtmfLow;             /**< FM TX DTMF low tone, Hz, 0 = off */
    uint16_t dtmfHigh;            /**< FM TX DTMF high tone, Hz         */
    char dtmfRx[17];              /**< Last DTMF digits received in FM  */
#endif
} rtxStatus_t;

/**
 * \enum bandwidth Enumeration type defining the current rtx bandwidth.
 */
enum bandwidth {
    BW_12_5 = 0, /**< 12.5kHz bandwidth */
    BW_25 = 1    /**< 25kHz bandwidth   */
};

/**
 * \enum opmode Enumeration type defining the current rtx operating mode.
 */
enum opmode {
    OPMODE_NONE = 0, /**< No opMode selected */
    OPMODE_FM = 1,   /**< Analog FM          */
    OPMODE_DMR = 2,  /**< DMR                */
    OPMODE_M17 = 3   /**< M17                */
};

/**
 * \enum opstatus Enumeration type defining the current rtx operating status.
 */
enum opstatus {
    OFF = 0, /**< OFF          */
    RX = 1,  /**< Receiving    */
    TX = 2   /**< Transmitting */
};

/**
 * \enum pktStatus Enumeration type describing the status of a data packet.
 */
enum pktStatus {
    PKT_STATUS_IDLE,      /**< No operation in progress */
    PKT_STATUS_SUBMITTED, /**< Acquired by the rtx subsystem; descriptor
                           *   fields must not be modified by the
                           *   application layer until status transitions
                           *   to DONE or ERROR. */
    PKT_STATUS_DONE,      /**< RX/TX done */
    PKT_STATUS_ERROR,     /**< RX/TX error */
};

/**
 * Data packet descriptor
 */
struct pktDesc {
    enum pktStatus status;
    void *buffer;
    size_t size;
    ssize_t res;
};

/**
 * Initialise rtx stage.
 * @param m: pointer to the mutex protecting the shared configuration data
 * structure.
 */
void rtx_init(pthread_mutex_t *m);

/**
 * Shut down rtx stage
 */
void rtx_terminate();

/**
 * Post a new RTX configuration on the internal message queue. Data structure
 * \b must be protected by the same mutex whose pointer has been passed as a
 * parameter to rtx_init(). This driver only copies its content into the internal
 * data structure, eventual garbage collection has to be performed by caller.
 * @param cfg: pointer to a structure containing the new RTX configuration.
 */
void rtx_configure(const rtxStatus_t *cfg);

/**
 * Obtain a read-only pointer to the RTX driver's internal status data
 * structure. The pointer is valid for the lifetime of the process.
 * Callers must not write through it.  No copy is made; suitable for
 * use on threads with small stacks (e.g. the embedded RTX thread).
 * @return pointer to the RTX driver's internal status data structure.
 */
const rtxStatus_t *rtx_getStatus();

/**
 * High-level code is in charge of calling this function periodically, since it
 * contains all the RTX management functionalities.
 */
void rtx_task();

/**
 * Get current RSSI in dBm.
 * @return RSSI value in dBm.
 */
rssi_t rtx_getRssi();

/**
 * FM TX mic level, measured by the radio while transmitting FM, on targets
 * defining CONFIG_FM_MIC_LEVEL: dB below full scale (0 = maximum), -90 when
 * not transmitting. Read by the RTX thread, safe to call from the UI.
 *
 * @return mic level in dB.
 */
int8_t rtx_fmMicLevelDb();

/**
 * FM CTCSS decoder state, for the test page. Read by the RTX thread, safe to
 * call from the UI.
 *
 * @return -1 if no RX tone is set or not in FM RX, 0 if the tone is not
 * received, 1 if it is.
 */
int8_t rtx_fmRxToneDetected();

/**
 * M17 receive quality, for the test page. Written by the RTX thread, safe to
 * read from the UI.
 */
struct m17RxQuality {
    bool locked;            ///< Demodulator locked on a transmission.
    int16_t berPermille;    ///< Channel bit error rate, -1 if not measured yet.
    uint16_t frames;        ///< Stream frames of the current/last transmission.
    uint16_t badFrames;     ///< Of which rejected for too many bit errors.
    bool bertLocked;        ///< BERT frames received, PRBS9 sequence found.
    uint32_t bertBits;      ///< BERT payload bits checked.
    uint32_t bertErrors;    ///< Of which wrong after the error correction.
    uint32_t bertBitsSum;   ///< BERT bits checked since power-on, over all
                            ///< transmissions and resynchronisations.
    uint32_t bertErrorsSum; ///< Of which wrong, since power-on.
    uint32_t bertLocks;     ///< PRBS9 locks found since power-on: more than
                            ///< one per transmission means resyncs.
};

/**
 * Get the M17 receive quality. The values of the last transmission are kept
 * until the next one starts.
 *
 * @param quality: where to store the values.
 */
void rtx_m17RxQuality(struct m17RxQuality *quality);

/**
 * Start or end a transmission on request of a host tool over USB (test mode,
 * "ORTX-TEST TX"). It acts like the PTT, also when the UI blocks the PTT,
 * but never against a hard TX lockout (txDisable). Thread-safe.
 *
 * @param on: true to transmit.
 */
void rtx_setHostPtt(bool on);

/**
 * @return true while a host tool requests a transmission.
 */
bool rtx_hostPtt();

/**
 * Get current status of the RX squelch. This function is thread-safe and can
 * be called also from threads other than the one running the RTX task.
 * @return true if RX squelch is open.
 */
bool rtx_rxSquelchOpen();

/**
 * Enable or disable the heartbeat of the green LED: a short flash every
 * RTX_HEARTBEAT_PERIOD_MS while the receiver is idle, so that the radio
 * visibly is on also with the display dark. The UI sets it from the settings.
 * Thread safe; the LED itself is driven by the RTX thread together with the
 * RX/TX indications, which always take precedence.
 *
 * @param enable: true to let the green LED flash while idle.
 */
void rtx_setLedHeartbeat(bool enable);

/**
 * Check if the green LED has to be lit for the heartbeat right now.
 * Called by the operating mode handlers from their LED logic, only where the
 * LEDs would otherwise be off.
 *
 * @return true during the flash window of an enabled heartbeat.
 */
bool rtx_ledHeartbeat();

/**
 * Submit a packet reception request.
 *
 * @param packet: pointer to packet descriptor.
 * @return zero on success a negative error code otherwise.
 */
int rtx_addPacketRx(struct pktDesc *packet);

/**
 * Submit a packet transmission request.
 *
 * @param packet: pointer to packet descriptor.
 * @return zero on success a negative error code otherwise.
 */
int rtx_addPacketTx(struct pktDesc *packet);

#ifdef __cplusplus
}
#endif

#endif /* RTX_H */
