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
#include "core/utils.h"
#include "radioUtils.h"
#include "drivers/baseband/HR_C6000.h"
#include "drivers/baseband/AT1846S.h"
#include "core/state.h"


static const rtxStatus_t *config;                // Pointer to data structure with radio configuration

static mduv3x0Calib_t calData;                   // Calibration data
static Band    currRxBand = BND_NONE;            // Current band for RX
static Band    currTxBand = BND_NONE;            // Current band for TX
static uint8_t txpwr_lo   = 0;                   // APC voltage for TX output power control, low power
static uint8_t txpwr_hi   = 0;                   // APC voltage for TX output power control, high power
static uint8_t rxModBias  = 0;                   // VCXO bias for RX
static uint8_t txModBias  = 0;                   // VCXO bias for TX

static enum opstatus radioStatus;                // Current operating status

HR_C6000 C6000((const struct spiDevice *) &c6000_spi, { DMR_CS }); // HR_C6000 driver
static AT1846S& at1846s = AT1846S::instance();   // AT1846S driver

#ifdef CONFIG_TX_START_TEST
/*
 * Write the VCXO bias of the two-point modulator directly, as a signed 10 bit
 * value. setModOffset() takes the calibration value v (0 - 255) and writes
 * v - 128 in this form: bits [9:8] in register 0x48, bits [7:0] in 0x47 and
 * 0x04. Used to move the bias outside the range of the calibration value.
 */
static void setVcxoBias(const int16_t bias)
{
    uint16_t value = static_cast< uint16_t >(bias) & 0x03FF;
    uint8_t  lower = static_cast< uint8_t >(value & 0xFF);

    C6000.writeCfgRegister(0x48, static_cast< uint8_t >(value >> 8));
    C6000.writeCfgRegister(0x47, lower);
    C6000.writeCfgRegister(0x04, lower);
}
#endif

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
}

void radio_terminate()
{
    radio_disableRtx();
    C6000.terminate();
    at1846s.terminate();

    DAC->DHR12R1 = 0;
    RCC->APB1ENR &= ~RCC_APB1ENR_DACEN;
}

