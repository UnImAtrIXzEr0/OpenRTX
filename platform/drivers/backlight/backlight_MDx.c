/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "peripherals/gpio.h"
#include "hwconfig.h"
#include "backlight.h"

#if (defined(PLATFORM_MDUV3x0) || defined(PLATFORM_DM1701)) \
    && defined(CONFIG_SCREEN_BRIGHTNESS)

#if defined(CONFIG_GPS_STM32_USART3)
#error "Backlight dimming on MD-UV3x0/DM-1701 needs USART3, which is assigned to the GPS"
#endif

/*
 * Hardware backlight dimming for MD-UV3x0.
 *
 * The backlight control pin (PD8) is not connected to any timer output compare
 * channel, but its alternate function 7 is the TX line of USART3. The USART is
 * used as a PWM generator: one 9-bit word is sent over and over by DMA1
 * Stream 3 (channel 4, USART3_TX) in circular mode, with no CPU involvement.
 *
 * Every frame is 11 bits long: a start bit (low), nine data bits sent LSB
 * first and a stop bit (high). Setting the (k - 1) most significant data bits
 * gives a single high pulse of k bits right before the next start bit, that
 * is a duty cycle of k/11 with k = 1 ... 10. Fully off and fully on are done
 * by driving the pin as a plain GPIO with the USART stopped.
 *
 * USART3 is clocked by APB1 (42MHz): BRR = 159 gives 264.15kbit/s, that is a
 * PWM frequency of 24.01kHz. This is above the audio band, unlike the 256Hz
 * software PWM used before, which was heard as a continuous tone. It is also
 * three times the 8kHz audio sample rate within 14Hz, so any ripple reaching
 * the microphone ADC folds down to a few hertz instead of an audible tone.
 */

#define BKLIGHT_USART_BRR   159U
#define BKLIGHT_PWM_STEPS   11U

/*
 * The DMA cannot reach the CCM RAM, where .data and .bss live on this target:
 * keep the PWM word in the main SRAM. The section is not initialised, the word
 * is always written before the DMA is started.
 */
static volatile uint16_t __attribute__((section(".bss2"))) pwmWord;

static void pwm_start()
{
    if((USART3->CR1 & USART_CR1_UE) != 0)
        return;

    DMA1_Stream3->CR = 0;
    while((DMA1_Stream3->CR & DMA_SxCR_EN) != 0) ;

    DMA1->LIFCR = DMA_LIFCR_CFEIF3  | DMA_LIFCR_CDMEIF3
                | DMA_LIFCR_CTEIF3  | DMA_LIFCR_CHTIF3
                | DMA_LIFCR_CTCIF3;

    DMA1_Stream3->PAR  = (uint32_t) &(USART3->DR);
    DMA1_Stream3->M0AR = (uint32_t) &pwmWord;
    DMA1_Stream3->NDTR = 1;
    DMA1_Stream3->FCR  = 0;                 /* Direct mode                */
    DMA1_Stream3->CR   = DMA_SxCR_CHSEL_2   /* Channel 4: USART3_TX       */
                       | DMA_SxCR_MSIZE_0   /* 16 bit memory reads        */
                       | DMA_SxCR_PSIZE_0   /* 16 bit peripheral writes   */
                       | DMA_SxCR_CIRC      /* Repeat forever             */
                       | DMA_SxCR_DIR_0     /* Memory to peripheral       */
                       | DMA_SxCR_EN;

    USART3->BRR = BKLIGHT_USART_BRR;
    USART3->CR2 = 0;                        /* One stop bit               */
    USART3->CR3 = USART_CR3_DMAT;           /* TX requests go to the DMA  */
    USART3->CR1 = USART_CR1_UE              /* 9 data bits, no parity     */
                | USART_CR1_M
                | USART_CR1_TE;

    gpio_setMode(LCD_BKLIGHT, ALTERNATE | ALTERNATE_FUNC(7));
}

static void pwm_stop()
{
    /* Hand the pin back to the GPIO first, its level has already been set */
    gpio_setMode(LCD_BKLIGHT, OUTPUT);

    USART3->CR1 = 0;
    USART3->CR3 = 0;
    DMA1_Stream3->CR = 0;
}

void backlight_init()
{
    gpio_clearPin(LCD_BKLIGHT);
    gpio_setMode(LCD_BKLIGHT, OUTPUT);

    RCC->AHB1ENR |= RCC_AHB1ENR_DMA1EN;
    RCC->APB1ENR |= RCC_APB1ENR_USART3EN;
    __DSB();
}

void backlight_terminate()
{
    gpio_clearPin(LCD_BKLIGHT);
    pwm_stop();

    RCC->APB1ENR &= ~RCC_APB1ENR_USART3EN;
    __DSB();
}

/*
 * This function is defined in display.h
 */
void display_setBacklightLevel(uint8_t level)
{
    if(level == 0)
    {
        gpio_clearPin(LCD_BKLIGHT);
        pwm_stop();
        return;
    }

    if(level >= 100)
    {
        gpio_setPin(LCD_BKLIGHT);
        pwm_stop();
        return;
    }

    /* Number of high bits per frame, 1 to 10 */
    uint32_t high = ((level * BKLIGHT_PWM_STEPS) + 50) / 100;
    if(high < 1)
        high = 1;
    if(high > BKLIGHT_PWM_STEPS - 1)
        high = BKLIGHT_PWM_STEPS - 1;

    pwmWord = (0x1FFU << (BKLIGHT_PWM_STEPS - 1 - high)) & 0x1FFU;
    pwm_start();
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
