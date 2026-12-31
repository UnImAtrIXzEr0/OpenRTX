/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "hwconfig.h"
#include <pthread.h>
#include "core/usb_test.h"
#include "core/usb_sms.h"
#include "core/ui.h"
#include "core/state.h"
#include "core/threads.h"
#include "core/graphics.h"
#include "interfaces/platform.h"
#include "interfaces/delays.h"
#include "interfaces/radio.h"
#include "core/event.h"
#include "rtx/rtx.h"
#include <string.h>
#include "core/utils.h"
#include "core/input.h"
#include "core/backup.h"
#include "core/gps.h"
#include "core/voicePrompts.h"
#include "core/messages.h"
#include "core/lastheard.h"
#include "protocols/M17/MessageSource.h"
#include "core/beeps.h"
#include "core/dtmf.h"

#if defined(PLATFORM_TTWRPLUS)
#include "pmu.h"
#endif

/* Mutex for concurrent access to RTX state variable */
pthread_mutex_t rtx_mutex;

/*
 * The UI thread has written the Last Heard log and the inbox, before a transfer
 * or the end of the power supply.
 */
static volatile bool logsWritten = false;

/**
 * \internal Wait until the UI thread has written what it still held and leaves
 * the external flash alone, at most two seconds: the radio has to go off.
 */
static void waitLogsWritten()
{
    for(int i = 0; (i < 200) && (logsWritten == false); i++)
        sleepFor(0, 10);
}

/**
 * \internal M17 by the baseband chip's modem, and its microphone by the chip.
 */
static bool useM17Chip()
{
    #ifdef CONFIG_M17_CHIP_MODEM
    return usbTest_m17Chip(settings_m17Chip(&state.settings));
    #else
    return false;
    #endif
}

static bool useM17ChipMic()
{
    #ifdef CONFIG_M17_CHIP_MIC
    return useM17Chip() && usbTest_m17ChipMic(!state.settings.m17AdcMic);
    #else
    return false;
    #endif
}

/**
 * \internal Settings that are part of the RTX configuration were changed
 * without the UI, by a host tool. A transmission in progress is left alone, the
 * change follows after it.
 */
static bool rtxSettingsChanged(const rtxStatus_t *cfg)
{
    if(rtx_getStatus()->opStatus == TX)
        return false;

    return (cfg->canRxEn != (state.settings.m17_can_rx != 0))
        || (cfg->m17Chip != useM17Chip())
        || (cfg->m17ChipMic != useM17ChipMic())
        || (strncmp(cfg->source_address, state.settings.callsign,
                    sizeof(cfg->source_address)) != 0);
}

/**
 * \internal Thread managing user input and UI
 */
