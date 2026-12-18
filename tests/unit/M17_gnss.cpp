/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>

#include "protocols/M17/LinkSetupFrame.hpp"

using namespace M17;

// One step of the 24 bit longitude is about 21 micro degrees
static constexpr int32_t TOLERANCE = 25;

static bool near(int32_t value, int32_t expected)
{
    return std::abs(value - expected) <= TOLERANCE;
}

TEST_CASE("M17 GNSS position round trip", "[m17][gnss]")
{
    LinkSetupFrame lsf;
    int32_t lat = 0;
    int32_t lon = 0;

    lsf.clear();
    REQUIRE(lsf.getGnssPosition(lat, lon) == false);

    SECTION("North east")
    {
        lsf.setGnssPosition(48145833, 11541667, GNSS_STATION_HANDHELD);
        REQUIRE(lsf.getGnssPosition(lat, lon));
        REQUIRE(near(lat, 48145833));
        REQUIRE(near(lon, 11541667));
    }

    SECTION("South west")
    {
        lsf.setGnssPosition(-33868820, -74005974, GNSS_STATION_FIXED);
        REQUIRE(lsf.getGnssPosition(lat, lon));
        REQUIRE(near(lat, -33868820));
        REQUIRE(near(lon, -74005974));
    }
}

TEST_CASE("M17 GNSS data from a GPS fix", "[m17][gnss]")
{
    LinkSetupFrame lsf;
    gps_t gps;
    int32_t lat = 0;
    int32_t lon = 0;

    memset(&gps, 0, sizeof(gps));
    gps.latitude = 52520008;
    gps.longitude = 13404954;
    lsf.clear();

    // No fix: nothing is set
    gps.fix_type = FIX_TYPE_NOT_AVAIL;
    lsf.setGnssData(&gps, GNSS_STATION_HANDHELD);
    REQUIRE(lsf.getGnssPosition(lat, lon) == false);

    gps.fix_type = FIX_TYPE_3D;
    lsf.setGnssData(&gps, GNSS_STATION_HANDHELD);
    REQUIRE(lsf.getGnssPosition(lat, lon));
    REQUIRE(near(lat, 52520008));
    REQUIRE(near(lon, 13404954));
}

TEST_CASE("M17 meta text is not read as a position", "[m17][gnss]")
{
    LinkSetupFrame lsf;
    int32_t lat = 0;
    int32_t lon = 0;

    lsf.clear();
    lsf.setGnssPosition(48145833, 11541667, GNSS_STATION_HANDHELD);

    streamType_t type = lsf.getType();
    type.fields.encSubType = META_TEXT;
    lsf.setType(type);
    REQUIRE(lsf.getGnssPosition(lat, lon) == false);
}

TEST_CASE("M17 GNSS meta field layout", "[m17][gnss]")
{
    // META starts after destination, source and type: 6 + 6 + 2 bytes
    static constexpr size_t META_OFFSET = 14;

    LinkSetupFrame lsf;
    lsf.clear();
    lsf.setGnssPosition(48145833, 11541667, GNSS_STATION_HANDHELD);

    const uint8_t *meta = lsf.getData() + META_OFFSET;

    // Data source OpenRTX (1), station type handheld (2)
    REQUIRE(meta[0] == 0x12);
    // Valid: coordinates and radius; radius code 7; bearing MSB 0
    REQUIRE(meta[1] == 0x9E);
    // Latitude 48.145833 / 90 * (2^23 - 1) = 0x44795C, big endian
    REQUIRE(meta[3] == 0x44);
    REQUIRE(meta[4] == 0x79);
    REQUIRE(meta[5] == 0x5C);
    // Altitude, speed and the reserved bits stay zero
    for (size_t i = 9; i < 14; i++)
        REQUIRE(meta[i] == 0);
}
