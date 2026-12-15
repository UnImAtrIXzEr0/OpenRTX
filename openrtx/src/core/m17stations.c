/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/m17stations.h"
#include "core/nvmem_access.h"
#include "core/crc.h"
#include "hwconfig.h"
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <errno.h>

/*
 * The whole list is one record: a magic word, a CRC and the callsigns. Erased
 * flash, or a record whose magic word or CRC does not match, is an empty list.
 * Saving rewrites the sector, which only happens on an explicit user action.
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
// inside the area reserved for the device memory.
#define M17STATIONS_SECTOR 4096
#define M17STATIONS_ADDR (CONFIG_DEVMEM_ADDR + 0x3000)

static uint16_t m17stations_crc()
{
    return crc_ccitt(&list.count,
                     sizeof(list) - offsetof(struct m17stationsRecord, count));
}

static void m17stations_load()
{
    loaded = true;

    if ((nvm_read(0, 0, M17STATIONS_ADDR, &list, sizeof(list)) < 0)
        || (list.magic != M17STATIONS_MAGIC) || (list.count > M17STATIONS_MAX)
        || (list.crc != m17stations_crc())) {
        memset(&list, 0, sizeof(list));
        return;
    }

    for (uint8_t i = 0; i < list.count; i++)
        list.call[i][M17STATIONS_LEN - 1] = '\0';
}

static int m17stations_store()
{
    list.magic = M17STATIONS_MAGIC;
    list.crc = m17stations_crc();

    int ret = nvm_erase(0, 0, M17STATIONS_ADDR, M17STATIONS_SECTOR);
    if (ret < 0)
        return ret;

    return nvm_write(0, 0, M17STATIONS_ADDR, &list, sizeof(list));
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
