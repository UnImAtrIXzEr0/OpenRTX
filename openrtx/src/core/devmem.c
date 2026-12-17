/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/devmem.h"
#include "core/nvmem_access.h"
#include "core/crc.h"
#include "hwconfig.h"
#include <string.h>
#include <errno.h>

#ifdef CONFIG_DEVMEM

/*
 * Layout: DEVMEM_SLOTS records, DEVMEM_SLOTS_PER_SECTOR in each 4 kB flash
 * sector. A record holds a magic word, a CRC of the channel and the channel.
 * A slot whose magic word or CRC does not match (erased flash included) is
 * empty. This layout is also read and written by qRTX: do not change it.
 *
 * A free slot is written in place. Changing or clearing a used slot needs
 * the whole sector to be erased and written again: if the power is lost in
 * between, all the slots of that sector would be gone. So the new content
 * of the sector is first written to a journal sector, together with a
 * header saying which sector it belongs to and its CRC. Only then is the
 * sector itself erased and written, and the journal erased afterwards.
 * At power on, devmem_init() finds a complete journal left by an
 * interrupted rewrite and finishes it. Whatever the moment of the power
 * loss, each sector holds either its old or its new content.
 *
 * Journal sector, last sector of the 64 kB device memory region:
 *  offset 0: new content of the sector (DEVMEM_DATA_LEN bytes)
 *  offset DEVMEM_JOURNAL_HDR: header, written after the data has been
 *  verified, its magic word last:
 *      uint16 sector index, uint16 CRC of the data, uint16 inverted CRC,
 *      uint16 reserved (0xFFFF), uint32 magic "DMJ1"
 */
#define DEVMEM_SECTOR 4096
#define DEVMEM_MAGIC 0x4D44 // "DM"

struct devmemRecord {
    uint16_t magic;
    uint16_t crc;
    channel_t channel;
} __attribute__((packed));

struct devmemJournalHdr {
    uint16_t sector;
    uint16_t crc;
    uint16_t crcInv;
    uint16_t reserved;
    uint32_t magic;
} __attribute__((packed));

#define DEVMEM_SLOTS_PER_SECTOR (DEVMEM_SECTOR / sizeof(struct devmemRecord))
#define DEVMEM_SECTORS                                                    \
    ((DEVMEM_SLOTS + DEVMEM_SLOTS_PER_SECTOR - 1) / DEVMEM_SLOTS_PER_SECTOR)
#define DEVMEM_DATA_LEN (DEVMEM_SLOTS_PER_SECTOR * sizeof(struct devmemRecord))
#define DEVMEM_JOURNAL_ADDR (CONFIG_DEVMEM_ADDR + 0xF000)
#define DEVMEM_JOURNAL_HDR (DEVMEM_SECTOR - 16)
#define DEVMEM_JOURNAL_MAGIC 0x314A4D44 // "DMJ1"

_Static_assert(DEVMEM_DATA_LEN <= DEVMEM_JOURNAL_HDR,
               "Device memory records overlap the journal header");
_Static_assert((DEVMEM_SECTORS * DEVMEM_SECTOR) <= 0x3000,
               "Device memory overlaps the M17 stations sector");

static uint8_t sectorBuf[DEVMEM_SECTOR];

static uint32_t devmem_recordAddr(uint16_t slot)
{
    uint32_t sector = slot / DEVMEM_SLOTS_PER_SECTOR;
    uint32_t index = slot % DEVMEM_SLOTS_PER_SECTOR;

    return CONFIG_DEVMEM_ADDR + (sector * DEVMEM_SECTOR)
         + (index * sizeof(struct devmemRecord));
}

/**
 * Compare a flash area with a buffer.
 *
 * @param data: expected content, NULL for erased flash (all 0xFF).
 * @return 0 if equal, 1 if different, a negative error code if the flash
 * could not be read.
 */
