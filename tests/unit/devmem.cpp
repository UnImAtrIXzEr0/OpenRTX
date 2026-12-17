/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Device memory (core/devmem.c) on a simulated SPI flash, with the power
 * lost at every flash operation of a slot change: after devmem_init(), each
 * slot must hold either its old or its new content, and the other slots
 * must be untouched.
 */

#include <catch2/catch_test_macros.hpp>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <vector>

extern "C" {
#include "core/devmem.h"
#include "core/nvmem_access.h"
}

static const uint32_t BASE = 0xFA0000;
static const uint32_t SIZE = 0x10000;

static std::vector<uint8_t> flash(SIZE, 0xFF);

/*
 * Power loss simulation: opsLeft flash program/erase operations complete,
 * the next one is cut after cutLen bytes and every following one does
 * nothing, as with the power gone. A negative opsLeft never cuts.
 */
static int opsLeft = -1;
static size_t cutLen = 0;
static bool powerGone = false;
static unsigned int opsDone = 0;

static bool startOp()
{
    if (powerGone)
        return false;

    opsDone++;
    if (opsLeft < 0)
        return true;

    if (opsLeft == 0) {
        powerGone = true;
        return false;
    }

    opsLeft--;
    return true;
}

static void powerOn()
{
    opsLeft = -1;
    powerGone = false;
}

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

    bool cut = !startOp();
    if (cut && (opsLeft != 0 || cutLen == 0))
        return 0;

    size_t n = len;
    if (cut)
        n = (cutLen < len) ? cutLen : len;

    // Programming only clears bits
    const uint8_t *src = (const uint8_t *)data;
    for (size_t i = 0; i < n; i++)
        flash[offset - BASE + i] &= src[i];

    if (cut)
        cutLen = 0;

    return 0;
}

extern "C" int nvm_erase(const uint32_t idx, const uint32_t part,
                         uint32_t offset, size_t size)
{
    REQUIRE(idx == 0);
    REQUIRE(part == 0);
    REQUIRE((offset % 4096) == 0);
    REQUIRE((size % 4096) == 0);
    REQUIRE(offset >= BASE);
    REQUIRE((offset + size) <= (BASE + SIZE));

    bool cut = !startOp();
    if (cut && (opsLeft != 0 || cutLen == 0))
        return 0;

    size_t n = size;
    if (cut)
        n = (cutLen < size) ? cutLen : size;

    // A cut erase leaves part of the sector erased, the rest scrambled
    for (size_t i = 0; i < size; i++) {
        if (i < n)
            flash[offset - BASE + i] = 0xFF;
        else if (cut)
            flash[offset - BASE + i] ^= 0x5A;
    }

    if (cut)
        cutLen = 0;

    return 0;
}

static channel_t makeChannel(unsigned int id)
{
    channel_t ch;
    memset(&ch, 0, sizeof(ch));
    ch.mode = 1;
    ch.rx_frequency = 430000000 + id * 12500;
    ch.tx_frequency = ch.rx_frequency;
    snprintf(ch.name, sizeof(ch.name), "CH %u", id);
    return ch;
}

static bool sameChannel(const channel_t &a, const channel_t &b)
{
    return memcmp(&a, &b, sizeof(channel_t)) == 0;
}

/*
 * Fill the device memory: slot i holds makeChannel(i), except every 7th
 * slot which is left empty.
 */
static void fill()
{
    std::fill(flash.begin(), flash.end(), 0xFF);
    powerOn();
    for (unsigned int i = 0; i < DEVMEM_SLOTS; i++) {
        if ((i % 7) == 6)
            continue;
        channel_t ch = makeChannel(i);
        REQUIRE(devmem_write(i, &ch) == 0);
    }
}

/*
 * Check all slots: the changed one holds the old or the new content, all
 * others their content from fill().
 */
