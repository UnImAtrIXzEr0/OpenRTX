/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * M17 Last Heard log (core/lastheard.c) on a simulated SPI flash: records
 * survive a restart, the ring buffer drops whole sectors of the oldest
 * transmissions, a record cut by a power loss is skipped.
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
#include "core/datetime.h"
#include "core/lastheard.h"
#include "core/nvmem_access.h"
}

static const uint32_t BASE = CONFIG_LASTHEARD_ADDR;
static const uint32_t SIZE = LASTHEARD_SECTORS * LASTHEARD_SECTOR_SIZE;

static std::vector<uint8_t> flash(SIZE, 0xFF);
static size_t cutWrite = SIZE; // Bytes the next write programs
static unsigned int erases = 0;
static bool powerGone = false; // Set by a cut write, flash ops do nothing

extern "C" int nvm_read(const uint32_t idx, const uint32_t part,
                        uint32_t offset, void *data, size_t len)
{
    REQUIRE(idx == 0);
    REQUIRE(part == 0);
    REQUIRE(offset >= BASE);
    REQUIRE((offset + len) <= (BASE + SIZE));

    memcpy(data, &flash[offset - BASE], len);
    return 0;
}

extern "C" int nvm_write(const uint32_t idx, const uint32_t part,
                         uint32_t offset, const void *data, size_t len)
{
    REQUIRE(idx == 0);
    REQUIRE(part == 0);
    REQUIRE(offset >= BASE);
    REQUIRE((offset + len) <= (BASE + SIZE));

    if (powerGone)
        return 0;

    const uint8_t *src = static_cast<const uint8_t *>(data);
    size_t n = (len < cutWrite) ? len : cutWrite;
    powerGone = (n < len);
    for (size_t i = 0; i < n; i++)
        flash[offset - BASE + i] &= src[i]; // NOR flash: 1 -> 0 only

    cutWrite = SIZE;
    return 0;
}

extern "C" int nvm_erase(const uint32_t idx, const uint32_t part,
                         uint32_t offset, size_t size)
{
    REQUIRE(idx == 0);
    REQUIRE(part == 0);
    REQUIRE((offset % LASTHEARD_SECTOR_SIZE) == 0);
    REQUIRE(size == LASTHEARD_SECTOR_SIZE);

    if (powerGone)
        return 0;

    memset(&flash[offset - BASE], 0xFF, size);
    erases++;
    return 0;
}

static datetime_t noTime()
{
    datetime_t t;
    memset(&t, 0, sizeof(t));
    return t;
}

// One transmission of a station, 'len' ms long, then the gap that ends it
static long long transmit(const char *call, long long now, long long len,
                          int32_t rssi = -90)
{
    struct lastheardRx rx = {};
    rx.receiving = true;
    rx.src = call;
    rx.dst = "ALL";
    rx.refl = "M17-M17 C";
    rx.link = "DB0ABC";
    rx.rssi = rssi;

    for (long long t = 0; t <= len; t += 100)
        lastheard_update(&rx, now + t, noTime(), false);

    rx.receiving = false;
    lastheard_update(&rx, now + len + 2100, noTime(), false);
    return now + len + 3000;
}

static void reset()
{
    std::fill(flash.begin(), flash.end(), 0xFF);
    cutWrite = SIZE;
    powerGone = false;
    erases = 0;
    lastheard_init();
}

TEST_CASE("Last Heard callsign encoding", "[lastheard]")
{
    const char *calls[] = { "DB2OE", "M17-M17 C", "ALL", "W2YQ/P", "" };

    for (const char *call : calls) {
        uint8_t enc[6];
        char dec[LASTHEARD_CALL_LEN];
        lastheard_encodeCall(call, enc);
        lastheard_decodeCall(enc, dec);
        REQUIRE(strcmp(dec, call) == 0);
    }

    // M17 spec example: "AB1CD" = 0x00 00 00 9F DD 51
    uint8_t enc[6];
    lastheard_encodeCall("AB1CD", enc);
    const uint8_t expected[6] = { 0x00, 0x00, 0x00, 0x9F, 0xDD, 0x51 };
    REQUIRE(memcmp(enc, expected, 6) == 0);
}

TEST_CASE("Seconds since 2000 and back", "[lastheard][datetime]")
{
    datetime_t t = noTime();
    t.year = 26;
    t.month = 12;
    t.date = 18;
    t.hour = 13;
    t.minute = 47;
    t.second = 5;

    uint32_t s = datetime_toSeconds(t);
    REQUIRE(s == 850916825UL); // 2026-12-18 13:47:05 UTC - 946684800

    datetime_t back = datetime_fromSeconds(s);
    REQUIRE(back.year == 26);
    REQUIRE(back.month == 12);
    REQUIRE(back.date == 18);
    REQUIRE(back.hour == 13);
    REQUIRE(back.minute == 47);
    REQUIRE(back.second == 5);

    t.year = 24; // Leap day
    t.month = 2;
    t.date = 29;
    back = datetime_fromSeconds(datetime_toSeconds(t));
    REQUIRE(back.month == 2);
    REQUIRE(back.date == 29);
}

