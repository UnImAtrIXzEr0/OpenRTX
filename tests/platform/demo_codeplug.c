/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Writes a small demo codeplug for the Linux emulator: a few FM and M17
 * channels, two memory banks, M17 reflectors and stations. The emulator
 * opens default.rtxc in its working directory.
 *
 * Usage: demo_codeplug [FILE]   (default: default.rtxc)
 */

#include <stdio.h>
#include <string.h>
#include "core/cps.h"
#include "interfaces/cps_io.h"

#define CTCSS_67_0 0

struct demoChannel {
    const char *name;
    uint8_t mode;
    uint32_t rx;
    uint32_t tx;
    uint32_t power;
    uint8_t tone;
    const char *dest;
};

static const struct demoChannel channels[] = {
    { "DB0WIZ M17", OPMODE_M17, 439412500, 431812500, 1000, 0, "ALL" },
    { "Hotspot", OPMODE_M17, 433475000, 433475000, 250, 0, "M17-DEU A" },
    { "M17 Simplex", OPMODE_M17, 433450000, 433450000, 5000, 0, "ALL" },
    { "DB0WIZ FM", OPMODE_FM, 438950000, 431350000, 5000, 1, "" },
    { "70cm Anruf", OPMODE_FM, 433500000, 433500000, 5000, 0, "" },
    { "2m Anruf", OPMODE_FM, 145500000, 145500000, 5000, 0, "" },
};

static const char *contacts[] = {
    "M17-DEU A", "M17-DEU B", "M17-WIZ C", "DL3XYZ", "DO1ABC", "DK7QRS",
};

static const struct {
    const char *name;
    uint32_t channels[4];
    uint16_t count;
} banks[] = {
    { "M17", { 0, 1, 2 }, 3 },
    { "FM Relais", { 3, 4, 5 }, 3 },
};

int main(int argc, char **argv)
{
    char *file = (argc > 1) ? argv[1] : "default.rtxc";

    if ((cps_create(file) != 0) || (cps_open(file) != 0)) {
        printf("Error: cannot create %s\n", file);
        return -1;
    }

    for (size_t i = 0; i < sizeof(contacts) / sizeof(contacts[0]); i++) {
        contact_t ct;
        memset(&ct, 0, sizeof(ct));
        strncpy(ct.name, contacts[i], sizeof(ct.name) - 1);
        ct.mode = OPMODE_M17;
        cps_insertContact(ct, i);
    }

    for (size_t i = 0; i < sizeof(channels) / sizeof(channels[0]); i++) {
        const struct demoChannel *d = &channels[i];
        channel_t ch = cps_getDefaultChannel();
        strncpy(ch.name, d->name, sizeof(ch.name) - 1);
        ch.mode = d->mode;
        ch.rx_frequency = d->rx;
        ch.tx_frequency = d->tx;
        ch.power = d->power;
        if (d->mode == OPMODE_FM) {
            ch.fm.rxToneEn = 0;
            ch.fm.txToneEn = d->tone;
            ch.fm.txTone = CTCSS_67_0;
        } else {
            memset(&ch.m17, 0, sizeof(ch.m17));
            ch.m17.mode = 1;
        }
        memset(ch.m17_dest, 0, sizeof(ch.m17_dest));
        strncpy(ch.m17_dest, d->dest, sizeof(ch.m17_dest) - 1);
        cps_insertChannel(ch, i);
    }

    for (size_t b = 0; b < sizeof(banks) / sizeof(banks[0]); b++) {
        bankHdr_t hdr;
        memset(&hdr, 0, sizeof(hdr));
        strncpy(hdr.name, banks[b].name, sizeof(hdr.name) - 1);
        cps_insertBankHeader(hdr, b);
        for (uint16_t i = 0; i < banks[b].count; i++)
            cps_insertBankData(banks[b].channels[i], b, i);
    }

    cps_close();
    printf("%s written\n", file);
    return 0;
}
