/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17STATIONS_H
#define M17STATIONS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * M17 stations saved on the radio: callsigns that can be picked as M17
 * destination, next to the M17 contacts of the codeplug. They are kept in one
 * flash sector right after the device memory channels (radios with
 * CONFIG_DEVMEM), so writing a codeplug leaves them alone. Radios without
 * device memory keep them in RAM until the next power cycle.
 */

#define M17STATIONS_MAX 32  ///< Maximum number of saved stations
#define M17STATIONS_LEN 10  ///< Callsign buffer size, terminator included

/**
 * @return the number of saved stations.
 */
uint8_t m17stations_count();

/**
 * Get a saved station, the most recently saved one comes first.
 *
 * @param index: position in the list, from 0.
 * @param call: buffer of M17STATIONS_LEN bytes for the callsign.
 * @return 0 on success, -1 if there is no such station.
 */
int m17stations_get(uint8_t index, char *call);

/**
 * Look for a callsign in the saved stations.
 *
 * @param call: the callsign.
 * @return its position in the list, -1 if it is not saved.
 */
int m17stations_find(const char *call);

/**
 * Save a station at the top of the list. A callsign already in the list
 * stays where it is.
 *
 * @param call: the callsign, at most M17STATIONS_LEN - 1 characters.
 * @return 0 if saved, 1 if it was already saved, -ENOSPC if the list is
 * full, another negative error code if the flash could not be written.
 */
int m17stations_add(const char *call);

/**
 * Remove a saved station.
 *
 * @param index: position in the list, from 0.
 * @return 0 on success, a negative error code otherwise.
 */
int m17stations_remove(uint8_t index);

#ifdef __cplusplus
}
#endif

#endif // M17STATIONS_H
