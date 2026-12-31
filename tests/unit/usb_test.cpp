/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Test mode for host tools (core/usb_test.c) with simulated time, PTT and
 * RTX status: confirmation, command checks, the start of a transmission and
 * every way it ends, restore of the radio state, USB bus events and the
 * values of the last transmission.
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
static uint32_t busEvents = 0;
static uint32_t encFrames = 0;
static uint32_t clipFrames = 0;
static bool codecRunning = false;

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

uint32_t vcom_busEvents()
{
    return busEvents;
}

bool codec_running()
{
    return codecRunning;
}

uint32_t codec_encodedFrames()
{
    return encFrames;
}

uint32_t codec_clippedFrames()
{
    return clipFrames;
}
}

static std::string cmd(const char *arg)
{
    char reply[USB_TEST_REPLY_MAX];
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
            cmd("ping");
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
    cmd("off");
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

    std::string r = cmd("on");
    if (r == "OK ask")
        usbTest_answer(true);

    run(10);
    REQUIRE(usbTest_active());
}

TEST_CASE("USB test mode needs a confirmation once", "[usbtest]")
{
    // Fresh power-on, whatever test ran before
    usbTest_shutdown();

    REQUIRE(cmd("freq 145500000") == "ERR NOT ON");
    REQUIRE(cmd("on") == "OK ask");
    REQUIRE(usbTest_asking());
    REQUIRE(cmd("state") == "OK state ask");

    usbTest_answer(false);
    REQUIRE(cmd("state") == "OK state denied");
    REQUIRE(usbTest_active() == false);

    REQUIRE(cmd("on") == "OK ask");
    run(USB_TEST_ASK_TIMEOUT_MS + 100, 1000);
    REQUIRE(cmd("state") == "OK state denied");

    REQUIRE(cmd("on") == "OK ask");
    usbTest_answer(true);
    REQUIRE(cmd("state") == "OK state on");
    REQUIRE(cmd("off") == "OK off");

    // Asked only once until the next power-on
    REQUIRE(cmd("on") == "OK on");
    cmd("off");
}

TEST_CASE("USB test mode checks the values", "[usbtest]")
{
    startOn();

    // Starts at the lowest power, channel values applied, rx-only lifted
    REQUIRE(state.channel.power == 100);
    REQUIRE(state.channel.rx_only == 0);

    REQUIRE(cmd("freq 433500000") == "OK freq 433500000");
    REQUIRE(cmd("freq 300000000") == "ERR VALUE");
    REQUIRE(cmd("freq 4335x") == "ERR VALUE");
    REQUIRE(cmd("mode nfm") == "OK mode nfm");
    REQUIRE(cmd("mode fm") == "OK mode fm");
    REQUIRE(cmd("mode dmr") == "ERR VALUE");
    REQUIRE(cmd("power 500") == "OK power 500");
    REQUIRE(cmd("power 900") == "OK power 1000");
    REQUIRE(cmd("power 2500") == "ERR VALUE");
    REQUIRE(cmd("power 0") == "ERR VALUE");
    REQUIRE(cmd("ctcss 670") == "OK ctcss 670");
    REQUIRE(cmd("ctcss 671") == "ERR VALUE");
    REQUIRE(cmd("rxctcss 719") == "OK rxctcss 719");
    REQUIRE(cmd("rxctcss 72") == "ERR VALUE");
    // Upper case is refused: a host must never send a 'C'
    REQUIRE(cmd("CTCSS 670") == "ERR SYNTAX");
    REQUIRE(cmd("sig FM_1K") == "ERR VALUE");
    REQUIRE(cmd("sig fm_1k") == "OK sig fm_1k");
    REQUIRE(cmd("sig noise") == "ERR VALUE");
    REQUIRE(cmd("tx 31") == "ERR VALUE");
    REQUIRE(cmd("tx 0") == "ERR VALUE");
    REQUIRE(cmd("jump") == "ERR SYNTAX");

    run(10);
    REQUIRE(state.channel.rx_frequency == 433500000);
    REQUIRE(state.channel.tx_frequency == 433500000);
    REQUIRE(state.channel.bandwidth == BW_25);
    REQUIRE(state.channel.power == 1000);
    REQUIRE(state.channel.fm.txToneEn == 1);
    REQUIRE(state.channel.fm.txTone == 0);
    REQUIRE(state.channel.fm.rxToneEn == 1);
    REQUIRE(state.channel.fm.rxTone == 2);
    REQUIRE(stat().find(" tctcss=670 rctcss=719 ") != std::string::npos);
    REQUIRE(cmd("rxctcss 0") == "OK rxctcss 0");
    run(10);
    REQUIRE(state.channel.fm.rxToneEn == 0);
    REQUIRE(state.testSignal == TEST_FM_1K);

    // STAT reports the signal really set, so a host sees when it is gone
    REQUIRE(stat().find(" sig=fm_1k ") != std::string::npos);
    state.testSignal = TEST_OFF;
    REQUIRE(stat().find(" sig=off ") != std::string::npos);

    // Right after a sig command STAT shows the requested signal, before the
    // UI thread has taken it over
    REQUIRE(cmd("sig fm_2tone") == "OK sig fm_2tone");
    REQUIRE(stat().find(" sig=fm_2tone ") != std::string::npos);
    run(10);
    REQUIRE(state.testSignal == TEST_FM_2TONE);
    REQUIRE(cmd("sig fm_1k") == "OK sig fm_1k");
    run(10);
    state.testSignal = TEST_OFF;

    // A transmission sets it again
    REQUIRE(cmd("tx 1") == "OK tx 1");
    run(200, 1000);
    REQUIRE(state.testSignal == TEST_FM_1K);
    run(1000, 500);

    cmd("off");
    run(10);
}

