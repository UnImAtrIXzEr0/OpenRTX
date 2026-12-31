/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "drivers/tones/toneGenerator_MDx.h"
#include "interfaces/delays.h"
#include "interfaces/nvmem.h"
#include "interfaces/radio.h"
#include "peripherals/gpio.h"
#include "calibration/calibInfo_MDx.h"
#include "drivers/SPI/spi_bitbang.h"
#include "drivers/ADC/adc_stm32.h"
#include "hwconfig.h"
#include "c5000_probe.h"
#ifdef CONFIG_M17_CHIP_MODEM
#include "drivers/audio/C6000_symbols.h"
#include "drivers/audio/C6000_modem.h"
#include "drivers/audio/C5000_speaker.h"
#endif
#include "drivers/audio/fm_tones_MD3x0.h"
#include "core/usb_test.h"
#include <algorithm>
#include <cmath>
#include "core/state.h"
#include "core/test_signal.h"
#include "core/utils.h"
#include "drivers/baseband/HR_C5000.h"
#include "drivers/baseband/SKY72310.h"

static const freq_t IF_FREQ = 49950000;         // Intermediate frequency: 49.95MHz

static const rtxStatus_t  *config;              // Pointer to data structure with radio configuration

static md3x0Calib_t calData;                    // Calibration data
static bool    isVhfBand = false;               // True if rtx stage is for VHF band
static uint8_t vtune_rx  = 0;                   // Tuning voltage for RX input filter
static uint8_t txpwr_lo  = 0;                   // APC voltage for TX output power control, low power
static uint8_t txpwr_hi  = 0;                   // APC voltage for TX output power control, high power
static uint16_t txDacVal = 0;                   // APC voltage of the current transmission

static enum opstatus radioStatus;               // Current operating status
static bool    lineTone  = false;               // Tones to the line input of the HR_C5000 on

// Configuration the transmitter was started with: a change of the tones alone
// needs no new start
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

static HR_C5000 C5000((const struct spiDevice *) &c5000_spi, { DMR_CS });

/*
 * Parameters for RSSI voltage (mV) to input power (dBm) conversion.
 * Gain is from the measurements of Wojciech SP5WWP. The offset is measured on a
 * UHF MD-380 from 400 to 480MHz, where a single value fits within +/-1.2dB
 * between -125dBm and -75dBm; above, the voltage no longer rises. The VHF model
 * has the first of the values measured by SP5WWP, as before.
 */
static const float rssi_gain       = 22.0f;
static const float rssi_offset_uhf = 3805.0f;
static const float rssi_offset_vhf = 3277.618f;


/**
 * Set the control voltage of the 16.8MHz reference oscillator, with the
 * scaling of the TYT firmware.
 *
 * The amplifier in front of the oscillator (gain 2 for the bias) also takes the
 * CTCSS output, through 560k against 100k of feedback. That output floats
 * without a tone and sits at half the supply with one (measured as 2038 DAC
 * steps), which adds 100/560 of the difference between the bias and it. Move
 * the bias so that the sum, and with it the carrier, stays the same.
 *
 * @param ctcss: true if a CTCSS tone is going to be transmitted.
 */
static void setReference(const bool ctcss)
{
    int32_t bias = (calData.freqAdjustMid * 4) + 0x600;
    #ifdef CONFIG_REF_TRIM
    bias += state.settings.refTrim;
    #endif
    #ifdef CONFIG_C5000_PROBE
    bias += c5000Probe_refOffset();
    #endif

    // b' = b + (mid - b) * k / (2 + k), with k = 100/560
    if(ctcss)
    {
        const float diff = static_cast< float >(2038 - bias);
        bias += static_cast< int32_t >(lroundf(diff * 0.082f));
    }

    DAC->DHR12R2 = std::max< int32_t >(0, std::min< int32_t >(bias, 4095));
}