static int devmem_compare(uint32_t addr, const uint8_t *data, size_t len)
{
    uint8_t buf[256];

    while (len > 0) {
        size_t chunk = (len > sizeof(buf)) ? sizeof(buf) : len;
        int ret = nvm_read(0, 0, addr, buf, chunk);
        if (ret < 0)
            return ret;

        for (size_t i = 0; i < chunk; i++) {
            uint8_t expected = (data != NULL) ? data[i] : 0xFF;
            if (buf[i] != expected)
                return 1;
        }

        addr += chunk;
        len -= chunk;
        if (data != NULL)
            data += chunk;
    }

    return 0;
}

/**
 * Write data and read it back.
 */
static int devmem_writeVerify(uint32_t addr, const void *data, size_t len)
{
    int ret = nvm_write(0, 0, addr, data, len);
    if (ret < 0)
        return ret;

    ret = devmem_compare(addr, data, len);
    if (ret < 0)
        return ret;

    return (ret == 0) ? 0 : -EIO;
}

/**
 * Erase a sector unless it is erased already, then check it.
 */
static int devmem_eraseSector(uint32_t addr)
{
    int ret = devmem_compare(addr, NULL, DEVMEM_SECTOR);
    if (ret <= 0)
        return ret;

    ret = nvm_erase(0, 0, addr, DEVMEM_SECTOR);
    if (ret < 0)
        return ret;

    ret = devmem_compare(addr, NULL, DEVMEM_SECTOR);
    if (ret < 0)
        return ret;

    return (ret == 0) ? 0 : -EIO;
}

/**
 * Erase a device memory sector and write the first DEVMEM_DATA_LEN bytes of
 * sectorBuf to it.
 */
static int devmem_programSector(uint16_t sector)
{
    const uint32_t addr = CONFIG_DEVMEM_ADDR + (sector * DEVMEM_SECTOR);

    int ret = nvm_erase(0, 0, addr, DEVMEM_SECTOR);
    if (ret < 0)
        return ret;

    return devmem_writeVerify(addr, sectorBuf, DEVMEM_DATA_LEN);
}

/**
 * Rewrite a whole sector with the content of sectorBuf, through the journal.
 */
static int devmem_rewriteSector(uint16_t sector)
{
    struct devmemJournalHdr hdr;

    int ret = devmem_eraseSector(DEVMEM_JOURNAL_ADDR);
    if (ret < 0)
        return ret;

    ret = devmem_writeVerify(DEVMEM_JOURNAL_ADDR, sectorBuf, DEVMEM_DATA_LEN);
    if (ret < 0)
        return ret;

    // Header fields first, the magic word last: once it is there, the
    // journal is complete
    hdr.sector = sector;
    hdr.crc = crc_ccitt(sectorBuf, DEVMEM_DATA_LEN);
    hdr.crcInv = ~hdr.crc;
    hdr.reserved = 0xFFFF;
    hdr.magic = DEVMEM_JOURNAL_MAGIC;

    const uint32_t hdrAddr = DEVMEM_JOURNAL_ADDR + DEVMEM_JOURNAL_HDR;
    const size_t fieldsLen = sizeof(hdr) - sizeof(hdr.magic);
    ret = devmem_writeVerify(hdrAddr, &hdr, fieldsLen);
    if (ret < 0)
        return ret;

    ret = devmem_writeVerify(hdrAddr + fieldsLen, &hdr.magic,
                             sizeof(hdr.magic));
    if (ret < 0)
        return ret;

    ret = devmem_programSector(sector);
    if (ret < 0)
        return ret;

    // Done: drop the journal. Should the power be lost before, the sector
    // is compared with the journal again at the next power on.
    return devmem_eraseSector(DEVMEM_JOURNAL_ADDR);
}