TEST_CASE("Last Heard log survives a restart", "[lastheard]")
{
    reset();
    REQUIRE(lastheard_stationCount() == 0);
    REQUIRE(lastheard_session() == 1);

    long long now = 1000;
    now = transmit("DB2OE", now, 5000, -80);
    now = transmit("W2YQ", now, 1200);
    now = transmit("DB2OE", now, 300);

    REQUIRE(lastheard_stationCount() == 2);

    lastheard_init(); // Power cycle
    REQUIRE(lastheard_session() == 2);
    REQUIRE(lastheard_stationCount() == 2);

    struct lastheardEntry e;
    uint16_t count;
    bool live;
    REQUIRE(lastheard_station(0, &e, &count, &live) == 0);
    REQUIRE(strcmp(e.src, "DB2OE") == 0);
    REQUIRE(strcmp(e.dst, "ALL") == 0);
    REQUIRE(strcmp(e.refl, "M17-M17 C") == 0);
    REQUIRE(strcmp(e.link, "DB0ABC") == 0);
    REQUIRE(count == 2);
    REQUIRE(live == false);
    REQUIRE(e.duration == 3);
    REQUIRE(e.session == 1);

    REQUIRE(lastheard_station(1, &e, &count, &live) == 0);
    REQUIRE(strcmp(e.src, "W2YQ") == 0);
    REQUIRE(count == 1);
    REQUIRE(e.duration == 12);
    REQUIRE(e.rssi == -90);

    // Age only known in the same session when there was no valid time
    uint32_t age;
    REQUIRE(lastheard_age(0, 0, noTime(), false, &age) < 0);
}

TEST_CASE("Last Heard transmission in progress is listed", "[lastheard]")
{
    reset();
    struct lastheardRx rx = {};
    rx.receiving = true;
    rx.src = "DL1ABC";
    rx.dst = "DB2OE";
    rx.rssi = -100;
    rx.posValid = true;
    rx.lat = 52000000;
    rx.lon = 13000000;

    lastheard_update(&rx, 100, noTime(), false);
    lastheard_update(&rx, 900, noTime(), false);

    struct lastheardEntry e;
    bool live;
    REQUIRE(lastheard_stationCount() == 1);
    REQUIRE(lastheard_station(0, &e, nullptr, &live) == 0);
    REQUIRE(live);
    REQUIRE(e.duration == 8);
    REQUIRE((e.flags & LASTHEARD_POS_VALID) != 0);

    lastheard_terminate();
    lastheard_init();
    REQUIRE(lastheard_station(0, &e, nullptr, &live) == 0);
    REQUIRE(live == false);
    REQUIRE(strcmp(e.src, "DL1ABC") == 0);
    REQUIRE(e.lat == 52000000);
}

TEST_CASE("Last Heard keeps the time when it is valid", "[lastheard]")
{
    reset();
    datetime_t t = noTime();
    t.year = 26;
    t.month = 12;
    t.date = 18;
    t.hour = 12;

    struct lastheardRx rx = {};
    rx.receiving = true;
    rx.src = "DB2OE";
    lastheard_update(&rx, 0, t, true);
    lastheard_terminate();
    lastheard_init();

    struct lastheardEntry e;
    REQUIRE(lastheard_station(0, &e, nullptr, nullptr) == 0);
    REQUIRE((e.flags & LASTHEARD_TIME_VALID) != 0);
    REQUIRE(e.time == datetime_toSeconds(t));

    uint32_t age;
    t.minute = 5;
    REQUIRE(lastheard_age(0, 0, t, true, &age) == 0);
    REQUIRE(age == 300);
    REQUIRE(lastheard_age(0, 0, t, false, &age) < 0);
}

// Reception from t = from to t = to, every 100 ms
static void receive(const char *src, const char *link, long long from,
                    long long to)
{
    struct lastheardRx rx = {};
    rx.receiving = true;
    rx.src = src;
    rx.dst = "ALL";
    rx.link = link;
    rx.rssi = -90;
    for (long long t = from; t <= to; t += 100)
        lastheard_update(&rx, t, noTime(), false);
}

static void requireStation(uint8_t index, const char *call, uint16_t count,
                           uint16_t duration)
{
    struct lastheardEntry e;
    uint16_t n;
    REQUIRE(lastheard_station(index, &e, &n, nullptr) == 0);
    CHECK(std::string(e.src) == call);
    CHECK(n == count);
    CHECK(e.duration == duration);
}

