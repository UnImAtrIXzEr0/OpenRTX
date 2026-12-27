/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <cstring>
#include <array>
#include <algorithm>
#include "protocols/M17/Callsign.hpp"
#include "protocols/M17/Datatypes.hpp"

using namespace std;

TEST_CASE("Encode callsign AB1CD", "[m17][callsign]")
{
    const char callsign[] = "AB1CD";
    M17::call_t expected = { 0x00, 0x00, 0x00, 0x9f, 0xdd, 0x51 };

    M17::Callsign test = M17::Callsign(callsign);
    M17::call_t actual = test;
    REQUIRE(equal(begin(actual), end(actual), begin(expected), end(expected)));
}

TEST_CASE("Encode empty callsign", "[m17][callsign]")
{
    const char callsign[] = "";
    M17::call_t expected = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

    M17::Callsign test = M17::Callsign(callsign);
    M17::call_t actual = test;
    REQUIRE(equal(begin(actual), end(actual), begin(expected), end(expected)));
}

TEST_CASE("Decode callsign AB1CD", "[m17][callsign]")
{
    M17::call_t callsign = { 0x00, 0x00, 0x00, 0x9f, 0xdd, 0x51 };

    M17::Callsign test = M17::Callsign(callsign);
    const char expected[] = "AB1CD";
    const char *actual = test;
    REQUIRE(strcmp(expected, actual) == 0);
}

TEST_CASE("Decode all-zero callsign as the default one", "[m17][callsign]")
{
    M17::call_t callsign = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };

    REQUIRE(M17::Callsign(callsign) == M17::Callsign());
    REQUIRE_FALSE(M17::Callsign("DB2OE") == M17::Callsign());
}

TEST_CASE("Tell reflectors from other callsigns", "[m17][callsign]")
{
    // As received: encoded, then decoded
    M17::call_t encoded = M17::Callsign("M17-D22 C");
    REQUIRE(M17::Callsign(encoded).isReflector());
    REQUIRE_FALSE(M17::Callsign(encoded).isSpecial());

    for (const char *call : { "DB2OE", "ALL", "ECHO", "INFO", "UNLINK", "M17",
                              "M17AB", "DB2OE-M17", "" })
        REQUIRE_FALSE(M17::Callsign(call).isReflector());
}
