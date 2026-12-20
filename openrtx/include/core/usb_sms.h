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
 */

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

#endif

#ifdef __cplusplus
}
#endif

#endif /* USB_SMS_H */
