/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_sms.h"
#include "core/messages.h"
#include "core/state.h"
#include "interfaces/delays.h"
#include <pthread.h>
#include <stdarg.h>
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

/*
 * Reading the inbox. The inbox belongs to the UI thread, so the USB thread
 * posts a request and the UI task answers it into readLine, with both
 * protected by the module mutex. Reading marks nothing as read; a message is
 * only removed by "delete". The counters for "ORTX-STAT" are copied by the UI task on every
 * pass and read without the mutex.
 */
enum readReq {
    REQ_NONE = 0,
    REQ_LIST,
    REQ_INFO,
    REQ_READ,
    REQ_DELETE,
};

// Time the USB thread waits for the UI task, and its polling step, in ms
#define READ_WAIT_MS 1000
#define READ_STEP_MS 5

static enum readReq readReq = REQ_NONE;
static bool readDone = false;
static uint32_t readSeq = 0;
static uint32_t readOff = 0;
static char readLine[USB_SMS_REPLY_MAX];

static volatile bool statActive = false;
static volatile uint32_t statCount = 0;
static volatile uint32_t statUnread = 0;
static volatile uint32_t statLast = 0;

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

/*
 * Parse a decimal number that fills the whole string, false if there is
 * none or it is too large.
 */
static bool parseNumber(const char *str, uint32_t *value)
{
    if ((str[0] < '0') || (str[0] > '9'))
        return false;

    uint32_t v = 0;
    for (; *str != '\0'; str++) {
        if ((*str < '0') || (*str > '9') || (v > 99999999u))
            return false;
        v = (v * 10u) + (uint32_t)(*str - '0');
    }

    *value = v;
    return true;
}

/*
 * Post a read request to the UI task and wait for its answer. Called with
 * the module mutex held, which is released while waiting.
 */
static void readRequest(enum readReq req, uint32_t seq, uint32_t off,
                        char *reply, size_t len)
{
    if (readReq != REQ_NONE) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    readReq = req;
    readSeq = seq;
    readOff = off;
    readDone = false;

    for (unsigned int waited = 0; waited < READ_WAIT_MS;
         waited += READ_STEP_MS) {
        pthread_mutex_unlock(&smsMutex);
        sleepFor(0, READ_STEP_MS);
        pthread_mutex_lock(&smsMutex);
        if (readDone)
            break;
    }

    if (readDone)
        snprintf(reply, len, "%s", readLine);
    else
        snprintf(reply, len, "ERR BUSY");

    readReq = REQ_NONE;
    readDone = false;
}

/*
 * "info <seq>", "delete <seq>" and "read <seq> <offset>": check the
 * arguments, then ask the UI task.
 */
