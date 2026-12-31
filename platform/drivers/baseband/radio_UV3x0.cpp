/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "interfaces/radio.h"
#include "peripherals/gpio.h"
#include "calibration/calibInfo_MDx.h"
#include "hwconfig.h"
#include <algorithm>
#include <cmath>
#include "core/utils.h"
#include "radioUtils.h"
#include "drivers/baseband/HR_C6000.h"
#include "drivers/baseband/AT1846S.h"
#include "core/state.h"
#include "core/usb_test.h"
#ifdef CONFIG_M17_CHIP_MODEM
#include "drivers/audio/C6000_modem.h"
#endif


static const rtxStatus_t *config;                // Pointer to data structure with radio configuration

static mduv3x0Calib_t calData;                   // Calibration data
static Band    currRxBand = BND_NONE;            // Current band for RX
static Band    currTxBand = BND_NONE;            // Current band for TX
static uint8_t txpwr_lo   = 0;                   // APC voltage for TX output power control, low power
static uint8_t txpwr_hi   = 0;                   // APC voltage for TX output power control, high power
static uint16_t txDacVal  = 0;                   // APC voltage of the current transmission
static uint8_t rxModBias  = 0;                   // VCXO bias for RX
static uint8_t txModBias  = 0;                   // VCXO bias for TX
#ifdef CONFIG_TX_DRIFT_TRIM
static long long txStartTick = 0;                // Time the TX PA was turned on
static long long txEndTick   = -100000;          // End of the last transmission
static float   txDriftStart  = 1.0f;             // Part of the drift at the start of TX
static float   txDriftEnd    = 1.0f;             // The same at the end of the last TX
static int16_t txDriftSteps  = 0;                // Drift correction in use
#endif

static enum opstatus radioStatus;                // Current operating status
#ifdef CONFIG_USB_TEST
static bool testTxRegs = false;                 // Test TX gain registers written
#endif

HR_C6000 C6000((const struct spiDevice *) &c6000_spi, { DMR_CS }); // HR_C6000 driver
static AT1846S& at1846s = AT1846S::instance();   // AT1846S driver

// TX configuration the transmitter was started with, to tell a change of the
// tone settings alone from one needing a full TX restart.
static struct
{
    freq_t   frequency;
    uint32_t power;
    uint16_t txTone;
    uint8_t  opMode;
    uint8_t  bandwidth;
    bool     txToneEn;
}
txStarted;

// See setTxDeviation()
static constexpr uint16_t FM_DEVIATION_DEFAULT = 0x0B90;
static constexpr uint16_t FM_DEVIATION_12P5    = 0x0BD0;
static constexpr uint16_t FM_DEVIATION_12P5_T  = 0x0A50;  // With a CTCSS tone
static constexpr uint16_t FM_DEVIATION_25      = 0x0B90;
static constexpr uint16_t FM_DEVIATION_25_T    = 0x0A10;  // With a CTCSS tone

#ifdef CONFIG_FM_LIMITER
static constexpr uint8_t FM_LIMITER_OPEN = 0xFF;  // No limit, see fmLimiter()
#endif

void radio_init(const rtxStatus_t *rtxState)
{
    config      = rtxState;
    radioStatus = OFF;

    /*
     * Configure RTX GPIOs
     */
    gpio_setMode(VHF_LNA_EN,   OUTPUT);
    gpio_setMode(UHF_LNA_EN,   OUTPUT);
    gpio_setMode(TX_PA_EN,     OUTPUT);
    gpio_setMode(RF_APC_SW,    OUTPUT);
    gpio_setMode(PA_SEL_SW,    OUTPUT);

    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    gpio_clearPin(PA_SEL_SW);

    // TODO: keep audio connected to HR_C6000, for volume control
#ifndef PLATFORM_DM1701
    gpio_setMode(RX_AUDIO_MUX, OUTPUT);
    gpio_setPin(RX_AUDIO_MUX);
#endif

    /*
     * Configure and enable DAC
     */
    gpio_setMode(APC_REF, ANALOG);

    RCC->APB1ENR |= RCC_APB1ENR_DACEN;
    DAC->CR = DAC_CR_EN1;
    DAC->DHR12R1 = 0;

    /*
     * Load calibration data
     */
    nvm_readCalibData(&calData);

    /*
     * Initialize AT1846S keep AF output disabled at power on.
     * HR_C6000 is initialized in advance by the audio system.
     */
    at1846s.init();
    radio_disableAfOutput();

    #ifdef CONFIG_FM_LIMITER
    // The same for M17 before and after the first FM transmission
    C6000.writeCfgRegister(0x3F, FM_LIMITER_OPEN);
    #endif
}

void radio_terminate()
{
    radio_disableRtx();
    C6000.terminate();
    at1846s.terminate();

    DAC->DHR12R1 = 0;
    RCC->APB1ENR &= ~RCC_APB1ENR_DACEN;
}

#ifdef CONFIG_FM_RX_VOLUME
// AT1846S RX analog DAC gain last written by radio_setFmRxVolume(), 0xFF when
// the chip holds its default (setOpMode() rewrites register 0x44)
static uint8_t fmRxDacGain = 0xFF;
#endif

