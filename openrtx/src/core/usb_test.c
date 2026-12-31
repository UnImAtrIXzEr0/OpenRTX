/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/usb_test.h"
#include "core/test_signal.h"
#include "core/state.h"
#include "core/utils.h"
#include "rtx/rtx.h"
#include "core/audio_codec.h"
#include "core/memory_profiling.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#ifdef CONFIG_USB_BUS_EVENTS
// USB bus resets since power-on (drivers/usb_vcom.h)
uint32_t vcom_busEvents();
#endif
#include <pthread.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

/*
 * Time between applying the configuration for a transmission and starting
 * it, so the RTX thread has switched frequency, mode and test signal.
 */
#define TX_ARM_DELAY_MS 100

// Highest power the host may set, in mW: enough for any measurement
#define TEST_POWER_MAX_MW 1000

enum testState {
    TEST_STATE_OFF = 0,
    TEST_STATE_ASK,
    TEST_STATE_ON,
};

enum stopReason {
    STOP_NONE = 0,
    STOP_TIME,
    STOP_CMD,
    STOP_HOST,
    STOP_KEY,
    STOP_LOCKOUT,
    STOP_OFF,
    STOP_USB,
};

static const char *stopNames[] = {
    "none", "time", "cmd", "host", "key", "lockout", "off", "usb",
};

enum txState {
    TX_IDLE = 0,
    TX_REQUESTED, ///< Waiting for the UI thread to apply the configuration
    TX_ARMED,     ///< Configuration applied, waiting TX_ARM_DELAY_MS
    TX_ON,
};

struct testSignalName {
    const char *name;
    uint8_t signal;
};

static const struct testSignalName sigNames[] = {
    { "off", TEST_OFF },
    { "fm_1k", TEST_FM_1K },
    { "fm_2tone", TEST_FM_2TONE },
    { "fm_carrier", TEST_FM_CARRIER },
    { "m17_cal", TEST_M17_CAL },
    { "m17_mute", TEST_M17_MUTE },
    { "m17_outer", TEST_M17_OUTER },
    { "m17_inner", TEST_M17_INNER },
    { "m17_bert", TEST_M17_BERT },
};

// Transmit power levels, in mW, as in the UI
static const uint32_t pwrLevels[] = {
#ifdef CONFIG_TX_PWR_SUB_1W
    100,  200,  500,
#endif
    1000, 2500, 5000,
};

/*
 * Values requested by the host. Written by the main thread, applied to the
 * radio state by the UI thread: both under the module mutex.
 */
struct testValues {
    freq_t freq;
    uint32_t power;
    uint8_t mode;
    uint8_t bandwidth;
    uint8_t signal;
    uint8_t toneIdx;
    uint8_t toneEn;
    uint8_t rxToneIdx;
    uint8_t rxToneEn;
};

/*
 * Receiver experiments for the test bench, applied by the radio driver each
 * time it enters RX while the test mode is on, never stored: an offset of
 * the receive frequency and raw values of AT1846S filter registers.
 */
#define TEST_RX_TRIM_MAX_HZ 4000
#define TEST_REG_MAX 8

struct testReg {
    uint16_t addr; ///< Register, 0x100 + reg for page 1 (0x7F = 1)
    uint16_t val;
};

// Repeater shift of the receive frequency and wait before the TX power rises
#define TEST_RX_SHIFT_MAX_HZ 30000000
#define TEST_TX_WAIT_MAX_MS 100

static int32_t rxTrimHz = 0;
static int32_t rxShiftHz = 0;
static int16_t txWaitMs = -1;
static int8_t m17TxEq = -1;

/*
 * M17 modem of the baseband chip, -1 = as in the settings: kept after the test
 * mode, for transmissions with the PTT, until power-off. The factor scales the
 * DMR modulation calibration, made for 1944 Hz, to the 2400 Hz of M17. That
 * would be 1235; with it one RT3S was 0.6 % (435 MHz) and 2 % (145.5 MHz) low.
 */
#define M17_CHIP_DEV_DEFAULT 1256
#define M17_CHIP_DEV_MIN 500
#define M17_CHIP_DEV_MAX 1500

static volatile int8_t m17Chip = -1;
static volatile uint16_t m17ChipDev = M17_CHIP_DEV_DEFAULT;

#ifdef CONFIG_FM_LIMITER
static volatile int16_t fmLimit = FM_LIMIT_DEFAULT;
#endif

#ifdef CONFIG_M17_CHIP_MIC
static volatile int8_t m17ChipMic = -1;
#endif

/*
 * Microphone recording, one second. The codec thread writes while it is armed.
 * The buffer is allocated by the first recording and then kept until power-off,
 * so that only the test bench pays for its 16 kB. A failed allocation restarts
 * a radio with Miosix: refuse beforehand if a transmission needs the memory.
 */
#define MIC_REC_SAMPLES 8000
#define MIC_REC_SKIP 4000
#define MIC_REC_LINE 32
#define MIC_REC_MIN_HEAP (32 * 1024)

static int16_t *micRec = NULL;
static volatile bool micRecArmed = false;
static volatile size_t micRecCount = 0; ///< Samples seen, also the skipped
static volatile size_t micRecSkip = MIC_REC_SKIP;

