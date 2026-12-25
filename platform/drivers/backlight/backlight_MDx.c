/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include <stdbool.h>
#include "interfaces/platform.h"
#include "peripherals/gpio.h"
#include "hwconfig.h"
#include "backlight.h"

#if (defined(PLATFORM_MDUV3x0) || defined(PLATFORM_DM1701)) \
    && defined(CONFIG_SCREEN_BRIGHTNESS)

/*
 * Hardware backlight dimming for MD-UV3x0 and DM-1701.
 *
 * The backlight control pin (PD8) is not connected to any timer output compare
 * channel. TIM1 is used only as a time base: its update event triggers DMA2
 * Stream 5 (channel 6), which writes the "set PD8" word to GPIOD->BSRR, and
 * its channel 1 compare event triggers DMA2 Stream 3 (channel 6), which writes
 * the "reset PD8" word. Both streams run in circular mode, so the PWM needs no
 * CPU time once started. Fully off and fully on are done by driving the pin as
 * a plain GPIO with the timer stopped.
 *
 * TIM1 is clocked at 168MHz: PSC = 655 and ARR = 255 give a PWM frequency of
 * 1.0kHz with 256 steps, the same as TIM8 on the MD-3x0. A first version ran
 * at 24kHz: there the shortest pulse was about 2us, and the backlight driver
 * stage stretches short pulses, so the lowest levels stayed far too bright.
 * At 1kHz the lowest level is a 47us pulse, like on the MD-3x0.
 *
 * The level is mapped to the duty cycle in the same way as on the MD-3x0
 * (TIM8, 0 - 255), so both radios get the same brightness for the same
 * setting: the lowest menu level (5) gives about 4.7%.
 */

#define BKLIGHT_TIM_PSC     655U
#define BKLIGHT_TIM_ARR     255U
#define BKLIGHT_PIN_NUM     8U

/*
 * The DMA cannot reach the CCM RAM, where .data and .bss live on this target:
 * keep the two BSRR words in the main SRAM. The section is not initialised,
 * the words are always written before the DMA is started.
 */
static volatile uint32_t __attribute__((section(".bss2"))) bsrrSet;
static volatile uint32_t __attribute__((section(".bss2"))) bsrrReset;

static void dma_setup(DMA_Stream_TypeDef *stream, volatile uint32_t *word)
{
    stream->CR = 0;
    while((stream->CR & DMA_SxCR_EN) != 0) ;

    stream->PAR  = (uint32_t) &(GPIOD->BSRR);
    stream->M0AR = (uint32_t) word;
    stream->NDTR = 1;
    stream->FCR  = 0;                       /* Direct mode                */
    stream->CR   = DMA_SxCR_CHSEL_2         /* Channel 6                  */
                 | DMA_SxCR_CHSEL_1
                 | DMA_SxCR_MSIZE_1         /* 32 bit memory reads        */
                 | DMA_SxCR_PSIZE_1         /* 32 bit peripheral writes   */
                 | DMA_SxCR_CIRC            /* Repeat forever             */
                 | DMA_SxCR_DIR_0           /* Memory to peripheral       */
                 | DMA_SxCR_EN;
}

static bool pwm_running()
{
    return (TIM1->CR1 & TIM_CR1_CEN) != 0;
}

static void pwm_start(uint32_t ccr)
{
    if(pwm_running())
    {
        /* Preloaded: takes effect at the next update, no glitch */
        TIM1->CCR1 = ccr;
        return;
    }

    bsrrSet   = (1U << BKLIGHT_PIN_NUM);
    bsrrReset = (1U << (BKLIGHT_PIN_NUM + 16));

    DMA2->LIFCR = DMA_LIFCR_CFEIF3  | DMA_LIFCR_CDMEIF3
                | DMA_LIFCR_CTEIF3  | DMA_LIFCR_CHTIF3
                | DMA_LIFCR_CTCIF3;
    DMA2->HIFCR = DMA_HIFCR_CFEIF5  | DMA_HIFCR_CDMEIF5
                | DMA_HIFCR_CTEIF5  | DMA_HIFCR_CHTIF5
                | DMA_HIFCR_CTCIF5;

    dma_setup(DMA2_Stream5, &bsrrSet);      /* TIM1_UP  */
    dma_setup(DMA2_Stream3, &bsrrReset);    /* TIM1_CH1 */

    TIM1->CR1   = TIM_CR1_ARPE;
    TIM1->PSC   = BKLIGHT_TIM_PSC;
    TIM1->ARR   = BKLIGHT_TIM_ARR;
    TIM1->CCMR1 = TIM_CCMR1_OC1PE;          /* Frozen mode, only the event */
    TIM1->CCER  = 0;                        /* No timer output pin         */
    TIM1->CCR1  = ccr;
    TIM1->CNT   = 0;
    TIM1->EGR   = TIM_EGR_UG;               /* Load preloaded registers    */
    TIM1->SR    = 0;
    TIM1->DIER  = TIM_DIER_UDE              /* Update -> set pin           */
                | TIM_DIER_CC1DE;           /* Compare -> reset pin        */

    gpio_setPin(LCD_BKLIGHT);               /* Period starts with pin high */
    TIM1->CR1  |= TIM_CR1_CEN;
}

