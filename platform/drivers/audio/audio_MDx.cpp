/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/audio.h"
#include "interfaces/radio.h"
#include "peripherals/gpio.h"
#include "hwconfig.h"
#include "core/threads.h"
#include "core/state.h"
#include "drivers/tones/toneGenerator_MDx.h"
#include "stm32_pwm.h"
#include "stm32_adc.h"

#if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
#include "drivers/baseband/HR_C6000.h"
#include "Cx000_dac.h"
#endif

#ifdef CONFIG_M17_CHIP_MODEM
#include "C6000_symbols.h"
#ifndef CONFIG_M17_CHIP_NO_RX
#include "C6000_fmcopy.h"
#endif
#include "C6000_modem.h"
#ifdef PLATFORM_MD3x0
#include "rx_pair_MD3x0.h"
#include "C5000_speaker.h"
#endif
#endif

#ifdef CONFIG_M17_CHIP_MIC
#include "stm32_i2s.h"
#endif


#define PATH(x,y) ((x << 4) | y)

static const uint8_t pathCompatibilityMatrix[9][9] =
{
    // MIC-SPK MIC-RTX MIC-MCU RTX-SPK RTX-RTX RTX-MCU MCU-SPK MCU-RTX MCU-MCU
    {    0   ,   0   ,   0   ,   1   ,   0   ,   1   ,   1   ,   0   ,   1   },  // MIC-RTX
    {    0   ,   0   ,   0   ,   0   ,   1   ,   1   ,   0   ,   0   ,   1   },  // MIC-SPK
    {    0   ,   0   ,   0   ,   1   ,   1   ,   0   ,   1   ,   1   ,   0   },  // MIC-MCU
    {    0   ,   1   ,   1   ,   0   ,   0   ,   0   ,   0   ,   1   ,   1   },  // RTX-SPK
    {    1   ,   0   ,   1   ,   0   ,   0   ,   0   ,   1   ,   0   ,   1   },  // RTX-RTX
    {    1   ,   1   ,   0   ,   0   ,   0   ,   0   ,   1   ,   1   ,   0   },  // RTX-MCU
    {    0   ,   1   ,   1   ,   0   ,   1   ,   1   ,   0   ,   0   ,   0   },  // MCU-SPK
    {    0   ,   0   ,   1   ,   1   ,   0   ,   1   ,   0   ,   0   ,   0   },  // MCU-RTX
    {    1   ,   1   ,   0   ,   1   ,   1   ,   0   ,   0   ,   0   ,   0   }   // MCU-MCU
};


static void stm32pwm_startCbk()
{
    toneGen_lockBeep();
    TIM3->CCER |= TIM_CCER_CC3E;
    TIM3->CR1  |= TIM_CR1_CEN;
}

static void stm32pwm_stopCbk()
{
    TIM3->CCER &= ~TIM_CCER_CC3E;
    toneGen_unlockBeep();
}

static const struct PwmChannelCfg stm32pwm_cfg =
{
    &(TIM3->CCR3),
    stm32pwm_startCbk,
    stm32pwm_stopCbk,
    false
};

#ifdef PLATFORM_MD3x0
/*
 * Speaker: 10 bits at 82kHz instead of 8 at 109kHz. The volume is set by scaling
 * the samples, see CONFIG_SW_VOLUME, which costs resolution when it is low.
 */
static void setPwmPeriod(const uint32_t prescaler, const uint32_t reload)
{
    TIM3->PSC = prescaler;
    TIM3->ARR = reload;
    TIM3->EGR = TIM_EGR_UG;     // Both are preloaded: take them over now
}

static void speakerPwm_startCbk()
{
    toneGen_lockBeep();
    TIM3->CR1 &= ~TIM_CR1_CEN;
    setPwmPeriod(0, 1023);
    TIM3->CCER |= TIM_CCER_CC3E;
    TIM3->CR1  |= TIM_CR1_CEN;
}

static void speakerPwm_stopCbk()
{
    TIM3->CCER &= ~TIM_CCER_CC3E;
    setPwmPeriod(2, 255);       // As toneGen_init() left it
    toneGen_unlockBeep();
}