/*
 * FM limiter of the HR_C5000, register 0x3F. Peak deviation on a UHF MD-380
 * with a two-tone signal at full scale, before the CTCSS tone, which is added
 * behind the limiter with 0.3kHz and 0.6kHz:
 *
 *   value    12.5kHz    25kHz
 *     7      3.7kHz    6.6kHz
 *     5      2.7kHz    4.9kHz
 *     4      2.1kHz    4.0kHz
 *
 * These are for the vendor's modulation factors (register 0x35) of 0x1E and
 * 0x3C. The factor acts behind the limiter, neither on the distortion nor on
 * the CTCSS tone, 72Hz per step at 12.5kHz and 68Hz at 25kHz: it sets the
 * highest peak just below 2.5kHz and 5kHz, with and without a tone.
 */
static constexpr uint8_t FM_LIMIT          = 0x04;
static constexpr uint8_t MOD_FACTOR_12P5   = 0x21;
static constexpr uint8_t MOD_FACTOR_12P5_T = 0x1D;  // With a CTCSS tone
static constexpr uint8_t MOD_FACTOR_25     = 0x48;
static constexpr uint8_t MOD_FACTOR_25_T   = 0x3F;  // With a CTCSS tone
static constexpr uint8_t MOD_FACTOR_M17    = 0x3C;

/**
 * Set the FM modulation factor together with the limiter.
 */
static void setModFactor(const uint8_t factor)
{
    C5000.setModFactor(factor);
    C5000.writeCfgRegister(0x3F, FM_LIMIT);
}

/**
 * Set point of the transmit power control. The factory calibration has two
 * points for each frequency, 1W and 5W.
 *
 * Below 1W the voltage goes with the square root of the power: measured on a
 * UHF MD-380 at 435MHz, from 0.03W up to 1W, without steps or hysteresis and
 * within 0.03dB from one transmission to the next. The set point is a number of
 * DAC steps (12 bit) below the 1W point: 458 for 0.1W, 370 for 0.2W and 196 for
 * 0.5W.
 *
 * @param mW: requested power.
 * @return value for the left aligned DAC register.
 */
static uint16_t apcValue(const uint32_t mW)
{
    static constexpr float STEPS_PER_SQRT_W = 670.0f;

    float power = static_cast< float >(mW) / 1000.0f;
    if(power < 1.0f)
    {
        power = std::max(power, 0.1f);
        float below = STEPS_PER_SQRT_W * (1.0f - sqrtf(power));
        float value = (static_cast< float >(txpwr_lo) * 255.0f)
                    - (below * 16.0f);

        return static_cast< uint16_t >(std::max(value, 0.0f));
    }

    power = std::min(power, 5.0f);
    float pwrHi = static_cast< float >(txpwr_hi);
    float pwrLo = static_cast< float >(txpwr_lo);
    float apc   = pwrLo + (pwrHi - pwrLo)/4.0f*(power - 1.0f);

    return static_cast< uint8_t >(apc) * 0xFF;
}

/**
 * Move the set point of the transmit power control within 2ms.
 *
 * @param from: left aligned DAC value to start from.
 * @param to: left aligned DAC value to end with.
 */
static void rampPower(const int32_t from, const int32_t to)
{
    static constexpr int32_t STEPS = 20;

    for(int32_t i = 1; i <= STEPS; i++)
    {
        DAC->DHR12L1 = from + (((to - from) * i) / STEPS);
        delayUs(100);
    }
}

/**
 * @return FM modulation factor for voice, see FM_LIMIT.
 */
static uint8_t voiceModFactor(const enum bandwidth bw)
{
    const bool tone = (config->txToneEn == 1);

    if(bw == BW_12_5)
        return tone ? MOD_FACTOR_12P5_T : MOD_FACTOR_12P5;

    return tone ? MOD_FACTOR_25_T : MOD_FACTOR_25;
}

void _setBandwidth(const enum bandwidth bw)
{
    switch(bw)
    {
        case BW_12_5:
            #ifndef MDx_ENABLE_SWD
            gpio_clearPin(WN_SW);
            #endif
            setModFactor(voiceModFactor(BW_12_5));
            break;

        case BW_25:
            #ifndef MDx_ENABLE_SWD
            gpio_setPin(WN_SW);
            #endif
            if(config->opMode != OPMODE_FM)
                setModFactor(MOD_FACTOR_M17);
            else
                setModFactor(voiceModFactor(BW_25));
            break;

        default:
            break;
    }
}

