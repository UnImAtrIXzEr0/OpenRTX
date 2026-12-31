/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Received M17 data survives a new configuration, e.g. of opening a menu while
 * a station is being received.
 */

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <pthread.h>
#include <string>

extern "C" {
#include "rtx/rtx.h"
}

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;

static void configure(rtxStatus_t *cfg)
{
    rtx_configure(cfg);
    rtx_task();
}

TEST_CASE("Received M17 data and a new configuration", "[rtx]")
{
    rtx_init(&mutex);

    rtxStatus_t cfg = {};
    cfg.opMode = OPMODE_FM;
    cfg.rxFrequency = 433475000;
    cfg.txFrequency = 433475000;
    cfg.pttDisable = 1;
    configure(&cfg);

    // As the M17 mode does it, on the data of the driver
    auto status = const_cast<rtxStatus_t *>(rtx_getStatus());
    status->lsfOk = true;
    strcpy(status->M17_src, "N0CALL");
    strcpy(status->M17_dst, "ALL");
    strcpy(status->M17_meta_text, "Hello");
    status->M17_gnssValid = true;
    status->M17_lat = 52000000;
    status->M17_lon = 13000000;

    SECTION("Kept on the same frequency, the configuration is applied")
    {
        cfg.sqlLevel = 7;
        cfg.pttDisable = 0;
        cfg.testSignal = 0;
        strcpy(cfg.destination_address, "TEST");
        configure(&cfg);

        CHECK(status->sqlLevel == 7);
        CHECK(status->pttDisable == 0);
        CHECK(std::string(status->destination_address) == "TEST");
        CHECK(status->lsfOk);
        CHECK(std::string(status->M17_src) == "N0CALL");
        CHECK(std::string(status->M17_dst) == "ALL");
        CHECK(std::string(status->M17_meta_text) == "Hello");
        CHECK(status->M17_gnssValid);
        CHECK(status->M17_lat == 52000000);
        CHECK(status->M17_lon == 13000000);
    }

    SECTION("Cleared on another frequency")
    {
        cfg.rxFrequency += 12500;
        configure(&cfg);
        CHECK_FALSE(status->lsfOk);
        CHECK(status->M17_src[0] == '\0');
        CHECK(status->M17_meta_text[0] == '\0');
        CHECK_FALSE(status->M17_gnssValid);
    }

    SECTION("Cleared in another mode")
    {
        cfg.opMode = OPMODE_NONE;
        configure(&cfg);
        CHECK_FALSE(status->lsfOk);
        CHECK(status->M17_src[0] == '\0');
    }
}