// Counters since power-on, each written by a single thread
static volatile uint32_t m17Slots = 0;
static volatile uint32_t m17SlotsMissed = 0;
static volatile uint32_t m17Underruns = 0;
static volatile uint32_t m17Late = 0;
static volatile uint32_t m17MicLost = 0;
static int8_t paDrive = -1;
static int16_t apcCal = -1;
static int16_t apcDac = -1;
static struct testReg regs[TEST_REG_MAX];
static uint8_t regCount = 0;

/*
 * Registers the host may write: only those that the driver writes again on
 * every change of the channel bandwidth (AT1846S::setBandwidth), so leaving
 * the test mode restores them. The TX gain registers in regTx apply while
 * transmitting FM, all others while receiving.
 */
#ifdef PLATFORM_MD3x0
// Here the FM modulation factor and the FM limiter of the HR_C5000, written at
// each start of a transmission
static const uint16_t regTx[] = { 0x035, 0x03F };

static const uint16_t regAllowed[] = { 0x035, 0x03F };
#else
// 0x200 + register: HR_C6000
static const uint16_t regTx[] = { 0x041, 0x043, 0x044, 0x059, 0x235 };

static const uint16_t regAllowed[] = {
    0x041, 0x043, 0x044, 0x059, 0x235, 0x015, 0x032, 0x03C, 0x03F,
    0x048, 0x060, 0x062, 0x065, 0x066, 0x106, 0x107, 0x108, 0x109,
    0x10A, 0x10B, 0x10C, 0x10D, 0x10E, 0x10F, 0x112,
};
#endif

/*
 * Radio state before the test mode, restored when it ends.
 */
struct savedState {
    channel_t channel;
    uint8_t testSignal;
    bool reverse;
    bool toneEnabled;
};

static pthread_mutex_t testMutex = PTHREAD_MUTEX_INITIALIZER;
static enum testState testState = TEST_STATE_OFF;
static bool confirmed = false;
static bool denied = false;
static bool dirty = false;
static bool restore = false;
static bool keyPress = false;
static bool started = false;
static enum txState txState = TX_IDLE;
static enum stopReason lastStop = STOP_NONE;
static uint16_t txSec = 0;
static long long lastCmd = 0;
static long long askTime = 0;
static long long armTime = 0;
static long long txEnd = 0;
static int8_t micPeak = -90;
static uint32_t busEvents = 0;

/*
 * Values of the last transmission, of any kind, for "ORTX-STAT": mic peak
 * over the whole transmission, length and, in M17, encoded and clipped
 * voice frames. Kept until the next transmission ends.
 */
struct lastTx {
    int8_t micPeak;
    uint32_t ms;
    uint32_t frames;
    uint32_t clipped;
};

static bool txSeen = false;
static long long txStart = 0;
static struct lastTx curTx = { -90, 0, 0, 0 };
static struct lastTx lastTx = { -90, 0, 0, 0 };
static struct testValues values;
static struct savedState saved;

/*
 * Values the host set since "on". The UI thread takes the start values from
 * the radio state only when it applies the test mode, which can be after the
 * first commands of the host: those must not be overwritten.
 */
enum hostSetBits {
    SET_FREQ = 0x01,
    SET_MODE = 0x02,
    SET_POWER = 0x04,
    SET_TONE = 0x08,
    SET_SIG = 0x10,
    SET_RX_TONE = 0x20,
};

static uint8_t hostSet = 0;

/*
 * @return true if a test signal can be sent in a mode: FM signals only in
 * FM, M17 signals only in M17, "off" in both.
 */
static bool signalFitsMode(const uint8_t signal, const uint8_t mode)
{
    if (testSignalIsFm(signal))
        return mode == OPMODE_FM;
    if (testSignalIsM17(signal))
        return mode == OPMODE_M17;
    return true;
}

static bool freqValid(const freq_t freq)
{
    const hwInfo_t *hw = platform_getHwInfo();
    bool vhf = hw->vhf_band && (freq >= (hw->vhf_minFreq * 1000000u))
            && (freq <= (hw->vhf_maxFreq * 1000000u));
    bool uhf = hw->uhf_band && (freq >= (hw->uhf_minFreq * 1000000u))
            && (freq <= (hw->uhf_maxFreq * 1000000u));
    return vhf || uhf;
}

static uint32_t nearestPower(const uint32_t mw)
{
    uint32_t best = pwrLevels[0];
    for (size_t i = 0; i < ARRAY_SIZE(pwrLevels); i++) {
        uint32_t d = (pwrLevels[i] > mw) ? (pwrLevels[i] - mw) :
                                           (mw - pwrLevels[i]);
        uint32_t dBest = (best > mw) ? (best - mw) : (mw - best);
        if ((d < dBest) && (pwrLevels[i] <= TEST_POWER_MAX_MW))
            best = pwrLevels[i];
    }

    return best;
}

static const char *modeName(const uint8_t mode, const uint8_t bandwidth)
{
    if (mode == OPMODE_M17)
        return "m17";

    return (bandwidth == BW_25) ? "fm" : "nfm";
}

static const char *signalName(const uint8_t signal)
{
    for (size_t i = 0; i < ARRAY_SIZE(sigNames); i++) {
        if (sigNames[i].signal == signal)
            return sigNames[i].name;
    }

    return "?";
}

/*
 * Stop a transmission of the host. Called with the module mutex held.
 */
static void stopTx(const enum stopReason reason)
{
    if (txState == TX_IDLE)
        return;

    rtx_setHostPtt(false);
    txState = TX_IDLE;
    lastStop = reason;
}

/*
 * Leave the test mode, the UI thread restores the radio state. Called with
 * the module mutex held.
 */