void radio_init(const rtxStatus_t *rtxState)
{
    config      = rtxState;
    radioStatus = OFF;
    isVhfBand   = (platform_getHwInfo()->vhf_band == 1) ? true : false;

    /*
     * Configure RTX GPIOs
     */
    gpio_setMode(PLL_PWR,   OUTPUT);
    gpio_setMode(VCOVCC_SW, OUTPUT);
    gpio_setMode(DMR_SW,    OUTPUT);
    #ifndef MDx_ENABLE_SWD
    gpio_setMode(WN_SW,     OUTPUT);
    #endif
    gpio_setMode(FM_SW,     OUTPUT);
    gpio_setMode(RF_APC_SW, OUTPUT);
    gpio_setMode(TX_STG_EN, OUTPUT);
    gpio_setMode(RX_STG_EN, OUTPUT);
    gpio_setMode(FM_MUTE,   OUTPUT);

    gpio_clearPin(PLL_PWR);    // PLL off
    gpio_setPin(VCOVCC_SW);    // VCOVCC high enables RX VCO, TX VCO if low
    #ifndef MDx_ENABLE_SWD
    gpio_setPin(WN_SW);        // 25kHz bandwidth
    #endif
    gpio_clearPin(FM_MUTE);    // Mute FM AF output
    gpio_clearPin(DMR_SW);     // Disconnect HR_C5000 input IF signal and audio out
    gpio_clearPin(FM_SW);      // Disconnect analog FM audio path
    gpio_clearPin(RF_APC_SW);  // Disable TX power control
    gpio_clearPin(TX_STG_EN);  // Disable TX power stage
    gpio_clearPin(RX_STG_EN);  // Disable RX input stage

    /*
     * Configure and enable DAC
     */
    gpio_setMode(APC_TV,    ANALOG);
    gpio_setMode(MOD2_BIAS, ANALOG);
    RCC->APB1ENR |= RCC_APB1ENR_DACEN;
    DAC->CR = DAC_CR_EN2 | DAC_CR_EN1;
    DAC->DHR12R2 = 0;
    DAC->DHR12R1 = 0;

    /*
     * Load calibration data
     */
    nvm_readCalibData(&calData);

    /*
     * Enable and configure PLL and HR_C5000
     */
    spiBitbang_init(&pll_spi);
    spiBitbang_init(&c5000_spi);

    gpio_setPin(PLL_PWR);
    SKY73210_init(&pll, 31);
    C5000.init();
    #ifdef CONFIG_M17_CHIP_MODEM
    C6000symbols_init(&C5000);
    C5000speaker_init(&C5000);
    #ifdef CONFIG_C5000_PROBE
    c5000Probe_init(&C5000);
    #endif
    #endif

    /*
     * Modulation bias settings, as per TYT firmware.
     */
    setReference(false);
    C5000.setModOffset(calData.freqAdjustMid);
}

void radio_terminate()
{
    SKY73210_terminate(&pll);
    C5000.terminate();

    gpio_clearPin(PLL_PWR);    // PLL off
    gpio_clearPin(DMR_SW);     // Disconnect HR_C5000 input IF signal and audio out
    gpio_clearPin(FM_SW);      // Disconnect analog FM audio path
    gpio_clearPin(RF_APC_SW);  // Disable RF power control
    gpio_clearPin(TX_STG_EN);  // Disable TX power stage
    gpio_clearPin(RX_STG_EN);  // Disable RX input stage

    DAC->DHR12R2 = 0;
    DAC->DHR12R1 = 0;
    RCC->APB1ENR &= ~RCC_APB1ENR_DACEN;
}