TEST_CASE("USB test mode keeps values sent right after on", "[usbtest]")
{
    // Radio in M17, a session there, then off and on again with the next
    // commands before the UI thread runs
    startOn();
    cmd("off");
    run(10);
    state.channel.mode = OPMODE_M17;
    REQUIRE(cmd("on") == "OK on");
    run(10);
    REQUIRE(cmd("sig m17_cal") == "OK sig m17_cal");
    run(10);
    REQUIRE(state.channel.mode == OPMODE_M17);

    REQUIRE(cmd("off") == "OK off");
    REQUIRE(cmd("on") == "OK on");
    REQUIRE(cmd("mode nfm") == "OK mode nfm");
    REQUIRE(cmd("freq 433500000") == "OK freq 433500000");
    REQUIRE(cmd("sig fm_carrier") == "OK sig fm_carrier");
    run(10);
    REQUIRE(state.channel.mode == OPMODE_FM);
    REQUIRE(state.channel.bandwidth == BW_12_5);
    REQUIRE(state.channel.rx_frequency == 433500000);
    REQUIRE(state.testSignal == TEST_FM_CARRIER);
    REQUIRE(stat().find(" tmode=nfm ") != std::string::npos);

    cmd("off");
    run(10);
}

TEST_CASE("USB test signals must fit the mode", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("mode nfm") == "OK mode nfm");
    REQUIRE(cmd("sig m17_cal") == "ERR VALUE");
    REQUIRE(cmd("sig fm_1k") == "OK sig fm_1k");

    // Mode change drops the FM signal, M17 signals then fit
    REQUIRE(cmd("mode m17") == "OK mode m17");
    run(10);
    REQUIRE(state.testSignal == TEST_OFF);
    REQUIRE(cmd("sig fm_carrier") == "ERR VALUE");
    REQUIRE(cmd("sig m17_cal") == "OK sig m17_cal");
    REQUIRE(cmd("sig off") == "OK sig off");

    // Mode taken from the radio state when the host did not set it
    cmd("off");
    run(10);
    state.channel.mode = OPMODE_M17;
    REQUIRE(cmd("on") == "OK on");
    run(10);
    REQUIRE(cmd("sig fm_1k") == "ERR VALUE");
    REQUIRE(cmd("sig m17_bert") == "OK sig m17_bert");

    cmd("off");
    run(10);
}

TEST_CASE("USB test transmission ends on its time limit", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("tx 2") == "OK tx 2");
    run(200, 500);
    REQUIRE(hostPtt);
    REQUIRE(stat().find("mic_pk=-12") != std::string::npos);
    run(1700, 500);
    REQUIRE(hostPtt);
    run(300, 500);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=time") != std::string::npos);
    cmd("off");
}

