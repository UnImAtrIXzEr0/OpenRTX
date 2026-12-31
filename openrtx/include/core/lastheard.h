/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef LASTHEARD_H
#define LASTHEARD_H

#include "core/datetime.h"
#include "hwconfig.h" // CONFIG_LASTHEARD_ADDR selects the size of the log
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Log of the received M17 transmissions ("Last Heard"): one record per
 * transmission (over), with its callsigns, time, duration, mean signal level
 * and the position the station sent.
 *
 * On radios with CONFIG_LASTHEARD_ADDR the log is a ring buffer in the
 * external flash: LASTHEARD_SECTORS sectors of 4 kB. The first
 * LASTHEARD_RECORD_SIZE bytes of a sector are its header, starting with the
 * magic word LASTHEARD_MAGIC; a sector without it holds no records (old data
 * of the area is never taken for records). LASTHEARD_PER_SECTOR records of
 * LASTHEARD_RECORD_SIZE bytes follow. Records are only appended, a sector is
 * erased when the log moves into it, dropping the oldest records. Each record
 * has its own CRC, so a power loss while writing costs at most that record.
 * Other radios keep a short log in RAM.
 *
 * Record layout (little endian, callsigns M17 base-40 encoded, 6 bytes, most
 * significant byte first as sent over the air):
 *
 *   0  u32  sequence number, 1 and up (0xFFFFFFFF: empty)
 *   4  u8[6] source callsign
 *  10  u8[6] destination callsign
 *  16  u8[6] reflector and module the network traffic came from
 *  22  u32  time: seconds since 2000-01-01 00:00 UTC if LASTHEARD_TIME_VALID,
 *           else seconds since the radio was switched on
 *  26  u16  session: counts the power cycles with received traffic
 *  28  u16  duration, tenths of a second
 *  30  i8   mean RSSI, dBm
 *  31  u8   flags (LASTHEARD_TIME_VALID, LASTHEARD_POS_VALID)
 *  32  i32  latitude, micro degrees
 *  36  i32  longitude, micro degrees
 *  40  u8[6] station that relayed the traffic (hotspot/repeater)
 *  46  u16  CRC-CCITT (XMODEM) of bytes 0-45
 */

#define LASTHEARD_RECORD_SIZE 48
#define LASTHEARD_MAGIC 0x31484C4FUL ///< Sector header, "OLH1" in flash
#define LASTHEARD_CALL_LEN 10  ///< Callsign buffer size, terminator included
#define LASTHEARD_STATIONS 100 ///< Stations listed at most

#define LASTHEARD_TIME_VALID 0x01
#define LASTHEARD_POS_VALID 0x02

#ifdef CONFIG_LASTHEARD_ADDR
#define LASTHEARD_SECTOR_SIZE 4096
#define LASTHEARD_SECTORS 4
#else
#define LASTHEARD_SECTOR_SIZE (10 * LASTHEARD_RECORD_SIZE)
#define LASTHEARD_SECTORS 2
#endif

#define LASTHEARD_PER_SECTOR \
    ((LASTHEARD_SECTOR_SIZE / LASTHEARD_RECORD_SIZE) - 1)
#define LASTHEARD_SLOTS (LASTHEARD_PER_SECTOR * LASTHEARD_SECTORS)

/**
 * One received transmission.
 */
struct lastheardEntry {
    char src[LASTHEARD_CALL_LEN];
    char dst[LASTHEARD_CALL_LEN];
    char refl[LASTHEARD_CALL_LEN];
    char link[LASTHEARD_CALL_LEN];
    uint32_t time;     ///< See LASTHEARD_TIME_VALID
    uint16_t session;  ///< Power cycle number
    uint16_t duration; ///< Tenths of a second
    int8_t rssi;       ///< Mean RSSI, dBm
    uint8_t flags;
    int32_t lat;       ///< Micro degrees
    int32_t lon;
};

/**
 * What the radio receives right now, passed to lastheard_update() ten times
 * a second.
 */
struct lastheardRx {
    bool receiving;   ///< M17 mode, valid LSF, not transmitting
    const char *src;  ///< Source callsign
    const char *dst;  ///< Destination callsign
    const char *refl; ///< Reflector and module, may be empty
    const char *link; ///< Relaying station, may be empty
    int32_t rssi;     ///< dBm
    bool posValid;
    int32_t lat;
    int32_t lon;
};

/**
 * Read the log, find where the next record goes and build the station list.
 * Called once at startup, before any other function of this module.
 */
void lastheard_init(void);

/**
 * Follow the reception: a transmission starts when a station is received and
 * ends after LASTHEARD_GAP_MS without it, or when another station is
 * received. Its record is written when it ends. A repeater heard before it
 * names the station it relays is not logged on its own.
 *
 * @param rx: what is being received.
 * @param now: system tick, ms.
 * @param time: current UTC time.
 * @param timeValid: the clock was set (GPS or by hand) and not reset since.
 */
void lastheard_update(const struct lastheardRx *rx, long long now,
                      datetime_t time, bool timeValid);

/**
 * Write the transmission still being received, e.g. at power off.
 */
void lastheard_terminate(void);

/**
 * @return the number of different stations in the log, at most
 * LASTHEARD_STATIONS.
 */
uint8_t lastheard_stationCount(void);

/**
 * Get a station of the log, the most recently heard first.
 *
 * @param index: position in the list, from 0.
 * @param entry: filled with its last transmission.
 * @param count: if not NULL, set to the number of its transmissions in the
 * log.
 * @param live: if not NULL, set to true when the transmission is still going.
 * @return 0 on success, -1 if there is no such station.
 */
int lastheard_station(uint8_t index, struct lastheardEntry *entry,
                      uint16_t *count, bool *live);

/**
 * Seconds since the transmission of a station, if it can be known.
 *
 * @param index: position in the station list.
 * @param now: system tick, ms.
 * @param time: current UTC time.
 * @param timeValid: time is valid.
 * @param age: set to the age in seconds.
 * @return 0 if the age is known, -1 otherwise.
 */
int lastheard_age(uint8_t index, long long now, datetime_t time, bool timeValid,
                  uint32_t *age);

/**
 * @return the number of the current power cycle (session).
 */
uint16_t lastheard_session(void);

/**
 * M17 base-40 callsign encoding of up to 9 characters, 6 bytes most
 * significant first. Characters out of the M17 alphabet become spaces.
 */
void lastheard_encodeCall(const char *call, uint8_t *out);
void lastheard_decodeCall(const uint8_t *in, char *call);

#ifdef __cplusplus
}
#endif

#endif /* LASTHEARD_H */
