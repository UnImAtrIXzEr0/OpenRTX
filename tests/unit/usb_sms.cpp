/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * M17 SMS sent by a host tool over USB (core/usb_sms.c), with a simulated
 * inbox: text in hex parts, checks, hand-over in the UI task and the
 * following of the transmission, and reading the inbox.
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

static bool haveStore = true; // Radio that saves its inbox
static bool loaded = true;
static int holds = 0;

// The messages task loads the inbox after the next pass of the USB task
bool messages_hold(void)
{
    holds++;
    return haveStore || loaded;
}

bool messages_isLoaded(void)
{
    return loaded;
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

/*
 * Simulated inbox for reading: when inboxLen is nonzero it replaces the
 * single sent entry above. uiRuns is false to simulate a UI that does not
 * answer.
 */
static struct message inbox[4];
static size_t inboxLen = 0;
static bool uiRuns = true;
static int uiPasses = 0;

const struct message *messages_get(size_t idx)
{
    if (inboxLen > 0)
        return (idx < inboxLen) ? &inbox[idx] : NULL;
    return (haveEntry && (idx == 0)) ? &sent : NULL;
}

size_t messages_findBySequence(uint32_t sequence)
{
    if (inboxLen > 0) {
        for (size_t i = 0; i < inboxLen; i++)
            if (inbox[i].sequence == sequence)
                return i;
        return SIZE_MAX;
    }
    return (haveEntry && (sequence == sent.sequence)) ? 0 : SIZE_MAX;
}

int messages_delete(size_t idx)
{
    if (idx >= inboxLen)
        return -1;
    for (size_t i = idx; i + 1 < inboxLen; i++)
        inbox[i] = inbox[i + 1];
    inboxLen--;
    return 0;
}

size_t messages_count(void)
{
    if (inboxLen > 0)
        return inboxLen;
    return haveEntry ? 1 : 0;
}

size_t messages_countUnread(void)
{
    size_t n = 0;
    for (size_t i = 0; i < inboxLen; i++)
        if (inbox[i].unread)
            n++;
    return n;
}

// The USB thread waits for the UI task: run it here instead
void sleepFor(unsigned int seconds, unsigned int mseconds)
{
    (void)seconds;
    (void)mseconds;
    uiPasses++;
    if (uiRuns) {
        usbSms_uiTask();
        loaded = loaded || (haveStore && (holds > 0));
    }
}
}