void *ui_threadFunc(void *arg)
{
    (void) arg;

    kbd_msg_t   kbd_msg;
    rtxStatus_t rtx_cfg = { 0 };
    bool        sync_rtx = true;
    long long   time     = 0;

    #if defined(CONFIG_MESSAGES)
    messages_init();
    #endif

    #if defined(CONFIG_M17_SMS)
    messages_registerSource(&m17_sms_src);
    #endif

    // Load initial state and update the UI
    pthread_mutex_lock(&state_mutex);
    ui_restoreChannel();
    ui_saveState();
    pthread_mutex_unlock(&state_mutex);
    ui_updateGUI();

    // Keep the splash screen for one second  before rendering the new UI screen
    sleepFor(1u, 0u);
    gfx_render();

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        bool keyEvent = input_scanKeyboard(&kbd_msg);
        if(keyEvent)
        {
            ui_pushEvent(EVENT_KBD, kbd_msg.value);
        }

        pthread_mutex_lock(&state_mutex);   // Lock r/w access to radio state
        ui_updateFSM(&sync_rtx);            // Update UI FSM
        #if defined(CONFIG_USB_TEST)
        // Values of a host tool in test mode, any key stops its transmission.
        // Only a new press counts: releasing or holding the ENTER that
        // confirmed the test mode must not stop the first transmission.
        bool keyPressed = keyEvent && (kbd_msg.keys != 0)
                       && (kbd_msg.long_press == 0);
        if(usbTest_uiTask(keyPressed))
            sync_rtx = true;
        #else
        (void) keyEvent;
        #endif
        #if defined(CONFIG_DTMF)
        if(dtmf_task(platform_getPttStatus(), time))
            sync_rtx = true;
        #endif
        // A host tool can change settings of the RTX configuration as well
        if(rtxSettingsChanged(&rtx_cfg))
            sync_rtx = true;
        ui_saveState();                     // Save local state copy
        #if defined(CONFIG_MESSAGES)
        messages_setTime(state.time);       // Time stamp of new messages
        #endif
        #if defined(CONFIG_USB_SMS)
        usbSms_uiTask();                    // M17 SMS sent by a host tool
        #endif
        pthread_mutex_unlock(&state_mutex); // Unlock r/w access to radio state

        vp_tick();                           // continue playing voice prompts in progress if any.

        // The radio restarts after a flash transfer: write the logs once before
        // it and not again, a restore must not get older data on top.
        bool running = (state.devStatus != DATATRANSFER);
        #if defined(CONFIG_EFLASH_BACKUP)
        if((running == false) && (logsWritten == false))
        {
            #if defined(CONFIG_M17)
            lastheard_terminate();
            #endif
            #if defined(CONFIG_MESSAGES)
            messages_terminate();
            #endif
            logsWritten = true;
        }
        #endif

        #if defined(CONFIG_MESSAGES)
        if(running && (messages_task(state.channel.mode) > 0))
            vp_beep(BEEP_NEW_MESSAGE, LONG_BEEP);
        #else
        (void) running;
        #endif

        // If synchronization needed take mutex and update RTX configuration
        if(sync_rtx)
        {
            pthread_mutex_lock(&rtx_mutex);
            rtx_cfg.opMode      = state.channel.mode;
            rtx_cfg.bandwidth   = state.channel.bandwidth;
            rtx_cfg.rxFrequency = state.channel.rx_frequency;
            rtx_cfg.txFrequency = state.channel.tx_frequency;
            // Reverse: listen on the TX frequency, transmit on the RX one
            if(state.reverse)
            {
                rtx_cfg.rxFrequency = state.channel.tx_frequency;
                rtx_cfg.txFrequency = state.channel.rx_frequency;
            }
            rtx_cfg.txPower     = state.channel.power;
            rtx_cfg.sqlLevel    = state.channel.sqlLevel;
            rtx_cfg.rxToneEn    = state.channel.fm.rxToneEn;
            rtx_cfg.rxTone      = ctcss_tone[state.channel.fm.rxTone];
            rtx_cfg.txToneEn    = state.channel.fm.txToneEn;
            rtx_cfg.txTone      = ctcss_tone[state.channel.fm.txTone];
            rtx_cfg.toneEn      = state.tone_enabled;
            rtx_cfg.testSignal  = state.testSignal;
            #if defined(CONFIG_DTMF)
            dtmf_getTones(&rtx_cfg.dtmfLow, &rtx_cfg.dtmfHigh);
            #endif

            // Monitor: squelch and CTCSS decode open while it is active
            if(state.monitor)
            {
                rtx_cfg.sqlLevel = 0;
                rtx_cfg.rxToneEn = 0;
            }

            // Hard channel TX lockout: rx-only channels and a reached
            // transmit time limit block all transmission, ending one in
            // progress.
            // PTT gate: additionally blocked when the UI is outside VFO/MEM screens.
            rtx_cfg.txDisable  = state.channel.rx_only || state.txTimeout;
            rtx_cfg.pttDisable = rtx_cfg.txDisable || state.pttDisable;

            // Copy new M17 CAN, source and destination addresses
            rtx_cfg.m17_can = state.channel.m17_can;
            rtx_cfg.canRxEn = state.settings.m17_can_rx;
            rtx_cfg.m17Chip = useM17Chip();
            rtx_cfg.m17ChipMic = useM17ChipMic();
            strncpy(rtx_cfg.source_address,      state.settings.callsign, 10);
            strncpy(rtx_cfg.destination_address, state.channel.m17_dest, 10);

            pthread_mutex_unlock(&rtx_mutex);

            rtx_configure(&rtx_cfg);
            sync_rtx = false;
        }

        // Update UI and render on screen, if necessary
        if(ui_updateGUI() == true)
        {
            gfx_render();
        }

        // 40Hz update rate for keyboard and UI
        time += 25;
        sleepUntil(time);
    }

    ui_terminate();
    gfx_terminate();

    #if defined(CONFIG_M17)
    lastheard_terminate();
    #endif

    #if defined(CONFIG_MESSAGES)
    messages_terminate();
    #endif

    logsWritten = true;

    return NULL;
}

