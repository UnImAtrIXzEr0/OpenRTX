/*
 * SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "core/position.h"

// Positions in micro degrees
static constexpr int32_t MUNICH_LAT = 48137154;
static constexpr int32_t MUNICH_LON = 11576124;
static constexpr int32_t BERLIN_LAT = 52520008;
static constexpr int32_t BERLIN_LON = 13404954;

static bool near(int64_t value, int64_t expected, int64_t tolerance)
{
    return std::llabs(value - expected) <= tolerance;
}

TEST_CASE("Locator to coordinates", "[position]")
{
    int32_t lat = 0;
    int32_t lon = 0;

    // JO31: 51-52 N, 6-8 E, centre 51.5 N 7 E
    REQUIRE(position_fromLocator("JO31", &lat, &lon) == 0);
    REQUIRE(lat == 51500000);
    REQUIRE(lon == 7000000);

    // JN58SD, Munich: 48.125-48.1667 N, 11.5-11.5833 E
    REQUIRE(position_fromLocator("jn58sd", &lat, &lon) == 0);
    REQUIRE(near(lat, 48145833, 1));
    REQUIRE(near(lon, 11541667, 1));

    // Eight characters, centre of the extended square
    REQUIRE(position_fromLocator("JN58SD00", &lat, &lon) == 0);
    REQUIRE(near(lat, 48127083, 1));
    REQUIRE(near(lon, 11504167, 1));

    // South-west corner of the grid
    REQUIRE(position_fromLocator("AA00AA", &lat, &lon) == 0);
    REQUIRE(near(lat, -89979167, 1));
    REQUIRE(near(lon, -179958333, 1));
}

TEST_CASE("Invalid locators are rejected", "[position]")
{
    int32_t lat = 0;
    int32_t lon = 0;

    REQUIRE(position_fromLocator("", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("JO3", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("JO31N", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("SO31", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("JOA1", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("JO31NZ", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("JO31NK0A", &lat, &lon) == -EINVAL);
    REQUIRE(position_fromLocator("JO31NK001", &lat, &lon) == -EINVAL);
}

TEST_CASE("Coordinates to locator", "[position]")
{
    char loc[8];

    position_toLocator(MUNICH_LAT, MUNICH_LON, loc, sizeof(loc));
    REQUIRE(std::string(loc) == "JN58SD");

    position_toLocator(BERLIN_LAT, BERLIN_LON, loc, sizeof(loc));
    REQUIRE(std::string(loc) == "JO62QM");

    // Sydney, south and east
    position_toLocator(-33868820, 151209290, loc, sizeof(loc));
    REQUIRE(std::string(loc) == "QF56OD");

    // New York, north and west
    position_toLocator(40712776, -74005974, loc, sizeof(loc));
    REQUIRE(std::string(loc) == "FN20XR");
}

TEST_CASE("Locator round trip", "[position]")
{
    int32_t lat = 0;
    int32_t lon = 0;
    char loc[8];

    REQUIRE(position_fromLocator("JO31NK", &lat, &lon) == 0);
    position_toLocator(lat, lon, loc, sizeof(loc));
    REQUIRE(std::string(loc) == "JO31NK");
}

TEST_CASE("Distance between positions", "[position]")
{
    // Munich - Berlin, about 504 km
    uint32_t d = position_distance(MUNICH_LAT, MUNICH_LON, BERLIN_LAT,
                                   BERLIN_LON);
    REQUIRE(near(d, 504000, 2000));

    // Same point
    REQUIRE(position_distance(MUNICH_LAT, MUNICH_LON, MUNICH_LAT, MUNICH_LON)
            == 0);

    // 0.01 degrees of latitude, about 1112 m
    d = position_distance(MUNICH_LAT, MUNICH_LON, MUNICH_LAT + 10000,
                          MUNICH_LON);
    REQUIRE(near(d, 1112, 5));
}

TEST_CASE("Bearing between positions", "[position]")
{
    // Munich to Berlin is about 15 degrees, north north east
    uint16_t b = position_bearing(MUNICH_LAT, MUNICH_LON, BERLIN_LAT,
                                  BERLIN_LON);
    REQUIRE(near(b, 15, 2));

    // Due east and due west along the equator
    REQUIRE(position_bearing(0, 0, 0, 1000000) == 90);
    REQUIRE(position_bearing(0, 0, 0, -1000000) == 270);
    REQUIRE(position_bearing(0, 0, -1000000, 0) == 180);
}

TEST_CASE("Compass points", "[position]")
{
    REQUIRE(std::string(position_compassPoint(0)) == "N");
    REQUIRE(std::string(position_compassPoint(22)) == "N");
    REQUIRE(std::string(position_compassPoint(23)) == "NE");
    REQUIRE(std::string(position_compassPoint(90)) == "E");
    REQUIRE(std::string(position_compassPoint(200)) == "S");
    REQUIRE(std::string(position_compassPoint(337)) == "NW");
    REQUIRE(std::string(position_compassPoint(338)) == "N");
    REQUIRE(std::string(position_compassPoint(359)) == "N");
}
