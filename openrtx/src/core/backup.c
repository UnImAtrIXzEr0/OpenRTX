/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/backup.h"
#include "core/xmodem.h"
#include "core/nvmem_device.h"
#include <string.h>

extern const struct nvmDevice eflash;

#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
static const size_t EFLASH_SIZE = 1024*1024;    // 1 MB
#else
static const size_t EFLASH_SIZE = 16*1024*1024; // 16 MB
#endif

static const size_t SECTOR_SIZE = 4096;

static size_t memAddr = 0;

static int getDataCallback(uint8_t *ptr, size_t size)
{
    if((memAddr + size) > EFLASH_SIZE) return -1;
    if(nvm_devRead(&eflash, memAddr, ptr, size) < 0) return -1;
    memAddr += size;
    return 0;
}

static void writeDataCallback(uint8_t *ptr, size_t size)
{
    if((memAddr + size) > EFLASH_SIZE) return;

    // Erase each 4kB sector before writing its first byte
    size_t firstSector = (memAddr + SECTOR_SIZE - 1) / SECTOR_SIZE;
    size_t endSector   = (memAddr + size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    for(size_t sec = firstSector; sec < endSector; sec++)
        nvm_devErase(&eflash, sec * SECTOR_SIZE, SECTOR_SIZE);

    nvm_devWrite(&eflash, memAddr, ptr, size);
    memAddr += size;
}

void eflash_dump()
{
    memAddr = 0;
    xmodem_sendData(EFLASH_SIZE, getDataCallback);
}

void eflash_restore()
{
    memAddr = 0;
    xmodem_receiveData(EFLASH_SIZE, writeDataCallback);
}