static void checkSlots(uint16_t changed, const channel_t *newCh)
{
    for (unsigned int i = 0; i < DEVMEM_SLOTS; i++) {
        channel_t ch;
        int ret = devmem_read(i, &ch);
        REQUIRE(ret >= 0);

        bool wasEmpty = ((i % 7) == 6);
        channel_t old = makeChannel(i);
        bool isOld = wasEmpty ? (ret == 1) :
                                ((ret == 0) && sameChannel(ch, old));

        if (i != changed) {
            INFO("slot " << i);
            REQUIRE(isOld);
            continue;
        }

        bool isNew = (newCh == nullptr) ?
                         (ret == 1) :
                         ((ret == 0) && sameChannel(ch, *newCh));
        INFO("changed slot " << i);
        REQUIRE((isOld || isNew));
    }
}

TEST_CASE("devmem: slots read back, change and clear", "[core][devmem]")
{
    fill();
    REQUIRE(devmem_init() == 0);
    checkSlots(0xFFFF, nullptr);

    channel_t ch = makeChannel(100);
    REQUIRE(devmem_write(3, &ch) == 0);
    checkSlots(3, &ch);

    channel_t rd;
    REQUIRE(devmem_read(3, &rd) == 0);
    REQUIRE(sameChannel(rd, ch));

    REQUIRE(devmem_write(3, nullptr) == 0);
    REQUIRE(devmem_read(3, &rd) == 1);

    // The journal is left erased
    for (uint32_t i = 0xF000; i < SIZE; i++)
        REQUIRE(flash[i] == 0xFF);

    REQUIRE(devmem_write(DEVMEM_SLOTS, &ch) == -EINVAL);
}

TEST_CASE("devmem: records stay where qRTX expects them", "[core][devmem]")
{
    std::fill(flash.begin(), flash.end(), 0xFF);
    powerOn();
    channel_t ch = makeChannel(1);
    REQUIRE(devmem_write(25, &ch) == 0);
    // Slot 25 is the first one of the second sector, magic "DM" first
    REQUIRE(flash[0x1000] == 0x44);
    REQUIRE(flash[0x1001] == 0x4D);
    REQUIRE(memcmp(&flash[0x1004], &ch, sizeof(ch)) == 0);
}

static void powerCutTest(uint16_t slot, const channel_t *newCh)
{
    // Count the flash operations of an undisturbed change
    fill();
    opsDone = 0;
    REQUIRE(devmem_write(slot, newCh) == 0);
    const unsigned int total = opsDone;
    REQUIRE(total > 0);

    const size_t cuts[] = { 0, 1, 2048, 4095 };
    for (unsigned int op = 0; op <= total; op++) {
        for (size_t cut : cuts) {
            INFO("cut at operation " << op << " after " << cut << " bytes");
            fill();
            opsLeft = op;
            cutLen = cut;
            devmem_write(slot, newCh);

            // Power on again, possibly with a second loss during recovery
            powerOn();
            REQUIRE(devmem_init() >= 0);
            checkSlots(slot, newCh);
            REQUIRE(devmem_init() == 0);

            // Still usable afterwards
            channel_t other = makeChannel(200);
            REQUIRE(devmem_write(slot, &other) == 0);
            checkSlots(slot, &other);
        }
    }
}

TEST_CASE("devmem: power loss while changing a slot", "[core][devmem]")
{
    channel_t ch = makeChannel(100);
    powerCutTest(3, &ch);
    powerCutTest(30, &ch);
    powerCutTest(63, &ch);
}

TEST_CASE("devmem: power loss while clearing a slot", "[core][devmem]")
{
    powerCutTest(10, nullptr);
}

TEST_CASE("devmem: power loss while saving to a free slot", "[core][devmem]")
{
    channel_t ch = makeChannel(100);
    powerCutTest(6, &ch);
}

TEST_CASE("devmem: power loss during the recovery itself", "[core][devmem]")
{
    channel_t ch = makeChannel(100);

    fill();
    opsDone = 0;
    REQUIRE(devmem_write(4, &ch) == 0);
    const unsigned int total = opsDone;

    for (unsigned int op = 0; op <= total; op++) {
        for (unsigned int op2 = 0; op2 < 6; op2++) {
            INFO("cut at " << op << ", recovery cut at " << op2);
            fill();
            opsLeft = op;
            cutLen = 2048;
            devmem_write(4, &ch);

            powerOn();
            opsLeft = op2;
            cutLen = 100;
            devmem_init();

            powerOn();
            REQUIRE(devmem_init() >= 0);
            checkSlots(4, &ch);
        }
    }
}