TEST_CASE("Last Heard joins repeater and relayed station", "[lastheard]")
{
    reset();

    SECTION("Station named after 1.7 s")
    {
        receive("DB0WIZ", "", 0, 1700);
        receive("DD5XL", "DB0WIZ", 1800, 6200);
        lastheard_terminate();
        lastheard_init();
        REQUIRE(lastheard_stationCount() == 1);
        requireStation(0, "DD5XL", 1, 62);
    }

    SECTION("Earlier transmissions of both stay in the list")
    {
        receive("DD5XL", "", 0, 1000);
        receive("DB0WIZ", "", 1100, 11100); // The repeater itself
        lastheard_terminate();
        receive("DB0WIZ", "", 20000, 21000);
        receive("DD5XL", "DB0WIZ", 21100, 22000);
        REQUIRE(lastheard_stationCount() == 2);
        requireStation(0, "DD5XL", 2, 20);
        requireStation(1, "DB0WIZ", 1, 100);
    }

    SECTION("Lock lost in the middle")
    {
        receive("DD5XL", "DB0WIZ", 0, 3000);
        receive("DB0WIZ", "", 3500, 5200);
        receive("DD5XL", "DB0WIZ", 5300, 7000);
        lastheard_terminate();
        REQUIRE(lastheard_stationCount() == 1);
        requireStation(0, "DD5XL", 1, 70);
    }

    SECTION("Another station through the same repeater")
    {
        receive("DD5XL", "DB0WIZ", 0, 3000);
        receive("DB0WIZ", "", 3500, 5200);
        receive("W2YQ", "DB0WIZ", 5300, 7000);
        lastheard_terminate();
        REQUIRE(lastheard_stationCount() == 2);
        requireStation(0, "W2YQ", 1, 17);
        requireStation(1, "DD5XL", 1, 30);
    }

    SECTION("The repeater itself after a station")
    {
        receive("DD5XL", "DB0WIZ", 0, 3000);
        receive("DB0WIZ", "", 3500, 12000);
        lastheard_terminate();
        REQUIRE(lastheard_stationCount() == 2);
        requireStation(0, "DB0WIZ", 1, 45); // From 4.5 s after the station
        requireStation(1, "DD5XL", 1, 30);
    }

    SECTION("Another repeater is another transmission")
    {
        receive("DB0ABC", "", 0, 1000);
        receive("DD5XL", "DB0WIZ", 1100, 2000);
        lastheard_terminate();
        REQUIRE(lastheard_stationCount() == 2);
    }
}

TEST_CASE("Last Heard ring buffer drops the oldest sector", "[lastheard]")
{
    reset();
    long long now = 0;
    char call[LASTHEARD_CALL_LEN];

    for (int i = 0; i < (LASTHEARD_SLOTS + 10); i++) {
        snprintf(call, sizeof(call), "N%dX", i % 50);
        now = transmit(call, now, 100);
    }

    // Every sector erased once at the start, then once more per wrap
    REQUIRE(erases == (LASTHEARD_SECTORS + 1));

    lastheard_init();
    REQUIRE(lastheard_stationCount() == 50);

    // Newest first
    struct lastheardEntry e;
    uint16_t count;
    REQUIRE(lastheard_station(0, &e, &count, nullptr) == 0);
    snprintf(call, sizeof(call), "N%dX", (LASTHEARD_SLOTS + 9) % 50);
    REQUIRE(strcmp(e.src, call) == 0);

    // 10 records in the newest sector + 3 full sectors
    uint32_t total = 0;
    for (uint8_t i = 0; i < lastheard_stationCount(); i++) {
        REQUIRE(lastheard_station(i, &e, &count, nullptr) == 0);
        total += count;
    }
    REQUIRE(total == (10 + 3 * LASTHEARD_PER_SECTOR));
}

TEST_CASE("Last Heard record cut by a power loss is skipped", "[lastheard]")
{
    reset();
    long long now = 0;
    now = transmit("DB2OE", now, 1000);

    cutWrite = 20; // Power lost in the middle of the next record
    now = transmit("W2YQ", now, 1000);
    REQUIRE(powerGone);

    powerGone = false; // Power back on
    lastheard_init();
    REQUIRE(lastheard_stationCount() == 1);

    // The next record goes after the cut one
    now = transmit("DL1ABC", now, 1000);
    lastheard_init();
    REQUIRE(lastheard_stationCount() == 2);

    struct lastheardEntry e;
    REQUIRE(lastheard_station(0, &e, nullptr, nullptr) == 0);
    REQUIRE(strcmp(e.src, "DL1ABC") == 0);
    REQUIRE(lastheard_station(1, &e, nullptr, nullptr) == 0);
    REQUIRE(strcmp(e.src, "DB2OE") == 0);
}

TEST_CASE("Last Heard ignores old data in its flash area", "[lastheard]")
{
    reset();

    // A record that is valid except for the sector header
    long long now = transmit("DB2OE", 0, 1000);
    for (size_t i = 0; i < 4; i++)
        flash[i] = 0x00;
    lastheard_init();
    REQUIRE(lastheard_stationCount() == 0);

    // The sector is taken over again on the next record
    now = transmit("W2YQ", now, 1000);
    lastheard_init();
    REQUIRE(lastheard_stationCount() == 1);
}
