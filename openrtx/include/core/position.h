/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef POSITION_H
#define POSITION_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Geographic positions are given in micro degrees, as in gps_t: latitude is
 * positive north, longitude positive east.
 */

/**
 * Maximum length of a Maidenhead locator handled here, without terminator.
 */
#define POSITION_LOCATOR_LEN 8

/**
 * Convert a Maidenhead locator of 4, 6 or 8 characters into the coordinates
 * of the centre of its square. Letters may be upper or lower case.
 *
 * @param locator: the locator, e.g. "JO31" or "JO31nk".
 * @param lat: latitude, micro degrees.
 * @param lon: longitude, micro degrees.
 * @return 0 on success, -EINVAL if the locator is not valid.
 */
int position_fromLocator(const char *locator, int32_t *lat, int32_t *lon);

/**
 * Convert coordinates into a 6 character Maidenhead locator, e.g. "JO31NK".
 *
 * @param lat: latitude, micro degrees.
 * @param lon: longitude, micro degrees.
 * @param buf: output buffer, at least 7 bytes.
 * @param len: size of the output buffer.
 */
void position_toLocator(int32_t lat, int32_t lon, char *buf, size_t len);

/**
 * Great circle distance between two positions.
 *
 * @param lat1: latitude of the first position, micro degrees.
 * @param lon1: longitude of the first position, micro degrees.
 * @param lat2: latitude of the second position, micro degrees.
 * @param lon2: longitude of the second position, micro degrees.
 * @return distance in metres.
 */
uint32_t position_distance(int32_t lat1, int32_t lon1, int32_t lat2,
                           int32_t lon2);

/**
 * Initial bearing from the first position towards the second one.
 *
 * @param lat1: latitude of the first position, micro degrees.
 * @param lon1: longitude of the first position, micro degrees.
 * @param lat2: latitude of the second position, micro degrees.
 * @param lon2: longitude of the second position, micro degrees.
 * @return bearing in degrees, 0 to 359, 0 is north and 90 east.
 */
uint16_t position_bearing(int32_t lat1, int32_t lon1, int32_t lat2,
                          int32_t lon2);

/**
 * Name of the 8-point compass direction closest to a bearing, e.g. "NE".
 *
 * @param bearing: bearing in degrees, 0 to 359.
 * @return direction name.
 */
const char *position_compassPoint(uint16_t bearing);

#ifdef __cplusplus
}
#endif

#endif // POSITION_H
