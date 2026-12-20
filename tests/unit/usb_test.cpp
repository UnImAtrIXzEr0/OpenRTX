/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Test mode for host tools (core/usb_test.c) with simulated time, PTT and
 * RTX status: confirmation, command checks, the start of a transmission and
 * every way it ends, restore of the radio state.
 */

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <string>

extern "C" {
#include "core/usb_test.h"
#include "core/state.h"
#include "core/test_signal.h"
#include "interfaces/platform.h"
#include "rtx/rtx.h"
}

static long long now = 0;
static bool ptt = false;
static bool hostPtt = false;
static rtxStatus_t rtxStatus;
static hwInfo_t hwInfo;

/*
 * Band limits of a VHF/UHF radio, set before any test case runs (Catch2 may
 * run the cases in random order).
 */
static const bool hwInfoSet = []() {
    hwInfo.vhf_band = 1;
    hwInfo.vhf_minFreq = 136;
    hwInfo.vhf_maxFreq = 174;
    hwInfo.uhf_band = 1;
    hwInfo.uhf_minFreq = 400;
    hwInfo.uhf_maxFreq = 480;
    return true;
}();

state_t state;
pthread_mutex_t state_mutex = PTHREAD_MUTEX_INITIALIZER;

extern "C" {
const uint16_t ctcss_tone[CTCSS_FREQ_NUM] = { 670, 693, 719, 744, 770 };

long long getTick()
{
    return now;
}

bool platform_getPttStatus()
{
    return ptt;
}

const hwInfo_t *platform_getHwInfo()
{
    return &hwInfo;
}

const rtxStatus_t *rtx_getStatus()
{
    return &rtxStatus;
}

void rtx_setHostPtt(bool on)
{
    hostPtt = on;
}

int8_t codec_micLevelDb()
{
    return -20;
}

int8_t rtx_fmMicLevelDb()
{
    return -12;
}
}

static std::string cmd(const char *arg)
{
    char reply[64];
    usbTest_command(arg, reply, sizeof(reply));
    return std::string(reply);
}

static std::string stat()
{
    char buf[256];
    size_t n = usbTest_statFields(buf, sizeof(buf));
    return std::string(buf, n);
}

/*
 * Run the main and UI tasks for a time, as the threads do, with the host
 * sending a keepalive every pingMs (0: none).
 */
static void run(long long ms, long long pingMs = 0)
{
    long long end = now + ms;
    long long nextPing = now + pingMs;
    while (now < end) {
        now += 5;
        if ((pingMs != 0) && (now >= nextPing)) {
            cmd("PING");
            nextPing = now + pingMs;
        }

        usbTest_uiTask(false);
        usbTest_mainTask();
        rtxStatus.opStatus = hostPtt ? TX : OFF;
    }
}

/*
 * Test mode on and confirmed, from a known radio state.
 */
static void startOn()
{
    cmd("OFF");
    run(10);
    std::memset(&rtxStatus, 0, sizeof(rtxStatus));
    rtxStatus.opMode = OPMODE_FM;
    ptt = false;
    state.channel.rx_frequency = 145500000;
    state.channel.tx_frequency = 145500000;
    state.channel.mode = OPMODE_FM;
    state.channel.power = 5000;
    state.channel.rx_only = 1;
    state.txTimeout = false;
    state.testSignal = TEST_OFF;

    std::string r = cmd("ON");
    if (r == "OK ASK")
        usbTest_answer(true);

    run(10);
    REQUIRE(usbTest_active());
}

TEST_CASE("USB test mode needs a confirmation once", "[usbtest]")
{
    // Fresh power-on, whatever test ran before
    usbTest_shutdown();

    REQUIRE(cmd("FREQ 145500000") == "ERR NOT ON");
    REQUIRE(cmd("ON") == "OK ASK");
    REQUIRE(usbTest_asking());
    REQUIRE(cmd("STATE") == "OK STATE ASK");

    usbTest_answer(false);
    REQUIRE(cmd("STATE") == "OK STATE DENIED");
    REQUIRE(usbTest_active() == false);

    REQUIRE(cmd("ON") == "OK ASK");
    run(USB_TEST_ASK_TIMEOUT_MS + 100, 1000);
    REQUIRE(cmd("STATE") == "OK STATE DENIED");

    REQUIRE(cmd("ON") == "OK ASK");
    usbTest_answer(true);
    REQUIRE(cmd("STATE") == "OK STATE ON");
    REQUIRE(cmd("OFF") == "OK OFF");

    // Asked only once until the next power-on
    REQUIRE(cmd("ON") == "OK ON");
    cmd("OFF");
}