void radio_setOpmode(const enum opmode mode)
{
    // Speech or a voice prompt may still be playing through the chip
    #ifdef CONFIG_C5000_SPEAKER
    C5000speaker_release();
    #endif

    switch(mode)
    {
        case OPMODE_FM:
            gpio_clearPin(DMR_SW);      // Disconnect analog paths for DMR
            gpio_setPin(FM_SW);         // Enable analog RX stage after superhet
            C5000.fmMode();             // HR_C5000 in FM mode
            C5000.setInputGain(+3);     // Input gain in dB, as per TYT firmware
            break;

        case OPMODE_DMR:
            gpio_clearPin(FM_SW);       // Disable analog RX stage after superhet
            gpio_setPin(DMR_SW);        // Enable analog paths for DMR
            _setBandwidth(BW_12_5);     // Set bandwidth to 12.5kHz
            //C5000_dmrMode();
            break;

        case OPMODE_M17:
            gpio_clearPin(DMR_SW);      // Disconnect analog paths for DMR
            gpio_setPin(FM_SW);         // Enable analog RX stage after superhet
            C5000.fmMode();             // HR_C5000 in FM mode
            C5000.setInputGain(-3);     // Input gain in dB, found experimentally
            _setBandwidth(BW_25);       // Set bandwidth to 25kHz for proper deviation
            break;

        default:
            break;
    }
}

bool radio_checkRxDigitalSquelch()
{
    if(radioStatus != RX)
        return false;

    fmTones_update();
    return fmTones_ctcssDetected();
}

char radio_readRxDtmf()
{
    if(radioStatus != RX)
        return 0;

    fmTones_update();
    return fmTones_readDtmf();
}

void radio_startTxTail(const uint8_t shift)
{
    if((radioStatus != TX) || (config->txToneEn == 0))
        return;

    // 1 to 3 for 120, 180 and 240 degrees, see enum ctcssTail
    toneGen_shiftTone(60 * (shift + 1));
}

uint8_t radio_checkRxTail()
{
    return (radioStatus == RX) ? fmTones_ctcssTail() : 0;
}

void radio_rearmRxTail()
{
    fmTones_rearmTail();
}

uint16_t radio_rxTailFlags()
{
    // No chip flags here: the level of the tone in ADC steps in the upper byte
    // and its share of the sub-audio band, in percent, in the lower one
    uint16_t amplitude;
    uint8_t  percent;
    fmTones_ctcssLevel(&amplitude, &percent);

    return (std::min< uint16_t >(amplitude, 255) << 8) | percent;
}

void radio_enableAfOutput()
{
    // TODO: AF output management for DMR mode
    gpio_setPin(FM_MUTE);
}

void radio_disableAfOutput()
{
    gpio_clearPin(FM_MUTE);
}

void radio_enableRx()
{
    setReference(false);
    gpio_clearPin(TX_STG_EN);          // Disable TX PA

    gpio_clearPin(RF_APC_SW);          // APC/TV used for RX filter tuning
    gpio_setPin(VCOVCC_SW);            // Enable RX VCO

    // Set PLL frequency and filter tuning voltage
    float pllFreq = static_cast< float >(config->rxFrequency);
    if(isVhfBand)
    {
        pllFreq += static_cast< float >(IF_FREQ);
        pllFreq *= 2.0f;
    }
    else
    {
        pllFreq -= static_cast< float >(IF_FREQ);
    }

    SKY73210_setFrequency(&pll, pllFreq, 5);
    DAC->DHR12L1 = vtune_rx * 0xFF;

    gpio_setPin(RX_STG_EN);            // Enable RX LNA
    radioStatus = RX;

    // CTCSS and DTMF decoders. M17 needs the ADC for its baseband
    if(config->opMode == OPMODE_FM)
        fmTones_start(config->rxFrequency, config->rxToneEn ? config->rxTone : 0);
    else
        fmTones_stop();
}

/**
 * Stop the tones to the line input of the HR_C5000.
 */
static void stopLineTone()
{
    if(lineTone == false)
        return;

    lineTone = false;
    toneGen_beepOff();
    gpio_setMode(BEEP_OUT, INPUT);
}

/**
 * FM microphone gain of the HR_C5000 for the settings "Gain NFM" and "Gain FM"
 * (0 to -15 dB). -9 dB for NFM and -6 dB for FM stand for the +3 dB of the TYT
 * firmware on both bandwidths. The defaults are higher, see
 * FM_MIC_ATT_NFM_DEFAULT in hwconfig.h. The chip has steps of 1.5 dB.
 */