void radio_setOpmode(const enum opmode mode)
{
    #ifdef CONFIG_FM_RX_VOLUME
    fmRxDacGain = 0xFF;
    #endif

    switch(mode)
    {
        case OPMODE_FM:
            at1846s.setOpMode(AT1846S_OpMode::FM);  // AT1846S in FM mode
            C6000.fmMode();                         // HR_C6000 in FM mode
            C6000.setInputGain(-3);                 // Input gain in dB, as per TYT firmware
            #if defined(PLATFORM_DM1701)
            // Back from the M17 value to the one of the chip setup (initSeq2 in
            // HR_C6000_UV3x0.cpp), which the MD-UV3x0 always uses. Not 0xFF,
            // the value of register 0x35 on the AUX page: with it the voice was
            // hardly audible (DM-1701, 2026-12-29).
            C6000.writeCfgRegister(0x35, 0x14);     // FM deviation coefficient
            #endif
            break;

        case OPMODE_DMR:
            at1846s.setOpMode(AT1846S_OpMode::DMR);
            at1846s.setBandwidth(AT1846S_BW::_12P5);
//             C6000.dmrMode();
            break;

        case OPMODE_M17:
            at1846s.setOpMode(AT1846S_OpMode::DMR); // AT1846S in DMR mode, disables RX filter
            at1846s.setBandwidth(AT1846S_BW::_25);  // Set bandwidth to 25kHz for proper deviation
            C6000.fmMode();                         // HR_C6000 in FM mode
            #if defined(PLATFORM_DM1701)
            C6000.setInputGain(-6);                 // Input gain in dB, found experimentally
            C6000.writeCfgRegister(0x35, 0x12);     // FM deviation coefficient
            #else
            C6000.setInputGain(+6);                 // Input gain in dB, found experimentally
            #endif
            break;

        default:
            break;
    }
}

#ifdef CONFIG_FM_RX_VOLUME
void radio_setFmRxVolume(const uint8_t volume)
{
    // The volume knob sets the HR_C6000 DAC gain, -30dB to -1dB above "off"
    // (audio_MDx.cpp). FM audio comes from the AT1846S at full gain, so the
    // lowest knob position was still loud. Below FM_RX_VOL_KNEE the AT1846S
    // analog DAC gain (register 0x44 bits 7:4, default 15) is lowered too,
    // one step every few knob counts, down to FM_RX_DAC_MIN at the lowest
    // position. Step size in dB is not documented.
    static constexpr uint8_t FM_RX_VOL_KNEE = 64;
    static constexpr uint8_t FM_RX_VOL_LOW  = 11;   // Lowest position, 20mV
    static constexpr uint8_t FM_RX_DAC_MIN  = 1;

    uint8_t dacGain = 15;
    if(volume < FM_RX_VOL_KNEE)
    {
        uint8_t pos = (volume > FM_RX_VOL_LOW) ? volume : FM_RX_VOL_LOW;
        uint32_t span  = FM_RX_VOL_KNEE - FM_RX_VOL_LOW;
        uint32_t steps = ((FM_RX_VOL_KNEE - pos) * (15 - FM_RX_DAC_MIN)) / span;
        dacGain = 15 - steps;
    }

    if(dacGain == fmRxDacGain)
        return;

    at1846s.setRxAudioGain(dacGain, 0x0F);
    fmRxDacGain = dacGain;
}
#endif

bool radio_checkRxDigitalSquelch()
{
    return at1846s.rxCtcssDetected();
}

void radio_enableAfOutput()
{
    // Undocumented register, bits [1:0] seem to enable/disable FM audio RX.
    // TODO: AF output management for DMR mode
    // 0xFD enable FM receive.
    C6000.writeCfgRegister(0x26, 0xFD);
}

void radio_disableAfOutput()
{
    // Undocumented register, disable FM receive
    C6000.writeCfgRegister(0x26, 0xFE);
}

/*
 * FM pre-emphasis and de-emphasis as set in Settings > Audio. Without the FM
 * settings their defaults apply: pre-emphasis in one stage, de-emphasis on.
 */
static uint8_t fmPreEmphasis()
{
    #ifdef CONFIG_DTMF
    return settings_fmPreEmph(&state.settings);
    #else
    return FM_PREEMPH_SINGLE;
    #endif
}

static bool fmDeEmphasis()
{
    #ifdef CONFIG_DTMF
    return state.settings.fmDeEmphOff == 0;
    #else
    return true;
    #endif
}

/*
 * FM microphone gain, Settings > Audio > Microphone > Gain NFM / Gain FM, in
 * 1 dB steps from -15 dB up to 0 dB, or higher where hwconfig.h says so (see
 * FM_MIC_ATT_NFM_MIN and FM_MIC_ATT_NFM_DEFAULT, also for 25 kHz channels). The
 * deviation does not scale with the channel bandwidth, hence the separate
 * 25 kHz value.
 *
 * The HR_C6000 mic input gain only has 3 dB steps, used from -12 dB on. The rest
 * is done by the AT1846S digital TX voice gain (register 0x41, 0x22 in FM
 * mode), which only ever attenuates here: -1 dB, -2 dB or, below -12 dB, up
 * to -3 dB.
 */
struct fmMicSetting
{
    int8_t  c6000Db;      // HR_C6000 input gain, dB
    uint8_t at1846sGain;  // AT1846S voice_gain_tx
};

static struct fmMicSetting fmMicGain(const uint8_t bandwidth)
{
    static const uint8_t voiceGain[] = { 0x22, 30, 27, 24 }; // 0..-3 dB
    int8_t db = -3;       // TYT firmware value

    #ifdef CONFIG_DTMF
    db = settings_fmMicGain(&state.settings, bandwidth == BW_25);
    #else
    (void) bandwidth;
    #endif

    // Steps of 3 dB at or above the gain, the AT1846S takes off the rest
    int8_t coarse = (db > 0) ? 3 * ((db + 2) / 3) : -3 * (-db / 3);
    if(coarse < -12)
        coarse = -12;

    struct fmMicSetting gain;
    gain.c6000Db     = coarse;
    gain.at1846sGain = voiceGain[coarse - db];
    return gain;
}

/*
 * FM TX dynamics of the HR_C6000, Settings > Audio > Microphone, test
 * options: the 2:1 syllabic compressor (register 0x34 bit 6, 0 dB point in
 * 0x2D[3:0]) and the codec mic AGC (0xC2 bit 7, target level 0xC3/0xC4).
 * Both act on the TX mic path only: 0x34 goes back to the RX value when TX
 * stops, and the AGC is turned off in RX and M17.
 */
static bool fmCompressor()
{
    #ifdef CONFIG_DTMF
    return state.settings.fmCompressor != 0;
    #else
    return false;
    #endif
}