static const struct PwmChannelCfg speakerPwm_cfg =
{
    &(TIM3->CCR3),
    speakerPwm_startCbk,
    speakerPwm_stopCbk,
    true
};
#endif

#ifdef CONFIG_M17_CHIP_MODEM
// Analog baseband paths, when M17 does not go through the HR_C6000's modem
static const struct C6000modemPath rtxOutAnalog =
{
    &stm32_pwm_audio_driver, &stm32pwm_cfg
};

static const struct C6000modemPath rtxInAnalog =
{
    #ifdef PLATFORM_MD3x0
    &MD3x0_rx_pair_audio_driver, NULL
    #else
    &stm32_adc_audio_driver, (const void *) 13
    #endif
};

#ifdef CONFIG_M17_CHIP_MIC
// Microphone: the HR_C6000's codec, or the ADC sampled 6 times faster
static const struct C6000micPaths micPaths =
{
    {&stm32_i2s_audio_driver, (const void *) STM32_I2S_LEFT},
    {&stm32_adc_audio_driver, (const void *) 3},
    6
};
#endif

// HR_C6000 timeslot interrupt, falling edge
void __attribute__((used)) EXTI0_IRQHandler()
{
    EXTI->PR = EXTI_PR_PR0;
    C6000symbols_timeslotIrq();
}

#ifndef CONFIG_M17_CHIP_NO_RX
// HR_C6000 system interrupt, falling edge
void __attribute__((used)) EXTI1_IRQHandler()
{
    EXTI->PR = EXTI_PR_PR1;
    C6000fmcopy_systemIrq();
}
#endif

/**
 * Route the HR_C6000 timeslot (DMR_TS_INT, PC0) and system (DMR_SYS_INT, PC1)
 * interrupts to EXTI lines 0 and 1, falling edge.
 */
static void chipModemInit()
{
    // The radio driver of the MD-3x0 owns the chip and registers it
    #ifndef PLATFORM_MD3x0
    C6000symbols_init(&C6000);
    #endif
    #ifndef CONFIG_M17_CHIP_NO_RX
    C6000fmcopy_init(&C6000);
    #endif

    gpio_setMode(DMR_TS_INT,  INPUT);
    gpio_setMode(DMR_SYS_INT, INPUT);
    RCC->APB2ENR |= RCC_APB2ENR_SYSCFGEN;
    __DSB();
    SYSCFG->EXTICR[0] = (SYSCFG->EXTICR[0]
                      & ~(SYSCFG_EXTICR1_EXTI0 | SYSCFG_EXTICR1_EXTI1))
                      | SYSCFG_EXTICR1_EXTI0_PC | SYSCFG_EXTICR1_EXTI1_PC;
    EXTI->FTSR |= EXTI_FTSR_TR0;
    EXTI->PR    = EXTI_PR_PR0;
    EXTI->IMR  |= EXTI_IMR_MR0;
    NVIC_SetPriority(EXTI0_IRQn, 10);
    NVIC_EnableIRQ(EXTI0_IRQn);
    #ifndef CONFIG_M17_CHIP_NO_RX
    EXTI->FTSR |= EXTI_FTSR_TR1;
    EXTI->PR    = EXTI_PR_PR1;
    EXTI->IMR  |= EXTI_IMR_MR1;
    NVIC_SetPriority(EXTI1_IRQn, 10);
    NVIC_EnableIRQ(EXTI1_IRQn);
    #endif
}
#endif

#if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
static void *audio_thread(void *arg)
{
    (void) arg;

    static uint8_t oldVolume = 0xFF;
    unsigned long long now = getTick();

    Cx000dac_init(&C6000);

    while(state.devStatus != SHUTDOWN)
    {
        Cx000dac_task();
        #ifdef CONFIG_M17_CHIP_MODEM
        C6000symbols_task();
        #endif

        if(state.volume != oldVolume)
        {
            // Map the 0 - 255 volume range into -31 (DAC off) to -1. On an
            // MD-UV380 the output rises steadily from -30 to -1, is a bit
            // quieter at 0 and clips from +1 up, so positive gains are not
            // used.
            int8_t gain = ((int16_t) state.volume * 30) / 255 - 31;
            C6000.setDacGain(gain);

            oldVolume = state.volume;
        }

        // The HR_C6000 sample FIFO holds 64 samples (8ms at 8kHz) and asks
        // for a new block of 32 (4ms) when half empty. Polling it every 4ms
        // lets it run dry whenever the request comes right after a poll; the
        // datasheet (appendix A1.2) prescribes polling every 1ms.
        now += 1;
        sleepUntil(now);
    }

    Cx000dac_terminate();

    return NULL;
}
#endif