TEST_CASE("USB test transmission ends without keepalive", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("tx 30") == "OK tx 30");
    run(USB_TEST_KEEPALIVE_MS - 100);
    REQUIRE(hostPtt);
    run(200);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=host") != std::string::npos);

    // A stopped transmission never restarts by itself
    run(1000, 500);
    REQUIRE(hostPtt == false);
    cmd("off");
}

TEST_CASE("USB test transmission ends on a key, the PTT or STOP", "[usbtest]")
{
    startOn();
    cmd("tx 10");
    run(500, 500);
    REQUIRE(hostPtt);
    usbTest_uiTask(true);
    run(10, 500);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=key") != std::string::npos);

    cmd("tx 10");
    run(500, 500);
    REQUIRE(hostPtt);
    ptt = true;
    run(10, 500);
    ptt = false;
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=key") != std::string::npos);

    cmd("tx 10");
    run(500, 500);
    REQUIRE(cmd("stop") == "OK stop");
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=cmd") != std::string::npos);

    cmd("tx 10");
    run(500, 500);
    rtxStatus.txDisable = 1;
    run(10, 500);
    REQUIRE(hostPtt == false);
    REQUIRE(stat().find("stop=lockout") != std::string::npos);
    rtxStatus.txDisable = 0;

    // No transmission while the radio's own time limit blocks it
    state.txTimeout = true;
    REQUIRE(cmd("tx 10") == "ERR INHIBIT");
    state.txTimeout = false;
    cmd("off");
}

TEST_CASE("USB test mode restores the radio state", "[usbtest]")
{
    startOn();
    cmd("freq 433500000");
    cmd("sig fm_2tone");
    cmd("tx 5");
    run(500, 500);
    REQUIRE(hostPtt);

    REQUIRE(cmd("off") == "OK off");
    REQUIRE(hostPtt == false);
    run(10);
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(state.channel.power == 5000);
    REQUIRE(state.channel.rx_only == 1);
    REQUIRE(state.testSignal == TEST_OFF);

    // Ends by itself without commands, also at power-off
    startOn();
    cmd("freq 433500000");
    run(10);
    run(USB_TEST_IDLE_MS + 100);
    REQUIRE(usbTest_active() == false);
    REQUIRE(state.channel.rx_frequency == 145500000);

    startOn();
    cmd("freq 433500000");
    run(10);
    usbTest_shutdown();
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(usbTest_active() == false);
}

TEST_CASE("USB test mode ends on a USB bus reset", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("tx 30") == "OK tx 30");
    run(200, 500);
    REQUIRE(hostPtt);

    busEvents++;
    run(10);
    REQUIRE(hostPtt == false);
    REQUIRE(usbTest_active() == false);
    REQUIRE(stat().find("test=0") != std::string::npos);
    REQUIRE(stat().find("stop=usb") != std::string::npos);

    // Also without a transmission
    REQUIRE(cmd("on") == "OK ask");
    usbTest_answer(true);
    run(10);
    REQUIRE(usbTest_active());
    REQUIRE(cmd("tx 1") == "OK tx 1");
    run(1500, 500);
    REQUIRE(stat().find("stop=time") != std::string::npos);
    busEvents++;
    run(10);
    REQUIRE(usbTest_active() == false);
    REQUIRE(stat().find("stop=usb") != std::string::npos);

    // ENTER needed again
    REQUIRE(cmd("on") == "OK ask");
    usbTest_answer(true);
    run(10);
    REQUIRE(usbTest_active());

    // A bus event while the test mode is off changes nothing later
    cmd("off");
    run(10);
    busEvents++;
    run(10);
    REQUIRE(cmd("on") == "OK on");
    run(10);
    REQUIRE(usbTest_active());
    cmd("off");
    run(10);
}