int devmem_init(void)
{
    struct devmemJournalHdr hdr;

    int ret = nvm_read(0, 0, DEVMEM_JOURNAL_ADDR + DEVMEM_JOURNAL_HDR, &hdr,
                       sizeof(hdr));
    if (ret < 0)
        return ret;

    // No complete journal: nothing was interrupted, or the power was lost
    // before the sector itself was touched. A partly written journal is
    // erased before its next use.
    if ((hdr.magic != DEVMEM_JOURNAL_MAGIC) || (hdr.sector >= DEVMEM_SECTORS)
        || (hdr.crcInv != (uint16_t)~hdr.crc))
        return 0;

    ret = nvm_read(0, 0, DEVMEM_JOURNAL_ADDR, sectorBuf, DEVMEM_DATA_LEN);
    if (ret < 0)
        return ret;

    // Data damaged, for instance by a journal erase that was cut short
    // after the sector had been written: the sector is fine, drop it
    if (crc_ccitt(sectorBuf, DEVMEM_DATA_LEN) != hdr.crc)
        return devmem_eraseSector(DEVMEM_JOURNAL_ADDR);

    const uint32_t addr = CONFIG_DEVMEM_ADDR + (hdr.sector * DEVMEM_SECTOR);
    ret = devmem_compare(addr, sectorBuf, DEVMEM_DATA_LEN);
    if (ret < 0)
        return ret;

    if (ret != 0) {
        ret = devmem_programSector(hdr.sector);
        if (ret < 0)
            return ret;
    }

    ret = devmem_eraseSector(DEVMEM_JOURNAL_ADDR);
    if (ret < 0)
        return ret;

    return 1;
}

int devmem_read(uint16_t slot, channel_t *channel)
{
    struct devmemRecord rec;

    if (slot >= DEVMEM_SLOTS)
        return -1;

    memset(channel, 0, sizeof(channel_t));

    if (nvm_read(0, 0, devmem_recordAddr(slot), &rec, sizeof(rec)) < 0)
        return -1;

    if (rec.magic != DEVMEM_MAGIC)
        return 1;

    if (crc_ccitt(&rec.channel, sizeof(channel_t)) != rec.crc)
        return 1;

    memcpy(channel, &rec.channel, sizeof(channel_t));
    channel->name[sizeof(channel->name) - 1] = '\0';
    return 0;
}

int devmem_write(uint16_t slot, const channel_t *channel)
{
    struct devmemRecord rec;

    if (slot >= DEVMEM_SLOTS)
        return -EINVAL;

    const uint16_t sector = slot / DEVMEM_SLOTS_PER_SECTOR;
    const uint32_t sectorAddr = CONFIG_DEVMEM_ADDR + (sector * DEVMEM_SECTOR);
    const uint32_t offset = devmem_recordAddr(slot) - sectorAddr;

    memset(&rec, 0xFF, sizeof(rec));
    if (channel != NULL) {
        rec.magic = DEVMEM_MAGIC;
        memcpy(&rec.channel, channel, sizeof(channel_t));
        rec.crc = crc_ccitt(&rec.channel, sizeof(channel_t));
    }

    int ret = nvm_read(0, 0, sectorAddr, sectorBuf, DEVMEM_DATA_LEN);
    if (ret < 0)
        return ret;

    // Nothing to do if the record is already there
    if (memcmp(&sectorBuf[offset], &rec, sizeof(rec)) == 0)
        return 0;

    // A slot which is still erased can be written in place. This is the
    // usual case, saving to a free slot: an interrupted write leaves a
    // record with a wrong CRC, an empty slot, and the other slots are not
    // touched.
    bool erased = true;
    for (size_t i = 0; i < sizeof(rec); i++) {
        if (sectorBuf[offset + i] != 0xFF) {
            erased = false;
            break;
        }
    }

    if (erased)
        return devmem_writeVerify(sectorAddr + offset, &rec, sizeof(rec));

    memcpy(&sectorBuf[offset], &rec, sizeof(rec));
    return devmem_rewriteSector(sector);
}

#else

int devmem_init(void)
{
    return 0;
}

int devmem_read(uint16_t slot, channel_t *channel)
{
    (void)slot;
    memset(channel, 0, sizeof(channel_t));
    return -1;
}

int devmem_write(uint16_t slot, const channel_t *channel)
{
    (void)slot;
    (void)channel;
    return -ENOTSUP;
}

#endif