static int8_t fmMicGain()
{
    if(config->bandwidth == BW_25)
        return 9 + settings_fmMicGain(&state.settings, true);

    return 12 + settings_fmMicGain(&state.settings, false);
}

/**
 * Select what modulates an FM transmission: the microphone or, through the line
 * input, one or two tones from the tone generator. Can be called while
 * transmitting, the carrier is not interrupted.
 *
 * The modulation factor of 0x1E gives a full scale tone 3.3kHz of deviation
 * (measured at 1750Hz), half of it is meant for 12.5kHz channels. Test signals
 * have the factor of the microphone instead, to see how far the limiter lets
 * the deviation go. Of two tones each has half of the amplitude.
 *
 * @return the audio source, for HR_C5000::startAnalogTx().
 */
static TxAudioSource setupTxAudio()
{
    const bool narrow = (config->bandwidth == BW_12_5);
    const uint8_t micFactor = voiceModFactor(narrow ? BW_12_5 : BW_25);
    uint8_t factor = narrow ? 0x0F : 0x1E;
    float   tone1  = 0.0f;
    float   tone2  = 0.0f;
    bool    lineIn = true;

    if(testSignalIsFm(config->testSignal))
    {
        factor = micFactor;
        if(config->testSignal == TEST_FM_1K)
        {
            tone1 = 1000.0f;
        }
        else if(config->testSignal == TEST_FM_2TONE)
        {
            tone1 = 700.0f;
            tone2 = 1900.0f;
        }
        else
        {
            factor = 0;     // Carrier only
        }
    }
    else if(config->dtmfLow != 0)
    {
        tone1 = config->dtmfLow;
        tone2 = config->dtmfHigh;
    }
    else if(config->toneEn)
    {
        tone1 = 1750.0f;
    }
    else
    {
        factor = micFactor;
        lineIn = false;
    }

    setModFactor(factor);

    #ifdef CONFIG_USB_TEST
    // Test bench: another value for the FM limiter
    int32_t  trimHz;
    uint16_t regAddr[8];
    uint16_t regVal[8];
    uint8_t  regCount;
    usbTest_rxTweaks(&trimHz, regAddr, regVal, &regCount);
    for(uint8_t i = 0; i < regCount; i++)
        C5000.writeCfgRegister(regAddr[i], regVal[i]);
    #endif

    C5000.setInputGain(lineIn ? 3 : fmMicGain());

    if(tone1 > 0.0f)
    {
        gpio_setMode(BEEP_OUT, ALTERNATE | ALTERNATE_FUNC(2));
        toneGen_setSecondBeep(tone2);
        toneGen_beepOn(tone1, 255, 0);
        lineTone = true;
    }
    else
    {
        stopLineTone();
    }

    return lineIn ? TxAudioSource::LINE_IN : TxAudioSource::MIC;
}

/**
 * @return true if the configuration differs from the one the transmission was
 * started with in more than the tone burst, DTMF and test signal.
 */
static bool txConfigChanged()
{
    return (txStarted.frequency != config->txFrequency)
        || (txStarted.power     != config->txPower)
        || (txStarted.txTone    != config->txTone)
        || (txStarted.opMode    != config->opMode)
        || (txStarted.bandwidth != config->bandwidth)
        || (txStarted.txToneEn  != config->txToneEn);
}

/**
 * Time the PLL needs to lock on the TX frequency when coming from RX.
 *
 * The tuning voltage left over from the RX VCO puts the TX VCO 17MHz above the
 * RX frequency. From there it moves by 1.46MHz per ms, then swings in and is
 * within 100Hz after about 10ms more (UHF MD-380, 430 to 440MHz, wideband IQ
 * captures). The VHF model is not measured.
 *
 * @return time in ms.
 */
static uint32_t txLockTime()
{
    if(isVhfBand) return 30;

    const float rxFreq = static_cast< float >(config->rxFrequency);
    const float txFreq = static_cast< float >(config->txFrequency);
    const float slew   = fabsf(17.0e6f + rxFreq - txFreq) / 1.46e6f;

    return static_cast< uint32_t >(std::min(slew, 65.0f) + 13.5f);
}

