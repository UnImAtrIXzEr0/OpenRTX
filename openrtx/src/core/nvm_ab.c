/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/nvm_ab.h"
#include "core/nvmem_access.h"
#include <errno.h>
#include <string.h>

#define NVM_AB_MAGIC 0x42415653 // "SVAB"
#define NVM_AB_SECTOR 4096

struct nvmAbTrailer {
    uint32_t seq;
    uint32_t magic;
} __attribute__((packed));

_Static_assert(sizeof(struct nvmAbTrailer) == NVM_AB_TRAILER,
               "Wrong trailer size");

/**
 * Sequence number of a valid copy: from its trailer, 0 without trailer.
 */
static uint32_t nvmAb_seq(const struct nvmAb *ab, uint32_t addr)
{
    struct nvmAbTrailer tr;

    if (nvm_read(0, 0, addr + ab->size - sizeof(tr), &tr, sizeof(tr)) < 0)
        return 0;

    if ((tr.magic != NVM_AB_MAGIC) || (tr.seq == 0xFFFFFFFF))
        return 0;

    return tr.seq;
}

/**
 * Index of the current copy, -1 if none is valid.
 */
static int nvmAb_index(const struct nvmAb *ab, nvmAbValid valid, void *arg,
                       uint32_t *seq)
{
    int cur = -1;
    uint32_t curSeq = 0;

    for (int i = 0; i < 2; i++) {
        if (valid(ab->addr[i], arg) == false)
            continue;

        uint32_t s = nvmAb_seq(ab, ab->addr[i]);
        if ((cur < 0) || (s > curSeq)) {
            cur = i;
            curSeq = s;
        }
    }

    if (seq != NULL)
        *seq = curSeq;

    return cur;
}

uint32_t nvmAb_current(const struct nvmAb *ab, nvmAbValid valid, void *arg)
{
    int cur = nvmAb_index(ab, valid, arg, NULL);
    return (cur < 0) ? 0 : ab->addr[cur];
}

static int nvmAb_writeVerify(uint32_t addr, const void *data, size_t len)
{
    int ret = nvm_write(0, 0, addr, data, len);
    if (ret < 0)
        return ret;

    const uint8_t *ptr = (const uint8_t *)data;
    uint8_t buf[128];
    while (len > 0) {
        size_t chunk = (len > sizeof(buf)) ? sizeof(buf) : len;
        ret = nvm_read(0, 0, addr, buf, chunk);
        if (ret < 0)
            return ret;

        if (memcmp(buf, ptr, chunk) != 0)
            return -EIO;

        addr += chunk;
        ptr += chunk;
        len -= chunk;
    }

    return 0;
}

int nvmAb_write(const struct nvmAb *ab, nvmAbValid valid, void *arg,
                const void *data, size_t len)
{
    struct nvmAbTrailer tr;

    if (((ab->size % NVM_AB_SECTOR) != 0) || (len > (ab->size - sizeof(tr))))
        return -EINVAL;

    uint32_t seq;
    int cur = nvmAb_index(ab, valid, arg, &seq);
    const uint32_t addr = ab->addr[(cur == 0) ? 1 : 0];

    int ret = nvm_erase(0, 0, addr, ab->size);
    if (ret < 0)
        return ret;

    ret = nvmAb_writeVerify(addr, data, len);
    if (ret < 0)
        return ret;

    // Sequence number first, the magic word last: only then does this copy
    // become the current one
    tr.seq = seq + 1;
    tr.magic = NVM_AB_MAGIC;

    const uint32_t trAddr = addr + ab->size - sizeof(tr);
    ret = nvmAb_writeVerify(trAddr, &tr.seq, sizeof(tr.seq));
    if (ret < 0)
        return ret;

    return nvmAb_writeVerify(trAddr + sizeof(tr.seq), &tr.magic,
                             sizeof(tr.magic));
}
