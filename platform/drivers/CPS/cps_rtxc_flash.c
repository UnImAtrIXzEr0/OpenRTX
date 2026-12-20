/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <string.h>
#include "cps_rtxc_flash.h"

static const struct nvmDevice *rtxcDev = NULL;
static uint32_t rtxcData = 0; // Address of the RTXC data
static uint32_t rtxcLen = 0;  // Length of the RTXC data
static cps_header_t rtxcHdr;
static bool rtxcOk = false;

static inline uint32_t readLe32(const uint8_t *p)
{
    return ((uint32_t)p[0]) | (((uint32_t)p[1]) << 8) | (((uint32_t)p[2]) << 16)
         | (((uint32_t)p[3]) << 24);
}

uint32_t rtxcFlash_crc32(uint32_t crc, const uint8_t *data, size_t len)
{
    crc = ~crc;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }

    return ~crc;
}

/*
 * Read from the RTXC data, refusing anything outside of it.
 */
static int readData(uint32_t offset, void *buf, size_t len)
{
    if ((offset > rtxcLen) || (len > (rtxcLen - offset)))
        return -1;

    return nvm_devRead(rtxcDev, rtxcData + offset, buf, len);
}

static uint32_t banksOffset()
{
    return sizeof(cps_header_t) + (rtxcHdr.ct_count * sizeof(contact_t))
         + (rtxcHdr.ch_count * sizeof(channel_t));
}

bool rtxcFlash_open(const struct nvmDevice *dev, uint32_t base, uint32_t size)
{
    uint8_t hdr[RTXC_FLASH_HDR_SIZE];

    rtxcOk = false;
    if ((dev == NULL) || (size <= RTXC_FLASH_HDR_SIZE))
        return false;

    if (nvm_devRead(dev, base, hdr, sizeof(hdr)) < 0)
        return false;

    if (memcmp(hdr, RTXC_FLASH_MAGIC, 8) != 0)
        return false;

    uint32_t len = readLe32(hdr + 8);
    uint32_t crc = readLe32(hdr + 12);
    if ((len < sizeof(cps_header_t)) || (len > (size - RTXC_FLASH_HDR_SIZE)))
        return false;

    // Check the CRC over the whole data, in small chunks
    uint8_t buf[256];
    uint32_t calc = 0;
    for (uint32_t pos = 0; pos < len; pos += sizeof(buf)) {
        size_t chunk = len - pos;
        if (chunk > sizeof(buf))
            chunk = sizeof(buf);

        if (nvm_devRead(dev, base + RTXC_FLASH_HDR_SIZE + pos, buf, chunk) < 0)
            return false;

        calc = rtxcFlash_crc32(calc, buf, chunk);
    }

    if (calc != crc)
        return false;

    rtxcDev = dev;
    rtxcData = base + RTXC_FLASH_HDR_SIZE;
    rtxcLen = len;

    if (nvm_devRead(dev, rtxcData, &rtxcHdr, sizeof(rtxcHdr)) < 0)
        return false;

    if ((rtxcHdr.magic != CPS_MAGIC)
        || ((rtxcHdr.version_number >> 8) != CPS_VERSION_MAJOR))
        return false;

    // Contacts, channels and the bank offset table must fit in the data
    uint64_t needed = (uint64_t)banksOffset()
                    + ((uint64_t)rtxcHdr.b_count * sizeof(uint32_t));
    if (needed > len)
        return false;

    rtxcOk = true;
    return true;
}

bool rtxcFlash_valid()
{
    return rtxcOk;
}

int rtxcFlash_readContact(contact_t *contact, uint16_t pos)
{
    if ((rtxcOk == false) || (pos >= rtxcHdr.ct_count))
        return -1;

    uint32_t offset = sizeof(cps_header_t) + (pos * sizeof(contact_t));
    return (readData(offset, contact, sizeof(contact_t)) < 0) ? -1 : 0;
}

int rtxcFlash_readChannel(channel_t *channel, uint16_t pos)
{
    if ((rtxcOk == false) || (pos >= rtxcHdr.ch_count))
        return -1;

    uint32_t offset = sizeof(cps_header_t)
                    + (rtxcHdr.ct_count * sizeof(contact_t))
                    + (pos * sizeof(channel_t));
    return (readData(offset, channel, sizeof(channel_t)) < 0) ? -1 : 0;
}

/*
 * Offset of a bank header in the data. Bank offsets are relative to the end
 * of the offset table, as written by cps_io_libc.c.
 */
static int bankOffset(uint16_t pos, uint32_t *offset)
{
    if ((rtxcOk == false) || (pos >= rtxcHdr.b_count))
        return -1;

    uint32_t table = banksOffset();
    uint32_t rel = 0;
    if (readData(table + (pos * sizeof(uint32_t)), &rel, sizeof(rel)) < 0)
        return -1;

    *offset = table + (rtxcHdr.b_count * sizeof(uint32_t)) + rel;
    return 0;
}

int rtxcFlash_readBankHeader(bankHdr_t *b_header, uint16_t pos)
{
    uint32_t offset;
    if (bankOffset(pos, &offset) < 0)
        return -1;

    return (readData(offset, b_header, sizeof(bankHdr_t)) < 0) ? -1 : 0;
}

int rtxcFlash_readBankData(uint16_t bank_pos, uint16_t pos)
{
    uint32_t offset;
    bankHdr_t bank;
    if (bankOffset(bank_pos, &offset) < 0)
        return -1;

    if (readData(offset, &bank, sizeof(bankHdr_t)) < 0)
        return -1;

    if (pos >= bank.ch_count)
        return -1;

    uint32_t index = 0;
    offset += sizeof(bankHdr_t) + (pos * sizeof(uint32_t));
    if (readData(offset, &index, sizeof(index)) < 0)
        return -1;

    if (index >= rtxcHdr.ch_count)
        return -1;

    return (int)index;
}