TEST_CASE("USB test reports the last transmission", "[usbtest]")
{
    startOn();
    REQUIRE(stat().find(" last_mic_pk=") != std::string::npos);

    // FM: mic peak and length, no frames
    REQUIRE(cmd("tx 1") == "OK tx 1");
    run(1500, 500);
    REQUIRE(hostPtt == false);
    std::string s = stat();
    REQUIRE(s.find(" last_mic_pk=-12 ") != std::string::npos);
    REQUIRE(s.find(" last_frames=0 last_clip=0") != std::string::npos);
    size_t p = s.find(" last_ms=");
    REQUIRE(p != std::string::npos);
    long ms = std::stol(s.substr(p + 9));
    REQUIRE(ms >= 900);
    REQUIRE(ms <= 1100);

    // M17: frames and clipped frames of the voice encoder
    rtxStatus.opMode = OPMODE_M17;
    encFrames = 50;
    clipFrames = 3;
    REQUIRE(cmd("tx 1") == "OK tx 1");
    run(1500, 500);
    s = stat();
    REQUIRE(s.find(" last_mic_pk=-20 ") != std::string::npos);
    REQUIRE(s.find(" last_frames=50 last_clip=3") != std::string::npos);

    // Kept until the next transmission ends
    run(1000, 500);
    REQUIRE(stat().find(" last_frames=50 last_clip=3") != std::string::npos);
    cmd("off");
    run(10);
}

TEST_CASE("USB test mode repeater shift and TX wait", "[usbtest]")
{
    startOn();
    cmd("freq 433500000");
    REQUIRE(usbTest_txWait() == -1);

    REQUIRE(cmd("rxshift 5000000") == "OK rxshift 5000000");
    REQUIRE(cmd("rxshift 30000001") == "ERR VALUE");
    REQUIRE(cmd("rxshift 1x") == "ERR VALUE");
    REQUIRE(cmd("txwait 25") == "OK txwait 25");
    REQUIRE(cmd("txwait 101") == "ERR VALUE");
    run(10);
    REQUIRE(state.channel.rx_frequency == 438500000);
    REQUIRE(state.channel.tx_frequency == 433500000);
    REQUIRE(usbTest_txWait() == 25);
    REQUIRE(cmd("txwait off") == "OK txwait off");
    REQUIRE(usbTest_txWait() == -1);

    // Out of the band: no shift
    cmd("rxshift -30000000");
    cmd("txwait 0");
    cmd("freq 145500000");
    run(10);
    REQUIRE(state.channel.rx_frequency == 145500000);
    REQUIRE(usbTest_txWait() == 0);

    cmd("off");
    run(10);
    REQUIRE(usbTest_txWait() == -1);
}