/*
 * FM deviation limiter for the bandwidth of the channel, on for the time of an
 * FM transmission. The analog M17 baseband goes through the same modulator and
 * needs the limiter open. Reading the register at power-on and writing the value
 * back is no way to do that: it halved the M17 deviation.
 */
static void fmLimiter(const bool on, const uint8_t bandwidth)
{
    #ifdef CONFIG_FM_LIMITER
    uint8_t limit = FM_LIMITER_OPEN;
    if(on)
    {
        limit = (bandwidth == BW_25) ? FM_LIMITER_25 : FM_LIMITER_12P5;

        #ifdef CONFIG_USB_TEST
        const int16_t testLimit = usbTest_fmLimit();
        if(testLimit != FM_LIMIT_DEFAULT)
            limit = static_cast< uint8_t >(testLimit);
        #endif
    }

    C6000.writeCfgRegister(0x3F, limit);
    #else
    (void) on;
    (void) bandwidth;
    #endif
}

/*
 * Carrier correction for M17 transmissions, in bias steps of the HR_C6000
 * two-point modulation, from the setting m17DcTrim (10 Hz each).
 *
 * In M17 the carrier comes out about 300 Hz above the FM carrier on both
 * bands, the same in Hz and not in ppm. It does not come from the PWM
 * baseband (a DC offset there does not reach the carrier, the path to the
 * HR_C6000 is AC coupled) but from inside the HR_C6000; its own modem has the
 * same offset (+340 Hz on both bands, measured on one RT3S). The bias moves
 * the 26 MHz reference instead, about 0.0966 ppm per step (42 Hz at 435 MHz,
 * measured), so the steps are worked out for the TX frequency.
 */
static int16_t m17CarrierTrim(const rtxStatus_t *config)
{
#ifdef CONFIG_M17_DC_TRIM
    if(config->opMode != OPMODE_M17)
        return 0;

    int32_t hz = static_cast< int32_t >(state.settings.m17DcTrim) * 10;
    if(hz == 0)
        return 0;

    float hzPerStep = static_cast< float >(config->txFrequency) * 0.0966e-6f;
    float steps     = static_cast< float >(hz) / hzPerStep;
    return static_cast< int16_t >((steps < 0.0f) ? (steps - 0.5f)
                                                 : (steps + 0.5f));
#else
    (void) config;
    return 0;
#endif
}

/*
 * Signed VCXO bias for the HR_C6000 (see HR_Cx000::setModBias): factory
 * calibration value, plus the user correction of the reference oscillator
 * (setting "ref_trim", same steps as the calibration, about 0.0966 ppm each),
 * plus an extra correction for the current mode.
 */
static int16_t vcxoBias(const uint8_t calValue, const int16_t extra)
{
    int16_t bias = static_cast< int16_t >(calValue) - 128 + extra;
#ifdef CONFIG_REF_TRIM
    bias += state.settings.refTrim;
#endif
    return bias;
}

#ifdef CONFIG_TX_DRIFT_TRIM
/*
 * Drift of the carrier (see TX_DRIFT_TAU_MS): what is left of it some time
 * after the start of the transmission, as a part of the full amount.
 */
static float txDriftLeft(const long long elapsed)
{
    return txDriftStart * expf(-static_cast< float >(elapsed) / TX_DRIFT_TAU_MS);
}

/*
 * Bias steps to take off for a part of the drift.
 */
static int16_t txDriftTrim(const float part)
{
    const float ppb = (currTxBand == BND_VHF) ? TX_DRIFT_PPB_VHF
                                              : TX_DRIFT_PPB_UHF;
    return static_cast< int16_t >((ppb * part / 96.6f) + 0.5f);
}

void radio_trackTxDrift()
{
    if((radioStatus != TX) || (txDriftSteps == 0)) return;

    // One step at a time: each one is a small jump of the frequency
    if(txDriftTrim(txDriftLeft(getTick() - txStartTick)) >= txDriftSteps) return;

    txDriftSteps -= 1;
    C6000.setModBias(vcxoBias(txModBias, m17CarrierTrim(config) - txDriftSteps));
}
#endif

static void fmMicAgc(const bool on)
{
    #ifdef CONFIG_DTMF
    if(on && state.settings.fmMicAgc)
    {
        C6000.writeCfgRegister(0xC3, 2 * (state.settings.fmAgcLevel + 1));
        C6000.writeCfgRegister(0xC4, 0x00);
        C6000.writeCfgRegister(0xC2, 0x80);
        return;
    }
    #else
    (void) on;
    #endif

    C6000.writeCfgRegister(0xC2, 0x00);
}

/**
 * FM deviation of the AT1846S, behind the limiter of the HR_C6000: register
 * 0x59, bits 15:6 for voice and CTCSS together, bits 5:0 for CTCSS alone. The
 * values set the highest peak just below 2.5kHz and 5kHz, with and without a
 * CTCSS tone (two tones at full scale, measured on an RT3S).
 */
static void setTxDeviation()
{
    uint16_t value = FM_DEVIATION_DEFAULT;

    if(config->opMode == OPMODE_FM)
    {
        const bool tone = (config->txToneEn != 0);
        if(config->bandwidth == BW_25)
            value = tone ? FM_DEVIATION_25_T : FM_DEVIATION_25;
        else
            value = tone ? FM_DEVIATION_12P5_T : FM_DEVIATION_12P5;
    }

    at1846s.writeTestRegister(0x59, value);
}