static void endTest(const enum stopReason reason)
{
    stopTx(reason);
    rxTrimHz = 0;
    rxShiftHz = 0;
    txWaitMs = -1;
    regCount = 0;
    m17TxEq = -1;
    paDrive = -1;
    apcCal = -1;
    apcDac = -1;
    if (testState == TEST_STATE_ON)
        restore = true;

    // Also without a transmission: "stop=" tells why the test mode ended
    if (testState != TEST_STATE_OFF)
        lastStop = reason;

    testState = TEST_STATE_OFF;
}

static void cmdOn(char *reply, size_t len)
{
    if (testState == TEST_STATE_ON) {
        snprintf(reply, len, "OK on");
        return;
    }

    if (testState == TEST_STATE_ASK) {
        snprintf(reply, len, "OK ask");
        return;
    }

    denied = false;
    hostSet = 0;
    if (confirmed) {
        testState = TEST_STATE_ON;
        dirty = true;
        snprintf(reply, len, "OK on");
        return;
    }

    testState = TEST_STATE_ASK;
    askTime = getTick();
    snprintf(reply, len, "OK ask");
}

static void cmdState(char *reply, size_t len)
{
    const char *s = "off";
    if (testState == TEST_STATE_ON)
        s = "on";
    else if (testState == TEST_STATE_ASK)
        s = "ask";
    else if (denied)
        s = "denied";

    snprintf(reply, len, "OK state %s", s);
}

static void cmdFreq(const char *arg, char *reply, size_t len)
{
    char *end;
    unsigned long hz = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (freqValid(hz) == false)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    values.freq = hz;
    hostSet |= SET_FREQ;
    dirty = true;
    snprintf(reply, len, "OK freq %lu", hz);
}