TEST_CASE("USB test mode receiver experiments", "[usbtest]")
{
    startOn();

    int32_t trim;
    uint16_t addr[8];
    uint16_t val[8];
    uint8_t n;
    REQUIRE(usbTest_rxTweaks(&trim, addr, val, &n) == false);

    REQUIRE(cmd("rxtrim -1188") == "OK rxtrim -1188");
    REQUIRE(cmd("rxtrim 4001") == "ERR VALUE");
    REQUIRE(cmd("rxtrim 12x") == "ERR VALUE");
    REQUIRE(cmd("reg 15 1300") == "OK reg 015 1300");
    REQUIRE(cmd("reg 10a 0314") == "OK reg 10a 0314");
    REQUIRE(cmd("reg 15 1500") == "OK reg 015 1500");
    REQUIRE(cmd("reg 30 0000") == "ERR VALUE");
    REQUIRE(cmd("reg 15 10000") == "ERR VALUE");
    REQUIRE(cmd("reg 15") == "ERR SYNTAX");
    REQUIRE(cmd("reg 41 4111") == "OK reg 041 4111");
    REQUIRE(cmd("reg 5a 0000") == "ERR VALUE");

    REQUIRE(usbTest_rxTweaks(&trim, addr, val, &n));
    REQUIRE(trim == -1188);
    REQUIRE(n == 3);
    REQUIRE(addr[0] == 0x015);
    REQUIRE(val[0] == 0x1500);
    REQUIRE(addr[1] == 0x10A);
    REQUIRE(val[1] == 0x0314);
    REQUIRE(addr[2] == 0x041);
    REQUIRE(val[2] == 0x4111);
    REQUIRE(usbTest_regIsTx(0x041));
    REQUIRE(usbTest_regIsTx(0x044));
    REQUIRE(usbTest_regIsTx(0x059));
    REQUIRE(usbTest_regIsTx(0x235));
    REQUIRE(usbTest_regIsTx(0x015) == false);

    REQUIRE(cmd("reg clear") == "OK reg clear");
    REQUIRE(usbTest_rxTweaks(&trim, addr, val, &n));
    REQUIRE(n == 0);

    REQUIRE(usbTest_m17TxEq() == -1);
    REQUIRE(cmd("m17eq 1") == "OK m17eq 1");
    REQUIRE(cmd("m17eq 2") == "ERR VALUE");
    REQUIRE(usbTest_m17TxEq() == 1);
    REQUIRE(cmd("m17eq 0") == "OK m17eq 0");
    REQUIRE(usbTest_m17TxEq() == 0);
    REQUIRE(stat().find(" m17eq=0") != std::string::npos);

    // The stored setting counts until the host picks a path
    REQUIRE(usbTest_m17Chip(false) == false);
    REQUIRE(usbTest_m17Chip(true));
    REQUIRE(cmd("m17chip 0") == "OK m17chip 0");
    REQUIRE(usbTest_m17Chip(true) == false);
    REQUIRE(usbTest_m17ChipDev() == 1256);
    REQUIRE(cmd("m17chip 2") == "ERR VALUE");
    REQUIRE(cmd("m17chip 1") == "OK m17chip 1");
    REQUIRE(usbTest_m17Chip(false));
    REQUIRE(cmd("m17dev 499") == "ERR VALUE");
    REQUIRE(cmd("m17dev 1501") == "ERR VALUE");
    REQUIRE(cmd("m17dev 1210") == "OK m17dev 1210");
    REQUIRE(usbTest_m17ChipDev() == 1210);
    usbTest_countM17Slots(1, 0);
    usbTest_countM17Slots(1, 2);
    usbTest_countM17Glitches(3, 4);
    REQUIRE(cmd("m17stat")
            == "OK m17stat chip=1 slots=2 miss=2 late=4 und=3 "
               "mic=1 lost=0");

    // The chip's microphone, only with its modem
    REQUIRE(usbTest_m17ChipMic(false) == false);
    REQUIRE(usbTest_m17ChipMic(true));
    REQUIRE(cmd("m17mic 2") == "ERR VALUE");
    REQUIRE(cmd("m17mic 0") == "OK m17mic 0");
    REQUIRE(usbTest_m17ChipMic(true) == false);
    REQUIRE(cmd("m17mic 1") == "OK m17mic 1");
    REQUIRE(usbTest_m17ChipMic(false));
    usbTest_countM17MicLost();
    REQUIRE(cmd("m17stat").find(" mic=1 lost=1") != std::string::npos);
    REQUIRE(cmd("m17chip 0") == "OK m17chip 0");
    REQUIRE(cmd("m17stat").find(" mic=0 lost=1") != std::string::npos);
    REQUIRE(cmd("m17chip 1") == "OK m17chip 1");

    REQUIRE(usbTest_fmLimit() == FM_LIMIT_DEFAULT);
    REQUIRE(cmd("fmlimit 256") == "ERR VALUE");
    REQUIRE(cmd("fmlimit -1") == "ERR VALUE");
    REQUIRE(cmd("fmlimit state") == "OK fmlimit on");
    REQUIRE(cmd("fmlimit 5") == "OK fmlimit 5");
    REQUIRE(cmd("fmlimit state") == "OK fmlimit 5");
    REQUIRE(usbTest_fmLimit() == 5);
    REQUIRE(cmd("fmlimit on") == "OK fmlimit on");
    REQUIRE(usbTest_fmLimit() == FM_LIMIT_DEFAULT);
    REQUIRE(cmd("fmlimit off") == "OK fmlimit off");
    REQUIRE(usbTest_fmLimit() == FM_LIMIT_OFF);

    int8_t drive;
    int16_t apc;
    int16_t dac;
    usbTest_paRaw(&drive, &apc, &dac);
    REQUIRE(drive == -1);
    REQUIRE(apc == -1);
    REQUIRE(cmd("drive 4") == "OK drive 4");
    REQUIRE(cmd("drive 16") == "ERR VALUE");
    REQUIRE(cmd("apc 350") == "OK apc 350");
    REQUIRE(cmd("apc 1001") == "ERR VALUE");
    REQUIRE(cmd("apc -1") == "ERR VALUE");
    usbTest_paRaw(&drive, &apc, &dac);
    REQUIRE(drive == 4);
    REQUIRE(apc == 350);
    REQUIRE(stat().find(" drive=4 apc=350 dac=-1") != std::string::npos);
    REQUIRE(cmd("dac 800") == "OK dac 800");
    REQUIRE(cmd("dac 4096") == "ERR VALUE");
    usbTest_paRaw(&drive, &apc, &dac);
    REQUIRE(dac == 800);
    REQUIRE(cmd("drive off") == "OK drive off");
    usbTest_paRaw(&drive, &apc, &dac);
    REQUIRE(drive == -1);

    // Nothing is kept after the test mode
    REQUIRE(cmd("off") == "OK off");
    REQUIRE(usbTest_rxTweaks(&trim, addr, val, &n) == false);
    REQUIRE(trim == 0);
    REQUIRE(usbTest_m17TxEq() == -1);
    // but the modem, for transmissions with the PTT
    REQUIRE(usbTest_m17Chip(false));
    REQUIRE(usbTest_m17ChipDev() == 1210);
    REQUIRE(usbTest_fmLimit() == FM_LIMIT_OFF);
    usbTest_paRaw(&drive, &apc, &dac);
    REQUIRE(apc == -1);
    REQUIRE(dac == -1);
}

