/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/msgtemplates.h"
#include "core/nvmem_access.h"
#include "core/crc.h"
#include "hwconfig.h"
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#define MSGTEMPLATES_MAGIC 0x544D // "MT"

struct msgtemplatesRecord {
    uint16_t magic;
    uint16_t crc;
    uint8_t count;
    char text[MSGTEMPLATES_MAX][MSGTEMPLATES_LEN];
} __attribute__((packed));

static const char *defaults[] = {
    "QRV?",
    "QRV on {DEST}",
    "Call me on {QRG}",
    "My locator is {LOC}",
    "QRT, 73 de {CALL}",
    "Thanks for the QSO, 73",
};

static struct msgtemplatesRecord list;
static bool loaded = false;

static void useDefaults()
{
    memset(&list, 0, sizeof(list));
    list.count = sizeof(defaults) / sizeof(defaults[0]);
    for (uint8_t i = 0; i < list.count; i++)
        strncpy(list.text[i], defaults[i], MSGTEMPLATES_LEN - 1);
}

static void msgtemplates_load()
{
    loaded = true;

#ifdef CONFIG_MSG_TEMPLATES_ADDR
    if ((nvm_read(0, 0, CONFIG_MSG_TEMPLATES_ADDR, &list, sizeof(list)) < 0)
        || (list.magic != MSGTEMPLATES_MAGIC) || (list.count == 0)
        || (list.count > MSGTEMPLATES_MAX)
        || (list.crc
            != crc_ccitt(&list.count,
                         sizeof(list)
                             - offsetof(struct msgtemplatesRecord, count)))) {
        useDefaults();
        return;
    }

    // Only printable ASCII, the radio fonts have nothing else
    for (uint8_t i = 0; i < list.count; i++) {
        list.text[i][MSGTEMPLATES_LEN - 1] = '\0';
        for (char *c = list.text[i]; *c != '\0'; c++) {
            if ((*c < ' ') || (*c > '~'))
                *c = '?';
        }
    }
#else
    useDefaults();
#endif
}

uint8_t msgtemplates_count()
{
    if (!loaded)
        msgtemplates_load();

    return list.count;
}

int msgtemplates_get(uint8_t index, char *buf)
{
    if (index >= msgtemplates_count())
        return -1;

    strncpy(buf, list.text[index], MSGTEMPLATES_LEN);
    buf[MSGTEMPLATES_LEN - 1] = '\0';
    return 0;
}

size_t msgtemplates_expand(const char *tmpl, const char *call, const char *dest,
                           uint32_t qrg, const char *loc, char *out, size_t len)
{
    size_t o = 0;

    if (len == 0)
        return 0;

    while ((*tmpl != '\0') && (o + 1 < len)) {
        const char *rep = NULL;
        size_t skip = 0;
        char freq[16];

        if (strncmp(tmpl, "{CALL}", 6) == 0) {
            rep = call;
            skip = 6;
        } else if (strncmp(tmpl, "{DEST}", 6) == 0) {
            rep = dest;
            skip = 6;
        } else if (strncmp(tmpl, "{QRG}", 5) == 0) {
            snprintf(freq, sizeof(freq), "%lu.%04lu",
                     (unsigned long)(qrg / 1000000),
                     (unsigned long)((qrg % 1000000) / 100));
            rep = freq;
            skip = 5;
        } else if (strncmp(tmpl, "{LOC}", 5) == 0) {
            rep = loc;
            skip = 5;
        }

        if (skip == 0) {
            out[o++] = *tmpl++;
            continue;
        }

        if (rep != NULL) {
            for (; (*rep != '\0') && (o + 1 < len); rep++)
                out[o++] = *rep;
        }

        tmpl += skip;
    }

    out[o] = '\0';
    return o;
}
