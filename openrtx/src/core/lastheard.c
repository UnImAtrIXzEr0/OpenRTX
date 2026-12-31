/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/lastheard.h"
#include "core/crc.h"
#include "core/nvmem_access.h"
#include "core/utils.h"
#include "hwconfig.h"
#include <ctype.h>
#include <string.h>

#ifdef CONFIG_LASTHEARD_ADDR
// Smaller sectors are refused by the flash driver: nothing would be stored
_Static_assert(LASTHEARD_SECTOR_SIZE == 4096, "wrong Last Heard sector size");
#endif

/*
 * A transmission ends after this time without the station, so that short
 * fades do not split it.
 */
#define LASTHEARD_GAP_MS 2000

/*
 * A repeater sends its own callsign as source and names the station it relays
 * only now and then: MMDVMHost in the first frame and in every eighth link
 * setup data, about 2 s apart. Within this time (two of them, one may be lost)
 * the repeater and the station are taken as one transmission.
 */
#define LASTHEARD_RELAY_MS 4500

#define LASTHEARD_NO_SEQ 0xFFFFFFFFUL
#define LASTHEARD_LIVE 0xFFFF // Station list: transmission still going
#define LASTHEARD_CRC_LEN (LASTHEARD_RECORD_SIZE - 2)
#define LASTHEARD_CALL_BYTES 6
#define LASTHEARD_WRITE_TRIES 3 // Slots tried per record, limits erases

struct station {
    uint16_t slot;  // Newest record, or LASTHEARD_LIVE
    uint16_t count; // Transmissions in the log
    char call[LASTHEARD_CALL_LEN];
};

struct transmission {
    long long start; // System tick of the first frame
    long long last;  // System tick of the last frame
    int32_t rssiSum;
    uint16_t rssiCount;
    bool active;
    struct lastheardEntry entry;
};

static struct station stations[LASTHEARD_STATIONS];
static uint8_t numStations;
static struct transmission cur;
static uint32_t nextSeq;
static uint16_t nextSlot;
static uint16_t session;
static bool sectorValid[LASTHEARD_SECTORS]; // Header has the magic word

