/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef USB_SMS_H
#define USB_SMS_H

#include "hwconfig.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Send an M17 SMS from a host tool over USB ("ORTX-SMS ..."), on the current
 * channel or VFO and with the same rules as sending from the radio: M17 mode,
 * own callsign as sender, not on an RX-only channel or while the transmit
 * time limit blocks TX. The message is stored in the inbox like one composed
 * on the radio.
 *
 * Commands, all lower case like "ORTX-TEST": the host must never send an
 * upper case 'C' (XMODEM CRC request of the backup menu). The text is sent
 * in hex in parts, as a USB command line holds 95 characters:
 *   clear         empty the text buffer
 *   add <hex>     append bytes to the text (lower case hex, at most 40
 *                 bytes per line, printable characters or UTF-8)
 *   send <dest>   send the text to a callsign (lower case, the radio
 *                 converts it), "all" for a broadcast
 *   state         state of the last send
 * Replies: "OK clear", "OK add <length>", "OK send", "OK state <state>
 * [<sequence>]" with state idle, queued, sending, sent, failed or echoed;
 * errors "ERR SYNTAX|VALUE|LEN|EMPTY|BUSY|MODE|INHIBIT".
 *
 * Reading the inbox (received and sent messages) marks nothing as read.
 * Messages are named by their sequence number,
 * which stays the same while new ones arrive. This works in any mode:
 * outside M17 the inbox is loaded for the host and released a minute after
 * the last command. "ERR MODE" on radios that do not save their inbox.
 *   list          "OK list <count> <unread> <seq> ..." newest first
 *   info <seq>    "OK info <seq> rx|tx <status> new|read <sender>
 *                 <recipient> <via> <time> <length> <type>" with status
 *                 received, sending, sent, failed or echoed, "-" for an
 *                 empty address, time UTC as yymmddhhmmss or "-"
 *   read <seq> <offset>
 *                 "OK read <seq> <offset> <hex>": up to USB_SMS_READ_CHUNK
 *                 bytes of the text from offset on, lower case hex; no
 *                 hex at the end of the text
 *   delete <seq>  "OK delete <seq>": remove the message from the radio
 *                 (capability "SMSDEL"), "ERR BUSY" while it is being sent.
 *                 The numbers start anew when the radio loads its inbox, so
 *                 a host checks with "info" that it still means the message.
 *                 To delete all, it deletes those it has listed: one that
 *                 arrived meanwhile stays.
 * Errors "ERR SYNTAX|VALUE|NOTFOUND|MODE|BUSY" (BUSY: the UI did not answer
 * within a second).
 *
 * "ORTX-STAT" adds " sms=<count> sms_new=<unread> sms_last=<seq>" (highest
 * sequence number) while the inbox is loaded, so a host tool can poll for
 * new messages. That is in M17, and in the other modes for a minute after a
 * command that reads or deletes messages.
 */

// Longest reply line, and text bytes per "read" reply
#define USB_SMS_REPLY_MAX 400
#define USB_SMS_READ_CHUNK 160

#ifdef CONFIG_USB_SMS

/**
 * Handle a "ORTX-SMS" command. Called by the USB command parser.
 *
 * @param arg: the text after "ORTX-SMS", without leading spaces.
 * @param reply: buffer for the reply line.
 * @param len: size of the reply buffer.
 */
void usbSms_command(const char *arg, char *reply, size_t len);

/**
 * Hand a queued message to the inbox and follow its transmission. Called by
 * the UI thread with the state mutex held, before messages_task().
 */
void usbSms_uiTask(void);

/**
 * Append the inbox counters to an "ORTX-STAT" line, nothing while the inbox
 * is not loaded.
 *
 * @param buf: where to append.
 * @param len: space left in the buffer.
 * @return number of characters appended.
 */
size_t usbSms_statFields(char *buf, size_t len);

#else

static inline void usbSms_command(const char *arg, char *reply, size_t len)
{
    (void)arg;
    (void)reply;
    (void)len;
}

static inline void usbSms_uiTask(void)
{
}

static inline size_t usbSms_statFields(char *buf, size_t len)
{
    (void)buf;
    (void)len;
    return 0;
}

#endif

#ifdef __cplusplus
}
#endif

#endif /* USB_SMS_H */
