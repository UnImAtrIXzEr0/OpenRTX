/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * The VFO is stored in slices, and only those that changed are written.
 */

#include <catch2/catch_test_macros.hpp>
#include <cerrno>
#include <cstring>

extern "C" {
#include "core/cps.h"
#include "core/crc.h"
#include "core/nvmem_access.h"
#include "core/vfo.h"
}

static uint8_t memory[512];
static int writes = 0;
static bool readFails = false;

static const struct nvmInfo info = { 1, 1, 1000, NVM_WRITE | NVM_ERASE };

extern "C" {
int nvm_read(const uint32_t, const uint32_t, uint32_t offset, void *data,
             size_t len)
{
    if (readFails)
        return -EIO;

    memcpy(data, memory + offset, len);
    return 0;
}

int nvm_write(const uint32_t, const uint32_t, uint32_t offset, const void *data,
              size_t len)
{
    memcpy(memory + offset, data, len);
    writes++;
    return 0;
}

int nvm_erasePartition(const uint32_t, const uint32_t)
{
    memset(memory, 0xFF, sizeof(memory));
    return 0;
}

const struct nvmInfo *nvm_getDevInfo(const uint32_t)
{
    return &info;
}

channel_t cps_getDefaultChannel()
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.rx_frequency = 430000000;
    return ch;
}
}

/** Frequency found at the next start of the radio */
static freq_t storedFrequency()
{
    channel_t ch;
    REQUIRE(vfo_load(&ch) == 0);
    return ch.rx_frequency;
}

/** Start with an empty memory, then store and read back a first VFO */
static channel_t firstStart(const freq_t freq)
{
    channel_t ch;
    memset(memory, 0xFF, sizeof(memory));
    readFails = false;
    vfo_init(0, 0);
    REQUIRE(vfo_load(&ch) < 0);

    ch.rx_frequency = freq;
    REQUIRE(vfo_save(&ch) == 0);
    REQUIRE(storedFrequency() == freq);
    writes = 0;
    return ch;
}

TEST_CASE("VFO changed and set back is stored", "[vfo]")
{
    channel_t ch = firstStart(433500000);

    ch.rx_frequency = 145000000;
    REQUIRE(vfo_save(&ch) == 0);
    ch.rx_frequency = 433500000;
    REQUIRE(vfo_save(&ch) == 0);

    REQUIRE(storedFrequency() == 433500000);
}

TEST_CASE("Every change of the VFO frequency is stored", "[vfo]")
{
    // More steps than values of the 8 bit checksum of a slice: some of these
    // changes keep it
    channel_t ch = firstStart(144000000);
    const channel_t first = ch;
    int wrong = 0;

    for (int i = 1; i < 2000; i++) {
        REQUIRE(vfo_save(&first) == 0);
        ch.rx_frequency = 144000000 + (i * 12500);
        REQUIRE(vfo_save(&ch) == 0);
        if (storedFrequency() != ch.rx_frequency)
            wrong++;
    }

    REQUIRE(wrong == 0);
}

TEST_CASE("Only the changed part of the VFO is written", "[vfo]")
{
    channel_t ch = firstStart(433500000);

    REQUIRE(vfo_save(&ch) == 0);
    REQUIRE(writes == 0);

    ch.rx_frequency = 433512500;
    REQUIRE(vfo_save(&ch) == 0);
    REQUIRE(writes >= 1);
    REQUIRE(writes <= 2);
}

TEST_CASE("VFO is written when the memory cannot be read", "[vfo]")
{
    channel_t ch = firstStart(433500000);

    readFails = true;
    ch.rx_frequency = 145000000;
    REQUIRE(vfo_save(&ch) == 0);
    readFails = false;

    REQUIRE(storedFrequency() == 145000000);
}
