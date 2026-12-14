/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/backup.h"
#include "core/xmodem.h"
#include "core/nvmem_device.h"
#include "core/nvmem_access.h"
#include "core/state.h"
#include "rtx/rtx.h"
#include "interfaces/platform.h"
#include "drivers/usb_vcom.h"
#include <string.h>
#include <stdbool.h>

extern const struct nvmDevice eflash;

#if defined(PLATFORM_GD77) || defined(PLATFORM_DM1801)
static const size_t EFLASH_SIZE = 1024*1024;    // 1 MB
#else
static const size_t EFLASH_SIZE = 16*1024*1024; // 16 MB
#endif

static const size_t SECTOR_SIZE = 4096;

static size_t memAddr = 0;

/*
 * A restore may start with a segment header block instead of a raw image
 * starting at address 0. This lets a host (e.g. a codeplug editor) rewrite
 * only some regions of the flash in a single transfer:
 *
 *  offset 0: "ORTXSEG1" magic
 *  offset 8: number of segments (uint32, little endian, 1..RESTORE_MAX_SEGS)
 *  offset 12: per segment start address and length (2 x uint32, LE). Both
 *             must be multiples of the 4 kB sector size.
 *
 * The data of all segments follows the header block, in the given order.
 */
#define RESTORE_MAX_SEGS 64

static const char SEG_MAGIC[8] = { 'O', 'R', 'T', 'X', 'S', 'E', 'G', '1' };

/*
 * Flash regions a segmented restore may write. A plain image (no segment
 * header) is the radio's own full backup and may write everything. On the
 * MD-UV3x0 and MD-3x0 the segments are limited to the codeplug areas: the
 * TYT/OpenRTX codeplug and the old DMR contact database. The OpenRTX
 * settings and VFO at the end of the flash are never written by a segment.
 */
struct flashRegion
{
    uint32_t start;
    uint32_t end;   // Exclusive
};

#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0)
static const struct flashRegion segAllowed[] =
{
    { 0x002000, 0x040000 },     // TYT general settings, zones, lists
    { 0x110000, 0x1A0000 },     // TYT channels and contacts, RTXC codeplug
    { 0x200000, 0xFB0000 },     // DMR contact database (cleanup only)
};
#else
static const struct flashRegion segAllowed[] =
{
    { 0x000000, 0xFFFFFFFF },
};
#endif

static bool segmentAllowed(uint32_t addr, uint32_t len)
{
    for(size_t i = 0; i < (sizeof(segAllowed) / sizeof(segAllowed[0])); i++)
    {
        if((addr >= segAllowed[i].start) && ((addr + len) <= segAllowed[i].end))
            return true;
    }

    return false;
}

/*
 * Security registers of the SPI flash, holding the calibration data and the
 * hardware information on the MD-UV3x0 and MD-3x0 (NVM areas 1 to 3, 256
 * bytes each). They are read for a full device backup, never written here.
 */
#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0)
#define SECREG_FIRST_AREA 1
#define SECREG_NUM        3
#define SECREG_SIZE       256
#else
#define SECREG_NUM        0
#endif

static bool fullDump = false;

static bool     firstBlock;
static uint32_t numSegs;
static uint32_t segAddr[RESTORE_MAX_SEGS];
static uint32_t segLen[RESTORE_MAX_SEGS];
static uint32_t curSeg;
static uint32_t segOffset;

static inline uint32_t readLe32(const uint8_t *p)
{
    return  ((uint32_t) p[0])        | (((uint32_t) p[1]) << 8)
         | (((uint32_t) p[2]) << 16) | (((uint32_t) p[3]) << 24);
}

static int getDataCallback(uint8_t *ptr, size_t size)
{
    if((memAddr + size) > EFLASH_SIZE) return -1;
    if(nvm_devRead(&eflash, memAddr, ptr, size) < 0) return -1;
    memAddr += size;
    return 0;
}

/**
 * Write data to the flash, erasing each 4kB sector before writing its first
 * byte. Writes must proceed linearly from a sector-aligned address.
 */
static void writeLinear(uint32_t addr, const uint8_t *ptr, size_t size)
{
    if((addr + size) > EFLASH_SIZE) return;

    size_t firstSector = (addr + SECTOR_SIZE - 1) / SECTOR_SIZE;
    size_t endSector   = (addr + size + SECTOR_SIZE - 1) / SECTOR_SIZE;
    for(size_t sec = firstSector; sec < endSector; sec++)
        nvm_devErase(&eflash, sec * SECTOR_SIZE, SECTOR_SIZE);

    nvm_devWrite(&eflash, addr, ptr, size);
}

static bool parseSegmentHeader(const uint8_t *ptr, size_t size)
{
    if((size < 12) || (memcmp(ptr, SEG_MAGIC, sizeof(SEG_MAGIC)) != 0))
        return false;

    uint32_t count = readLe32(ptr + 8);
    if((count == 0) || (count > RESTORE_MAX_SEGS) || ((12 + 8 * count) > size))
        return false;

    for(uint32_t i = 0; i < count; i++)
    {
        uint32_t addr = readLe32(ptr + 12 + 8 * i);
        uint32_t len  = readLe32(ptr + 16 + 8 * i);

        // Reject the whole header on bad segments, nothing gets written
        if(((addr % SECTOR_SIZE) != 0) || ((len % SECTOR_SIZE) != 0) ||
           ((addr + len) > EFLASH_SIZE) || ((addr + len) < addr) ||
           (segmentAllowed(addr, len) == false))
        {
            numSegs = 0;
            return true;
        }

        segAddr[i] = addr;
        segLen[i]  = len;
    }

    numSegs = count;
    return true;
}