#if defined(PLATFORM_MD3x0) && defined(CONFIG_M17_CHIP_MODEM)
/**
 * Give the HR_C5000 its next symbols after each timeslot interrupt.
 */
static void *symbol_thread(void *arg)
{
    (void) arg;

    while(state.devStatus != SHUTDOWN)
    {
        C6000symbols_task();
        sleepFor(0, 2);
    }

    return NULL;
}
#endif

const struct audioDevice outputDevices[] =
{
    {NULL,                    NULL,          0, SINK_MCU},
    #if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
    {&Cx000_dac_audio_driver, NULL,          0, SINK_SPK},
    #elif defined(PLATFORM_MD3x0)
    {&C5000_speaker_audio_driver, &speakerPwm_cfg, 0, SINK_SPK},
    #else
    {&stm32_pwm_audio_driver, &stm32pwm_cfg, 0, SINK_SPK},
    #endif
    #ifdef CONFIG_M17_CHIP_MODEM
    {&C6000_modem_out_audio_driver, &rtxOutAnalog, 0, SINK_RTX},
    #else
    {&stm32_pwm_audio_driver, &stm32pwm_cfg, 0, SINK_RTX},
    #endif
};

const struct audioDevice inputDevices[] =
{
    {NULL,                    0,                 0,              SOURCE_MCU},
    #ifdef CONFIG_M17_CHIP_MODEM
    {&C6000_modem_in_audio_driver, &rtxInAnalog, STM32_ADC_ADC2, SOURCE_RTX},
    #else
    {&stm32_adc_audio_driver, (const void *) 13, STM32_ADC_ADC2, SOURCE_RTX},
    #endif
    #ifdef CONFIG_M17_CHIP_MIC
    {&C6000_modem_mic_audio_driver, &micPaths,   STM32_ADC_ADC2, SOURCE_MIC},
    #else
    {&stm32_adc_audio_driver, (const void *) 3,  STM32_ADC_ADC2, SOURCE_MIC},
    #endif
};

void audio_init()
{
    gpio_setMode(AIN_MIC,  ANALOG);
    gpio_setMode(SPK_MUTE, OUTPUT);
    #ifndef PLATFORM_MD9600
    gpio_setMode(AIN_RTX,      ANALOG);
    gpio_setMode(AUDIO_AMP_EN, OUTPUT);
    #ifndef MDx_ENABLE_SWD
    gpio_setMode(MIC_PWR,      OUTPUT);
    #endif
    #endif

    gpio_setMode(BEEP_OUT, INPUT);

    gpio_setPin(SPK_MUTE);          // Speaker muted
    #ifndef PLATFORM_MD9600
    gpio_clearPin(AUDIO_AMP_EN);    // Audio PA off
    #ifndef MDx_ENABLE_SWD
    gpio_clearPin(MIC_PWR);         // Mic preamp. off
    #endif
    #endif

    stm32pwm_init();
    stm32adc_init(STM32_ADC_ADC2);

    #if defined(PLATFORM_MDUV3x0) || defined (PLATFORM_DM1701)
    gpio_setMode(DMR_CLK,  OUTPUT);
    gpio_setMode(DMR_MOSI, OUTPUT);
    gpio_setMode(DMR_MISO, INPUT);
    spi_init((const struct spiDevice *) &c6000_spi);
    C6000.init();
    #ifdef CONFIG_M17_CHIP_MIC
    stm32i2s_init();
    #endif
    #ifdef CONFIG_M17_CHIP_MODEM
    chipModemInit();
    #endif

    pthread_attr_t attr;
    pthread_t      thread;
    struct sched_param param;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, AUDIO_THREAD_STKSIZE);

    param.sched_priority = THREAD_PRIO_RT;
    pthread_attr_setschedparam(&attr, &param);
    pthread_create(&thread, &attr, audio_thread, NULL);
    #endif

    #if defined(PLATFORM_MD3x0) && defined(CONFIG_M17_CHIP_MODEM)
    #ifdef CONFIG_M17_CHIP_MIC
    stm32i2s_init();
    #endif
    chipModemInit();

    pthread_attr_t attr;
    pthread_t      thread;
    struct sched_param param;

    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, AUDIO_THREAD_STKSIZE);

    param.sched_priority = THREAD_PRIO_RT;
    pthread_attr_setschedparam(&attr, &param);
    pthread_create(&thread, &attr, symbol_thread, NULL);
    #endif
}

