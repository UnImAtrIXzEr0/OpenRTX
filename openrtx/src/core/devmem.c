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
 * empty. A free slot is written in place, changing or clearing a used one
 * rewrites its whole sector.
 */
#define DEVMEM_SECTOR 4096
#define DEVMEM_MAGIC 0x4D44 // "DM"

struct devmemRecord {
    uint16_t magic;
    uint16_t crc;
    channel_t channel;
} __attribute__((packed));

#define DEVMEM_SLOTS_PER_SECTOR (DEVMEM_SECTOR / sizeof(struct devmemRecord))

static uint8_t sectorBuf[DEVMEM_SECTOR];

static uint32_t devmem_recordAddr(uint16_t slot)
{
    uint32_t sector = slot / DEVMEM_SLOTS_PER_SECTOR;
    uint32_t index = slot % DEVMEM_SLOTS_PER_SECTOR;

    return CONFIG_DEVMEM_ADDR + (sector * DEVMEM_SECTOR)
         + (index * sizeof(struct devmemRecord));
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

    const uint32_t addr = devmem_recordAddr(slot);
    const uint32_t sector = addr
                          - ((addr - CONFIG_DEVMEM_ADDR) % DEVMEM_SECTOR);
    const uint32_t offset = addr - sector;

    memset(&rec, 0xFF, sizeof(rec));
    if (channel != NULL) {
        rec.magic = DEVMEM_MAGIC;
        memcpy(&rec.channel, channel, sizeof(channel_t));
        rec.crc = crc_ccitt(&rec.channel, sizeof(channel_t));
    }

    int ret = nvm_read(0, 0, sector, sectorBuf, sizeof(sectorBuf));
    if (ret < 0)
        return ret;

    // Nothing to do if the record is already there
    if (memcmp(&sectorBuf[offset], &rec, sizeof(rec)) == 0)
        return 0;

    // A slot which is still erased can be written in place. This is the
    // usual case, saving to a free slot, and it does not put the other
    // slots of the sector at risk if the power is lost meanwhile.
    bool erased = true;
    for (size_t i = 0; i < sizeof(rec); i++) {
        if (sectorBuf[offset + i] != 0xFF) {
            erased = false;
            break;
        }
    }

    if (erased)
        return nvm_write(0, 0, addr, &rec, sizeof(rec));

    memcpy(&sectorBuf[offset], &rec, sizeof(rec));

    ret = nvm_erase(0, 0, sector, DEVMEM_SECTOR);
    if (ret < 0)
        return ret;

    return nvm_write(0, 0, sector, sectorBuf, sizeof(sectorBuf));
}

#else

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