void radio_enableRx()
{
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    DAC->DHR12R1 = 0;

    if(currRxBand == BND_NONE) return;

    C6000.setModBias(vcxoBias(rxModBias, 0));
    fmMicAgc(false);

    freq_t rxFreq = config->rxFrequency;
    #ifdef CONFIG_RX_TRIM
    // Per band receive frequency correction (settings)
    int32_t bandTrim = (rxFreq < 300000000) ? state.settings.rxTrimVhf
                                            : state.settings.rxTrimUhf;
    rxFreq = static_cast< freq_t >(static_cast< int32_t >(rxFreq) + bandTrim);
    #endif
    #ifdef CONFIG_USB_TEST
    // Test bench experiments: receive frequency offset and filter register
    // values, set before the frequency so its config reload applies them.
    // The bandwidth setting writes these registers again on every change.
    int32_t  trimHz;
    uint16_t regAddr[8];
    uint16_t regVal[8];
    uint8_t  regCount;
    if(testTxRegs)
    {
        // TX gain registers of the last transmission back to normal
        if(config->opMode == OPMODE_FM)
            at1846s.setBandwidth((config->bandwidth == BW_25) ?
                                 AT1846S_BW::_25 : AT1846S_BW::_12P5);
        // The last one is only set at power-on (initSeq2 in HR_C6000_UV3x0.cpp)
        setTxDeviation();
        C6000.writeCfgRegister(0x35, 0x14);
        testTxRegs = false;
    }

    if(usbTest_rxTweaks(&trimHz, regAddr, regVal, &regCount))
    {
        for(uint8_t i = 0; i < regCount; i++)
        {
            if(usbTest_regIsTx(regAddr[i]) == false)
                at1846s.writeTestRegister(regAddr[i], regVal[i]);
        }

        rxFreq = static_cast< freq_t >(static_cast< int32_t >(rxFreq) + trimHz);
    }
    #endif
    at1846s.setFrequency(rxFreq);

    // De-emphasis of the received FM audio, done by the AT1846S. Set before
    // entering RX, as the pre-emphasis is before entering TX.
    if(config->opMode == OPMODE_FM)
        at1846s.setEmphasis(fmDeEmphasis());

    at1846s.setFuncMode(AT1846S_FuncMode::RX);

    // M17 TX test: the M17 baseband enters the HR_C6000 through an AC coupled
    // codec input and the M17 modulation path is DC coupled (no band-pass).
    // That input (codec register 0xE0, bit 1) was only enabled when TX
    // started, so its bias step had to settle through the coupling capacitor
    // and every transmission started some kHz off frequency, decaying in
    // about 50ms. Keep it enabled while receiving in M17 mode.
    if(config->opMode == OPMODE_M17)
    {
        // Not with the microphone taken from the same codec: the line input
        // would be mixed into it, and the chip's modem does not need it.
        const bool chipMic = config->m17Chip && config->m17ChipMic;
        C6000.writeCfgRegister(0xE0, chipMic ? 0xC9 : 0xCB);
    }

    if(currRxBand == BND_VHF)
    {
        gpio_setPin(VHF_LNA_EN);
    }
    else
    {
        gpio_setPin(UHF_LNA_EN);
    }

    #ifdef CONFIG_CTCSS_TAIL
    // In TX the tail elimination function is on only for the tail, see
    // radio_startTxTail
    at1846s.enableTailElim(false);
    at1846s.setCtcssPhaseShift(0);
    #endif

    if(config->rxToneEn)
    {
        at1846s.enableRxCtcss(config->rxTone);
        #ifdef CONFIG_CTCSS_TAIL
        // Squelch tail elimination: watch for the phase shift of the tone.
        // Test (2026-12-20, 19e120b3): with only the function bit and the
        // detect bit set, no shift was ever flagged. The programming guide
        // describes shift_sel as the phase "for tx and rx tail elimination",
        // so the expected shift is selected here as well. Works on the RT3S
        // since the test builds of 2026-12-20/21.
        bool tail = (state.settings.ctcssTail != CTCSS_TAIL_OFF);
        at1846s.enableRxCtcssShiftDetect(tail);
        if(tail)
        {
            at1846s.setCtcssPhaseShift(state.settings.ctcssTail);
            at1846s.enableTailElim(true);
            // Test 2026-12-20 (0ebef02c): still no shift flagged with only
            // CTCSS2 set, CTCSS1 was 0 Hz in RX (disableCtcss)
            at1846s.enableRxCtcss1(config->rxTone);
        }
        #endif
    }

    #ifdef CONFIG_DTMF
    at1846s.enableRxDtmf(config->opMode == OPMODE_FM);
    #endif

    radioStatus = RX;
}

/*
 * Set the 1750 Hz tone burst or the DTMF tones for transmission. Called when
 * TX starts and again when only the tone settings change while transmitting.
 */
static void applyTxTones()
{
    // FM test signals from the tone generator replace the microphone
    if(config->opMode == OPMODE_FM)
    {
        if(config->testSignal == TEST_FM_1K)
        {
            at1846s.enableTone(10000);
            return;
        }

        if(config->testSignal == TEST_FM_2TONE)
        {
            at1846s.enableDualTone(7000, 19000);
            return;
        }
    }

    #ifdef CONFIG_DTMF
    if(config->dtmfLow != 0)
    {
        at1846s.enableDualTone(config->dtmfLow * 10, config->dtmfHigh * 10);
        return;
    }
    #endif

    if (config->toneEn)
        at1846s.enableTone(17500);
    else
        at1846s.disableTone();
}

// True if the TX configuration differs from the one TX was started with in
// more than the tone burst and DTMF settings.
static bool txConfigChanged()
{
    return (txStarted.frequency != config->txFrequency)
        || (txStarted.power     != config->txPower)
        || (txStarted.txTone    != config->txTone)
        || (txStarted.opMode    != config->opMode)
        || (txStarted.bandwidth != config->bandwidth)
        || (txStarted.txToneEn  != config->txToneEn);
}