void audio_terminate()
{
    gpio_setPin(SPK_MUTE);          // Speaker muted
    #ifndef PLATFORM_MD9600
    gpio_clearPin(AUDIO_AMP_EN);    // Audio PA off
    #ifndef MDx_ENABLE_SWD
    gpio_clearPin(MIC_PWR);         // Mic preamp. off
    #endif
    #endif

    stm32pwm_terminate();
    stm32adc_terminate();
    #ifdef CONFIG_M17_CHIP_MIC
    stm32i2s_terminate();
    #endif
}

void audio_connect(const enum AudioSource source, const enum AudioSink sink)
{
    uint32_t path = PATH(source, sink);

    switch(path)
    {
        case PATH(SOURCE_MIC, SINK_SPK):
        case PATH(SOURCE_MIC, SINK_RTX):
        case PATH(SOURCE_MIC, SINK_MCU):
            #if !defined(PLATFORM_MD9600) && !defined(MDx_ENABLE_SWD)
            gpio_setPin(MIC_PWR);
            #endif
            break;

        case PATH(SOURCE_RTX, SINK_SPK):
            radio_enableAfOutput();
            break;

        // MD-UV380 uses HR_C6000 for MCU->SPK audio output. Switching between
        // incoming FM audio and DAC output is done automatically inside the IC.
        #if !defined(PLATFORM_MDUV3x0) && !defined(PLATFORM_DM1701)
        case PATH(SOURCE_MCU, SINK_SPK):
        #endif
        case PATH(SOURCE_MCU, SINK_RTX):
            gpio_setMode(BEEP_OUT, ALTERNATE | ALTERNATE_FUNC(2));
            break;

        default:
            break;
    }

    if(sink == SINK_SPK)
    {
        // Anti-pop: unmute speaker after 10ms from amp. power on
        #ifndef PLATFORM_MD9600
        gpio_setPin(AUDIO_AMP_EN);
        #endif
        sleepFor(0, 10);
        gpio_clearPin(SPK_MUTE);
    }
}

void audio_disconnect(const enum AudioSource source, const enum AudioSink sink)
{
    uint32_t path = PATH(source, sink);

    if(sink == SINK_SPK)
    {
        gpio_setPin(SPK_MUTE);
        #ifndef PLATFORM_MD9600
        gpio_clearPin(AUDIO_AMP_EN);
        #endif
    }

    switch(path)
    {
        case PATH(SOURCE_MIC, SINK_SPK):
        case PATH(SOURCE_MIC, SINK_RTX):
        case PATH(SOURCE_MIC, SINK_MCU):
            #if !defined(PLATFORM_MD9600) && !defined(MDx_ENABLE_SWD)
            gpio_clearPin(MIC_PWR);
            #endif
            break;

        case PATH(SOURCE_RTX, SINK_SPK):
            radio_disableAfOutput();
            break;

        #if !defined(PLATFORM_MDUV3x0) && !defined(PLATFORM_DM1701)
        case PATH(SOURCE_MCU, SINK_SPK):
        #endif
        case PATH(SOURCE_MCU, SINK_RTX):
            gpio_setMode(BEEP_OUT, INPUT);  // Set output to Hi-Z
            break;

        default:
            break;
    }
}

bool audio_checkPathCompatibility(const enum AudioSource p1Source,
                                  const enum AudioSink   p1Sink,
                                  const enum AudioSource p2Source,
                                  const enum AudioSink   p2Sink)

{
    uint8_t p1Index = (p1Source * 3) + p1Sink;
    uint8_t p2Index = (p2Source * 3) + p2Sink;

    return pathCompatibilityMatrix[p1Index][p2Index] == 1;
}
