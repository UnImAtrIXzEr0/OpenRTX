/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <cerrno>
#include <cstddef>
#include <cstring>
#include <algorithm>
#include "core/messages.h"
#include "protocols/M17/SmsPacket.hpp"
#include "protocols/M17/MessageSource.h"
#include "protocols/M17/m17.h"
#include "rtx/rtx.h"

/*
 * An M17 packet buffer carries the source and destination callsigns, as
 * NUL-padded 10-byte fields, in front of the packet payload. On reception
 * pktDesc::res holds the payload length.
 */
static_assert(sizeof(struct m17Packet) <= MSG_PKT_MAX_SIZE,
              "M17 packets must fit in an inbox packet buffer");
static_assert(sizeof(m17Packet::src) <= MSG_ADDR_MAX_LEN,
              "M17 callsigns must fit in a message address");

/**
 * \internal
 * Copy a callsign between a message address field and a fixed-width M17
 * packet callsign field, in either direction: copy up to the field width,
 * zero-padding any remainder, and keep the destination NUL-terminated.
 */
static void copyCallsign(char *dst, const char *src)
{
    strncpy(dst, src, sizeof(m17Packet::src));
    dst[sizeof(m17Packet::src) - 1] = '\0';
}

/**
 * \internal Replace the UTF-8 characters the radio fonts lack: German umlauts
 * and sharp s become their two-letter spelling, any other non-ASCII character
 * a question mark, and control characters other than line feed a space. The
 * text never gets longer: each replaced sequence is at least as long.
 *
 * @return length of the converted text.
 */
static size_t toAscii(const char *in, size_t len, char *out)
{
    size_t o = 0;

    for (size_t i = 0; i < len;) {
        uint8_t c = static_cast<uint8_t>(in[i]);

        if (c < 0x80) {
            out[o++] = ((c < ' ') && (c != '\n')) ? ' ' : static_cast<char>(c);
            i++;
            continue;
        }

        // Length of the UTF-8 sequence, 1 for a stray byte
        size_t seq = 1;
        if ((c & 0xE0) == 0xC0)
            seq = 2;
        else if ((c & 0xF0) == 0xE0)
            seq = 3;
        else if ((c & 0xF8) == 0xF0)
            seq = 4;
        if (i + seq > len)
            seq = len - i;

        const char *rep = "?";
        if ((seq == 2) && (c == 0xC3)) {
            switch (static_cast<uint8_t>(in[i + 1])) {
                case 0xA4:
                    rep = "ae";
                    break;
                case 0xB6:
                    rep = "oe";
                    break;
                case 0xBC:
                    rep = "ue";
                    break;
                case 0x84:
                    rep = "Ae";
                    break;
                case 0x96:
                    rep = "Oe";
                    break;
                case 0x9C:
                    rep = "Ue";
                    break;
                case 0x9F:
                    rep = "ss";
                    break;
                default:
                    break;
            }
        }

        size_t repLen = std::min(strlen(rep), seq);
        memcpy(&out[o], rep, repLen);
        o += repLen;
        i += seq;
    }

    return o;
}

/**
 * \internal A message to ECHO coming back is the echo of one sent before:
 * mark that one as returned instead of filing it again. Further copies of
 * an echo that was already seen are dropped too.
 *
 * @return true if the message was an echo of a sent one.
 */
static bool markEcho(const char *dst, const char *text, size_t len)
{
    if (strcmp(dst, "ECHO") != 0)
        return false;

    bool echoedBefore = false;

    for (size_t i = 0; i < messages_count(); i++) {
        const struct message *entry = messages_get(i);
        if ((entry == nullptr) || (entry->direction != MSG_DIR_TX)
            || (entry->mode != OPMODE_M17)
            || (strcmp(entry->recipient, "ECHO") != 0)
            || (entry->bodyLen != len) || (memcmp(entry->body, text, len) != 0))
            continue;

        if (entry->status == MSG_STATUS_ECHOED) {
            echoedBefore = true;
            continue;
        }

        messages_setStatus(entry->sequence, MSG_STATUS_ECHOED);
        return true;
    }

    // A second copy of an echo already seen is dropped as well
    return echoedBefore;
}

static int processRx(const struct pktDesc *pkt)
{
    static char ascii[MSG_BODY_MAX_LEN];

    if ((pkt->buffer == nullptr) || (pkt->res <= 0))
        return -EINVAL;

    auto *packet = static_cast<const struct m17Packet *>(pkt->buffer);
    size_t textLen = 0;
    const char *text = M17::smsPacket_getText(packet->payload, pkt->res,
                                              &textLen);
    if (text == nullptr)
        return -EPROTO;

    if (textLen >= MSG_BODY_MAX_LEN)
        textLen = MSG_BODY_MAX_LEN - 1;
    textLen = toAscii(text, textLen, ascii);

    struct message msg = {};
    copyCallsign(msg.recipient, packet->dst);
    if (markEcho(msg.recipient, ascii, textLen))
        return 0;

    msg.body = ascii;
    msg.bodyLen = textLen;
    msg.mode = OPMODE_M17;
    msg.direction = MSG_DIR_RX;
    msg.status = MSG_STATUS_RECEIVED;
    msg.unread = 1;
    copyCallsign(msg.sender, packet->src);
    copyCallsign(msg.via, packet->via);

    if (messages_isRecentDuplicate(&msg))
        return 0;

    int32_t seq = messages_store(&msg);
    return (seq < 0) ? seq : 0;
}

static int formatTx(const struct message *msg, struct pktDesc *pkt)
{
    if ((pkt->buffer == nullptr) || (pkt->size <= M17_PKT_HEADER))
        return -EINVAL;

    if (msg->bodyLen == 0)
        return -EINVAL;

    auto *packet = static_cast<struct m17Packet *>(pkt->buffer);
    size_t capacity = std::min<size_t>(pkt->size - M17_PKT_HEADER,
                                       M17_MAX_PACKET_DATA);

    size_t len = M17::smsPacket_format(msg->body, msg->bodyLen, packet->payload,
                                       capacity);
    if (len == 0)
        return -EMSGSIZE;

    copyCallsign(packet->src, msg->sender);
    copyCallsign(packet->dst, msg->recipient);
    pkt->size = M17_PKT_HEADER + len;

    return 0;
}

#pragma GCC diagnostic ignored "-Wpedantic"
const struct messageSrc m17_sms_src = {
    .processRx = processRx,
    .formatTx = formatTx,
    .broadcastAddr = M17_BROADCAST_CALLSIGN,
    .name = "M17 SMS",
    .mode = OPMODE_M17,
};
#pragma GCC diagnostic pop