static const char alphabet[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/.";
#define M17_CALL_MAX 262144000000000ULL // 40^9

#ifndef CONFIG_LASTHEARD_ADDR
// Radios without a flash area for the log keep a short one in RAM
static uint8_t ram[LASTHEARD_SECTORS * LASTHEARD_SECTOR_SIZE];
#endif

/*
 * Storage of the log. The implementation is chosen inside each function, so
 * that each function is defined once (coverage tools need that).
 */
static int store_read(uint32_t offset, void *data, size_t len)
{
#ifdef CONFIG_LASTHEARD_ADDR
    return nvm_read(0, 0, CONFIG_LASTHEARD_ADDR + offset, data, len);
#else
    memcpy(data, &ram[offset], len);
    return 0;
#endif
}

static int store_write(uint32_t offset, const void *data, size_t len)
{
#ifdef CONFIG_LASTHEARD_ADDR
    return nvm_write(0, 0, CONFIG_LASTHEARD_ADDR + offset, data, len);
#else
    memcpy(&ram[offset], data, len);
    return 0;
#endif
}

static int store_erase(uint32_t offset)
{
#ifdef CONFIG_LASTHEARD_ADDR
    return nvm_erase(0, 0, CONFIG_LASTHEARD_ADDR + offset,
                     LASTHEARD_SECTOR_SIZE);
#else
    memset(&ram[offset], 0xFF, LASTHEARD_SECTOR_SIZE);
    return 0;
#endif
}

void lastheard_encodeCall(const char *call, uint8_t *out)
{
    uint64_t value = 0;
    size_t len = strnlen(call, LASTHEARD_CALL_LEN - 1);

    for (size_t i = len; i > 0; i--) {
        const char *pos = strchr(alphabet, toupper((unsigned char)call[i - 1]));
        uint8_t idx = 0;
        if ((pos != NULL) && (*pos != '\0'))
            idx = pos - alphabet;

        value = (value * 40) + idx;
    }

    for (int i = LASTHEARD_CALL_BYTES - 1; i >= 0; i--) {
        out[i] = value & 0xFF;
        value >>= 8;
    }
}

void lastheard_decodeCall(const uint8_t *in, char *call)
{
    uint64_t value = 0;
    size_t len = 0;

    for (size_t i = 0; i < LASTHEARD_CALL_BYTES; i++)
        value = (value << 8) | in[i];

    if (value >= M17_CALL_MAX) {
        strcpy(call, "ALL"); // M17 broadcast address
        return;
    }

    while ((value != 0) && (len < (LASTHEARD_CALL_LEN - 1))) {
        call[len++] = alphabet[value % 40];
        value /= 40;
    }

    call[len] = '\0';
}

static void putU16(uint8_t *p, uint16_t v)
{
    p[0] = v & 0xFF;
    p[1] = v >> 8;
}

static void putU32(uint8_t *p, uint32_t v)
{
    putU16(p, v & 0xFFFF);
    putU16(p + 2, v >> 16);
}

static uint16_t getU16(const uint8_t *p)
{
    return p[0] | (p[1] << 8);
}

static uint32_t getU32(const uint8_t *p)
{
    return getU16(p) | ((uint32_t)getU16(p + 2) << 16);
}

static void pack(const struct lastheardEntry *e, uint32_t seq, uint8_t *rec)
{
    putU32(&rec[0], seq);
    lastheard_encodeCall(e->src, &rec[4]);
    lastheard_encodeCall(e->dst, &rec[10]);
    lastheard_encodeCall(e->refl, &rec[16]);
    putU32(&rec[22], e->time);
    putU16(&rec[26], e->session);
    putU16(&rec[28], e->duration);
    rec[30] = (uint8_t)e->rssi;
    rec[31] = e->flags;
    putU32(&rec[32], (uint32_t)e->lat);
    putU32(&rec[36], (uint32_t)e->lon);
    lastheard_encodeCall(e->link, &rec[40]);
    putU16(&rec[46], crc_ccitt(rec, LASTHEARD_CRC_LEN));
}

static void unpack(const uint8_t *rec, struct lastheardEntry *e)
{
    lastheard_decodeCall(&rec[4], e->src);
    lastheard_decodeCall(&rec[10], e->dst);
    lastheard_decodeCall(&rec[16], e->refl);
    e->time = getU32(&rec[22]);
    e->session = getU16(&rec[26]);
    e->duration = getU16(&rec[28]);
    e->rssi = (int8_t)rec[30];
    e->flags = rec[31];
    e->lat = (int32_t)getU32(&rec[32]);
    e->lon = (int32_t)getU32(&rec[36]);
    lastheard_decodeCall(&rec[40], e->link);
}

static uint32_t slotOffset(uint16_t slot)
{
    return ((slot / LASTHEARD_PER_SECTOR) * LASTHEARD_SECTOR_SIZE)
         + (((slot % LASTHEARD_PER_SECTOR) + 1) * LASTHEARD_RECORD_SIZE);
}

static bool readSectorValid(uint8_t sector)
{
    uint8_t magic[4];

    if (store_read(sector * LASTHEARD_SECTOR_SIZE, magic, sizeof(magic)) < 0)
        return false;

    return getU32(magic) == LASTHEARD_MAGIC;
}

/*
 * Erase a sector and mark it as part of the log.
 */
static int startSector(uint8_t sector)
{
    uint8_t magic[4];
    uint32_t offset = sector * LASTHEARD_SECTOR_SIZE;

    sectorValid[sector] = false;
    putU32(magic, LASTHEARD_MAGIC);

    if (store_erase(offset) < 0)
        return -1;
    if (store_write(offset, magic, sizeof(magic)) < 0)
        return -1;

    sectorValid[sector] = readSectorValid(sector);
    return sectorValid[sector] ? 0 : -1;
}

/*
 * Read a record, return its sequence number or LASTHEARD_NO_SEQ if the slot
 * is empty or does not hold a valid record.
 */
static uint32_t readRecord(uint16_t slot, uint8_t *rec)
{
    if (sectorValid[slot / LASTHEARD_PER_SECTOR] == false)
        return LASTHEARD_NO_SEQ;

    if (store_read(slotOffset(slot), rec, LASTHEARD_RECORD_SIZE) < 0)
        return LASTHEARD_NO_SEQ;

    if (getU16(&rec[46]) != crc_ccitt(rec, LASTHEARD_CRC_LEN))
        return LASTHEARD_NO_SEQ;

    return getU32(&rec[0]);
}

static bool slotBlank(uint16_t slot)
{
    uint8_t rec[LASTHEARD_RECORD_SIZE];

    if (store_read(slotOffset(slot), rec, sizeof(rec)) < 0)
        return false;

    for (size_t i = 0; i < sizeof(rec); i++) {
        if (rec[i] != 0xFF)
            return false;
    }

    return true;
}

static int findStation(const char *call)
{
    for (uint8_t i = 0; i < numStations; i++) {
        if (strncmp(stations[i].call, call, LASTHEARD_CALL_LEN) == 0)
            return i;
    }

    return -1;
}

static void addStation(const char *call, uint16_t slot)
{
    if (numStations >= LASTHEARD_STATIONS)
        return;

    stations[numStations].slot = slot;
    stations[numStations].count = 1;
    strncpy(stations[numStations].call, call, LASTHEARD_CALL_LEN);
    numStations++;
}

/*
 * Station list from the log, newest first: walk back from the newest record
 * while the sequence numbers go down.
 */
static void buildStations(void)
{
    uint8_t rec[LASTHEARD_RECORD_SIZE];
    uint32_t prevSeq = nextSeq;
    uint16_t slot = nextSlot;

    numStations = 0;
    if (cur.active)
        addStation(cur.entry.src, LASTHEARD_LIVE);

    for (uint16_t i = 0; i < LASTHEARD_SLOTS; i++) {
        slot = (slot == 0) ? (LASTHEARD_SLOTS - 1) : (slot - 1);

        uint32_t seq = readRecord(slot, rec);
        if (seq == LASTHEARD_NO_SEQ)
            continue;
        if (seq >= prevSeq)
            break;

        prevSeq = seq;

        char call[LASTHEARD_CALL_LEN];
        lastheard_decodeCall(&rec[4], call);

        int pos = findStation(call);
        if (pos >= 0)
            stations[pos].count++;
        else
            addStation(call, slot);
    }
}

void lastheard_init(void)
{
    uint8_t rec[LASTHEARD_RECORD_SIZE];
    uint32_t maxSeq = 0;
    uint16_t maxSession = 0;
    uint16_t head = LASTHEARD_SLOTS - 1;

    memset(&cur, 0, sizeof(cur));

    for (uint8_t sector = 0; sector < LASTHEARD_SECTORS; sector++)
        sectorValid[sector] = readSectorValid(sector);

    for (uint16_t slot = 0; slot < LASTHEARD_SLOTS; slot++) {
        uint32_t seq = readRecord(slot, rec);
        if (seq == LASTHEARD_NO_SEQ)
            continue;

        if (seq > maxSeq) {
            maxSeq = seq;
            head = slot;
        }

        if (getU16(&rec[26]) > maxSession)
            maxSession = getU16(&rec[26]);
    }

    nextSeq = maxSeq + 1;
    nextSlot = (head + 1) % LASTHEARD_SLOTS;
    session = maxSession + 1;
    buildStations();
}

/*
 * Append a record. A sector is erased when the log moves into it, slots
 * that are not blank (a write cut by a power loss) are skipped. A failed
 * write moves on to the next slot, a few times at most.
 */
static int appendRecord(const struct lastheardEntry *e)
{
    uint8_t rec[LASTHEARD_RECORD_SIZE];
    uint8_t check[LASTHEARD_RECORD_SIZE];

    pack(e, nextSeq, rec);

    for (uint16_t tries = 0; tries < LASTHEARD_WRITE_TRIES; tries++) {
        uint16_t slot = nextSlot;
        nextSlot = (nextSlot + 1) % LASTHEARD_SLOTS;

        uint8_t sector = slot / LASTHEARD_PER_SECTOR;
        if (((slot % LASTHEARD_PER_SECTOR) == 0)
            || (sectorValid[sector] == false)) {
            if (startSector(sector) < 0)
                continue;
            slot = sector * LASTHEARD_PER_SECTOR;
            nextSlot = (slot + 1) % LASTHEARD_SLOTS;
        } else if (slotBlank(slot) == false) {
            continue;
        }

        if (store_write(slotOffset(slot), rec, sizeof(rec)) < 0)
            continue;
        if (store_read(slotOffset(slot), check, sizeof(check)) < 0)
            continue;
        if (memcmp(rec, check, sizeof(rec)) != 0)
            continue;

        nextSeq++;
        return slot;
    }

    return -1;
}

static void finishTransmission(void)
{
    struct lastheardEntry *e = &cur.entry;
    long long len = cur.last - cur.start;

    e->duration = (len >= 6553500) ? 65535 : (uint16_t)(len / 100);
    if (cur.rssiCount > 0)
        e->rssi = cur.rssiSum / cur.rssiCount;

    cur.active = false;

    int slot = appendRecord(e);
    if (slot < 0) {
        buildStations();
        return;
    }

    // A new sector was erased: older transmissions are gone
    if ((slot % LASTHEARD_PER_SECTOR) == 0) {
        buildStations();
        return;
    }

    int pos = findStation(e->src);
    if (pos >= 0)
        stations[pos].slot = slot;
}

/*
 * Put the station received now at the top of the list.
 */
static void stationToTop(const char *call)
{
    struct station top;
    int pos = findStation(call);

    if (pos >= 0) {
        top = stations[pos];
        top.count++;
    } else {
        memset(&top, 0, sizeof(top));
        top.count = 1;
        strncpy(top.call, call, LASTHEARD_CALL_LEN);
        if (numStations < LASTHEARD_STATIONS)
            numStations++;
        pos = numStations - 1;
    }

    top.slot = LASTHEARD_LIVE;
    memmove(&stations[1], &stations[0], pos * sizeof(stations[0]));
    stations[0] = top;
}

static void startTransmission(const struct lastheardRx *rx, long long now,
                              datetime_t time, bool timeValid)
{
    struct lastheardEntry *e = &cur.entry;

    memset(&cur, 0, sizeof(cur));
    strncpy(e->src, rx->src, LASTHEARD_CALL_LEN - 1);
    e->session = session;
    if (timeValid) {
        e->time = datetime_toSeconds(time);
        e->flags |= LASTHEARD_TIME_VALID;
    } else {
        e->time = now / 1000;
    }

    cur.start = now;
    cur.active = true;
    stationToTop(e->src);
}

static bool hasCall(const char *call)
{
    return (call != NULL) && (call[0] != '\0');
}

static bool sameCall(const char *a, const char *b)
{
    return hasCall(a) && hasCall(b)
        && (strncmp(a, b, LASTHEARD_CALL_LEN - 1) == 0);
}

static void copyCall(char *dst, const char *src)
{
    if (hasCall(src))
        strncpy(dst, src, LASTHEARD_CALL_LEN - 1);
}

void lastheard_update(const struct lastheardRx *rx, long long now,
                      datetime_t time, bool timeValid)
{
    bool heard = rx->receiving && hasCall(rx->src);

    if (heard == false) {
        if (cur.active && ((now - cur.last) >= LASTHEARD_GAP_MS))
            finishTransmission();
        return;
    }

    if (cur.active && (sameCall(cur.entry.src, rx->src) == false)) {
        if (sameCall(cur.entry.link, rx->src) && !hasCall(rx->link)
            && ((now - cur.last) < LASTHEARD_RELAY_MS))
            return; // Reception resumed, the station is not named yet

        if (sameCall(cur.entry.src, rx->link) && !hasCall(cur.entry.link)
            && ((now - cur.start) < LASTHEARD_RELAY_MS)) {
            // The station is named now: it was the one relayed all along
            memset(cur.entry.src, 0, LASTHEARD_CALL_LEN);
            strncpy(cur.entry.src, rx->src, LASTHEARD_CALL_LEN - 1);
            buildStations();
        } else {
            finishTransmission();
        }
    }

    if (cur.active == false)
        startTransmission(rx, now, time, timeValid);

    struct lastheardEntry *e = &cur.entry;
    cur.last = now;
    cur.rssiSum += rx->rssi;
    cur.rssiCount++;
    copyCall(e->dst, rx->dst);
    copyCall(e->refl, rx->refl);
    copyCall(e->link, rx->link);
    if (rx->posValid) {
        e->lat = rx->lat;
        e->lon = rx->lon;
        e->flags |= LASTHEARD_POS_VALID;
    }
}

void lastheard_terminate(void)
{
    if (cur.active)
        finishTransmission();
}

uint8_t lastheard_stationCount(void)
{
    return numStations;
}

int lastheard_station(uint8_t index, struct lastheardEntry *entry,
                      uint16_t *count, bool *live)
{
    if (index >= numStations)
        return -1;

    const struct station *st = &stations[index];
    bool isLive = (st->slot == LASTHEARD_LIVE);

    if (isLive) {
        *entry = cur.entry;
        entry->duration = (cur.last - cur.start) / 100;
        if (cur.rssiCount > 0)
            entry->rssi = cur.rssiSum / cur.rssiCount;
    } else {
        uint8_t rec[LASTHEARD_RECORD_SIZE];
        if (readRecord(st->slot, rec) == LASTHEARD_NO_SEQ)
            return -1;
        unpack(rec, entry);
    }

    if (count != NULL)
        *count = st->count;
    if (live != NULL)
        *live = isLive;

    return 0;
}

int lastheard_age(uint8_t index, long long now, datetime_t time, bool timeValid,
                  uint32_t *age)
{
    struct lastheardEntry e;
    bool live;

    if (lastheard_station(index, &e, NULL, &live) < 0)
        return -1;

    if (live) {
        *age = (now - cur.last) / 1000;
        return 0;
    }

    uint32_t end = e.time + (e.duration / 10);
    uint32_t nowSec;

    if (e.flags & LASTHEARD_TIME_VALID) {
        if (timeValid == false)
            return -1;
        nowSec = datetime_toSeconds(time);
    } else {
        if (e.session != session)
            return -1;
        nowSec = now / 1000;
    }

    *age = (nowSec > end) ? (nowSec - end) : 0;
    return 0;
}

uint16_t lastheard_session(void)
{
    return session;
}