static void pwm_stop()
{
    TIM1->CR1  &= ~TIM_CR1_CEN;
    TIM1->DIER  = 0;

    DMA2_Stream5->CR = 0;
    DMA2_Stream3->CR = 0;
    while((DMA2_Stream5->CR & DMA_SxCR_EN) != 0) ;
    while((DMA2_Stream3->CR & DMA_SxCR_EN) != 0) ;
}

void backlight_init()
{
    gpio_clearPin(LCD_BKLIGHT);
    gpio_setMode(LCD_BKLIGHT, OUTPUT);

    RCC->AHB1ENR |= RCC_AHB1ENR_DMA2EN;
    RCC->APB2ENR |= RCC_APB2ENR_TIM1EN;
    __DSB();
}

void backlight_terminate()
{
    pwm_stop();
    gpio_clearPin(LCD_BKLIGHT);

    RCC->APB2ENR &= ~RCC_APB2ENR_TIM1EN;
    __DSB();
}

/*
 * This function is defined in display.h
 */
void display_setBacklightLevel(uint8_t level)
{
    if(level == 0)
    {
        pwm_stop();
        gpio_clearPin(LCD_BKLIGHT);
        return;
    }

    if(level >= 100)
    {
        pwm_stop();
        gpio_setPin(LCD_BKLIGHT);
        return;
    }

    /* Same curve as the MD-3x0: level 0 - 100 to 0 - 255 */
    uint32_t pwmLevel = (2 * level) + (level * 55) / 100;
    if(pwmLevel < 1)
        pwmLevel = 1;

    pwm_start(pwmLevel);
}

#else /* PLATFORM_MDUV3x0 && CONFIG_SCREEN_BRIGHTNESS */

#if defined(PLATFORM_DM1701) && defined(CONFIG_SCREEN_BRIGHTNESS)

/*
 * Interrupt-based software PWM for backlight dimming on DM-1701.
 * On this family of devices the GPIO for backlight control is not connected to
 * any of the available timer compare output channels, thus making impossible to
 * implement an hardware-based PWM.
 * However, we provide a software-base backlight dimming for experimental purposes.
 */

/* Name of interrupt handler is mangled for C++ compatibility */
void _Z29TIM1_TRG_COM_TIM11_IRQHandlerv()
{
    if(TIM11->SR & TIM_SR_CC1IF)
    {
        gpio_clearPin(LCD_BKLIGHT); /* Clear pin on compare match */
    }

    if(TIM11->SR & TIM_SR_UIF)
    {
        gpio_setPin(LCD_BKLIGHT);   /* Set pin on counter reload */
    }

    TIM11->SR = 0;
}
#endif