void radio_enableTx()
{
    if(config->txDisable == 1) return;

    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);

    int16_t biasTrim = m17CarrierTrim(config);
    #ifdef CONFIG_TX_DRIFT_TRIM
    // After a short pause only a part of the drift comes back
    if(radioStatus == TX)
    {
        txDriftEnd = txDriftLeft(getTick() - txStartTick);
        txEndTick  = getTick();
    }
    const float pause = static_cast< float >(getTick() - txEndTick);
    txDriftStart = 1.0f - ((1.0f - txDriftEnd) * expf(-pause / TX_DRIFT_BACK_MS));
    txDriftSteps = txDriftTrim(txDriftStart);
    biasTrim    -= txDriftSteps;
    #endif
    C6000.setModBias(vcxoBias(txModBias, biasTrim));
    at1846s.setFrequency(config->txFrequency);

    // The APC voltage is the set point of a closed loop which regulates the
    // supply current of the PA chain (0.39 ohm sense resistor + NJM2904). The
    // factory calibration gives the set points for 1W (txpwr_lo) and 5W
    // (txpwr_hi); "calPower" below is the power on that calibration line.
    //
    // The real output was measured on an RT3S at 435MHz with a full battery.
    // Above about 0.35W it follows the set point: the requested power is
    // mapped to calPower by interpolating between the measured points. The
    // loop is never set above the factory 5W point. Below 0.35W the APC is
    // unusable (APC 0 switches the PA off, just above it the output jumps),
    // so the loop is kept at the 1W point and the drive level of the AT1846S
    // (reg 0x0A[14:11], 15 = default) is reduced instead. With drive 9 or
    // more the loop still reaches 1W.
    //
    // On 2m (measured 144.85-145.75MHz with a tinySA) the PA drive has no
    // effect: the loop reaches the 1W point at every drive level. The lowest
    // set point on the calibration line (power 0) gives about 0.28W. Below
    // that the APC DAC is set lower than the calibration line, by the steps
    // (12 bit) in vhfLowPoints: the PA starts at about 540 steps below, 100mW
    // were 195 steps below, 200mW 91 steps below. Measured on a single RT3S;
    // the output there moved up to 2dB with battery and temperature, so 100mW
    // is about 65 to 160mW. The offset to the radio's own calibration line
    // should fit other units better than a fixed DAC value.
    struct PwrPoint { float out; float cal; };
    static constexpr PwrPoint apcPoints[] =
    {
        {0.35f, 0.100f},
        {0.63f, 0.523f},
        {1.09f, 1.105f},
        {2.77f, 2.849f},
        {4.73f, 5.000f}
    };

    static constexpr PwrPoint apcPointsVhf[] =
    {
        {0.28f, 0.000f},
        {0.36f, 0.150f},
        {0.46f, 0.391f},
        {0.91f, 1.108f},
        {2.29f, 2.583f},
        {5.75f, 5.000f}
    };

    struct DacPoint { float out; float steps; };
    static constexpr DacPoint vhfLowPoints[] =
    {
        {0.045f, 291.0f},
        {0.100f, 195.0f},
        {0.200f,  91.0f},
        {0.280f,   0.0f}
    };

    struct DrvPoint { float out; float drive; };
    static constexpr DrvPoint drvPoints[] =
    {
        {0.07f, 0.0f},
        {0.12f, 3.0f},
        {0.20f, 6.0f}
    };

    constexpr size_t numDrv = sizeof(drvPoints) / sizeof(drvPoints[0]);

    const bool      vhf  = (config->txFrequency < 300000000);
    const PwrPoint* apcP = vhf ? apcPointsVhf : apcPoints;
    const size_t numApc  = vhf ? (sizeof(apcPointsVhf) / sizeof(apcPointsVhf[0]))
                               : (sizeof(apcPoints) / sizeof(apcPoints[0]));

    float   reqPower = static_cast < float >(config->txPower) / 1000.0f;
    float   power    = 1.0f;
    float   dacBelow = 0.0f;    // 12 bit DAC steps below the calibration line
    uint8_t paDrive  = 15;

    if(vhf && (reqPower < apcP[0].out))
    {
        // Below the calibration line on 2m, see above. Interpolated in dB.
        constexpr size_t numLow = sizeof(vhfLowPoints) / sizeof(vhfLowPoints[0]);
        power    = apcP[0].cal;
        dacBelow = vhfLowPoints[0].steps;
        for(size_t i = 1; i < numLow; i++)
        {
            if(reqPower <= vhfLowPoints[i].out)
            {
                const DacPoint& lo = vhfLowPoints[i - 1];
                const DacPoint& hi = vhfLowPoints[i];
                if(reqPower > lo.out)
                {
                    float pos = std::log10(reqPower / lo.out)
                              / std::log10(hi.out / lo.out);
                    dacBelow  = lo.steps + (hi.steps - lo.steps) * pos;
                }
                break;
            }
        }
    }
    else if(reqPower < apcP[0].out)
    {
        float drive = drvPoints[numDrv - 1].drive;
        if(reqPower <= drvPoints[0].out)
            drive = drvPoints[0].drive;

        for(size_t i = 1; i < numDrv; i++)
        {
            if(reqPower <= drvPoints[i].out)
            {
                const DrvPoint& lo = drvPoints[i - 1];
                const DrvPoint& hi = drvPoints[i];
                if(reqPower > lo.out)
                    drive = lo.drive + (hi.drive - lo.drive)
                          * (reqPower - lo.out) / (hi.out - lo.out);
                break;
            }
        }

        paDrive = static_cast< uint8_t >(drive + 0.5f);
        power   = 1.0f;
    }
    else
    {
        power = apcP[numApc - 1].cal;
        for(size_t i = 1; i < numApc; i++)
        {
            if(reqPower <= apcP[i].out)
            {
                const PwrPoint& lo = apcP[i - 1];
                const PwrPoint& hi = apcP[i];
                power = lo.cal + (hi.cal - lo.cal)
                      * (reqPower - lo.out) / (hi.out - lo.out);
                break;
            }
        }
    }

    #ifdef CONFIG_USB_TEST
    // Test bench: raw drive and APC set point for measuring a new table,
    // never above the 1 W calibration point
    int8_t  testDrive;
    int16_t testApc;
    int16_t testDac;
    usbTest_paRaw(&testDrive, &testApc, &testDac);
    if(testDrive >= 0)
        paDrive = static_cast< uint8_t >(testDrive);
    if(testApc >= 0)
    {
        power    = std::min(static_cast< float >(testApc) / 1000.0f, 1.0f);
        dacBelow = 0.0f;
    }
    #endif

    at1846s.setPaDrive(paDrive);

    float pwrHi  = static_cast< float >(txpwr_hi);
    float pwrLo  = static_cast< float >(txpwr_lo);
    float apc    = pwrLo + (pwrHi - pwrLo)/4.0f*(power - 1.0f);
          apc    = std::max(std::min(apc, 255.0f), 0.0f);

    // Use the full 12 bit DAC resolution instead of truncating the set point
    // to 8 bit: near the bottom of the range one 8 bit step is worth tens of
    // mW of output power.
    float    dacF   = std::max(apc * 256.0f - dacBelow * 16.0f, 0.0f);
    uint16_t dacVal = static_cast< uint16_t >(dacF) & 0xFFF0;

    #ifdef CONFIG_USB_TEST
    // Test bench: raw DAC value below the calibration line, never above the
    // 1 W point
    if(testDac >= 0)
    {
        uint16_t maxDac = static_cast< uint16_t >(pwrLo * 256.0f) & 0xFFF0;
        dacVal = std::min(static_cast< uint16_t >(testDac << 4), maxDac);
    }
    #endif

    DAC->DHR12L1 = dacVal;
    txDacVal     = dacVal;

    switch(config->opMode)
    {
        case OPMODE_FM:
        {
            FmConfig cfg = (config->bandwidth == BW_12_5) ? FmConfig::BW_12p5kHz
                                                          : FmConfig::BW_25kHz;
            // Pre-emphasis: HR_C6000 mic path and AT1846S, one of them or
            // none, see Settings > Audio > Microphone
            const uint8_t preEmph = fmPreEmphasis();
            bool c6000Emph  = (preEmph == FM_PREEMPH_DOUBLE);
            bool at1846Emph = (preEmph != FM_PREEMPH_OFF);
            #ifdef CONFIG_FM_PREEMPH_C6000
            if(preEmph == FM_PREEMPH_SINGLE)
            {
                c6000Emph  = true;
                at1846Emph = false;
            }
            #endif
            if(c6000Emph)
                cfg = cfg | FmConfig::PREEMPH_EN;
            // Band-pass filter of the HR_C6000 on, as in RX. Without it a
            // DC component of the microphone path reached the modulator: the
            // carrier sat ~280Hz high for ~0.5s once in every transmission
            // (IQ captures of an RT3S, 2026-12-15), and speech below 150Hz
            // added up to ~150Hz of deviation next to the CTCSS tone.
            cfg = cfg | FmConfig::BPF_EN;
            at1846s.setEmphasis(at1846Emph);
            struct fmMicSetting gain = fmMicGain(config->bandwidth);
            C6000.setInputGain(gain.c6000Db);
            at1846s.setMicGain(gain.at1846sGain);

            // Test signal: carrier with CTCSS only, voice gain zero
            if(config->testSignal == TEST_FM_CARRIER)
                at1846s.setMicGain(0);

            if(fmCompressor())
            {
                #ifdef CONFIG_DTMF
                // 0x2D: high nibble = RX expander point (unused), default 0x0B
                C6000.writeCfgRegister(0x2D, state.settings.fmCompPoint);
                #endif
                cfg = cfg | FmConfig::COMP_EN;
            }
            fmMicAgc(true);
            setTxDeviation();
            fmLimiter(true, config->bandwidth);
            C6000.startAnalogTx(TxAudioSource::MIC, cfg);
        }
            break;

        case OPMODE_M17:
            fmMicAgc(false);
            setTxDeviation();
            // Baseband from the PWM, unless the chip's own modem sends M17
            if(config->m17Chip == false)
                C6000.startAnalogTx(TxAudioSource::LINE_IN,
                                    FmConfig::BW_25kHz);
            break;

        default:
            break;
    }

    at1846s.setFuncMode(AT1846S_FuncMode::TX);

    //
    // Let both the synthesizer lock on the TX frequency and the HR_C6000
    // modulation path start up before turning the PA on. Before, the PA was
    // turned on right after the AT1846S had been switched to TX, so the
    // first milliseconds of each transmission went out while the PLL was
    // still pulling in. The 50ms wait was already there, before switching
    // the AT1846S to TX, to fix a small carrier-only gap at the beginning of
    // each transmission (truncating the M17 preamble): it now covers both.
    //
    // Switching the HR_C6000 and the AT1846S to TX also moves the carrier:
    // with the PA on after 50ms, every transmission started about 850Hz low
    // in FM and 900Hz high in M17, settling within ~100ms (IQ captures of an
    // RT3S, 2026-12-15, test38). Waiting 200ms lets this settle with the PA
    // still off; the start offset is then below ~200Hz and flat.
    //
    sleepFor(0, 200);


    if(currTxBand == BND_VHF)
    {
        gpio_clearPin(PA_SEL_SW);
    }
    else
    {
        gpio_setPin(PA_SEL_SW);
    }

    gpio_setPin(TX_PA_EN);
    gpio_setPin(RF_APC_SW);
    #ifdef CONFIG_TX_DRIFT_TRIM
    txStartTick = getTick();
    #endif

    if(config->txToneEn)
    {
        at1846s.enableTxCtcss(config->txTone);
    }

    #ifdef CONFIG_CTCSS_TAIL
    // Off for the transmission itself, only the tail turns it on
    at1846s.enableTailElim(false);
    #endif

    #ifdef CONFIG_DTMF
    at1846s.enableRxDtmf(false);
    #endif

    applyTxTones();

    #ifdef CONFIG_USB_TEST
    // Test bench experiments: FM TX gain registers, e.g. the tone level
    if(config->opMode == OPMODE_FM)
    {
        int32_t  trimHz;
        uint16_t regAddr[8];
        uint16_t regVal[8];
        uint8_t  regCount;
        usbTest_rxTweaks(&trimHz, regAddr, regVal, &regCount);
        for(uint8_t i = 0; i < regCount; i++)
        {
            if(usbTest_regIsTx(regAddr[i]))
            {
                if(regAddr[i] & 0x200)
                    C6000.writeCfgRegister(regAddr[i] & 0xFF, regVal[i]);
                else
                    at1846s.writeTestRegister(regAddr[i], regVal[i]);
                testTxRegs = true;
            }
        }
    }
    #endif

    txStarted.frequency = config->txFrequency;
    txStarted.power     = config->txPower;
    txStarted.txTone    = config->txTone;
    txStarted.opMode    = config->opMode;
    txStarted.bandwidth = config->bandwidth;
    txStarted.txToneEn  = config->txToneEn;

    radioStatus = TX;
}

