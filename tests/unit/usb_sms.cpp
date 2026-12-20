/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * M17 SMS sent by a host tool over USB (core/usb_sms.c), with a simulated
 * inbox: text in hex parts, checks, hand-over in the UI task and the
 * following of the transmission.
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <string>

extern "C" {
#include "core/usb_sms.h"
#include "core/messages.h"
#include "core/state.h"
}

state_t state;
pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;

static struct message sent;
static char sentBody[MSG_BODY_MAX_LEN];
static int sendResult = 0;
static int sendCalls = 0;
static bool composable = true;
static bool haveEntry = false;

extern "C" {
bool messages_canCompose(uint8_t mode)
{
    return composable && (mode == OPMODE_M17);
}

const char *messages_broadcastAddr(uint8_t mode)
{
    (void)mode;
    return "ALL";
}

int messages_send(const struct message *msg)
{
    sendCalls++;
    if (sendResult != 0)
        return sendResult;

    sent = *msg;
    memcpy(sentBody, msg->body, msg->bodyLen);
    sentBody[msg->bodyLen] = '\0';
    sent.body = sentBody;
    sent.sequence = 42;
    sent.direction = MSG_DIR_TX;
    sent.status = MSG_STATUS_SENDING;
    haveEntry = true;
    return 0;
}

const struct message *messages_get(size_t idx)
{
    return (haveEntry && (idx == 0)) ? &sent : NULL;
}

size_t messages_findBySequence(uint32_t sequence)
{
    return (haveEntry && (sequence == sent.sequence)) ? 0 : SIZE_MAX;
}
}

static std::string cmd(const char *arg)
{
    char reply[64];
    usbSms_command(arg, reply, sizeof(reply));
    return std::string(reply);
}

static void reset()
{
    // Finish any transmission of an earlier case
    if (haveEntry) {
        sent.status = MSG_STATUS_FAILED;
        usbSms_uiTask();
    }

    std::memset(&state, 0, sizeof(state));
    state.channel.mode = OPMODE_M17;
    std::strcpy(state.settings.callsign, "DB2OE");
    sendResult = 0;
    sendCalls = 0;
    composable = true;
    haveEntry = false;
    cmd("clear");
}

TEST_CASE("USB SMS checks the text and the callsign", "[usbsms]")
{
    reset();

    REQUIRE(cmd("send db2oe") == "ERR EMPTY");
    REQUIRE(cmd("add 48616c6c6f") == "OK add 5");
    REQUIRE(cmd("add 2120") == "OK add 7");
    REQUIRE(cmd("add 4") == "ERR VALUE");      // odd length
    REQUIRE(cmd("add 4G") == "ERR VALUE");     // not hex
    REQUIRE(cmd("add 4A") == "ERR VALUE");     // upper case hex
    REQUIRE(cmd("add 0a") == "ERR VALUE");     // control character
    REQUIRE(cmd("add c3a4") == "OK add 9");    // UTF-8 is fine
    REQUIRE(cmd("send DB2OE") == "ERR VALUE"); // upper case refused
    REQUIRE(cmd("send db2oe-toolong") == "ERR VALUE");
    REQUIRE(cmd("send db 2oe") == "ERR VALUE");
    REQUIRE(cmd("jump") == "ERR SYNTAX");

    // Longest text of one packet, no more
    cmd("clear");
    std::string line;
    for (int i = 0; i < 40; i++)
        line += "41";
    size_t total = 0;
    while (total + 40 <= MSG_BODY_MAX_LEN - 1) {
        REQUIRE(cmd(("add " + line).c_str()).rfind("OK add", 0) == 0);
        total += 40;
    }
    std::string rest;
    for (size_t i = total; i < MSG_BODY_MAX_LEN - 1; i++)
        rest += "41";
    REQUIRE(cmd(("add " + rest).c_str()).rfind("OK add", 0) == 0);
    REQUIRE(cmd("add 41") == "ERR LEN");
}

TEST_CASE("USB SMS is sent by the UI task and followed", "[usbsms]")
{
    reset();

    REQUIRE(cmd("add 48690a") == "ERR VALUE");
    REQUIRE(cmd("add 4869") == "OK add 2");
    REQUIRE(cmd("send db0abc/x") == "OK send");
    REQUIRE(cmd("state") == "OK state queued");
    REQUIRE(cmd("send db2oe") == "ERR BUSY");
    REQUIRE(cmd("add 21") == "ERR BUSY");

    usbSms_uiTask();
    REQUIRE(sendCalls == 1);
    REQUIRE(std::string(sent.recipient) == "DB0ABC/X");
    REQUIRE(std::string(sent.sender) == "DB2OE");
    REQUIRE(std::string(sentBody) == "Hi");
    REQUIRE(sent.mode == OPMODE_M17);
    REQUIRE(cmd("state") == "OK state sending 42");

    sent.status = MSG_STATUS_SENT;
    usbSms_uiTask();
    REQUIRE(cmd("state") == "OK state sent 42");

    // An echo service returns it later
    sent.status = MSG_STATUS_ECHOED;
    usbSms_uiTask();
    REQUIRE(cmd("state") == "OK state echoed 42");

    // Broadcast
    REQUIRE(cmd("send all") == "OK send");
    usbSms_uiTask();
    REQUIRE(std::string(sent.recipient) == "ALL");
}

TEST_CASE("USB SMS follows the rules of the radio", "[usbsms]")
{
    reset();
    cmd("add 4869");

    state.channel.mode = OPMODE_FM;
    REQUIRE(cmd("send db2oe") == "ERR MODE");

    state.channel.mode = OPMODE_M17;
    state.channel.rx_only = 1;
    REQUIRE(cmd("send db2oe") == "ERR INHIBIT");
    state.channel.rx_only = 0;
    state.txTimeout = true;
    REQUIRE(cmd("send db2oe") == "ERR INHIBIT");
    state.txTimeout = false;

    // Mode changed between the command and the UI task
    REQUIRE(cmd("send db2oe") == "OK send");
    state.channel.mode = OPMODE_FM;
    usbSms_uiTask();
    REQUIRE(sendCalls == 0);
    REQUIRE(cmd("state") == "OK state failed mode");

    // Inbox busy with another transmission
    state.channel.mode = OPMODE_M17;
    sendResult = -16;
    REQUIRE(cmd("send db2oe") == "OK send");
    usbSms_uiTask();
    REQUIRE(cmd("state") == "OK state failed busy");
}
