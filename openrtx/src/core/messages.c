/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "core/messages.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#ifdef CONFIG_MESSAGES_STORE_ADDR
#include "interfaces/delays.h"
#include "core/nvmem_access.h"
#include "core/crc.h"
#include "core/nvm_ab.h"
#endif

/* Maximum number of entries held in the inbox. */
#ifndef CONFIG_MESSAGES_MAX_ENTRIES
#define CONFIG_MESSAGES_MAX_ENTRIES 32
#endif

/* Size of the shared body pool, in bytes. */
#ifndef CONFIG_MESSAGES_POOL_BYTES
#define CONFIG_MESSAGES_POOL_BYTES 3200
#endif

/* Maximum number of protocol sources that can be registered. */
#ifndef CONFIG_MESSAGES_MAX_SOURCES
#define CONFIG_MESSAGES_MAX_SOURCES 2
#endif

/* Number of receive descriptors kept submitted to the rtx stage. */
#ifndef CONFIG_MESSAGES_RX_SLOTS
#define CONFIG_MESSAGES_RX_SLOTS 1
#endif

_Static_assert(CONFIG_MESSAGES_MAX_ENTRIES > 0,
               "CONFIG_MESSAGES_MAX_ENTRIES must be positive");
_Static_assert(CONFIG_MESSAGES_POOL_BYTES >= MSG_BODY_MAX_LEN,
               "CONFIG_MESSAGES_POOL_BYTES must hold at least one full body");

/**
 * \internal
 * A packet descriptor with its buffer and the operating mode it was
 * submitted in, which selects the source that handles it on completion.
 */
struct pktSlot {
    struct pktDesc desc;
    uint8_t mode;
    uint8_t buffer[MSG_PKT_MAX_SIZE];
};

/**
 * \internal
 * Everything the inbox needs while active, allocated as a single block.
 *
 * The entry table is a ring: head is the position of the oldest entry and
 * new entries are appended after the newest, so evicting the oldest is just
 * advancing head. Bodies live in the pool as NUL-terminated strings
 * allocated in arrival order: poolHead is the next byte to write and wraps
 * to zero when a body would not fit at the end.
 */
struct messageCtx {
    size_t head;
    size_t numEntries;
    size_t newArrivals;
    size_t poolHead;
    uint32_t txSequence;
    struct message entries[CONFIG_MESSAGES_MAX_ENTRIES];
    char pool[CONFIG_MESSAGES_POOL_BYTES];
    struct pktSlot rxSlots[CONFIG_MESSAGES_RX_SLOTS];
    struct pktSlot txSlot;
};

/*
 * Module state. The internal helpers below never reach for these directly:
 * the storage (ctx) and the source table (sources/numSources) are passed in
 * as the first parameters, so each helper's signature says what global state
 * it works on. Only the public API, which owns this state, names it.
 */
static const struct messageSrc *sources[CONFIG_MESSAGES_MAX_SOURCES];
static datetime_t clockNow;
static bool dirty;
static long long dirtyTick;
static bool held; // Loaded for a host tool, whatever the mode
static long long holdTick;
static size_t numSources;
static struct messageCtx *ctx;
static uint32_t nextSequence;
static uint32_t noticeSeq; // Newest unread arrival not yet noticed, 0 = none

/**
 * \internal
 * Get the source registered for an operating mode, NULL if none.
 *
 * @param sources: table of registered sources.
 * @param numSources: number of entries in the table.
 * @param mode: operating mode to look up.
 */
static const struct messageSrc *findSource(const struct messageSrc **sources,
                                           size_t numSources, uint8_t mode)
{
    for (size_t i = 0; i < numSources; i++) {
        if (sources[i]->mode == mode)
            return sources[i];
    }

    return NULL;
}

/**
 * \internal
 * Get an entry from its age: position 0 is the oldest entry stored,
 * position numEntries - 1 the newest.
 *
 * @param ctx: inbox storage.
 * @param pos: position of the entry, oldest first.
 * @return pointer to the entry.
 */
static inline struct message *entryAt(struct messageCtx *ctx, size_t pos)
{
    return &ctx->entries[(ctx->head + pos) % CONFIG_MESSAGES_MAX_ENTRIES];
}