static void writeDataCallback(uint8_t *ptr, size_t size)
{
    if(firstBlock)
    {
        firstBlock = false;
        curSeg     = 0;
        segOffset  = 0;

        if(parseSegmentHeader(ptr, size))
            return;

        // Plain image starting at address 0
        numSegs   = 1;
        segAddr[0] = 0;
        segLen[0]  = EFLASH_SIZE;
    }

    while((size > 0) && (curSeg < numSegs))
    {
        size_t chunk = segLen[curSeg] - segOffset;
        if(chunk > size) chunk = size;

        writeLinear(segAddr[curSeg] + segOffset, ptr, chunk);

        segOffset += chunk;
        ptr       += chunk;
        size      -= chunk;

        if(segOffset >= segLen[curSeg])
        {
            curSeg++;
            segOffset = 0;
        }
    }
}

#if SECREG_NUM > 0
/*
 * Full device backup: one 1 kB block with the security registers (one after
 * the other, then 0xFF), followed by the whole flash.
 */
static bool secRegsSent;

static int getFullDataCallback(uint8_t *ptr, size_t size)
{
    if(secRegsSent)
        return getDataCallback(ptr, size);

    secRegsSent = true;
    memset(ptr, 0xFF, size);
    for(size_t i = 0; i < SECREG_NUM; i++)
    {
        if(((i + 1) * SECREG_SIZE) > size)
            break;

        if(nvm_read(SECREG_FIRST_AREA + i, 0, 0, ptr + (i * SECREG_SIZE),
                    SECREG_SIZE) < 0)
            return -1;
    }

    return 0;
}
#endif

void eflash_dump()
{
    memAddr = 0;

#if SECREG_NUM > 0
    if(fullDump)
    {
        fullDump    = false;
        secRegsSent = false;
        xmodem_sendData(1024 + EFLASH_SIZE, getFullDataCallback);
        return;
    }
#endif

    xmodem_sendData(EFLASH_SIZE, getDataCallback);
}

void eflash_restore()
{
    firstBlock = true;
    numSegs    = 0;
    // One extra block for an optional segment header
    xmodem_receiveData(EFLASH_SIZE + 1024, writeDataCallback);
}


/*
 * Host commands on the USB serial port, see backup.h.
 */

#ifndef GIT_VERSION
#define GIT_VERSION "unknown"
#endif

#if defined(PLATFORM_MDUV3x0)
#define USB_PLATFORM_NAME "MD-UV3x0"
#elif defined(PLATFORM_MD3x0)
#define USB_PLATFORM_NAME "MD-3x0"
#else
#define USB_PLATFORM_NAME "unknown"
#endif

/*
 * Capabilities listed after the protocol name in the "ORTX?" reply:
 *  FULL "ORTX-READ-FULL" sends the security registers (calibration,
 *       hardware info) in front of the flash backup
 *  WL   segmented restores are limited to the codeplug areas
 *  RTXC an OpenRTX codeplug written to 0x110000 (see cps_rtxc_flash.h) is
 *       used instead of the TYT codeplug
 */
#if defined(PLATFORM_MDUV3x0)
#define USB_CAP_RTXC " RTXC"
#else
#define USB_CAP_RTXC ""
#endif

#if SECREG_NUM > 0
#define USB_CAPABILITIES " FULL WL" USB_CAP_RTXC
#else
#define USB_CAPABILITIES "" USB_CAP_RTXC
#endif

static char   usbCmd[24];
static size_t usbCmdLen = 0;

static void usbReply(const char *msg)
{
    vcom_writeBlock(msg, strlen(msg));
    vcom_writeBlock("\r\n", 2);
}

static bool radioTransmitting()
{
    const rtxStatus_t *status = rtx_getStatus();
    return (status->opStatus == TX) || platform_getPttStatus();
}

static void usbHandleCommand(const char *cmd)
{
    if(strcmp(cmd, "ORTX?") == 0)
    {
        usbReply("OpenRTX " USB_PLATFORM_NAME " " GIT_VERSION " ORTXSEG1"
                 USB_CAPABILITIES);
        return;
    }

    bool full = false;
#if SECREG_NUM > 0
    full = (strcmp(cmd, "ORTX-READ-FULL") == 0);
#endif
    bool backup  = (strcmp(cmd, "ORTX-READ") == 0) || full;
    bool restore = (strcmp(cmd, "ORTX-WRITE") == 0);
    if((backup == false) && (restore == false))
        return;

    if(radioTransmitting() || state.backup_eflash || state.restore_eflash)
    {
        usbReply("BUSY");
        return;
    }

    usbReply(full ? "OK FULL" : (backup ? "OK BACKUP" : "OK RESTORE"));
    fullDump        = full;
    state.devStatus = DATATRANSFER;
    if(backup)
        state.backup_eflash = true;
    else
        state.restore_eflash = true;
}

void eflash_pollUsbCommand()
{
    char c;
    while(vcom_readBlock(&c, 1) == 1)
    {
        if((c == '\r') || (c == '\n'))
        {
            if(usbCmdLen == 0)
                continue;

            usbCmd[usbCmdLen] = '\0';
            usbCmdLen = 0;
            usbHandleCommand(usbCmd);

            // Leave the rest of the input to the transfer, if one starts
            if(state.backup_eflash || state.restore_eflash)
                return;
        }
        else if(usbCmdLen < (sizeof(usbCmd) - 1))
        {
            usbCmd[usbCmdLen++] = c;
        }
        else
        {
            // Too long for any command: drop it
            usbCmdLen = 0;
        }
    }
}
