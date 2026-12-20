/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/position.h"
#include "core/utils.h"
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <string.h>

/*
 * Maidenhead locator grid, see the IARU Region 1 VHF Managers Handbook.
 * Longitude spans are twice the latitude ones: field 20 x 10 degrees,
 * square 2 x 1 degrees, subsquare 1/24 of a square, extended square 1/10
 * of a subsquare. Computations are done in 1/240 of a micro degree, so that
 * every subdivision is an integer.
 */
#define MICRO_DEG 1000000LL
#define FINE_STEPS 240
#define FIELD_LAT (10 * MICRO_DEG * FINE_STEPS)
#define SQUARE_LAT (MICRO_DEG * FINE_STEPS)
#define SUBSQUARE_LAT (SQUARE_LAT / 24)
#define EXT_SQUARE_LAT (SUBSQUARE_LAT / 10)
#define EARTH_RADIUS_M 6371000.0f
#define DEG_TO_RAD(x) ((x) * (float)M_PI / 180.0f)

/*
 * Value of one locator character pair. The first character of the pair is
 * for longitude, the second for latitude.
 */
static int pairValue(const char *pair, char first, char last, int32_t *lon,
                     int32_t *lat)
{
    char c0 = toupper((unsigned char)pair[0]);
    char c1 = toupper((unsigned char)pair[1]);

    if ((c0 < first) || (c0 > last) || (c1 < first) || (c1 > last))
        return -EINVAL;

    *lon = c0 - first;
    *lat = c1 - first;
    return 0;
}

int position_fromLocator(const char *locator, int32_t *lat, int32_t *lon)
{
    static const struct {
        char first;
        char last;
        int64_t step;
    } pairs[] = {
        { .first = 'A', .last = 'R', .step = FIELD_LAT },
        { .first = '0', .last = '9', .step = SQUARE_LAT },
        { .first = 'A', .last = 'X', .step = SUBSQUARE_LAT },
        { .first = '0', .last = '9', .step = EXT_SQUARE_LAT },
    };

    size_t len = strlen(locator);
    if ((len < 4) || (len > POSITION_LOCATOR_LEN) || ((len % 2) != 0))
        return -EINVAL;

    // Latitude, longitude is the same with doubled steps
    int64_t fineLat = -90 * MICRO_DEG * FINE_STEPS;
    int64_t fineLon = -180 * MICRO_DEG * FINE_STEPS;
    size_t numPairs = len / 2;

    for (size_t i = 0; i < numPairs; i++) {
        int32_t pairLon;
        int32_t pairLat;
        int ret = pairValue(&locator[2 * i], pairs[i].first, pairs[i].last,
                            &pairLon, &pairLat);
        if (ret < 0)
            return ret;

        fineLat += pairLat * pairs[i].step;
        fineLon += pairLon * pairs[i].step * 2;
    }

    // Centre of the smallest square given
    int64_t half = pairs[numPairs - 1].step / 2;
    fineLat += half;
    fineLon += half * 2;

    *lat = fineLat / FINE_STEPS;
    *lon = fineLon / FINE_STEPS;
    return 0;
}

void position_toLocator(int32_t lat, int32_t lon, char *buf, size_t len)
{
    if (len < 7)
        return;

    // Offset from the south-west corner of the grid, kept inside it
    int64_t fineLat = ((int64_t)lat + 90 * MICRO_DEG) * FINE_STEPS;
    int64_t fineLon = ((int64_t)lon + 180 * MICRO_DEG) * FINE_STEPS / 2;
    if (fineLat < 0)
        fineLat = 0;
    if (fineLat >= 18 * FIELD_LAT)
        fineLat = 18 * FIELD_LAT - 1;
    if (fineLon < 0)
        fineLon = 0;
    if (fineLon >= 18 * FIELD_LAT)
        fineLon = 18 * FIELD_LAT - 1;

    buf[0] = 'A' + fineLon / FIELD_LAT;
    buf[1] = 'A' + fineLat / FIELD_LAT;
    fineLon %= FIELD_LAT;
    fineLat %= FIELD_LAT;
    buf[2] = '0' + fineLon / SQUARE_LAT;
    buf[3] = '0' + fineLat / SQUARE_LAT;
    fineLon %= SQUARE_LAT;
    fineLat %= SQUARE_LAT;
    buf[4] = 'A' + fineLon / SUBSQUARE_LAT;
    buf[5] = 'A' + fineLat / SUBSQUARE_LAT;
    buf[6] = '\0';
}

uint32_t position_distance(int32_t lat1, int32_t lon1, int32_t lat2,
                           int32_t lon2)
{
    // Haversine formula, accurate also for short distances
    float phi1 = DEG_TO_RAD((float)lat1 / MICRO_DEG);
    float phi2 = DEG_TO_RAD((float)lat2 / MICRO_DEG);
    float dPhi = DEG_TO_RAD((float)(lat2 - lat1) / MICRO_DEG);
    float dLam = DEG_TO_RAD((float)(lon2 - lon1) / MICRO_DEG);

    float sinPhi = sinf(dPhi / 2.0f);
    float sinLam = sinf(dLam / 2.0f);
    float a = sinPhi * sinPhi + cosf(phi1) * cosf(phi2) * sinLam * sinLam;
    if (a > 1.0f)
        a = 1.0f;

    float c = 2.0f * asinf(sqrtf(a));
    return (uint32_t)(EARTH_RADIUS_M * c + 0.5f);
}

uint16_t position_bearing(int32_t lat1, int32_t lon1, int32_t lat2,
                          int32_t lon2)
{
    float phi1 = DEG_TO_RAD((float)lat1 / MICRO_DEG);
    float phi2 = DEG_TO_RAD((float)lat2 / MICRO_DEG);
    float dLam = DEG_TO_RAD((float)(lon2 - lon1) / MICRO_DEG);

    float y = sinf(dLam) * cosf(phi2);
    float x = cosf(phi1) * sinf(phi2) - sinf(phi1) * cosf(phi2) * cosf(dLam);
    float deg = atan2f(y, x) * 180.0f / (float)M_PI;

    int32_t bearing = (int32_t)lroundf(deg);
    return (uint16_t)((bearing + 360) % 360);
}

const char *position_compassPoint(uint16_t bearing)
{
    static const char *points[] = {
        "N", "NE", "E", "SE", "S", "SW", "W", "NW",
    };

    // Each point covers 45 degrees, centred on its direction
    size_t index = ((bearing * 2 + 45) / 90) % ARRAY_SIZE(points);
    return points[index];
}