/**
 * \internal
 * Remove an entry, keeping the remaining entries in order. Removing the
 * oldest entry, the only case eviction ever needs, just advances the ring
 * head; removing a newer one shifts the entries behind it.
 *
 * @param ctx: inbox storage.
 * @param pos: position of the entry, oldest first.
 */
static void removeEntry(struct messageCtx *ctx, size_t pos)
{
    if (pos == 0) {
        ctx->head = (ctx->head + 1) % CONFIG_MESSAGES_MAX_ENTRIES;
    } else {
        for (size_t i = pos; i + 1 < ctx->numEntries; i++)
            *entryAt(ctx, i) = *entryAt(ctx, i + 1);
    }

    ctx->numEntries--;
}

/**
 * \internal
 * Check whether any stored body overlaps a range of the pool.
 *
 * @param ctx: inbox storage.
 * @param start: first byte of the range.
 * @param end: one past the last byte of the range.
 * @return true if some body overlaps the range.
 */
static bool poolInUse(struct messageCtx *ctx, size_t start, size_t end)
{
    for (size_t i = 0; i < ctx->numEntries; i++) {
        const struct message *entry = entryAt(ctx, i);
        size_t bodyStart = entry->body - ctx->pool;
        size_t bodyEnd = bodyStart + entry->bodyLen + 1;

        if ((bodyStart < end) && (bodyEnd > start))
            return true;
    }

    return false;
}

/**
 * \internal
 * Reserve room in the pool for a body plus NUL, evicting the oldest entries
 * until nothing overlaps the reserved range. The pool is written in arrival
 * order, so the overlapping bodies are among the oldest, but after a wrap an
 * older body may survive at the end of the pool: evicting in age order
 * keeps eviction strictly oldest-first at the cost of an entry or two.
 *
 * @param ctx: inbox storage.
 * @param len: body length, not counting the NUL.
 * @return pool offset of the reserved range.
 */
static size_t poolAlloc(struct messageCtx *ctx, size_t len)
{
    size_t need = len + 1;

    if (ctx->poolHead + need > CONFIG_MESSAGES_POOL_BYTES)
        ctx->poolHead = 0;

    size_t start = ctx->poolHead;
    size_t end = ctx->poolHead + need;

    while (poolInUse(ctx, start, end))
        removeEntry(ctx, 0);

    ctx->poolHead = end;
    return start;
}

/**
 * \internal
 * Allocate and reset the storage. Returns NULL if the heap is exhausted; the
 * next task run tries again.
 *
 * @return the freshly allocated storage, or NULL on allocation failure.
 */
static struct messageCtx *allocate(void)
{
    struct messageCtx *storage = malloc(sizeof(*storage));
    if (storage == NULL)
        return NULL;

    // Zeroes every counter and sets each descriptor to PKT_STATUS_IDLE,
    // which is zero.
    memset(storage, 0, sizeof(*storage));
    return storage;
}

/**
 * \internal
 * Check whether the rtx stage still holds any packet descriptor: the storage
 * cannot be released before every one has been handed back.
 *
 * @param ctx: inbox storage.
 */
static bool slotsBusy(struct messageCtx *ctx)
{
    for (size_t i = 0; i < ARRAY_SIZE(ctx->rxSlots); i++) {
        if (ctx->rxSlots[i].desc.status == PKT_STATUS_SUBMITTED)
            return true;
    }

    return ctx->txSlot.desc.status == PKT_STATUS_SUBMITTED;
}

/**
 * \internal
 * Drive one receive slot: hand a completed packet to its source, then keep
 * the slot submitted while a source is registered for the current mode.
 *
 * @param sources: table of registered sources.
 * @param numSources: number of entries in the table.
 * @param slot: receive slot to drive.
 * @param src: source registered for the current mode, NULL if none.
 * @param mode: current operating mode.
 */
static void handleRx(const struct messageSrc **sources, size_t numSources,
                     struct pktSlot *slot, const struct messageSrc *src,
                     uint8_t mode)
{
    const struct messageSrc *owner;

    switch (slot->desc.status) {
        case PKT_STATUS_DONE:
            owner = findSource(sources, numSources, slot->mode);
            if (owner != NULL)
                owner->processRx(&slot->desc);

            /* fallthrough */
        case PKT_STATUS_ERROR:
            slot->desc.status = PKT_STATUS_IDLE;

            /* fallthrough */
        case PKT_STATUS_IDLE:
            if (src == NULL)
                break;

            slot->desc.buffer = slot->buffer;
            slot->desc.size = sizeof(slot->buffer);
            slot->mode = mode;
            rtx_addPacketRx(&slot->desc);
            break;

        case PKT_STATUS_SUBMITTED:
            break;
    }
}