void radio_disableRtx()
{
    // Let the power go down within 2ms: switched off at once, the end of the
    // transmission splashed into the neighbour channels
    if(radioStatus == TX)
    {
        for(uint32_t i = 20; i > 0; i--)
        {
            DAC->DHR12L1 = (txDacVal * i) / 20;
            delayUs(100);
        }

        #ifdef CONFIG_TX_DRIFT_TRIM
        txDriftEnd = txDriftLeft(getTick() - txStartTick);
        txEndTick  = getTick();
        #endif
    }

    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    DAC->DHR12L1 = 0;

    // If we are currently transmitting, stop tone and C6000 TX
    if(radioStatus == TX)
    {
        C6000.stopAnalogTx();
        fmLimiter(false, config->bandwidth);
    }

    at1846s.disableTone();
    at1846s.disableCtcss();
    at1846s.setFuncMode(AT1846S_FuncMode::OFF);
    radioStatus = OFF;
}

void radio_updateConfiguration()
{
    currRxBand = getBandFromFrequency(config->rxFrequency);
    currTxBand = getBandFromFrequency(config->txFrequency);

    if((currRxBand == BND_NONE) || (currTxBand == BND_NONE)) return;

    /*
     * VCXO bias voltage, separated values for TX and RX to allow for cross-band
     * operation.
     */
    txModBias = calData.vhfCal.freqAdjustMid;
    rxModBias = calData.vhfCal.freqAdjustMid;
    if(currRxBand == BND_UHF) rxModBias = calData.uhfCal.freqAdjustMid;
    if(currTxBand == BND_UHF) txModBias = calData.uhfCal.freqAdjustMid;

    uint8_t calPoints    = 5;
    freq_t  *txCalPoints = calData.vhfCal.txFreq;
    uint8_t *loPwrCal    = calData.vhfCal.txLowPower;
    uint8_t *hiPwrCal    = calData.vhfCal.txHighPower;
    uint8_t *qRangeCal   = (config->opMode == OPMODE_FM)
                         ? calData.vhfCal.analogSendQrange
                         : calData.vhfCal.sendQrange;

    if(currTxBand == BND_UHF)
    {
        calPoints   = 9;
        txCalPoints = calData.uhfCal.txFreq;
        loPwrCal    = calData.uhfCal.txLowPower;
        hiPwrCal    = calData.uhfCal.txHighPower;
        qRangeCal   = (config->opMode == OPMODE_FM)
                    ? calData.uhfCal.analogSendQrange
                    : calData.uhfCal.sendQrange;
    }

    // APC voltage for TX output power control
    txpwr_lo = interpCalParameter(config->txFrequency, txCalPoints, loPwrCal,
                                                                    calPoints);
    txpwr_hi = interpCalParameter(config->txFrequency, txCalPoints, hiPwrCal,
                                                                    calPoints);

    // HR_C6000 modulation amplitude
    uint8_t Q = interpCalParameter(config->txFrequency, txCalPoints, qRangeCal,
                                                                     calPoints);

    #ifdef CONFIG_M17_CHIP_MODEM
    // The chip's modem sends M17 symbols as DMR ones: scale the DMR
    // calibration from DMR's outer deviation (1944 Hz) to M17's (2400 Hz)
    bool chip = (config->opMode == OPMODE_M17) && config->m17Chip;
    if(chip)
    {
        uint32_t scaled = (Q * usbTest_m17ChipDev() + 500) / 1000;
        Q = std::min< uint32_t >(scaled, UINT8_MAX);
    }
    C6000modem_useChip(chip);
    #ifdef CONFIG_M17_CHIP_MIC
    C6000modem_useChipMic(chip && config->m17ChipMic);
    #endif

    #ifdef PLATFORM_DM1701
    // Upstream saw noise over the voice received by the chip's modem on a
    // DM-1701 and suspects the audio switch on PD9, which nothing drives on
    // this radio. Drive it as on the MD-UV3x0, but only once the chip's modem
    // is in use: FM and analog M17 work without it.
    if(chip)
    {
        gpio_setPin(RX_AUDIO_MUX);
        gpio_setMode(RX_AUDIO_MUX, OUTPUT);
    }
    #endif
    #endif

    C6000.setModAmplitude(0, Q);

    // Set bandwidth, only for analog FM mode
    if(config->opMode == OPMODE_FM)
    {
        switch(config->bandwidth)
        {
            case BW_12_5:
                at1846s.setBandwidth(AT1846S_BW::_12P5);
                break;

             case BW_25:
                at1846s.setBandwidth(AT1846S_BW::_25);
                break;

             default:
                 break;
        }
    }

    /*
     * Update VCO frequency and tuning parameters if current operating status
     * is different from OFF.
     * This is done by calling again the corresponding functions, which is safe
     * to do and avoids code duplication.
     */
    if(radioStatus == RX) radio_enableRx();

    // While transmitting, a change of the tone burst or of a DTMF digit only
    // switches the tone source: restarting TX would drop the carrier.
    if(radioStatus == TX)
    {
        if(txConfigChanged())
            radio_enableTx();
        else
            applyTxTones();
    }
}

