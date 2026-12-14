/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef DEVMEM_H
#define DEVMEM_H

#include "core/cps.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Device memory: channels saved on the radio itself, outside of the codeplug.
 * They live in a small area of the external flash (CONFIG_DEVMEM_ADDR), so
 * writing a codeplug leaves them alone, and they show up as an extra bank.
 */

#define DEVMEM_SLOTS 64     ///< Number of memory slots
#define DEVMEM_BANK  0xFFFF ///< Value of state.bank for the device memory

/**
 * Read a device memory slot.
 *
 * @param slot: slot number, from 0 to DEVMEM_SLOTS - 1.
 * @param channel: filled with the channel, all zero for an empty slot.
 * @return 0 for a stored channel, 1 for an empty slot, -1 if the slot does
 * not exist or the radio has no device memory.
 */
int devmem_read(uint16_t slot, channel_t *channel);

/**
 * Store a channel in a device memory slot, or clear the slot.
 *
 * @param slot: slot number, from 0 to DEVMEM_SLOTS - 1.
 * @param channel: channel to store, NULL clears the slot.
 * @return 0 on success, a negative error code otherwise.
 */
int devmem_write(uint16_t slot, const channel_t *channel);

#ifdef __cplusplus
}
#endif

#endif // DEVMEM_H