void radio_setOpmode(const enum opmode mode)
{
    switch(mode)
    {
        case OPMODE_FM:
            at1846s.setOpMode(AT1846S_OpMode::FM);  // AT1846S in FM mode
            C6000.fmMode();                         // HR_C6000 in FM mode
            C6000.setInputGain(-3);                 // Input gain in dB, as per TYT firmware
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
 * FM pre-emphasis and de-emphasis as set in Settings > FM. Without the FM
 * settings menu the original behaviour is kept: pre-emphasis in both chips,
 * de-emphasis on.
 */
static uint8_t fmPreEmphasis()
{
    #ifdef CONFIG_DTMF
    return state.settings.fmPreEmph;
    #else
    return FM_PREEMPH_DOUBLE;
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

void radio_enableRx()
{
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    DAC->DHR12R1 = 0;

    if(currRxBand == BND_NONE) return;

    C6000.setModOffset(rxModBias);
    at1846s.setFrequency(config->rxFrequency);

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
        C6000.writeCfgRegister(0xE0, 0xCB);

    if(currRxBand == BND_VHF)
    {
        gpio_setPin(VHF_LNA_EN);
    }
    else
    {
        gpio_setPin(UHF_LNA_EN);
    }

    if(config->rxToneEn)
    {
        at1846s.enableRxCtcss(config->rxTone);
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

    // Settings > Radio > TX Start (test): sequence used to start the
    // transmitter, see enum txStart. Read once, so that a change while
    // transmitting takes effect on the next transmission only.
    uint8_t txStart = TX_START_STD;
    #ifdef CONFIG_TX_START_TEST
    txStart = state.settings.txStart;
    #endif

    C6000.setModOffset(txModBias);

    #ifdef CONFIG_TX_START_TEST
    // Measurement aid: a known VCXO bias change, held for the whole
    // transmission. The difference to the settled carrier frequency of a
    // transmission with "Std" gives the frequency change per bias step,
    // needed to correct the start offset through the bias.
    if(txStart == TX_START_BIAS)
        setVcxoBias(static_cast< int16_t >(txModBias) - 128 + 32);
    #endif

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
    struct PwrPoint { float out; float cal; };
    static constexpr PwrPoint apcPoints[] =
    {
        {0.35f, 0.100f},
        {0.63f, 0.523f},
        {1.09f, 1.105f},
        {2.77f, 2.849f},
        {4.73f, 5.000f}
    };

    struct DrvPoint { float out; float drive; };
    static constexpr DrvPoint drvPoints[] =
    {
        {0.07f, 0.0f},
        {0.12f, 3.0f},
        {0.20f, 6.0f}
    };

    constexpr size_t numApc = sizeof(apcPoints) / sizeof(apcPoints[0]);
    constexpr size_t numDrv = sizeof(drvPoints) / sizeof(drvPoints[0]);

    float   reqPower = static_cast < float >(config->txPower) / 1000.0f;
    float   power    = 1.0f;
    uint8_t paDrive  = 15;

    if(reqPower < apcPoints[0].out)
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
        power = apcPoints[numApc - 1].cal;
        for(size_t i = 1; i < numApc; i++)
        {
            if(reqPower <= apcPoints[i].out)
            {
                const PwrPoint& lo = apcPoints[i - 1];
                const PwrPoint& hi = apcPoints[i];
                power = lo.cal + (hi.cal - lo.cal)
                      * (reqPower - lo.out) / (hi.out - lo.out);
                break;
            }
        }
    }

    at1846s.setPaDrive(paDrive);

    float pwrHi  = static_cast< float >(txpwr_hi);
    float pwrLo  = static_cast< float >(txpwr_lo);
    float apc    = pwrLo + (pwrHi - pwrLo)/4.0f*(power - 1.0f);
          apc    = std::max(std::min(apc, 255.0f), 0.0f);

    // Use the full 12 bit DAC resolution instead of truncating the set point
    // to 8 bit: near the bottom of the range one 8 bit step is worth tens of
    // mW of output power.
    DAC->DHR12L1 = static_cast< uint16_t >(apc * 256.0f) & 0xFFF0;

    switch(config->opMode)
    {
        case OPMODE_FM:
        {
            FmConfig cfg = (config->bandwidth == BW_12_5) ? FmConfig::BW_12p5kHz
                                                          : FmConfig::BW_25kHz;
            // Pre-emphasis: HR_C6000 mic path and AT1846S, AT1846S only or
            // none, see Settings > FM
            uint8_t preEmph = fmPreEmphasis();
            if(preEmph == FM_PREEMPH_DOUBLE)
                cfg = cfg | FmConfig::PREEMPH_EN;
            at1846s.setEmphasis(preEmph != FM_PREEMPH_OFF);
            C6000.startAnalogTx(TxAudioSource::MIC, cfg);
        }
            break;

        case OPMODE_M17:
            C6000.startAnalogTx(TxAudioSource::LINE_IN, FmConfig::BW_25kHz);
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
    // With "Settle" the PA is turned on 150ms later. The carrier starts
    // about 1kHz high at PA on and the offset decays with a time constant of
    // about 55ms (IQ captures of the RT3S, 2026-12-14): if the step that
    // causes it comes from starting the HR_C6000 TX path or the AT1846S, it
    // has settled to a few percent before the PA is on; if it comes from the
    // PA itself (supply, load pulling of the VCXO), the offset stays.
    //
    sleepFor(0, (txStart == TX_START_SETTLE) ? 200 : 50);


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

    if(config->txToneEn)
    {
        at1846s.enableTxCtcss(config->txTone);
    }

    #ifdef CONFIG_DTMF
    at1846s.enableRxDtmf(false);
    #endif

    applyTxTones();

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
    gpio_clearPin(VHF_LNA_EN);
    gpio_clearPin(UHF_LNA_EN);
    gpio_clearPin(TX_PA_EN);
    gpio_clearPin(RF_APC_SW);
    DAC->DHR12L1 = 0;

    // If we are currently transmitting, stop tone and C6000 TX
    if(radioStatus == TX)
    {
        C6000.stopAnalogTx();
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

rssi_t radio_getRssi()
{
    return static_cast< rssi_t >(at1846s.readRSSI());
}

enum opstatus radio_getStatus()
{
    return radioStatus;
}