void radio_enableTx()
{
    if(config->txDisable == 1) return;

    #ifdef CONFIG_C5000_PROBE
    // Chip registers were changed for a measurement: no transmission
    if(c5000Probe_txLocked()) return;
    #endif

    setReference(config->txToneEn == 1);
    DAC->DHR12L1 = 0;           // No output until the PLL has locked
    gpio_clearPin(TX_STG_EN);   // Disable TX PA, also on a retune
    gpio_clearPin(RX_STG_EN);   // Disable RX LNA
    fmTones_stop();

    gpio_setPin(RF_APC_SW);     // APC/TV in power control mode
    gpio_clearPin(VCOVCC_SW);   // Enable TX VCO

    // Set PLL frequency.
    float pllFreq = static_cast< float >(config->txFrequency);
    if(isVhfBand) pllFreq *= 2.0f;
    SKY73210_setFrequency(&pll, pllFreq, 5);

    // The supply of the TX stages also switches the VCO output from the mixer
    // to the driver, which can pull the VCO: do it before the PLL locks, with the
    // PA kept off by its power control.
    gpio_setPin(TX_STG_EN);

    uint16_t dacVal = apcValue(config->txPower);

    #ifdef CONFIG_USB_TEST
    // Test bench: raw 12 bit DAC value, never above the 1W point
    int8_t  testDrive;
    int16_t testApc;
    int16_t testDac;
    usbTest_paRaw(&testDrive, &testApc, &testDac);
    if(testDac >= 0)
    {
        const uint16_t maxDac = txpwr_lo * 0xFF;
        dacVal = std::min(static_cast< uint16_t >(testDac << 4), maxDac);
    }
    #endif

    switch(config->opMode)
    {
        case OPMODE_FM:
        {
            FmConfig cfg = (config->bandwidth == BW_12_5) ? FmConfig::BW_12p5kHz
                                                          : FmConfig::BW_25kHz;
            // The only pre-emphasis of this radio
            if(state.settings.fmPreEmph != FM_PREEMPH_OFF)
                cfg = cfg | FmConfig::PREEMPH_EN;

            if(state.settings.fmCompressor)
            {
                C5000.writeCfgRegister(0x2D, state.settings.fmCompPoint);
                cfg = cfg | FmConfig::COMP_EN;
            }

            // A key beep still sounding would keep on running
            toneGen_beepOff();
            C5000.startAnalogTx(setupTxAudio(), cfg);
        }
            break;

        case OPMODE_M17:
            // Baseband from the PWM, unless the chip's own modem sends M17,
            // which takes the chip from a voice prompt itself
            if(config->m17Chip == false)
            {
                #ifdef CONFIG_C5000_SPEAKER
                C5000speaker_release();
                #endif
                C5000.startAnalogTx(TxAudioSource::LINE_IN, FmConfig::BW_25kHz);
            }
            break;

        default:
            break;
    }

    // Let the PLL lock, then raise the output power within 2ms. Before, the
    // first milliseconds of each transmission went out at full power more than
    // 100kHz off the channel (IQ captures of a UHF MD-380 at 435MHz).
    uint32_t lockTime = txLockTime();
    #ifdef CONFIG_USB_TEST
    const int testWait = usbTest_txWait();
    if(testWait >= 0) lockTime = testWait;
    #endif
    sleepFor(0, lockTime);

    rampPower(0, dacVal);
    txDacVal = dacVal;

    if(config->txToneEn == 1)
    {
        // Full scale gives 2.2kHz of deviation, 75 gives 640Hz (measured on a
        // UHF MD-380 at 435MHz). The modulation factor does not act on it, so
        // 12.5kHz channels need a lower level.
        toneGen_setToneLevel((config->bandwidth == BW_12_5) ? 40 : 75);
        toneGen_toneOn();       // Enable CTSS
    }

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
    if(radioStatus == TX)
    {
        rampPower(txDacVal, 0); // Before the modulation and the supply stop
        C5000.stopAnalogTx();   // Stop HR_C5000 tx
        toneGen_toneOff();      // Stop CTCSS tone

        stopLineTone();
    }

    fmTones_stop();

    gpio_clearPin(TX_STG_EN);   // Disable TX PA
    gpio_clearPin(RX_STG_EN);   // Disable RX LNA
    gpio_clearPin(FM_MUTE);     // Mute analog path towards the audio amplifier

    radioStatus = OFF;
}