char radio_readRxDtmf()
{
    if(radioStatus != RX)
        return 0;

    return at1846s.readRxDtmf();
}

#ifdef CONFIG_CTCSS_TAIL
void radio_startTxTail(const uint8_t shift)
{
    if((radioStatus != TX) || (config->txToneEn == 0))
        return;

    // Measured on an RT3S (test bench, 2026-12-20): with the tail
    // elimination function (0x30 bit 11) on during the whole transmission,
    // the CTCSS tone was only sent while a phase shift was selected. So it is
    // turned on here, with the shift, for the tail only; radio_enableRx and
    // radio_enableTx turn it off again.
    at1846s.setCtcssPhaseShift(shift);
    at1846s.enableTailElim(true);
}

// Last value of the AT1846S CTCSS flag register 0x1C read by the RTX thread,
// for "ORTX-STAT" (the USB thread must not use the I2C bus itself)
static volatile uint16_t lastCtcssFlags = 0;

uint8_t radio_checkRxTail()
{
    if((radioStatus != RX) || (config->rxToneEn == 0))
        return 0;

    uint16_t flags = at1846s.readCtcssFlags();
    lastCtcssFlags = flags;
    // invert_det and ctcss_shift: they stay set after a shift, so only a
    // change of the value counts (rtx/ctcss_tail_rx.h)
    return static_cast< uint8_t >(flags & 0x0038);
}

