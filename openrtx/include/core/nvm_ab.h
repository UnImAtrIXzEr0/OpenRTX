/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef NVM_AB_H
#define NVM_AB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Two copies of a small data area in the external flash, written in turn,
 * so that a power loss while saving never loses the data saved before: the
 * copy being written is never the one in use.
 *
 * Each copy ends with an 8 byte trailer, written after the data has been
 * verified: a sequence number, then a magic word. The valid copy (checked by
 * the caller, e.g. magic word and CRC of its own header) with the highest
 * sequence number is the current one. A valid copy without trailer, as
 * written before this scheme, counts as sequence number 0, so data saved by
 * older firmware stays readable.
 */

#define NVM_AB_TRAILER 8 ///< Bytes at the end of each copy used by the trailer

struct nvmAb {
    uint32_t addr[2]; ///< Start of the two copies, the first one is the
                      ///  address used before this scheme
    uint32_t size;    ///< Size of each copy, multiple of the 4 kB sector
};

/**
 * Tells whether a copy holds valid data.
 *
 * @param addr: start address of the copy.
 * @param arg: argument passed to nvmAb_current() or nvmAb_write().
 */
typedef bool (*nvmAbValid)(uint32_t addr, void *arg);

/**
 * Find the current copy.
 *
 * @return start address of the current copy, 0 if no copy is valid.
 */
uint32_t nvmAb_current(const struct nvmAb *ab, nvmAbValid valid, void *arg);

/**
 * Save data to the copy which is not the current one, and make it current.
 *
 * @param data: data to save, at most size - NVM_AB_TRAILER bytes.
 * @return 0 on success, a negative error code otherwise. On failure the
 * previous copy stays current.
 */
int nvmAb_write(const struct nvmAb *ab, nvmAbValid valid, void *arg,
                const void *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif // NVM_AB_H