/**
 * \internal
 * Report the outcome of a completed transmission to its entry and free the
 * transmit slot.
 *
 * @param ctx: inbox storage.
 */
static void handleTx(struct messageCtx *ctx)
{
    switch (ctx->txSlot.desc.status) {
        case PKT_STATUS_DONE: {
            // An echo can come back before the end of the transmission is
            // seen here: keep the entry marked as echoed then
            size_t idx = messages_findBySequence(ctx->txSequence);
            const struct message *entry = messages_get(idx);
            if ((entry == NULL) || (entry->status != MSG_STATUS_ECHOED))
                messages_setStatus(ctx->txSequence, MSG_STATUS_SENT);
            ctx->txSlot.desc.status = PKT_STATUS_IDLE;
            break;
        }

        case PKT_STATUS_ERROR:
            messages_setStatus(ctx->txSequence, MSG_STATUS_FAILED);
            ctx->txSlot.desc.status = PKT_STATUS_IDLE;
            break;

        case PKT_STATUS_IDLE:
        case PKT_STATUS_SUBMITTED:
            break;
    }
}

/**
 * \internal
 * Transmit a stored message through the source registered for its operating
 * mode. The outcome is reported asynchronously by handleTx().
 *
 * @param ctx: inbox storage.
 * @param sources: table of registered sources.
 * @param numSources: number of entries in the table.
 * @param msg: stored message to transmit.
 */
static int transmit(struct messageCtx *ctx, const struct messageSrc **sources,
                    size_t numSources, const struct message *msg)
{
    const struct messageSrc *src = findSource(sources, numSources, msg->mode);

    if (ctx->txSlot.desc.status != PKT_STATUS_IDLE)
        return -EBUSY;

    ctx->txSlot.desc.buffer = ctx->txSlot.buffer;
    ctx->txSlot.desc.size = sizeof(ctx->txSlot.buffer);

    int ret = src->formatTx(msg, &ctx->txSlot.desc);
    if (ret != 0)
        return ret;

    ctx->txSlot.mode = msg->mode;
    ctx->txSequence = msg->sequence;

    return rtx_addPacketTx(&ctx->txSlot.desc);
}