static std::string cmd(const char *arg)
{
    char reply[USB_SMS_REPLY_MAX];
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
    haveStore = true;
    loaded = true;
    holds = 0;
    haveEntry = false;
    inboxLen = 0;
    uiRuns = true;
    uiPasses = 0;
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

static void addEntry(uint32_t seq, uint8_t dir, uint8_t status, bool unread,
                     const char *from, const char *to, const char *body)
{
    struct message *m = &inbox[inboxLen++];
    std::memset(m, 0, sizeof(*m));
    m->sequence = seq;
    m->direction = dir;
    m->status = status;
    m->unread = unread ? 1 : 0;
    m->mode = OPMODE_M17;
    m->body = body;
    m->bodyLen = (uint16_t)std::strlen(body);
    std::strncpy(m->sender, from, sizeof(m->sender) - 1);
    std::strncpy(m->recipient, to, sizeof(m->recipient) - 1);
}

TEST_CASE("USB SMS reads the inbox", "[usbsms]")
{
    reset();

    static const char longText[] = "0123456789012345678901234567890123456789"
                                   "0123456789012345678901234567890123456789"
                                   "0123456789012345678901234567890123456789"
                                   "0123456789012345678901234567890123456789"
                                   "abcde";

    // Newest first
    addEntry(7, MSG_DIR_RX, MSG_STATUS_RECEIVED, true, "DL1ABC", "DB2OE",
             "Hall\xc3\xb6");
    addEntry(5, MSG_DIR_TX, MSG_STATUS_SENT, false, "DB2OE", "ALL", longText);
    addEntry(2, MSG_DIR_RX, MSG_STATUS_RECEIVED, false, "M17-DE", "", "x");
    inbox[0].time = { 14, 5, 9, 1, 20, 12, 26 };
    std::strcpy(inbox[0].via, "M17-M17 A");

    REQUIRE(cmd("list") == "OK list 3 1 7 5 2");

    REQUIRE(cmd("info 7")
            == "OK info 7 rx received new DL1ABC DB2OE M17-M17_A 261220140509"
               " 6 0");
    REQUIRE(cmd("info 5") == "OK info 5 tx sent read DB2OE ALL - - 165 0");
    REQUIRE(cmd("info 2") == "OK info 2 rx received read M17-DE - - - 1 0");
    REQUIRE(cmd("info 9") == "ERR NOTFOUND");

    REQUIRE(cmd("read 7 0") == "OK read 7 0 48616c6cc3b6");
    REQUIRE(cmd("read 7 4") == "OK read 7 4 c3b6");
    REQUIRE(cmd("read 7 6") == "OK read 7 6 ");
    REQUIRE(cmd("read 7 7") == "ERR VALUE");

    // A long text in parts of USB_SMS_READ_CHUNK bytes
    std::string hex;
    for (size_t i = 0; i < USB_SMS_READ_CHUNK; i++) {
        char b[3];
        std::snprintf(b, sizeof(b), "%02x", (unsigned char)longText[i]);
        hex += b;
    }
    REQUIRE(cmd("read 5 0") == "OK read 5 0 " + hex);
    REQUIRE(cmd("read 5 160") == "OK read 5 160 6162636465");

    // Reading changes nothing
    REQUIRE(inbox[0].unread == 1);
    REQUIRE(inboxLen == 3);

    // Bad arguments
    REQUIRE(cmd("info") == "ERR SYNTAX");
    REQUIRE(cmd("info 0") == "ERR VALUE");
    REQUIRE(cmd("info x") == "ERR VALUE");
    REQUIRE(cmd("info 7 0") == "ERR SYNTAX");
    REQUIRE(cmd("read 7") == "ERR SYNTAX");
    REQUIRE(cmd("read 7 -1") == "ERR VALUE");
    REQUIRE(cmd("read 7 1a") == "ERR VALUE");
    REQUIRE(cmd("read 12345678901 0") == "ERR VALUE");
    REQUIRE(cmd("read 123456789012 0") == "ERR SYNTAX");
    REQUIRE(cmd("LIST") == "ERR SYNTAX");

    // Counters for ORTX-STAT, copied by the UI task
    usbSms_uiTask();
    char stat[64];
    size_t n = usbSms_statFields(stat, sizeof(stat));
    REQUIRE(std::string(stat, n) == " sms=3 sms_new=1 sms_last=7");
}

TEST_CASE("USB SMS deletes single messages", "[usbsms]")
{
    reset();
    addEntry(9, MSG_DIR_TX, MSG_STATUS_SENDING, false, "DB2OE", "ALL", "x");
    addEntry(7, MSG_DIR_RX, MSG_STATUS_RECEIVED, true, "DL1ABC", "DB2OE", "a");
    addEntry(5, MSG_DIR_TX, MSG_STATUS_SENT, false, "DB2OE", "ALL", "b");

    REQUIRE(cmd("delete 7") == "OK delete 7");
    REQUIRE(cmd("list") == "OK list 2 0 9 5");
    REQUIRE(cmd("delete 7") == "ERR NOTFOUND");
    REQUIRE(cmd("delete 9") == "ERR BUSY"); // Being sent
    REQUIRE(cmd("delete 0") == "ERR VALUE");
    REQUIRE(cmd("delete x") == "ERR VALUE");
    REQUIRE(cmd("delete") == "ERR SYNTAX");
    REQUIRE(cmd("delete 5 0") == "ERR SYNTAX");
    REQUIRE(inboxLen == 2);

    composable = false;
    haveStore = false;
    loaded = false;
    REQUIRE(cmd("delete 5") == "ERR MODE");
    composable = true;
    loaded = true;
    REQUIRE(cmd("delete 5") == "OK delete 5");
    REQUIRE(inboxLen == 1);
}

TEST_CASE("USB SMS reads and deletes in FM", "[usbsms]")
{
    reset();
    addEntry(5, MSG_DIR_RX, MSG_STATUS_RECEIVED, true, "DL1ABC", "DB2OE", "hi");
    addEntry(4, MSG_DIR_RX, MSG_STATUS_RECEIVED, true, "DL1ABC", "DB2OE", "a");
    state.channel.mode = OPMODE_FM;
    composable = false;
    loaded = false;

    // Not loaded: no counters, and nothing loads it without a request
    usbSms_uiTask();
    char stat[64];
    REQUIRE(usbSms_statFields(stat, sizeof(stat)) == 0);
    REQUIRE(holds == 0);

    REQUIRE(cmd("list") == "OK list 2 2 5 4");
    REQUIRE(holds > 0);
    REQUIRE(cmd("read 5 0") == "OK read 5 0 6869");
    REQUIRE(cmd("delete 5") == "OK delete 5");
    REQUIRE(cmd("list") == "OK list 1 1 4");

    // Sending still needs an M17 channel
    REQUIRE(cmd("clear") == "OK clear");
    REQUIRE(cmd("add 6869") == "OK add 2");
    REQUIRE(cmd("send dl1abc") == "ERR MODE");
}

TEST_CASE("USB SMS reading needs an inbox and a running UI", "[usbsms]")
{
    reset();
    addEntry(3, MSG_DIR_RX, MSG_STATUS_RECEIVED, true, "DL1ABC", "DB2OE", "hi");

    // Radio that does not save its inbox: only there in M17 mode
    composable = false;
    haveStore = false;
    loaded = false;
    REQUIRE(cmd("list") == "ERR MODE");
    REQUIRE(cmd("read 3 0") == "ERR MODE");
    usbSms_uiTask();
    char stat[64];
    REQUIRE(usbSms_statFields(stat, sizeof(stat)) == 0);
    composable = true;
    loaded = true;

    // The UI does not answer: give up after a second
    uiRuns = false;
    uiPasses = 0;
    REQUIRE(cmd("list") == "ERR BUSY");
    REQUIRE(uiPasses == 200);

    // A stale request is not answered later
    usbSms_uiTask();
    uiRuns = true;
    REQUIRE(cmd("list") == "OK list 1 1 3");
}