static void cmdRead(const char *arg, enum readReq req, char *reply, size_t len)
{
    bool body = (req == REQ_READ);
    char num[12];
    const char *sp = strchr(arg, ' ');
    size_t n = (sp != NULL) ? (size_t)(sp - arg) : strlen(arg);
    uint32_t seq = 0;
    uint32_t off = 0;

    if ((n == 0) || (n >= sizeof(num)) || ((sp != NULL) != body)) {
        snprintf(reply, len, "ERR SYNTAX");
        return;
    }

    memcpy(num, arg, n);
    num[n] = '\0';
    if (!parseNumber(num, &seq) || (seq == 0)
        || (body && !parseNumber(sp + 1, &off))) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    readRequest(req, seq, off, reply, len);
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
    } else if (strcmp(arg, "list") == 0) {
        readRequest(REQ_LIST, 0, 0, reply, len);
    } else if (strncmp(arg, "info ", 5) == 0) {
        cmdRead(arg + 5, REQ_INFO, reply, len);
    } else if (strncmp(arg, "read ", 5) == 0) {
        cmdRead(arg + 5, REQ_READ, reply, len);
    } else if (strncmp(arg, "delete ", 7) == 0) {
        cmdRead(arg + 7, REQ_DELETE, reply, len);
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

static const char *const statusNames[] = {
    "received", "sending", "sent", "failed", "echoed",
};

/*
 * Append text to the answer line, if it still fits.
 */
__attribute__((format(printf, 2, 3))) static void lineAdd(size_t *pos,
                                                          const char *fmt, ...)
{
    if (*pos >= sizeof(readLine))
        return;

    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(readLine + *pos, sizeof(readLine) - *pos, fmt, ap);
    va_end(ap);
    if (n > 0)
        *pos += (size_t)n;
}

/*
 * An address as a word of the answer: "-" if empty, spaces replaced.
 */
static void addAddr(size_t *pos, const char *addr)
{
    char word[MSG_ADDR_MAX_LEN];
    size_t n = strnlen(addr, MSG_ADDR_MAX_LEN - 1);

    if (n == 0) {
        lineAdd(pos, " -");
        return;
    }

    for (size_t i = 0; i < n; i++)
        word[i] = ((addr[i] <= ' ') || (addr[i] == 0x7F)) ? '_' : addr[i];
    word[n] = '\0';
    lineAdd(pos, " %s", word);
}

/*
 * Answer a read request of the USB thread. Called with the module mutex
 * held, in the UI thread.
 */
static void answerRead(void)
{
    size_t pos = 0;
    readLine[0] = '\0';

    // Outside M17 mode the inbox is loaded for the host and kept for a while
    if (messages_hold() == false) {
        lineAdd(&pos, "ERR MODE");
        readDone = true;
        return;
    }

    if (messages_isLoaded() == false)
        return; // Loaded by the messages task, answered in the next pass

    if (readReq == REQ_LIST) {
        size_t count = messages_count();
        lineAdd(&pos, "OK list %u %u", (unsigned)count,
                (unsigned)messages_countUnread());
        for (size_t i = 0; i < count; i++) {
            const struct message *m = messages_get(i);
            if (m != NULL)
                lineAdd(&pos, " %lu", (unsigned long)m->sequence);
        }
        readDone = true;
        return;
    }

    size_t idx = messages_findBySequence(readSeq);
    const struct message *m = (idx != SIZE_MAX) ? messages_get(idx) : NULL;
    if (m == NULL) {
        lineAdd(&pos, "ERR NOTFOUND");
        readDone = true;
        return;
    }

    if (readReq == REQ_DELETE) {
        // One being sent is still needed for its outcome
        if (m->status == MSG_STATUS_SENDING) {
            lineAdd(&pos, "ERR BUSY");
        } else {
            messages_delete(idx);
            lineAdd(&pos, "OK delete %lu", (unsigned long)readSeq);
        }
        readDone = true;
        return;
    }

    if (readReq == REQ_INFO) {
        const char *st = (m->status
                          < (sizeof(statusNames) / sizeof(statusNames[0]))) ?
                             statusNames[m->status] :
                             "unknown";
        lineAdd(&pos, "OK info %lu %s %s %s", (unsigned long)m->sequence,
                (m->direction == MSG_DIR_TX) ? "tx" : "rx", st,
                m->unread ? "new" : "read");
        addAddr(&pos, m->sender);
        addAddr(&pos, m->recipient);
        addAddr(&pos, m->via);

        const datetime_t *t = &m->time;
        if ((t->year == 0) && (t->month == 0) && (t->date == 0)
            && (t->hour == 0) && (t->minute == 0) && (t->second == 0))
            lineAdd(&pos, " -");
        else
            lineAdd(&pos, " %02u%02u%02u%02u%02u%02u", (unsigned)t->year,
                    (unsigned)t->month, (unsigned)t->date, (unsigned)t->hour,
                    (unsigned)t->minute, (unsigned)t->second);

        lineAdd(&pos, " %u %u", (unsigned)m->bodyLen, (unsigned)m->type);
        readDone = true;
        return;
    }

    // REQ_READ
    if (readOff > m->bodyLen) {
        lineAdd(&pos, "ERR VALUE");
        readDone = true;
        return;
    }

    size_t n = m->bodyLen - readOff;
    if (n > USB_SMS_READ_CHUNK)
        n = USB_SMS_READ_CHUNK;

    lineAdd(&pos, "OK read %lu %lu ", (unsigned long)m->sequence,
            (unsigned long)readOff);
    for (size_t i = 0; i < n; i++)
        lineAdd(&pos, "%02x", (unsigned)(uint8_t)m->body[readOff + i]);
    readDone = true;
}

/*
 * Copy the inbox counters for "ORTX-STAT".
 */
static void updateStat(void)
{
    bool active = messages_isLoaded();
    uint32_t count = 0;
    uint32_t unread = 0;
    uint32_t last = 0;

    if (active) {
        count = (uint32_t)messages_count();
        unread = (uint32_t)messages_countUnread();
        for (size_t i = 0; i < count; i++) {
            const struct message *m = messages_get(i);
            if ((m != NULL) && (m->sequence > last))
                last = m->sequence;
        }
    }

    statCount = count;
    statUnread = unread;
    statLast = last;
    statActive = active;
}

size_t usbSms_statFields(char *buf, size_t len)
{
    if ((len == 0) || (statActive == false))
        return 0;

    int n = snprintf(buf, len, " sms=%lu sms_new=%lu sms_last=%lu",
                     (unsigned long)statCount, (unsigned long)statUnread,
                     (unsigned long)statLast);
    if (n < 0)
        return 0;

    return ((size_t)n < len) ? (size_t)n : (len - 1);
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

    if ((readReq != REQ_NONE) && (readDone == false))
        answerRead();

    updateStat();

    pthread_mutex_unlock(&smsMutex);
}
