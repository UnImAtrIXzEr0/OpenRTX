/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_sms.h"
#include "core/messages.h"
#include "core/state.h"
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Longest text, as on the radio: the body of one M17 packet-mode SMS
#define SMS_TEXT_MAX (MSG_BODY_MAX_LEN - 1)

enum smsState {
    SMS_IDLE = 0,
    SMS_QUEUED,
    SMS_SENDING,
    SMS_SENT,
    SMS_FAILED,
    SMS_ECHOED,
};

static const char *const stateNames[] = {
    "idle", "queued", "sending", "sent", "failed", "echoed",
};

static pthread_mutex_t smsMutex = PTHREAD_MUTEX_INITIALIZER;
static char text[SMS_TEXT_MAX + 1];
static size_t textLen = 0;
static char dest[MSG_ADDR_MAX_LEN];
static enum smsState smsState = SMS_IDLE;
static const char *failReason = "";
static uint32_t sequence = 0;

static int hexDigit(const char c)
{
    if ((c >= '0') && (c <= '9'))
        return c - '0';
    if ((c >= 'a') && (c <= 'f'))
        return c - 'a' + 10;
    return -1;
}

/*
 * Transmission inhibited by the radio state: read without the state mutex,
 * single values written by the UI thread. The UI task checks again.
 */
static const char *inhibitReason(void)
{
    if (state.channel.mode != OPMODE_M17)
        return "mode";
    if (state.channel.rx_only || state.txTimeout)
        return "inhibit";
    return NULL;
}

static void cmdAdd(const char *arg, char *reply, size_t len)
{
    size_t n = strlen(arg);
    if ((n == 0) || ((n % 2) != 0)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    if ((textLen + (n / 2)) > SMS_TEXT_MAX) {
        snprintf(reply, len, "ERR LEN");
        return;
    }

    // Check the whole line first: a bad one changes nothing
    for (size_t i = 0; i < n; i += 2) {
        int hi = hexDigit(arg[i]);
        int lo = hexDigit(arg[i + 1]);
        if ((hi < 0) || (lo < 0) || (((hi << 4) | lo) < 0x20)
            || (((hi << 4) | lo) == 0x7F)) {
            snprintf(reply, len, "ERR VALUE");
            return;
        }
    }

    for (size_t i = 0; i < n; i += 2)
        text[textLen++] = (char)((hexDigit(arg[i]) << 4)
                                 | hexDigit(arg[i + 1]));
    text[textLen] = '\0';

    snprintf(reply, len, "OK add %u", (unsigned)textLen);
}

static void cmdSend(const char *arg, char *reply, size_t len)
{
    size_t n = strlen(arg);
    if ((n == 0) || (n >= MSG_ADDR_MAX_LEN)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    char call[MSG_ADDR_MAX_LEN];
    for (size_t i = 0; i <= n; i++) {
        char c = arg[i];
        if ((c >= 'a') && (c <= 'z'))
            c = (char)(c - 'a' + 'A');
        else if ((c != '\0') && !((c >= '0') && (c <= '9')) && (c != '-')
                 && (c != '/') && (c != '.')) {
            snprintf(reply, len, "ERR VALUE");
            return;
        }
        call[i] = c;
    }

    if (textLen == 0) {
        snprintf(reply, len, "ERR EMPTY");
        return;
    }

    if ((smsState == SMS_QUEUED) || (smsState == SMS_SENDING)) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    const char *why = inhibitReason();
    if (why != NULL) {
        snprintf(reply, len, "ERR %s", (why[0] == 'm') ? "MODE" : "INHIBIT");
        return;
    }

    memcpy(dest, call, sizeof(dest));
    smsState = SMS_QUEUED;
    failReason = "";
    sequence = 0;
    snprintf(reply, len, "OK send");
}

void usbSms_command(const char *arg, char *reply, size_t len)
{
    pthread_mutex_lock(&smsMutex);

    if (strcmp(arg, "clear") == 0) {
        if (smsState == SMS_QUEUED) {
            snprintf(reply, len, "ERR BUSY");
        } else {
            textLen = 0;
            text[0] = '\0';
            snprintf(reply, len, "OK clear");
        }
    } else if (strncmp(arg, "add ", 4) == 0) {
        if (smsState == SMS_QUEUED)
            snprintf(reply, len, "ERR BUSY");
        else
            cmdAdd(arg + 4, reply, len);
    } else if (strncmp(arg, "send ", 5) == 0) {
        cmdSend(arg + 5, reply, len);
    } else if (strcmp(arg, "state") == 0) {
        if (sequence != 0)
            snprintf(reply, len, "OK state %s %lu", stateNames[smsState],
                     (unsigned long)sequence);
        else if (failReason[0] != '\0')
            snprintf(reply, len, "OK state %s %s", stateNames[smsState],
                     failReason);
        else
            snprintf(reply, len, "OK state %s", stateNames[smsState]);
    } else {
        snprintf(reply, len, "ERR SYNTAX");
    }

    pthread_mutex_unlock(&smsMutex);
}

/*
 * Hand the queued text to the inbox. Called with the module mutex held.
 */
static void sendQueued(void)
{
    const char *why = inhibitReason();
    if ((why == NULL) && (messages_canCompose(OPMODE_M17) == false))
        why = "mode";

    if (why != NULL) {
        smsState = SMS_FAILED;
        failReason = why;
        return;
    }

    struct message msg;
    memset(&msg, 0, sizeof(msg));
    msg.body = text;
    msg.bodyLen = (uint16_t)textLen;
    msg.mode = OPMODE_M17;
    strncpy(msg.sender, state.settings.callsign, sizeof(msg.sender) - 1);

    const char *bcast = messages_broadcastAddr(OPMODE_M17);
    if ((bcast != NULL) && (strcmp(dest, "ALL") == 0))
        strncpy(msg.recipient, bcast, sizeof(msg.recipient) - 1);
    else
        memcpy(msg.recipient, dest, sizeof(msg.recipient));

    if (messages_send(&msg) != 0) {
        smsState = SMS_FAILED;
        failReason = "busy";
        return;
    }

    // The new outgoing entry is the newest one
    const struct message *entry = messages_get(0);
    if ((entry != NULL) && (entry->direction == MSG_DIR_TX)) {
        sequence = entry->sequence;
        smsState = SMS_SENDING;
    } else {
        smsState = SMS_SENT;
    }
}

void usbSms_uiTask(void)
{
    // Never wait for the USB thread here, the UI thread must keep running
    if (pthread_mutex_trylock(&smsMutex) != 0)
        return;

    if (smsState == SMS_QUEUED) {
        sendQueued();
    } else if (((smsState == SMS_SENDING) || (smsState == SMS_SENT))
               && (sequence != 0)) {
        // Followed after "sent" too: an echo service may return it
        size_t idx = messages_findBySequence(sequence);
        const struct message *entry = (idx != SIZE_MAX) ? messages_get(idx) :
                                                          NULL;
        if (entry == NULL) {
            smsState = SMS_FAILED;
            failReason = "lost";
        } else if (entry->status == MSG_STATUS_SENT) {
            smsState = SMS_SENT;
        } else if (entry->status == MSG_STATUS_ECHOED) {
            smsState = SMS_ECHOED;
        } else if (entry->status == MSG_STATUS_FAILED) {
            smsState = SMS_FAILED;
        }
    }

    pthread_mutex_unlock(&smsMutex);
}