void radio_updateConfiguration()
{
    // Tuning voltage for RX input filter
    vtune_rx = interpCalParameter(config->rxFrequency, calData.rxFreq,
                                  calData.rxSensitivity, 9);

    // APC voltage for TX output power control
    txpwr_lo = interpCalParameter(config->txFrequency, calData.txFreq,
                                  calData.txLowPower, 9);

    txpwr_hi = interpCalParameter(config->txFrequency, calData.txFreq,
                                  calData.txHighPower, 9);

    // HR_C5000 modulation amplitude
    const uint8_t *Ical = calData.sendIrange;
    const uint8_t *Qcal = calData.sendQrange;

    if(config->opMode == OPMODE_FM)
    {
        Ical = calData.analogSendIrange;
        Qcal = calData.analogSendQrange;
    }

    uint8_t I = interpCalParameter(config->txFrequency, calData.txFreq, Ical, 9);
    uint8_t Q = interpCalParameter(config->txFrequency, calData.txFreq, Qcal, 9);

    #ifdef CONFIG_M17_CHIP_MODEM
    // The chip's modem sends M17 symbols as DMR ones: scale the DMR
    // calibration from DMR's outer deviation (1944 Hz) to M17's (2400 Hz)
    const bool chip = (config->opMode == OPMODE_M17) && config->m17Chip;
    if(chip)
    {
        const uint32_t dev = usbTest_m17ChipDev();
        I = std::min< uint32_t >((I * dev + 500) / 1000, UINT8_MAX);
        Q = std::min< uint32_t >((Q * dev + 500) / 1000, UINT8_MAX);
    }
    C6000modem_useChipMic(chip && config->m17ChipMic);
    #endif

    C5000.setModAmplitude(I, Q);

    // Set bandwidth, only for analog FM mode. It writes the modulation factor
    // of the microphone: not while a tone is being sent
    if((config->opMode == OPMODE_FM)
       && ((radioStatus != TX) || txConfigChanged()))
    {
        enum bandwidth bw = static_cast< enum bandwidth >(config->bandwidth);
        _setBandwidth(bw);
    }

    // Set CTCSS tone
    float tone = static_cast< float >(config->txTone) / 10.0f;
    toneGen_setToneFreq(tone);

    /*
     * Update VCO frequency and tuning parameters if current operating status
     * is different from OFF.
     * This is done by calling again the corresponding functions, which is safe
     * to do and avoids code duplication.
     */
    if(radioStatus == RX) radio_enableRx();

    if(radioStatus == TX)
    {
        if(txConfigChanged())
        {
            radio_enableTx();
        }
        else if(config->opMode == OPMODE_FM)
        {
            // Audio input of the HR_C5000 as in startAnalogTx()
            const bool mic = (setupTxAudio() == TxAudioSource::MIC);
            C5000.writeCfgRegister(0x0E, mic ? 0x44 : 0x42);
        }
    }
}

rssi_t radio_getRssi()
{
    /*
     * On MD3x0 devices, RSSI value is get by reading the analog RSSI output
     * from second IF stage (GT3136 IC).
     * The corresponding power value is obtained through the linear correlation
     * existing between measured voltage in mV and power in dBm.
     */

    float rssi_mv  = ((float) adc_getVoltage(&adc1, ADC_RSSI_CH)) / 1000.0f;
    float offset   = isVhfBand ? rssi_offset_vhf : rssi_offset_uhf;
    float rssi_dbm = (rssi_mv - offset) / rssi_gain;
    return static_cast< rssi_t >(rssi_dbm);
}

enum opstatus radio_getStatus()
{
    return radioStatus;
}
