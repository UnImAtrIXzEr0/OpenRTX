/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef CPS_RTXC_FLASH_H
#define CPS_RTXC_FLASH_H

#include <stdbool.h>
#include <stdint.h>
#include "core/cps.h"
#include "core/nvmem_device.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Read-only access to an OpenRTX native codeplug (RTXC) stored in a region of
 * an NVM device, e.g. the old TYT channel area of the MD-UV3x0 SPI flash.
 *
 * The region starts with a 16 byte container header, followed by the RTXC
 * data exactly as cps_io_libc.c writes it to a file (cps_header_t, contacts,
 * channels, bank offsets, banks):
 *
 *  offset  0: "ORTXCPS1" magic
 *  offset  8: length of the RTXC data in bytes (uint32, little endian)
 *  offset 12: CRC-32 (IEEE 802.3, as zlib) of the RTXC data (uint32, LE)
 *  offset 16: RTXC data
 *
 * A region is only used if magic, length, CRC and the RTXC header are valid,
 * so that an interrupted write never leads to garbage channels.
 */

#define RTXC_FLASH_MAGIC "ORTXCPS1"
#define RTXC_FLASH_HDR_SIZE 16

/**
 * Check the region for a valid RTXC codeplug and remember it for the read
 * functions below.
 *
 * @param dev: NVM device holding the region.
 * @param base: start address of the region.
 * @param size: size of the region in bytes.
 * @return true if a valid codeplug was found.
 */
bool rtxcFlash_open(const struct nvmDevice *dev, uint32_t base, uint32_t size);

/**
 * @return true if rtxcFlash_open() found a valid codeplug.
 */
bool rtxcFlash_valid();

int rtxcFlash_readContact(contact_t *contact, uint16_t pos);
int rtxcFlash_readChannel(channel_t *channel, uint16_t pos);
int rtxcFlash_readBankHeader(bankHdr_t *b_header, uint16_t pos);
int rtxcFlash_readBankData(uint16_t bank_pos, uint16_t pos);

/**
 * CRC-32 (IEEE 802.3, reflected, init and final XOR 0xFFFFFFFF), to be called
 * repeatedly over consecutive data: start with crc = 0.
 */
uint32_t rtxcFlash_crc32(uint32_t crc, const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CPS_RTXC_FLASH_H */