TEST_CASE("Microphone recording", "[usbtest]")
{
    startOn();
    REQUIRE(cmd("micrec 3") == "ERR VALUE");
    REQUIRE(cmd("micrec 11") == "ERR VALUE");
    REQUIRE(cmd("micpcm 0") == "ERR VALUE");

    // Nothing is recorded, nor written, before it is armed
    usbTest_micSample(1);
    REQUIRE(cmd("micrec state") == "OK micrec 0");

    codecRunning = true;
    REQUIRE(cmd("micrec 1") == "ERR BUSY");
    codecRunning = false;
    REQUIRE(cmd("micrec 1") == "OK micrec 1");

    // Half a second is skipped, then one second recorded
    for (int i = 0; i < 20000; i++)
        usbTest_micSample((int16_t)(i - 4001));

    REQUIRE(cmd("micrec state") == "OK micrec 8000");
    std::string line = cmd("micpcm 0");
    REQUIRE(line.substr(0, 24) == "OK micpcm 0 ffff00000001");
    REQUIRE(line.size() == 12 + 32 * 4);
    // 7990 - 1 = 0x1f35, and only the ten samples left
    line = cmd("micpcm 7990");
    REQUIRE(line.substr(0, 19) == "OK micpcm 7990 1f35");
    REQUIRE(line.size() == 15 + 10 * 4);
    REQUIRE(cmd("micpcm 8000") == "ERR VALUE");
    REQUIRE(cmd("micpcm x") == "ERR VALUE");

    // Or from the start of the transmission
    REQUIRE(cmd("micrec 2") == "OK micrec 2");
    for (int i = 0; i < 9000; i++)
        usbTest_micSample((int16_t)i);

    REQUIRE(cmd("micrec state") == "OK micrec 8000");
    REQUIRE(cmd("micpcm 0").substr(0, 24) == "OK micpcm 0 000000010002");

    REQUIRE(cmd("micrec 0") == "OK micrec 0");
    REQUIRE(cmd("micpcm 0") == "ERR VALUE");
}

TEST_CASE("Stored M17 modem follows the platform default", "[usbtest]")
{
    const bool def = (M17_CHIP_DEFAULT != 0);
    struct settings s = default_settings;

    // Settings of older firmware hold 0 here and keep the default
    REQUIRE(s.m17OtherModem == 0);
    REQUIRE(settings_m17Chip(&s) == def);

    settings_setM17Chip(&s, !def);
    REQUIRE(settings_m17Chip(&s) == !def);
    settings_setM17Chip(&s, def);
    REQUIRE(settings_m17Chip(&s) == def);
    REQUIRE(s.m17OtherModem == 0);
}