static void cmdMode(const char *arg, char *reply, size_t len)
{
    if (strcmp(arg, "nfm") == 0) {
        values.mode = OPMODE_FM;
        values.bandwidth = BW_12_5;
    } else if (strcmp(arg, "fm") == 0) {
        values.mode = OPMODE_FM;
        values.bandwidth = BW_25;
    }
#ifdef CONFIG_M17
    else if (strcmp(arg, "m17") == 0) {
        values.mode = OPMODE_M17;
        values.bandwidth = BW_12_5;
    }
#endif
    else {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    // A test signal of the other mode is dropped, never sent in this one
    if (signalFitsMode(values.signal, values.mode) == false) {
        values.signal = TEST_OFF;
        hostSet |= SET_SIG;
    }

    hostSet |= SET_MODE;
    dirty = true;
    snprintf(reply, len, "OK mode %s", arg);
}

static void cmdPower(const char *arg, char *reply, size_t len)
{
    char *end;
    unsigned long mw = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (mw == 0)
        || (mw > TEST_POWER_MAX_MW)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    values.power = nearestPower(mw);
    hostSet |= SET_POWER;
    dirty = true;
    snprintf(reply, len, "OK power %lu", (unsigned long)values.power);
}

/*
 * Parse a CTCSS tone in Hz * 10, 0 for none.
 *
 * @return true if valid; then *enable and *index hold the tone.
 */
static bool parseTone(const char *arg, uint8_t *enable, uint8_t *index)
{
    char *end;
    unsigned long tone = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0'))
        return false;

    if (tone == 0) {
        *enable = 0;
        return true;
    }

    for (size_t i = 0; i < CTCSS_FREQ_NUM; i++) {
        if (ctcss_tone[i] == tone) {
            *index = i;
            *enable = 1;
            return true;
        }
    }

    return false;
}

static void cmdCtcss(const char *arg, char *reply, size_t len)
{
    if (parseTone(arg, &values.toneEn, &values.toneIdx) == false) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    hostSet |= SET_TONE;
    dirty = true;
    snprintf(reply, len, "OK ctcss %u",
             values.toneEn ? ctcss_tone[values.toneIdx] : 0u);
}

/*
 * CTCSS tone squelch of the receiver, separate from "ctcss" (TX only).
 */
static void cmdRxCtcss(const char *arg, char *reply, size_t len)
{
    if (parseTone(arg, &values.rxToneEn, &values.rxToneIdx) == false) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    hostSet |= SET_RX_TONE;
    dirty = true;
    snprintf(reply, len, "OK rxctcss %u",
             values.rxToneEn ? ctcss_tone[values.rxToneIdx] : 0u);
}

/*
 * "rxtrim <Hz>": receive frequency offset, -4000..4000 Hz.
 */
static void cmdRxTrim(const char *arg, char *reply, size_t len)
{
    char *end;
    long hz = strtol(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (hz < -TEST_RX_TRIM_MAX_HZ)
        || (hz > TEST_RX_TRIM_MAX_HZ)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    rxTrimHz = hz;
    dirty = true;
    snprintf(reply, len, "OK rxtrim %ld", hz);
}

/*
 * "rxshift <Hz>": receive this much above (or below) the frequency set with
 * "freq", as on a repeater channel. The transmit frequency stays.
 */
static void cmdRxShift(const char *arg, char *reply, size_t len)
{
    char *end;
    long hz = strtol(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (hz < -TEST_RX_SHIFT_MAX_HZ)
        || (hz > TEST_RX_SHIFT_MAX_HZ)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    rxShiftHz = hz;
    dirty = true;
    snprintf(reply, len, "OK rxshift %ld", hz);
}

/*
 * "txwait <0..100|off>": time in ms between setting the PLL and raising the
 * power, instead of the time from the driver, from the next transmission on.
 */
static void cmdTxWait(const char *arg, char *reply, size_t len)
{
    if (strcmp(arg, "off") == 0) {
        txWaitMs = -1;
        snprintf(reply, len, "OK txwait off");
        return;
    }

    char *end;
    long ms = strtol(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (ms < 0)
        || (ms > TEST_TX_WAIT_MAX_MS)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    txWaitMs = (int16_t)ms;
    snprintf(reply, len, "OK txwait %ld", ms);
}

int usbTest_txWait()
{
    pthread_mutex_lock(&testMutex);
    int ms = (testState == TEST_STATE_ON) ? txWaitMs : -1;
    pthread_mutex_unlock(&testMutex);

    return ms;
}

/*
 * "drive <0..15|off>": AT1846S PA drive (0x0A[14:11]), "apc <0..1000|off>":
 * APC set point on the factory calibration line in mW, 1000 = the 1 W point
 * at most, and "dac <0..4095|off>": raw 12 bit APC DAC value, limited to the
 * 1 W point too, all instead of the power table from the next transmission.
 * Above the 1 W point never: the 1 W limit of the test mode stays.
 */
static void cmdPaRaw(const char *arg, int which, char *reply, size_t len)
{
    static const char *const names[] = { "drive", "apc", "dac" };
    static const long maxVal[] = { 15, 1000, 4095 };
    const char *name = names[which];
    long max = maxVal[which];
    long v = -1;

    if (strcmp(arg, "off") != 0) {
        char *end;
        v = strtol(arg, &end, 10);
        if ((end == arg) || (*end != '\0') || (v < 0) || (v > max)) {
            snprintf(reply, len, "ERR VALUE");
            return;
        }
    }

    if (which == 0)
        paDrive = (int8_t)v;
    else if (which == 1)
        apcCal = (int16_t)v;
    else
        apcDac = (int16_t)v;

    dirty = true;
    if (v < 0)
        snprintf(reply, len, "OK %s off", name);
    else
        snprintf(reply, len, "OK %s %ld", name, v);
}

void usbTest_paRaw(int8_t *drive, int16_t *apc, int16_t *dac)
{
    pthread_mutex_lock(&testMutex);
    bool on = (testState == TEST_STATE_ON);
    *drive = on ? paDrive : -1;
    *apc = on ? apcCal : -1;
    *dac = on ? apcDac : -1;
    pthread_mutex_unlock(&testMutex);
}

/*
 * "m17eq <0|1>": M17 transmit low shelf correction, overriding the setting
 * from the next transmission until the test mode ends.
 */
static void cmdM17Eq(const char *arg, char *reply, size_t len)
{
    if ((strcmp(arg, "0") != 0) && (strcmp(arg, "1") != 0)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    m17TxEq = (arg[0] == '1') ? 1 : 0;
    dirty = true;
    snprintf(reply, len, "OK m17eq %c", arg[0]);
}

#ifdef CONFIG_FM_LIMITER
/*
 * "fmlimit <on|off|0..255>": FM deviation limiter as in the firmware, off or
 * with another register value, from the next transmission on. "fmlimit state"
 * tells which.
 */
static void cmdFmLimit(const char *arg, char *reply, size_t len)
{
    if (strcmp(arg, "state") == 0) {
        if (fmLimit == FM_LIMIT_DEFAULT)
            snprintf(reply, len, "OK fmlimit on");
        else
            snprintf(reply, len, "OK fmlimit %d", (int)fmLimit);
        return;
    }

    char *end;
    long val = strtol(arg, &end, 10);

    if (strcmp(arg, "on") == 0) {
        val = FM_LIMIT_DEFAULT;
    } else if (strcmp(arg, "off") == 0) {
        val = FM_LIMIT_OFF;
    } else if ((end == arg) || (*end != '\0') || (val < 0) || (val > 255)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    if (txState != TX_IDLE) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    fmLimit = (int16_t)val;
    snprintf(reply, len, "OK fmlimit %s", arg);
}
#endif

#ifdef CONFIG_M17_CHIP_MODEM
/*
 * "m17chip <0|1>": M17 through the analog paths or the baseband chip's modem.
 */
static void cmdM17Chip(const char *arg, char *reply, size_t len)
{
    if ((strcmp(arg, "0") != 0) && (strcmp(arg, "1") != 0)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    if (txState != TX_IDLE) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    m17Chip = (arg[0] == '1') ? 1 : 0;
    dirty = true;
    snprintf(reply, len, "OK m17chip %c", arg[0]);
}

/*
 * "m17dev <500..1500>": deviation of the chip's modem, in thousandths of the
 * DMR calibration.
 */
static void cmdM17Dev(const char *arg, char *reply, size_t len)
{
    char *end;
    long val = strtol(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (val < M17_CHIP_DEV_MIN)
        || (val > M17_CHIP_DEV_MAX)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    m17ChipDev = (uint16_t)val;
    dirty = true;
    snprintf(reply, len, "OK m17dev %ld", val);
}
#endif

#ifdef CONFIG_M17_CHIP_MIC
/*
 * "m17mic <0|1>": M17 microphone from the ADC or from the baseband chip's
 * codec.
 */
static void cmdM17Mic(const char *arg, char *reply, size_t len)
{
    if ((strcmp(arg, "0") != 0) && (strcmp(arg, "1") != 0)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    if (txState != TX_IDLE) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    m17ChipMic = (arg[0] == '1') ? 1 : 0;
    dirty = true;
    snprintf(reply, len, "OK m17mic %c", arg[0]);
}
#endif

static size_t micRecorded()
{
    size_t count = micRecCount;
    return (count > micRecSkip) ? (count - micRecSkip) : 0;
}

/*
 * "micrec <0|1|2>", "micrec state": see usbTest_micSample().
 */
static void cmdMicRec(const char *arg, char *reply, size_t len)
{
    if (strcmp(arg, "state") == 0) {
        snprintf(reply, len, "OK micrec %u", (unsigned int)micRecorded());
        return;
    }

    if ((arg[0] < '0') || (arg[0] > '2') || (arg[1] != '\0')) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    if ((txState != TX_IDLE) || codec_running()) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    if ((arg[0] != '0') && (micRec == NULL)) {
        // The heap size is zero on the targets that can't tell it
        if ((getHeapSize() == 0) || (getCurrentFreeHeap() >= MIC_REC_MIN_HEAP))
            micRec = malloc(MIC_REC_SAMPLES * sizeof(int16_t));

        if (micRec == NULL) {
            snprintf(reply, len, "ERR MEMORY");
            return;
        }
    }

    micRecArmed = false;
    micRecCount = 0;
    micRecSkip = (arg[0] == '2') ? 0 : MIC_REC_SKIP;
    micRecArmed = (arg[0] != '0');

    snprintf(reply, len, "OK micrec %c", arg[0]);
}

/*
 * "micpcm <first sample>": 32 recorded samples, four hex digits each.
 */
static void cmdMicPcm(const char *arg, char *reply, size_t len)
{
    char *end;
    unsigned long first = strtoul(arg, &end, 10);
    size_t count = micRecorded();
    if ((end == arg) || (*end != '\0') || (first >= count)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    int pos = snprintf(reply, len, "OK micpcm %lu ", first);
    for (size_t i = first; (i < count) && (i < first + MIC_REC_LINE); i++) {
        if ((pos < 0) || ((size_t)pos + 5 > len))
            break;

        pos += snprintf(reply + pos, len - pos, "%04x",
                        (unsigned int)(uint16_t)micRec[i]);
    }
}

void usbTest_micSample(const int16_t sample)
{
    if (micRecArmed == false)
        return;

    size_t count = micRecCount;
    if (count >= micRecSkip)
        micRec[count - micRecSkip] = sample;

    micRecCount = count + 1;
    if (count + 1 == micRecSkip + MIC_REC_SAMPLES)
        micRecArmed = false;
}

bool usbTest_m17ChipMic(const bool stored)
{
#ifdef CONFIG_M17_CHIP_MIC
    return (m17ChipMic < 0) ? stored : (m17ChipMic != 0);
#else
    (void)stored;
    return false;
#endif
}

void usbTest_countM17MicLost()
{
    m17MicLost = m17MicLost + 1;
}

#ifdef CONFIG_FM_LIMITER
int16_t usbTest_fmLimit()
{
    return fmLimit;
}
#endif

bool usbTest_m17Chip(const bool stored)
{
    return (m17Chip < 0) ? stored : (m17Chip != 0);
}

uint16_t usbTest_m17ChipDev()
{
    return m17ChipDev;
}

void usbTest_countM17Slots(uint32_t served, uint32_t missed)
{
    m17Slots = m17Slots + served;
    m17SlotsMissed = m17SlotsMissed + missed;
}

void usbTest_countM17Glitches(uint32_t underruns, uint32_t late)
{
    m17Underruns = m17Underruns + underruns;
    m17Late = m17Late + late;
}

/*
 * "reg <addr> <value>" (hex, lower case), "reg clear": raw value of an
 * AT1846S filter register while receiving or of a gain register while
 * transmitting FM, see regAllowed.
 */
static void cmdReg(const char *arg, char *reply, size_t len)
{
    if (strcmp(arg, "clear") == 0) {
        regCount = 0;
        dirty = true;
        snprintf(reply, len, "OK reg clear");
        return;
    }

    char *end;
    unsigned long addr = strtoul(arg, &end, 16);
    if ((end == arg) || (*end != ' ')) {
        snprintf(reply, len, "ERR SYNTAX");
        return;
    }

    const char *valStr = end + 1;
    unsigned long val = strtoul(valStr, &end, 16);
    if ((end == valStr) || (*end != '\0') || (val > 0xFFFF)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    bool allowed = false;
    for (size_t i = 0; i < ARRAY_SIZE(regAllowed); i++) {
        if (regAllowed[i] == addr)
            allowed = true;
    }

    if (allowed == false) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    size_t i = 0;
    while ((i < regCount) && (regs[i].addr != addr))
        i++;

    if (i == TEST_REG_MAX) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    regs[i].addr = addr;
    regs[i].val = val;
    if (i == regCount)
        regCount++;

    dirty = true;
    snprintf(reply, len, "OK reg %03lx %04lx", addr, val);
}

bool usbTest_regIsTx(uint16_t addr)
{
    for (size_t i = 0; i < ARRAY_SIZE(regTx); i++) {
        if (regTx[i] == addr)
            return true;
    }

    return false;
}

int8_t usbTest_m17TxEq()
{
    pthread_mutex_lock(&testMutex);
    int8_t val = (testState == TEST_STATE_ON) ? m17TxEq : -1;
    pthread_mutex_unlock(&testMutex);

    return val;
}

bool usbTest_rxTweaks(int32_t *trimHz, uint16_t *addr, uint16_t *val,
                      uint8_t *count)
{
    pthread_mutex_lock(&testMutex);
    bool on = (testState == TEST_STATE_ON);
    *trimHz = on ? rxTrimHz : 0;
    *count = on ? regCount : 0;
    for (uint8_t i = 0; i < *count; i++) {
        addr[i] = regs[i].addr;
        val[i] = regs[i].val;
    }
    pthread_mutex_unlock(&testMutex);

    return (*trimHz != 0) || (*count != 0);
}

static void cmdSig(const char *arg, char *reply, size_t len)
{
    for (size_t i = 0; i < ARRAY_SIZE(sigNames); i++) {
        if (strcmp(arg, sigNames[i].name) != 0)
            continue;

        uint8_t signal = sigNames[i].signal;
#ifndef CONFIG_FM_TEST_SIGNALS
        if (testSignalIsFm(signal))
            break;
#endif
#ifndef CONFIG_M17
        if (testSignalIsM17(signal))
            break;
#endif
        // Refused in the other mode, once the mode is known: set by the
        // host or taken from the radio state
        if (((started && !restore) || (hostSet & SET_MODE))
            && (signalFitsMode(signal, values.mode) == false))
            break;

        values.signal = signal;
        hostSet |= SET_SIG;
        dirty = true;
        snprintf(reply, len, "OK sig %s", arg);
        return;
    }

    snprintf(reply, len, "ERR VALUE");
}

static void cmdTx(const char *arg, char *reply, size_t len)
{
    char *end;
    unsigned long sec = strtoul(arg, &end, 10);
    if ((end == arg) || (*end != '\0') || (sec == 0)
        || (sec > USB_TEST_TX_MAX_S)) {
        snprintf(reply, len, "ERR VALUE");
        return;
    }

    if (txState != TX_IDLE) {
        snprintf(reply, len, "ERR BUSY");
        return;
    }

    // Read without the state mutex: both flags are written by the UI thread
    if (state.txTimeout || platform_getPttStatus()) {
        snprintf(reply, len, "ERR INHIBIT");
        return;
    }

    txSec = sec;
    txState = TX_REQUESTED;
    lastStop = STOP_NONE;
    snprintf(reply, len, "OK tx %lu", sec);
}

void usbTest_command(const char *arg, char *reply, size_t len)
{
    pthread_mutex_lock(&testMutex);
    lastCmd = getTick();

    if (strcmp(arg, "on") == 0) {
        cmdOn(reply, len);
    } else if (strcmp(arg, "state") == 0) {
        cmdState(reply, len);
    } else if (strcmp(arg, "ping") == 0) {
        snprintf(reply, len, "OK ping");
    } else if (strcmp(arg, "off") == 0) {
        endTest(STOP_OFF);
        snprintf(reply, len, "OK off");
    } else if (testState != TEST_STATE_ON) {
        snprintf(reply, len, "ERR NOT ON");
    } else if (strcmp(arg, "stop") == 0) {
        stopTx(STOP_CMD);
        snprintf(reply, len, "OK stop");
    } else if (strncmp(arg, "freq ", 5) == 0) {
        cmdFreq(arg + 5, reply, len);
    } else if (strncmp(arg, "mode ", 5) == 0) {
        cmdMode(arg + 5, reply, len);
    } else if (strncmp(arg, "power ", 6) == 0) {
        cmdPower(arg + 6, reply, len);
    } else if (strncmp(arg, "ctcss ", 6) == 0) {
        cmdCtcss(arg + 6, reply, len);
    } else if (strncmp(arg, "rxctcss ", 8) == 0) {
        cmdRxCtcss(arg + 8, reply, len);
    } else if (strncmp(arg, "rxtrim ", 7) == 0) {
        cmdRxTrim(arg + 7, reply, len);
    } else if (strncmp(arg, "rxshift ", 8) == 0) {
        cmdRxShift(arg + 8, reply, len);
    } else if (strncmp(arg, "txwait ", 7) == 0) {
        cmdTxWait(arg + 7, reply, len);
    } else if (strncmp(arg, "drive ", 6) == 0) {
        cmdPaRaw(arg + 6, 0, reply, len);
    } else if (strncmp(arg, "apc ", 4) == 0) {
        cmdPaRaw(arg + 4, 1, reply, len);
    } else if (strncmp(arg, "dac ", 4) == 0) {
        cmdPaRaw(arg + 4, 2, reply, len);
    } else if (strncmp(arg, "m17eq ", 6) == 0) {
        cmdM17Eq(arg + 6, reply, len);
#ifdef CONFIG_FM_LIMITER
    } else if (strncmp(arg, "fmlimit ", 8) == 0) {
        cmdFmLimit(arg + 8, reply, len);
#endif
#ifdef CONFIG_M17_CHIP_MODEM
    } else if (strncmp(arg, "m17chip ", 8) == 0) {
        cmdM17Chip(arg + 8, reply, len);
    } else if (strncmp(arg, "m17dev ", 7) == 0) {
        cmdM17Dev(arg + 7, reply, len);
#endif
#ifdef CONFIG_M17_CHIP_MIC
    } else if (strncmp(arg, "m17mic ", 7) == 0) {
        cmdM17Mic(arg + 7, reply, len);
#endif
    } else if (strncmp(arg, "micrec ", 7) == 0) {
        cmdMicRec(arg + 7, reply, len);
    } else if (strncmp(arg, "micpcm ", 7) == 0) {
        cmdMicPcm(arg + 7, reply, len);
    } else if (strcmp(arg, "m17stat") == 0) {
        snprintf(reply, len,
                 "OK m17stat chip=%d slots=%lu miss=%lu late=%lu und=%lu "
                 "mic=%d lost=%lu",
                 usbTest_m17Chip(settings_m17Chip(&state.settings)) ? 1 : 0,
                 (unsigned long)m17Slots, (unsigned long)m17SlotsMissed,
                 (unsigned long)m17Late, (unsigned long)m17Underruns,
                 (usbTest_m17ChipMic(!state.settings.m17AdcMic)
                  && usbTest_m17Chip(settings_m17Chip(&state.settings))) ?
                     1 :
                     0,
                 (unsigned long)m17MicLost);
    } else if (strncmp(arg, "reg ", 4) == 0) {
        cmdReg(arg + 4, reply, len);
    } else if (strncmp(arg, "sig ", 4) == 0) {
        cmdSig(arg + 4, reply, len);
    } else if (strncmp(arg, "tx ", 3) == 0) {
        cmdTx(arg + 3, reply, len);
    } else {
        snprintf(reply, len, "ERR SYNTAX");
    }

    pthread_mutex_unlock(&testMutex);
}

void usbTest_touch()
{
    pthread_mutex_lock(&testMutex);
    lastCmd = getTick();
    pthread_mutex_unlock(&testMutex);
}

void usbTest_mainTask()
{
    pthread_mutex_lock(&testMutex);
    long long now = getTick();

    switch (testState) {
        case TEST_STATE_ASK:
            if ((now - askTime) > USB_TEST_ASK_TIMEOUT_MS) {
                testState = TEST_STATE_OFF;
                denied = true;
            }
            break;

        case TEST_STATE_ON:
            if ((now - lastCmd) > USB_TEST_IDLE_MS)
                endTest(STOP_HOST);
            break;

        default:
            break;
    }

#ifdef CONFIG_USB_BUS_EVENTS
    // The host reset the port (also after the cable was plugged in again or
    // the host woke up): end the test mode at once, a new "on" needs ENTER
    // again. A pulled cable alone stops a transmission by the keepalive.
    uint32_t events = vcom_busEvents();
    if (events != busEvents) {
        busEvents = events;
        if (testState != TEST_STATE_OFF) {
            endTest(STOP_USB);
            confirmed = false;
        }
    }
#else
    (void)busEvents;
#endif

    if (txState == TX_ARMED) {
        if ((now - armTime) >= TX_ARM_DELAY_MS) {
            txEnd = now + (txSec * 1000LL);
            txState = TX_ON;
            rtx_setHostPtt(true);
        }
    }

    if (txState != TX_IDLE) {
        const rtxStatus_t *rtx = rtx_getStatus();
        if (keyPress || platform_getPttStatus())
            stopTx(STOP_KEY);
        else if ((now - lastCmd) > USB_TEST_KEEPALIVE_MS)
            stopTx(STOP_HOST);
        else if ((txState == TX_ON) && (now >= txEnd))
            stopTx(STOP_TIME);
        else if (rtx->txDisable)
            stopTx(STOP_LOCKOUT);
    }

    // Mic peak for "ORTX-STAT", during any transmission
    const rtxStatus_t *status = rtx_getStatus();
    if (status->opStatus == TX) {
        int8_t level = -90;
        if (status->opMode == OPMODE_FM) {
#ifdef CONFIG_FM_MIC_LEVEL
            level = rtx_fmMicLevelDb();
#endif
        } else {
            level = codec_micLevelDb();
        }

        if (level > micPeak)
            micPeak = level;

        if (txSeen == false) {
            txSeen = true;
            txStart = now;
            curTx.micPeak = -90;
        }

        if (level > curTx.micPeak)
            curTx.micPeak = level;

        curTx.ms = (uint32_t)(now - txStart);
        curTx.frames = 0;
        curTx.clipped = 0;
        if (status->opMode == OPMODE_M17) {
            // Counted by the voice encoder since this transmission started
            curTx.frames = codec_encodedFrames();
            curTx.clipped = codec_clippedFrames();
        }
    } else if (txSeen) {
        txSeen = false;
        lastTx = curTx;
    }

    keyPress = false;
    pthread_mutex_unlock(&testMutex);
}

/*
 * Copy the host values to the radio state. Called with the state mutex and
 * the module mutex held.
 */
static void applyValues()
{
    // Out of the band: no shift
    const freq_t rxFreq = values.freq + rxShiftHz;
    state.channel.rx_frequency = freqValid(rxFreq) ? rxFreq : values.freq;
    state.channel.tx_frequency = values.freq;
    state.channel.mode = values.mode;
    state.channel.bandwidth = values.bandwidth;
    state.channel.power = values.power;
    state.channel.rx_only = 0;
    state.channel.fm.txToneEn = values.toneEn;
    state.channel.fm.txTone = values.toneIdx;
    state.channel.fm.rxToneEn = values.rxToneEn;
    state.channel.fm.rxTone = values.rxToneIdx;
    state.reverse = false;
    state.testSignal = values.signal;
}

/*
 * Drop a test signal that does not fit the mode. Called with the module
 * mutex held.
 */
static void checkSignal()
{
    if (signalFitsMode(values.signal, values.mode) == false)
        values.signal = TEST_OFF;
}

/*
 * Start the test mode: keep the radio state for the restore and take the
 * current channel as the start values, at the lowest power.
 */
static void startTest()
{
    saved.channel = state.channel;
    saved.testSignal = state.testSignal;
    saved.reverse = state.reverse;
    saved.toneEnabled = state.tone_enabled;

    // Start values for all that the host did not set yet
    if ((hostSet & SET_FREQ) == 0)
        values.freq = state.channel.rx_frequency;
    if ((hostSet & SET_MODE) == 0) {
        values.mode = state.channel.mode;
        values.bandwidth = state.channel.bandwidth;
        if ((values.mode != OPMODE_FM) && (values.mode != OPMODE_M17))
            values.mode = OPMODE_FM;
    }
    if ((hostSet & SET_POWER) == 0)
        values.power = pwrLevels[0];
    if ((hostSet & SET_SIG) == 0)
        values.signal = TEST_OFF;
    if ((hostSet & SET_TONE) == 0) {
        values.toneEn = 0;
        values.toneIdx = 0;
    }
    if ((hostSet & SET_RX_TONE) == 0) {
        values.rxToneEn = 0;
        values.rxToneIdx = 0;
    }

    checkSignal();
}

static void restoreState()
{
    state.channel = saved.channel;
    state.testSignal = saved.testSignal;
    state.reverse = saved.reverse;
    state.tone_enabled = saved.toneEnabled;
}

bool usbTest_uiTask(bool keyEvent)
{
    bool sync = false;

    pthread_mutex_lock(&testMutex);

    if (keyEvent)
        keyPress = true;

    // Restore only what the UI thread saved: the test mode may have ended
    // before it ever got applied
    if (restore) {
        if (started)
            restoreState();
        restore = false;
        started = false;
        sync = true;
    }

    if ((testState == TEST_STATE_ON) && (started == false)) {
        startTest();
        started = true;
        dirty = true;
    }

    if (dirty && (testState == TEST_STATE_ON)) {
        applyValues();
        dirty = false;
        sync = true;
    }

    // Set the test signal again for each transmission requested by the
    // host, in case anything changed it meanwhile
    if (txState == TX_REQUESTED) {
        applyValues();
        txState = TX_ARMED;
        armTime = getTick();
        sync = true;
    }

    pthread_mutex_unlock(&testMutex);
    return sync;
}

bool usbTest_active()
{
    return testState == TEST_STATE_ON;
}

bool usbTest_ownsChannel()
{
    return started;
}

bool usbTest_asking()
{
    return testState == TEST_STATE_ASK;
}

void usbTest_answer(bool yes)
{
    pthread_mutex_lock(&testMutex);
    if (testState == TEST_STATE_ASK) {
        confirmed = yes;
        denied = !yes;
        testState = yes ? TEST_STATE_ON : TEST_STATE_OFF;
        if (yes)
            dirty = true;
    }
    pthread_mutex_unlock(&testMutex);
}

bool usbTest_transmitting()
{
    return txState != TX_IDLE;
}

size_t usbTest_statFields(char *buf, size_t len)
{
    pthread_mutex_lock(&testMutex);

    int testVal = 0;
    if (testState == TEST_STATE_ON)
        testVal = 1;
    else if (testState == TEST_STATE_ASK)
        testVal = 2;

    long long left = 0;
    if (txState == TX_ON) {
        left = txEnd - getTick();
        if (left < 0)
            left = 0;
    }

    // The signal really set, not the requested one: read without the state
    // mutex, a single byte written by the UI thread. While the UI thread has
    // not taken over the host's values yet, the requested one.
    uint8_t signal = values.signal;
    if ((testState == TEST_STATE_ON) && (dirty == false))
        signal = state.testSignal;

    int n = snprintf(buf, len,
                     " test=%d tfreq=%lu tmode=%s pwr_mw=%lu sig=%s"
                     " tctcss=%u rctcss=%u txleft_ms=%lu stop=%s mic_pk=%d"
                     " last_mic_pk=%d last_ms=%lu last_frames=%lu"
                     " last_clip=%lu rxtrim=%ld regs=%u m17eq=%d"
                     " drive=%d apc=%d dac=%d",
                     testVal, (unsigned long)values.freq,
                     modeName(values.mode, values.bandwidth),
                     (unsigned long)values.power, signalName(signal),
                     values.toneEn ? ctcss_tone[values.toneIdx] : 0u,
                     values.rxToneEn ? ctcss_tone[values.rxToneIdx] : 0u,
                     (unsigned long)left, stopNames[lastStop], (int)micPeak,
                     (int)lastTx.micPeak, (unsigned long)lastTx.ms,
                     (unsigned long)lastTx.frames,
                     (unsigned long)lastTx.clipped, (long)rxTrimHz,
                     (unsigned)regCount, (int)m17TxEq, (int)paDrive,
                     (int)apcCal, (int)apcDac);
    micPeak = -90;

    pthread_mutex_unlock(&testMutex);

    if (n < 0)
        return 0;

    return ((size_t)n < len) ? (size_t)n : len;
}

void usbTest_shutdown()
{
    pthread_mutex_lock(&testMutex);
    endTest(STOP_OFF);
    if (started)
        restoreState();
    restore = false;
    started = false;
    // Power off: the next power-on asks again
    confirmed = false;
    denied = false;
    pthread_mutex_unlock(&testMutex);
}