/**
 * \internal Thread managing the device and update the global state variable.
 */
void *main_thread(void *arg)
{
    (void) arg;

    long long time = 0;

    #if defined(CONFIG_GPS)
    const struct gpsDevice *gps = platform_initGps();
    if(gps != NULL)
        state.gpsDetected = true;
    #endif

    while(state.devStatus != SHUTDOWN)
    {
        time = getTick();

        #if defined(PLATFORM_TTWRPLUS)
        pmu_handleIRQ();
        #endif

        // Check if power off is requested
        pthread_mutex_lock(&state_mutex);
        if(platform_pwrButtonStatus() == false)
            state.devStatus = SHUTDOWN;
        pthread_mutex_unlock(&state_mutex);

        // Run GPS task
        #if defined(CONFIG_GPS)
        gps_task(gps);
        #endif

        // Run state update task
        state_task();

        #if defined(CONFIG_EFLASH_BACKUP)
        // Backup or restore can also be started by a host tool over USB
        if((state.backup_eflash == false) && (state.restore_eflash == false))
            eflash_pollUsbCommand();

        #if defined(CONFIG_USB_TEST)
        // Time limits and stop conditions of the test mode
        usbTest_mainTask();
        #endif

        #if defined(BOOTLOADER_ENTRY)
        // Switch to the TYT bootloader once confirmed on the radio
        eflash_bootloaderTask();
        #endif

        // Flash backup or restore requested from the menu or over USB: the RTX thread
        // has stopped, run the transfer and restart the radio afterwards so
        // that a restored codeplug and settings are loaded.
        if(state.backup_eflash || state.restore_eflash)
        {
            // Changes made since a request over USB, or before one from the menu
            state_saveNow();
            waitLogsWritten();

            if(state.restore_eflash)
                eflash_restore();
            else
                eflash_dump();

            NVIC_SystemReset();
        }
        #endif

        // Run this loop once every 5ms
        time += 5;
        sleepUntil(time);
    }

    // The power goes off after this thread has ended
    waitLogsWritten();

    return NULL;
}

/**
 * \internal Thread for RTX management.
 */
void *rtx_threadFunc(void *arg)
{
    (void) arg;

    rtx_init(&rtx_mutex);

    while(state.devStatus == RUNNING)
    {
        rtx_task();
    }

    rtx_terminate();

    return NULL;
}

/**
 * \internal This function creates all the system tasks and mutexes.
 */
void create_threads()
{
    // Create RTX state mutex
    pthread_mutex_init(&rtx_mutex, NULL);

    // Create rtx radio thread
    pthread_attr_t rtx_attr;
    pthread_attr_init(&rtx_attr);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&rtx_attr, RTX_THREAD_STKSIZE);
    #else
    void *rtx_thread_stack = malloc(RTX_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&rtx_attr, rtx_thread_stack, RTX_THREAD_STKSIZE);
    #endif

    #ifdef _MIOSIX
    // Max priority for RTX thread when running with miosix rtos
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&rtx_attr, &param);
    #endif

    pthread_t rtx_thread;
    pthread_create(&rtx_thread, &rtx_attr, rtx_threadFunc, NULL);

    // Create UI thread
    pthread_attr_t ui_attr;
    pthread_attr_init(&ui_attr);

    #ifndef __ZEPHYR__
    pthread_attr_setstacksize(&ui_attr, UI_THREAD_STKSIZE);
    #else
    void *ui_thread_stack = malloc(UI_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&ui_attr, ui_thread_stack, UI_THREAD_STKSIZE);
    #endif

    pthread_t ui_thread;
    pthread_create(&ui_thread, &ui_attr, ui_threadFunc, NULL);
}
