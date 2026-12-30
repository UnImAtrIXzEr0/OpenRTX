/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Saved message inbox (core/messages.c) on a simulated SPI flash, used by a
 * host tool in a mode without messages: the inbox is loaded for it, a
 * deletion is saved and the memory is released again.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>
#include "rtx_packet_stub.h"

extern "C" {
#include "core/messages.h"
#include "core/nvmem_access.h"
#include "interfaces/delays.h"
}

static const uint8_t MODE_FM = 1;
static const uint8_t MODE_MSG = 3;
static const uint32_t BASE = 0xFA5000;
static const uint32_t SIZE = 0x4000;

static std::vector<uint8_t> flash(SIZE, 0xFF);
static long long now = 0;

extern "C" {
long long getTick()
{
    return now;
}

int nvm_read(const uint32_t, const uint32_t, uint32_t offset, void *data,
             size_t len)
{
    REQUIRE(offset >= BASE);
    REQUIRE((offset + len) <= (BASE + SIZE));
    memcpy(data, &flash[offset - BASE], len);
    return 0;
}

int nvm_write(const uint32_t, const uint32_t, uint32_t offset, const void *data,
              size_t len)
{
    REQUIRE(offset >= BASE);
    REQUIRE((offset + len) <= (BASE + SIZE));
    const uint8_t *src = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < len; i++)
        flash[offset - BASE + i] &= src[i];
    return 0;
}

int nvm_erase(const uint32_t, const uint32_t, uint32_t offset, size_t size)
{
    REQUIRE(offset >= BASE);
    REQUIRE((offset + size) <= (BASE + SIZE));
    memset(&flash[offset - BASE], 0xFF, size);
    return 0;
}

static int noRx(const struct pktDesc *)
{
    return 0;
}

static int noTx(const struct message *, struct pktDesc *)
{
    return -1;
}
}

static const struct messageSrc src = { noRx, noTx, nullptr, "Test", MODE_MSG };

static void release()
{
    struct pktDesc *desc = rtxStub_rxDesc();
    if ((desc != nullptr) && (desc->status == PKT_STATUS_SUBMITTED))
        desc->status = PKT_STATUS_ERROR;
}

/* Three saved messages, one of them unread, and the radio changed to FM */
static void savedInbox()
{
    std::fill(flash.begin(), flash.end(), 0xFF);
    now = 1000;
    rtxStub_reset();
    messages_init();
    REQUIRE(messages_registerSource(&src) == 0);
    messages_task(MODE_MSG);

    for (const char *text : { "one", "two", "three" }) {
        struct message msg = {};
        msg.body = text;
        msg.bodyLen = strlen(text);
        msg.mode = MODE_MSG;
        msg.unread = (strcmp(text, "three") == 0) ? 1 : 0;
        REQUIRE(messages_store(&msg) > 0);
    }

    messages_task(MODE_FM); // The receive slot is still busy
    release();
    messages_task(MODE_FM);
    REQUIRE_FALSE(messages_isLoaded());
    REQUIRE(messages_count() == 0);
}

TEST_CASE("messages store: loaded for a host tool in FM", "[messages]")
{
    savedInbox();
    size_t rx = rtxStub_rxSubmissions();

    REQUIRE(messages_hold());
    REQUIRE_FALSE(messages_isLoaded());
    REQUIRE(messages_task(MODE_FM) == 0); // Restored ones are no arrivals
    REQUIRE(messages_isLoaded());
    REQUIRE(messages_count() == 3);
    REQUIRE(messages_countUnread() == 1);
    REQUIRE(messages_noticeSequence() == 0);
    REQUIRE_FALSE(messages_canCompose(MODE_FM));
    REQUIRE(rtxStub_rxSubmissions() == rx); // Nothing received in FM

    // Same numbers as long as the host keeps asking
    uint32_t seq = messages_get(0)->sequence;
    for (int i = 0; i < 10; i++) {
        now += 50000;
        REQUIRE(messages_hold());
        messages_task(MODE_FM);
        REQUIRE(messages_get(0)->sequence == seq);
    }

    // Released a minute after the last request
    now += 60000;
    messages_task(MODE_FM);
    REQUIRE(messages_isLoaded());
    now += 1;
    messages_task(MODE_FM);
    REQUIRE_FALSE(messages_isLoaded());
    now += 1000;
    messages_task(MODE_FM);
    REQUIRE_FALSE(messages_isLoaded());
}

TEST_CASE("messages store: deleted in FM stays deleted", "[messages]")
{
    bool released = GENERATE(false, true);
    savedInbox();

    REQUIRE(messages_hold());
    messages_task(MODE_FM);
    REQUIRE(std::string(messages_get(1)->body) == "two");
    REQUIRE(messages_delete(1) == 0);

    now += released ? 60001 : 3001; // Release, or save after the change
    messages_task(MODE_FM);
    REQUIRE(messages_isLoaded() != released);

    // Power cycle
    messages_init();
    rtxStub_reset();
    REQUIRE(messages_registerSource(&src) == 0);
    messages_task(MODE_MSG);
    REQUIRE(messages_count() == 2);
    REQUIRE(std::string(messages_get(0)->body) == "three");
    REQUIRE(std::string(messages_get(1)->body) == "one");
    release();
}

TEST_CASE("messages store: changing to the message mode goes on", "[messages]")
{
    savedInbox();
    REQUIRE(messages_hold());
    messages_task(MODE_FM);
    uint32_t seq = messages_get(0)->sequence;
    size_t rx = rtxStub_rxSubmissions();

    messages_task(MODE_MSG);
    REQUIRE(messages_canCompose(MODE_MSG));
    REQUIRE(messages_get(0)->sequence == seq);
    REQUIRE(rtxStub_rxSubmissions() == (rx + 1));

    // Not released there, whatever the time
    now += 100000;
    messages_task(MODE_MSG);
    REQUIRE(messages_count() == 3);

    // And back: the host is gone, so it is released
    release();
    messages_task(MODE_FM);
    REQUIRE_FALSE(messages_isLoaded());
}

TEST_CASE("messages store: a change is saved at power off", "[messages]")
{
    savedInbox();
    messages_task(MODE_MSG);
    REQUIRE(messages_delete(1) == 0);

    // At once, and the rtx stage still holds the receive slot
    REQUIRE(rtxStub_rxDesc()->status == PKT_STATUS_SUBMITTED);
    messages_terminate();
    release();

    messages_init();
    rtxStub_reset();
    REQUIRE(messages_registerSource(&src) == 0);
    messages_task(MODE_MSG);
    REQUIRE(messages_count() == 2);
    REQUIRE(std::string(messages_get(0)->body) == "three");
    REQUIRE(std::string(messages_get(1)->body) == "one");
    release();
}