size_t messages_displayText(const char *in, char *out, size_t size)
{
    size_t o = 0;
    size_t len = strlen(in);

    if (size == 0)
        return 0;

    for (size_t i = 0; (i < len) && (o < (size - 1));) {
        uint8_t c = (uint8_t)in[i];

        if (c < 0x80) {
            out[o++] = (((c < ' ') && (c != '\n')) || (c == 0x7F)) ? ' ' :
                                                                     (char)c;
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
        if ((i + seq) > len)
            seq = len - i;

        const char *rep = "?";
        if ((seq == 2) && (c == 0xC3)) {
            switch ((uint8_t)in[i + 1]) {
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

        for (size_t r = 0; (rep[r] != '\0') && (r < seq) && (o < (size - 1));
             r++)
            out[o++] = rep[r];
        i += seq;
    }

    out[o] = '\0';
    return o;
}

/*
 * Time stamp of new entries: an all-zero datetime_t means unknown.
 */
static bool timeUnset(const datetime_t *t)
{
    return (t->month == 0) && (t->date == 0) && (t->hour == 0)
        && (t->minute == 0) && (t->second == 0) && (t->year == 0);
}

/* Newest entries checked for a repeated arrival, and how old one may be. */
#define MSG_DUP_DEPTH 4
#define MSG_DUP_WINDOW_S 60

/* Delay between the last change and saving the inbox, in ms. */
#define STORE_DELAY_MS 3000

/* How long messages_hold() keeps the inbox loaded, in ms. */
#define HOLD_MS 60000

/* Milliseconds since boot, only needed when the inbox is saved. */
#ifdef CONFIG_MESSAGES_STORE_ADDR
#define nowMs() getTick()
#else
#define nowMs() 0
#endif

static void markDirty(void)
{
    dirty = true;
    dirtyTick = nowMs();
}

#ifdef CONFIG_MESSAGES_STORE_ADDR

/*
 * The inbox is kept in a small area of the external flash, so that it
 * survives a change to a mode without messages and a power cycle. It is
 * written a short while after the last change, when the storage is released
 * and never while a message is being sent.
 *
 * Layout: header, then one record per entry, oldest first, each followed by
 * its body (bodyLen bytes, no terminator). Saved in turn to two copies
 * (core/nvm_ab.h), so that a power loss while saving keeps the inbox saved
 * before.
 */
#ifndef CONFIG_MESSAGES_STORE_ADDR_B
#error "CONFIG_MESSAGES_STORE_ADDR_B: second copy of the inbox needed"
#endif
#ifndef CONFIG_MESSAGES_STORE_SIZE
#define CONFIG_MESSAGES_STORE_SIZE 0x2000
#endif

#define STORE_MAGIC 0x494D // "MI"

struct storeHeader {
    uint16_t magic;
    uint16_t crc; // CRC-CCITT of everything after the header
    uint16_t count;
    uint16_t length;
} __attribute__((packed));

struct storeRecord {
    uint16_t type;
    uint8_t mode;
    uint8_t direction;
    uint8_t status;
    uint8_t unread;
    char sender[MSG_ADDR_MAX_LEN];
    char recipient[MSG_ADDR_MAX_LEN];
    char via[MSG_ADDR_MAX_LEN];
    datetime_t time;
    uint16_t bodyLen;
} __attribute__((packed));

_Static_assert(sizeof(struct storeHeader)
                       + (CONFIG_MESSAGES_MAX_ENTRIES
                          * sizeof(struct storeRecord))
                       + CONFIG_MESSAGES_POOL_BYTES + NVM_AB_TRAILER
                   <= CONFIG_MESSAGES_STORE_SIZE,
               "the saved inbox must fit its flash area");

static const struct nvmAb storeAb = {
    .addr = { CONFIG_MESSAGES_STORE_ADDR, CONFIG_MESSAGES_STORE_ADDR_B },
    .size = CONFIG_MESSAGES_STORE_SIZE,
};

/**
 * Read the header of a copy and check its data, true if it is valid. The
 * header is returned in arg.
 */
static bool storeValid(uint32_t addr, void *arg)
{
    struct storeHeader *hdr = (struct storeHeader *)arg;

    if (nvm_read(0, 0, addr, hdr, sizeof(*hdr)) < 0)
        return false;

    if ((hdr->magic != STORE_MAGIC)
        || (hdr->count > CONFIG_MESSAGES_MAX_ENTRIES)
        || (hdr->length
            > (CONFIG_MESSAGES_STORE_SIZE - sizeof(*hdr) - NVM_AB_TRAILER)))
        return false;

    // CRC of the data, read in small pieces
    uint8_t buf[64];
    uint16_t crc = 0;
    uint32_t pos = addr + sizeof(*hdr);
    size_t left = hdr->length;
    while (left > 0) {
        size_t chunk = (left > sizeof(buf)) ? sizeof(buf) : left;
        if (nvm_read(0, 0, pos, buf, chunk) < 0)
            return false;

        crc = crc_ccitt_update(crc, buf, chunk);
        pos += chunk;
        left -= chunk;
    }

    return crc == hdr->crc;
}

static void storeSave(struct messageCtx *ctx)
{
    size_t len = 0;
    for (size_t i = 0; i < ctx->numEntries; i++)
        len += sizeof(struct storeRecord) + entryAt(ctx, i)->bodyLen;

    uint8_t *buf = malloc(sizeof(struct storeHeader) + len);
    if (buf == NULL)
        return;

    uint8_t *ptr = buf + sizeof(struct storeHeader);
    for (size_t i = 0; i < ctx->numEntries; i++) {
        const struct message *entry = entryAt(ctx, i);
        struct storeRecord rec;

        memset(&rec, 0, sizeof(rec));
        rec.type = entry->type;
        rec.mode = entry->mode;
        rec.direction = entry->direction;
        // A transmission cut short by a power cycle did not complete
        rec.status = (entry->status == MSG_STATUS_SENDING) ? MSG_STATUS_FAILED :
                                                             entry->status;
        rec.unread = entry->unread;
        memcpy(rec.sender, entry->sender, MSG_ADDR_MAX_LEN);
        memcpy(rec.recipient, entry->recipient, MSG_ADDR_MAX_LEN);
        memcpy(rec.via, entry->via, MSG_ADDR_MAX_LEN);
        rec.time = entry->time;
        rec.bodyLen = entry->bodyLen;

        memcpy(ptr, &rec, sizeof(rec));
        ptr += sizeof(rec);
        memcpy(ptr, entry->body, entry->bodyLen);
        ptr += entry->bodyLen;
    }

    struct storeHeader hdr;
    hdr.magic = STORE_MAGIC;
    hdr.count = ctx->numEntries;
    hdr.length = len;
    hdr.crc = crc_ccitt(buf + sizeof(hdr), len);
    memcpy(buf, &hdr, sizeof(hdr));

    struct storeHeader scratch;
    nvmAb_write(&storeAb, storeValid, &scratch, buf, sizeof(hdr) + len);

    free(buf);
}

static void storeLoad(struct messageCtx *ctx)
{
    struct storeHeader hdr;

    const uint32_t addr = nvmAb_current(&storeAb, storeValid, &hdr);
    if ((addr == 0) || (storeValid(addr, &hdr) == false))
        return;

    uint8_t *buf = malloc(hdr.length + 1);
    if (buf == NULL)
        return;

    if ((nvm_read(0, 0, addr + sizeof(hdr), buf, hdr.length) < 0)
        || (crc_ccitt(buf, hdr.length) != hdr.crc)) {
        free(buf);
        return;
    }

    const uint8_t *ptr = buf;
    const uint8_t *end = buf + hdr.length;
    for (uint16_t i = 0; i < hdr.count; i++) {
        struct storeRecord rec;

        if ((size_t)(end - ptr) < sizeof(rec))
            break;

        memcpy(&rec, ptr, sizeof(rec));
        ptr += sizeof(rec);
        if ((rec.bodyLen >= MSG_BODY_MAX_LEN)
            || ((size_t)(end - ptr) < rec.bodyLen))
            break;

        struct message msg;
        memset(&msg, 0, sizeof(msg));
        msg.body = (const char *)ptr;
        msg.bodyLen = rec.bodyLen;
        msg.type = rec.type;
        msg.mode = rec.mode;
        msg.direction = rec.direction;
        msg.status = rec.status;
        msg.unread = rec.unread;
        memcpy(msg.sender, rec.sender, MSG_ADDR_MAX_LEN);
        memcpy(msg.recipient, rec.recipient, MSG_ADDR_MAX_LEN);
        memcpy(msg.via, rec.via, MSG_ADDR_MAX_LEN);
        msg.sender[MSG_ADDR_MAX_LEN - 1] = '\0';
        msg.recipient[MSG_ADDR_MAX_LEN - 1] = '\0';
        msg.via[MSG_ADDR_MAX_LEN - 1] = '\0';
        msg.time = rec.time;
        ptr += rec.bodyLen;

        // Restored, not new: does not count as an arrival nor a notice
        size_t arrivals = ctx->newArrivals;
        uint32_t notice = noticeSeq;
        messages_store(&msg);
        ctx->newArrivals = arrivals;
        noticeSeq = notice;
    }

    free(buf);
}

#else

static void storeSave(struct messageCtx *ctx)
{
    (void)ctx;
}

static void storeLoad(struct messageCtx *ctx)
{
    (void)ctx;
}

#endif

void messages_setTime(datetime_t now)
{
    clockNow = now;
}

void messages_init(void)
{
    memset(sources, 0, sizeof(sources));
    numSources = 0;
    nextSequence = 1;
    noticeSeq = 0;
    dirty = false;
    held = false;
    free(ctx);
    ctx = NULL;
}

void messages_terminate(void)
{
    // Saved in any case: at power off nobody waits for the rtx stage
    if ((ctx != NULL) && dirty)
        storeSave(ctx);
    dirty = false;

    if ((ctx != NULL) && slotsBusy(ctx))
        return;

    /*
     * Entries get new sequence numbers when they are loaded again, and a
     * message still unread then is a restored one: no notice for it.
     */
    noticeSeq = 0;

    free(ctx);
    ctx = NULL;
}

int messages_registerSource(const struct messageSrc *src)
{
    if ((src == NULL) || (src->processRx == NULL) || (src->formatTx == NULL))
        return -EINVAL;

    if (findSource(sources, numSources, src->mode) != NULL)
        return -EEXIST;

    if (numSources == ARRAY_SIZE(sources))
        return -ENOSPC;

    sources[numSources++] = src;
    return 0;
}

size_t messages_task(uint8_t mode)
{
    const struct messageSrc *src = findSource(sources, numSources, mode);

    if (held && ((nowMs() - holdTick) > HOLD_MS))
        held = false;

    if (ctx == NULL) {
        if ((src == NULL) && (held == false))
            return 0;

        ctx = allocate();
        if (ctx == NULL)
            return 0;

        storeLoad(ctx);
        dirty = false;
    }

    for (size_t i = 0; i < ARRAY_SIZE(ctx->rxSlots); i++)
        handleRx(sources, numSources, &ctx->rxSlots[i], src, mode);

    handleTx(ctx);

    /*
     * No source for the current mode: release the storage as soon as the
     * rtx stage has handed back every descriptor, dropping the content.
     * A host tool working on the inbox delays that.
     */
    if ((src == NULL) && (held == false)) {
        messages_terminate();
        return 0;
    }

    if (dirty && ((nowMs() - dirtyTick) > STORE_DELAY_MS)
        && (ctx->txSlot.desc.status != PKT_STATUS_SUBMITTED)) {
        storeSave(ctx);
        dirty = false;
    }

    size_t arrivals = ctx->newArrivals;
    ctx->newArrivals = 0;
    return arrivals;
}

bool messages_hold(void)
{
#ifdef CONFIG_MESSAGES_STORE_ADDR
    if (numSources > 0) {
        held = true;
        holdTick = nowMs();
    }
#endif

    return held || (ctx != NULL);
}

bool messages_isLoaded(void)
{
    return ctx != NULL;
}

size_t messages_count(void)
{
    if (ctx == NULL)
        return 0;

    return ctx->numEntries;
}

uint32_t messages_noticeSequence(void)
{
    if ((ctx == NULL) || (noticeSeq == 0))
        return 0;

    size_t idx = messages_findBySequence(noticeSeq);
    if ((idx == SIZE_MAX)
        || (entryAt(ctx, ctx->numEntries - idx - 1)->unread == 0)) {
        noticeSeq = 0;
        return 0;
    }

    return noticeSeq;
}

void messages_clearNotice(void)
{
    noticeSeq = 0;
}

size_t messages_countUnread(void)
{
    size_t unread = 0;

    for (size_t i = 0; i < messages_count(); i++) {
        if (entryAt(ctx, i)->unread != 0)
            unread++;
    }

    return unread;
}

/*
 * Seconds since the start of the month, or -1 if the time is unknown.
 */
static int32_t monthSeconds(const datetime_t *t)
{
    if (timeUnset(t))
        return -1;

    return (((int32_t)t->date * 24 + t->hour) * 60 + t->minute) * 60
         + t->second;
}

bool messages_isRecentDuplicate(const struct message *msg)
{
    if ((msg == NULL) || (ctx == NULL))
        return false;

    int32_t now = monthSeconds(&clockNow);
    size_t depth = (ctx->numEntries < MSG_DUP_DEPTH) ? ctx->numEntries :
                                                       MSG_DUP_DEPTH;

    for (size_t i = 0; i < depth; i++) {
        const struct message *entry = entryAt(ctx, ctx->numEntries - i - 1);

        if ((entry->direction != MSG_DIR_RX) || (entry->mode != msg->mode)
            || (entry->bodyLen != msg->bodyLen)
            || (strncmp(entry->sender, msg->sender, MSG_ADDR_MAX_LEN) != 0)
            || (strncmp(entry->recipient, msg->recipient, MSG_ADDR_MAX_LEN)
                != 0)
            || (memcmp(entry->body, msg->body, msg->bodyLen) != 0))
            continue;

        // Without a clock only the newest entry counts as a repeat
        int32_t then = monthSeconds(&entry->time);
        if ((now < 0) || (then < 0) || (entry->time.month != clockNow.month))
            return (i == 0);

        int32_t age = now - then;
        if ((age >= 0) && (age <= MSG_DUP_WINDOW_S))
            return true;
    }

    return false;
}

const struct message *messages_get(size_t idx)
{
    if (idx >= messages_count())
        return NULL;

    return entryAt(ctx, ctx->numEntries - idx - 1);
}

size_t messages_findBySequence(uint32_t sequence)
{
    for (size_t i = 0; i < messages_count(); i++) {
        if (entryAt(ctx, i)->sequence == sequence)
            return ctx->numEntries - i - 1;
    }

    return SIZE_MAX;
}

int32_t messages_store(const struct message *msg)
{
    if ((msg == NULL) || ((msg->body == NULL) && (msg->bodyLen != 0)))
        return -EINVAL;

    if (msg->bodyLen >= MSG_BODY_MAX_LEN)
        return -EMSGSIZE;

    if (ctx == NULL)
        return -ENODEV;

    if (ctx->numEntries == ARRAY_SIZE(ctx->entries))
        removeEntry(ctx, 0);

    size_t offset = poolAlloc(ctx, msg->bodyLen);
    if (msg->bodyLen > 0)
        memcpy(&ctx->pool[offset], msg->body, msg->bodyLen);
    ctx->pool[offset + msg->bodyLen] = '\0';

    struct message *entry = entryAt(ctx, ctx->numEntries);
    ctx->numEntries++;
    *entry = *msg;
    entry->body = &ctx->pool[offset];
    entry->sequence = nextSequence++;
    entry->sender[MSG_ADDR_MAX_LEN - 1] = '\0';
    entry->recipient[MSG_ADDR_MAX_LEN - 1] = '\0';
    entry->via[MSG_ADDR_MAX_LEN - 1] = '\0';
    if (timeUnset(&entry->time))
        entry->time = clockNow;
    markDirty();

    if ((entry->direction == MSG_DIR_RX) && (entry->unread != 0)) {
        ctx->newArrivals++;
        noticeSeq = entry->sequence;
    }

    return (int32_t)entry->sequence;
}

int messages_setStatus(uint32_t sequence, enum messageStatus status)
{
    size_t idx = messages_findBySequence(sequence);
    if (idx == SIZE_MAX)
        return -ENOENT;

    entryAt(ctx, ctx->numEntries - idx - 1)->status = status;
    markDirty();
    return 0;
}

int messages_markRead(size_t idx, bool read)
{
    if (idx >= messages_count())
        return -ENOENT;

    struct message *entry = entryAt(ctx, ctx->numEntries - idx - 1);
    uint8_t unread = read ? 0 : 1;
    if (entry->unread != unread) {
        entry->unread = unread;
        markDirty();
    }
    return 0;
}

int messages_delete(size_t idx)
{
    if (idx >= messages_count())
        return -ENOENT;

    removeEntry(ctx, ctx->numEntries - idx - 1);
    markDirty();
    return 0;
}

size_t messages_deleteUpTo(uint32_t last)
{
    size_t deleted = 0;

    // Entries are kept in the order of their sequence numbers
    while ((messages_count() > 0) && (entryAt(ctx, 0)->sequence <= last)) {
        removeEntry(ctx, 0);
        deleted++;
    }

    if (deleted > 0)
        markDirty();

    return deleted;
}

bool messages_canCompose(uint8_t mode)
{
    return (findSource(sources, numSources, mode) != NULL) && (ctx != NULL);
}

const char *messages_broadcastAddr(uint8_t mode)
{
    const struct messageSrc *src = findSource(sources, numSources, mode);

    return (src != NULL) ? src->broadcastAddr : NULL;
}

int messages_send(const struct message *msg)
{
    if (msg == NULL)
        return -EINVAL;

    if (findSource(sources, numSources, msg->mode) == NULL)
        return -ENOENT;

    if (ctx == NULL)
        return -ENODEV;

    struct message entry = *msg;
    entry.direction = MSG_DIR_TX;
    entry.status = MSG_STATUS_SENDING;
    entry.unread = 0;

    int32_t seq = messages_store(&entry);
    if (seq < 0)
        return seq;

    /* The entry just stored is the newest one. */
    struct message *stored = entryAt(ctx, ctx->numEntries - 1);
    int ret = transmit(ctx, sources, numSources, stored);
    if (ret != 0)
        stored->status = MSG_STATUS_FAILED;

    return ret;
}