void backlight_init()
{
    #if !defined(PLATFORM_MDUV3x0) && !defined(PLATFORM_DM1701)    /* MD-3x0 and MD-9600 */
    gpio_setMode(LCD_BKLIGHT, ALTERNATE | ALTERNATE_FUNC(3));

    /*
     * Configure TIM8 for backlight PWM: Fpwm = 1kHz with 8 bit of resolution.
     * APB2 freq. is 84MHz, but timer runs at twice this frequency.
     * Then: PSC = 655 to have Ftick = 256.097kHz
     * With ARR = 256, Fpwm is 1kHz;
     * Backlight pin is connected to TIM8 CR1.
     */
    RCC->APB2ENR |= RCC_APB2ENR_TIM8EN;
    __DSB();

    TIM8->ARR = 255;
    TIM8->PSC = 654;
    TIM8->CNT = 0;
    TIM8->CR1   |= TIM_CR1_ARPE;    /* LCD backlight is on PC6, TIM8-CH1 */
    TIM8->CCMR1 |= TIM_CCMR1_OC1M_2
                |  TIM_CCMR1_OC1M_1
                |  TIM_CCMR1_OC1PE;
    TIM8->CCER  |= TIM_CCER_CC1E;
    TIM8->BDTR  |= TIM_BDTR_MOE;
    TIM8->CCR1 = 0;
    TIM8->EGR  = TIM_EGR_UG;        /* Update registers */
    TIM8->CR1 |= TIM_CR1_CEN;       /* Start timer */
    #else
    gpio_setMode(LCD_BKLIGHT, OUTPUT);
    gpio_clearPin(LCD_BKLIGHT);

    #ifdef CONFIG_SCREEN_BRIGHTNESS
    /*
     * Configure TIM11 for backlight PWM: Fpwm = 256Hz, 8 bit of resolution.
     * APB2 freq. is 84MHz but timer runs at twice this frequency, then:
     * PSC = 2564 to have Ftick = 65.52kHz
     * With ARR = 256, Fpwm is 256Hz;
     */
    RCC->APB2ENR |= RCC_APB2ENR_TIM11EN;
    __DSB();

    TIM11->ARR = 255;
    TIM11->PSC = 2563;
    TIM11->CNT = 0;
    TIM11->CR1   |= TIM_CR1_ARPE;
    TIM11->CCMR1 |= TIM_CCMR1_OC1M_2
                 |  TIM_CCMR1_OC1M_1
                 |  TIM_CCMR1_OC1PE;
    TIM11->CCER  |= TIM_CCER_CC1E;
    TIM11->CCR1 = 0;
    TIM11->EGR  = TIM_EGR_UG;        /* Update registers            */
    TIM11->SR   = 0;                 /* Clear interrupt flags       */
    TIM11->DIER = TIM_DIER_CC1IE     /* Interrupt on compare match  */
                | TIM_DIER_UIE;      /* Interrupt on counter reload */
    TIM11->CR1 |= TIM_CR1_CEN;       /* Start timer                 */

    NVIC_ClearPendingIRQ(TIM1_TRG_COM_TIM11_IRQn);
    NVIC_SetPriority(TIM1_TRG_COM_TIM11_IRQn,15);
    NVIC_EnableIRQ(TIM1_TRG_COM_TIM11_IRQn);
    #endif
    #endif
}

void backlight_terminate()
{
    /* Shut down backlight */
    gpio_setMode(LCD_BKLIGHT, OUTPUT);
    gpio_clearPin(LCD_BKLIGHT);

    /* Shut down timer */
    RCC->APB2ENR &= ~RCC_APB2ENR_TIM8EN;
    RCC->APB2ENR &= ~RCC_APB2ENR_TIM11EN;
    __DSB();
}

/*
 * This function is defined in display.h
 */
void display_setBacklightLevel(uint8_t level)
{
    if(level > 100)
        level = 100;

    uint8_t pwmLevel = (2 * level) + (level * 55)/100;    // Convert value to 0 - 255

    #if !defined(PLATFORM_MDUV3x0) && !defined(PLATFORM_DM1701)
    TIM8->CCR1 = pwmLevel;
    #else
    /*
     * If CCR1 value is zero, a waveform with 99% duty cycle is generated: to
     * avoid this the PWM is cut off when backlight level is 1.
     */
    if(pwmLevel > 1)
    {
        #ifdef CONFIG_SCREEN_BRIGHTNESS
        TIM11->CCR1 = pwmLevel;
        TIM11->CR1 |= TIM_CR1_CEN;
        #else
        gpio_setPin(LCD_BKLIGHT);
        #endif
    }
    else
    {
        TIM11->CR1 &= ~TIM_CR1_CEN;
        gpio_clearPin(LCD_BKLIGHT);
    }
    #endif
}

#endif /* PLATFORM_MDUV3x0 && CONFIG_SCREEN_BRIGHTNESS */