TEST_CASE("USB test mode checks the values", "[usbtest]")
{
    startOn();

    // Starts at the lowest power, channel values applied, rx-only lifted
    REQUIRE(state.channel.power == 100);
    REQUIRE(state.channel.rx_only == 0);

    REQUIRE(cmd("FREQ 433500000") == "OK FREQ 433500000");
    REQUIRE(cmd("FREQ 300000000") == "ERR VALUE");
    REQUIRE(cmd("FREQ 4335x") == "ERR VALUE");
    REQUIRE(cmd("MODE NFM") == "OK MODE NFM");
    REQUIRE(cmd("MODE FM") == "OK MODE FM");
    REQUIRE(cmd("MODE DMR") == "ERR VALUE");
    REQUIRE(cmd("POWER 500") == "OK POWER 500");
    REQUIRE(cmd("POWER 900") == "OK POWER 1000");
    REQUIRE(cmd("POWER 2500") == "ERR VALUE");
    REQUIRE(cmd("POWER 0") == "ERR VALUE");
    REQUIRE(cmd("CTCSS 670") == "OK CTCSS 670");
    REQUIRE(cmd("CTCSS 671") == "ERR VALUE");
    REQUIRE(cmd("SIG FM_1K") == "OK SIG FM_1K");
    REQUIRE(cmd("SIG NOISE") == "ERR VALUE");
    REQUIRE(cmd("TX 31") == "ERR VALUE");
    REQUIRE(cmd("TX 0") == "ERR VALUE");
    REQUIRE(cmd("JUMP") == "ERR SYNTAX");

    run(10);
    REQUIRE(state.channel.rx_frequency == 433500000);
    REQUIRE(state.channel.tx_frequency == 433500000);
    REQUIRE(state.channel.bandwidth == BW_25);
    REQUIRE(state.channel.power == 1000);
    REQUIRE(state.channel.fm.txToneEn == 1);
    REQUIRE(state.channel.fm.txTone == 0);
    REQUIRE(state.testSignal == TEST_FM_1K);

    cmd("OFF");
    run(10);
}

TEST_CASE("USB test transmission ends on its time limit", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("TX 2") == "OK TX 2");
    run(200, 500);
    REQUIRE(hostPtt);
    REQUIRE(stat().find("mic_pk=-12") != std::string::npos);
    run(1700, 500);
    REQUIRE(hostPtt);
    run(300, 500);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=time") != std::string::npos);
    cmd("OFF");
}

TEST_CASE("USB test transmission ends without keepalive", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("TX 30") == "OK TX 30");
    run(USB_TEST_KEEPALIVE_MS - 100);
    REQUIRE(hostPtt);
    run(200);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=host") != std::string::npos);

    // A stopped transmission never restarts by itself
    run(1000, 500);
    REQUIRE(hostPtt == false);
    cmd("OFF");
}

TEST_CASE("USB test transmission ends on a key, the PTT or STOP", "[usbtest]")
{
    startOn();
    cmd("TX 10");
    run(500, 500);
    REQUIRE(hostPtt);
    usbTest_uiTask(true);
    run(10, 500);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=key") != std::string::npos);

    cmd("TX 10");
    run(500, 500);
    REQUIRE(hostPtt);
    ptt = true;
    run(10, 500);
    ptt = false;
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=key") != std::string::npos);

    cmd("TX 10");
    run(500, 500);
    REQUIRE(cmd("STOP") == "OK STOP");
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=cmd") != std::string::npos);

    cmd("TX 10");
    run(500, 500);
    rtxStatus.txDisable = 1;
    run(10, 500);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=lockout") != std::string::npos);
    rtxStatus.txDisable = 0;

    // No transmission while the radio's own time limit blocks it
    state.txTimeout = true;
    REQUIRE(cmd("TX 10") == "ERR LOCKOUT");
    state.txTimeout = false;
    cmd("OFF");
}

TEST_CASE("USB test mode restores the radio state", "[usbtest]")
{
    startOn();
    cmd("FREQ 433500000");
    cmd("SIG FM_2TONE");
    cmd("TX 5");
    run(500, 500);
    REQUIRE(hostPtt);

    REQUIRE(cmd("OFF") == "OK OFF");
    REQUIRE(hostPtt == false);
    run(10);
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(state.channel.power == 5000);
    REQUIRE(state.channel.rx_only == 1);
    REQUIRE(state.testSignal == TEST_OFF);

    // Ends by itself without commands, also at power-off
    startOn();
    cmd("FREQ 433500000");
    run(10);
    run(USB_TEST_IDLE_MS + 100);
    REQUIRE(usbTest_active() == false);
    REQUIRE(state.channel.rx_frequency == 145500000);

    startOn();
    cmd("FREQ 433500000");
    run(10);
    usbTest_shutdown();
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(usbTest_active() == false);
}