void radio_rearmRxTail()
{
    if((radioStatus != RX) || (config->rxToneEn == 0)
       || (state.settings.ctcssTail == CTCSS_TAIL_OFF))
        return;

    // Detection off and on again, assumed to clear the latched shift flag
    // (not documented in the programming guide)
    at1846s.enableRxCtcssShiftDetect(false);
    at1846s.enableRxCtcssShiftDetect(true);
}

uint16_t radio_rxTailFlags()
{
    return lastCtcssFlags;
}
#endif

#ifdef CONFIG_FM_MIC_LEVEL
/*
 * AT1846S mic_db reading (register 0x1A, low byte, 0.5 dB steps) taken as
 * full scale (0 dB). OpenGD77 reads the same register and shows speech
 * from 50 to 100 dB, i.e. raw 100 to 200; the former guess 0xFF put normal
 * speech 30 dB below full scale, under the 40 dB of the level bar.
 */
static constexpr int16_t FM_MIC_FULL_SCALE = 200;

int8_t radio_getMicLevelDb()
{
    if((radioStatus != TX) || (config->opMode != OPMODE_FM))
        return -90;

    int16_t db = (static_cast< int16_t >(at1846s.readMicLevel())
               - FM_MIC_FULL_SCALE) / 2;
    if(db < -90)
        db = -90;

    return static_cast< int8_t >(db);
}
#endif

#ifdef CONFIG_RSSI_MEASURE
// Last raw RSSI/noise register, for the calibration display
static volatile uint16_t lastRssiNoise = 0;
static volatile bool     lastPllLock   = false;

/**
 * Convert the raw AT1846S RSSI byte (register 0x1B, upper byte) to dBm.
 *
 * The upstream driver used a fixed offset (raw - 137) for both bands.
 * Measured on an RT3S with a level-calibrated tinySA Ultra (unmodulated
 * carrier at 145.500 and 435.000 MHz), in two segments that meet at about
 * -112 dBm:
 *
 *   -110 to -40 dBm (2026-12-16):
 *     VHF: raw = 0.815 * dBm + 125.3  (residual rms 2.2 dB)
 *     UHF: raw = 0.911 * dBm + 137.9  (residual rms 1.0 dB)
 *   -105 to -128 dBm (2026-12-17, 20 dB attenuator after the tinySA):
 *     VHF: raw = 1.073 * dBm + 154.1  (residual within +/-0.9 dB)
 *     UHF: raw = 1.055 * dBm + 154.1  (residual within +/-0.4 dB)
 *
 * Below -112 dBm the raw value does not flatten: it gets steeper (about one
 * step per dB), so the single upper line read up to 5 dB too low there.
 * Without a signal the raw value is 12-13 (about -132 dBm). The inverse of
 * each line is applied here in per-mille fixed point.
 */
static rssi_t rssiFromRaw(const uint8_t raw)
{
    int32_t slope;      // dBm per raw step, x1000
    int32_t offset;     // dBm at raw = 0, x1000

    if(currRxBand == BND_VHF)
    {
        if(raw >= 34)
        {
            slope  = 1226;
            offset = -153600;
        }
        else
        {
            slope  = 932;
            offset = -143573;
        }
    }
    else
    {
        if(raw >= 36)
        {
            slope  = 1098;
            offset = -151400;
        }
        else
        {
            slope  = 948;
            offset = -146044;
        }
    }

    int32_t mdbm = (static_cast< int32_t >(raw) * slope) + offset;
    if(mdbm >= 0)
        return static_cast< rssi_t >((mdbm + 500) / 1000);

    return static_cast< rssi_t >((mdbm - 500) / 1000);
}

void radio_getRssiNoiseRaw(uint8_t *rssi, uint8_t *noise)
{
    uint16_t reg = lastRssiNoise;
    *rssi  = static_cast< uint8_t >(reg >> 8);
    *noise = static_cast< uint8_t >(reg & 0xFF);
}

bool radio_pllLocked()
{
    return lastPllLock;
}
#endif

rssi_t radio_getRssi()
{
    #ifdef CONFIG_RSSI_MEASURE
    uint16_t reg  = at1846s.readRssiNoise();
    lastRssiNoise = reg;
    lastPllLock   = at1846s.pllLocked();
    return rssiFromRaw(static_cast< uint8_t >(reg >> 8));
    #else
    return static_cast< rssi_t >(at1846s.readRSSI());
    #endif
}

enum opstatus radio_getStatus()
{
    return radioStatus;
}
