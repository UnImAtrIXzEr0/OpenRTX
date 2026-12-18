/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/m17stations.h"
#include "core/nvmem_access.h"
#include "core/crc.h"
#include "core/nvm_ab.h"
#include "hwconfig.h"
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>

/*
 * The whole list is one record: a magic word, a CRC and the callsigns. Erased
 * flash, or a record whose magic word or CRC does not match, is an empty list.
 * Saving only happens on an explicit user action. It goes to the other one
 * of two copies (core/nvm_ab.h), so that a power loss while saving keeps the
 * list saved before.
 */
#define M17STATIONS_MAGIC 0x534D // "MS"

struct m17stationsRecord {
    uint16_t magic;
    uint16_t crc;
    uint8_t count;
    char call[M17STATIONS_MAX][M17STATIONS_LEN];
} __attribute__((packed));

static struct m17stationsRecord list;
static bool loaded = false;

#ifdef CONFIG_DEVMEM

// One 4 kB sector after the three sectors of the device memory channels,
// inside the area reserved for the device memory, and a second copy further
// on in the same area.
#define M17STATIONS_SECTOR 4096
#define M17STATIONS_ADDR (CONFIG_DEVMEM_ADDR + 0x3000)
#define M17STATIONS_ADDR_B (CONFIG_DEVMEM_ADDR + 0x9000)

_Static_assert(sizeof(struct m17stationsRecord)
                   <= (M17STATIONS_SECTOR - NVM_AB_TRAILER),
               "M17 stations list does not fit its sector");

static const struct nvmAb m17stationsAb = {
    .addr = { M17STATIONS_ADDR, M17STATIONS_ADDR_B },
    .size = M17STATIONS_SECTOR,
};

static uint16_t m17stations_crc(const struct m17stationsRecord *rec)
{
    return crc_ccitt(&rec->count,
                     sizeof(*rec) - offsetof(struct m17stationsRecord, count));
}

/**
 * Read the list from a copy, true if it is valid.
 */
static bool m17stations_read(uint32_t addr, void *arg)
{
    struct m17stationsRecord *rec = (struct m17stationsRecord *)arg;

    return (nvm_read(0, 0, addr, rec, sizeof(*rec)) == 0)
        && (rec->magic == M17STATIONS_MAGIC) && (rec->count <= M17STATIONS_MAX)
        && (rec->crc == m17stations_crc(rec));
}

static void m17stations_load()
{
    loaded = true;

    uint32_t addr = nvmAb_current(&m17stationsAb, m17stations_read, &list);
    if ((addr == 0) || (m17stations_read(addr, &list) == false)) {
        memset(&list, 0, sizeof(list));
        return;
    }

    for (uint8_t i = 0; i < list.count; i++)
        list.call[i][M17STATIONS_LEN - 1] = '\0';
}

static int m17stations_store()
{
    static struct m17stationsRecord scratch;

    list.magic = M17STATIONS_MAGIC;
    list.crc = m17stations_crc(&list);

    return nvmAb_write(&m17stationsAb, m17stations_read, &scratch, &list,
                       sizeof(list));
}

#else

static void m17stations_load()
{
    loaded = true;
    memset(&list, 0, sizeof(list));
}

static int m17stations_store()
{
    return 0;
}

#endif

uint8_t m17stations_count()
{
    if (!loaded)
        m17stations_load();

    return list.count;
}

int m17stations_get(uint8_t index, char *call)
{
    if (index >= m17stations_count())
        return -1;

    strncpy(call, list.call[index], M17STATIONS_LEN);
    call[M17STATIONS_LEN - 1] = '\0';
    return 0;
}

int m17stations_find(const char *call)
{
    for (uint8_t i = 0; i < m17stations_count(); i++) {
        if (strncmp(list.call[i], call, M17STATIONS_LEN) == 0)
            return i;
    }

    return -1;
}

int m17stations_add(const char *call)
{
    if ((call == NULL) || (call[0] == '\0'))
        return -EINVAL;

    if (m17stations_find(call) >= 0)
        return 1;

    if (list.count >= M17STATIONS_MAX)
        return -ENOSPC;

    memmove(&list.call[1], &list.call[0], list.count * M17STATIONS_LEN);
    memset(list.call[0], 0, M17STATIONS_LEN);
    strncpy(list.call[0], call, M17STATIONS_LEN - 1);
    list.count++;

    int ret = m17stations_store();
    if (ret < 0)
        m17stations_load();

    return ret;
}

int m17stations_remove(uint8_t index)
{
    if (index >= m17stations_count())
        return -EINVAL;

    memmove(&list.call[index], &list.call[index + 1],
            (list.count - index - 1) * M17STATIONS_LEN);
    list.count--;
    memset(list.call[list.count], 0, M17STATIONS_LEN);

    int ret = m17stations_store();
    if (ret < 0)
        m17stations_load();

    return ret;
}
