/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "core/audio_stream.h"
#include "core/audio_codec.h"
#include <pthread.h>
#include "core/threads.h"
#include "core/state.h"
// codec2 system library has a weird include prefix
#if defined(PLATFORM_LINUX)
#include <codec2/codec2.h>
#else
#include "codec2.h"
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <math.h>
#include "core/dsp.h"
#include "core/utils.h"
#include "hwconfig.h"
#include "core/usb_test.h"
#ifdef CONFIG_C5000_SPEAKER
#include "drivers/audio/C5000_speaker.h"
#endif

#define BUF_SIZE 4
#define CODEC2_FRAME_SAMPLES 160 /* Samples per codec2 3200-mode frame */
#define DMA_BUF_SAMPLES (CODEC2_FRAME_SAMPLES * 2) /* Double-buffered DMA */
/* Strong mic overdrive: twice full scale (+6 dBFS) before the soft limiter */
#define OVERDRIVE_LEVEL 65534.0f

#ifndef CONFIG_MIC_GAIN
#define CONFIG_MIC_GAIN 1
#endif

#ifndef CONFIG_MIC_OVERSAMPLE
#define CONFIG_MIC_OVERSAMPLE 1
#endif

static pathId audioPath;
static uint8_t decodeGain;

static uint8_t initCnt = 0;
static bool running;

static bool reqStop;
static pthread_t codecThread;
static pthread_attr_t codecAttr;
static pthread_mutex_t data_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t init_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wakeup_cond = PTHREAD_COND_INITIALIZER;

static uint8_t readPos;
static uint8_t writePos;
static uint8_t numElements;
static uint32_t droppedFrames;
static uint32_t encodedFrames;
static uint32_t clippedFrames;
static uint32_t overdrivenFrames;
static uint32_t underruns;
static uint64_t dataBuffer[BUF_SIZE];
/*
 * Mic and received speech processing. The settings are written by the UI or
 * RTX thread and picked up by the codec thread at the start of a frame: a
 * change of cfgVersion tells it to set up its filters again.
 */
static volatile float micGain = CONFIG_MIC_GAIN;
static volatile float micSourceGain = 1.0f;
static volatile bool micFilter = false;
static volatile int8_t micBass = 0;
static volatile int8_t micTreble = 0;
static volatile float rxGain = 1.0f;
static volatile int8_t rxBass = 0;
static volatile int8_t rxTreble = 0;
static volatile uint8_t cfgVersion = 0;
static volatile int8_t micLevelDb = -90;
static bool decodeRxConfig;

static void *encodeFunc(void *arg);
static void *decodeFunc(void *arg);
static bool startThread(const pathId path, void *(*func)(void *),
                        const uint8_t gain);
static void stopThread();
static void detachThread();

#ifdef CONFIG_CODEC_KEEP_THREAD
/*
 * One codec thread, created by the first codec_init() and never ended, runs
 * the encode and decode functions one after the other. A new thread for every
 * voice stream means a new stack of 16kB from the heap: small blocks allocated
 * in between land in the gap left by the previous one, the stack does not fit
 * there anymore and the heap grows by another 16kB.
 */
static pthread_mutex_t jobMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t jobCond = PTHREAD_COND_INITIALIZER;
static void *(*job)(void *) = NULL; // Function to run, NULL once it returned
static bool threadUp = false;

static void *codecLoop(void *arg)
{
    (void)arg;

    pthread_mutex_lock(&jobMutex);
    while (true) {
        while (job == NULL)
            pthread_cond_wait(&jobCond, &jobMutex);

        void *(*func)(void *) = job;
        pthread_mutex_unlock(&jobMutex);
        func(&audioPath);
        pthread_mutex_lock(&jobMutex);

        job = NULL;
        pthread_cond_broadcast(&jobCond);
    }

    return NULL;
}

/**
 * \internal
 * Wait until the codec thread has nothing to do. The caller either asked the
 * current function to stop or knows that it is about to return.
 */
static void waitJobDone()
{
    pthread_mutex_lock(&jobMutex);
    while (job != NULL)
        pthread_cond_wait(&jobCond, &jobMutex);
    pthread_mutex_unlock(&jobMutex);
}

/**
 * \internal
 * Create the codec thread, if not done already. To be called with init_mutex
 * locked.
 *
 * @return true if the thread is there.
 */
static bool createThread()
{
    if (threadUp)
        return true;

    pthread_attr_init(&codecAttr);
    pthread_attr_setdetachstate(&codecAttr, PTHREAD_CREATE_DETACHED);
#if defined(_MIOSIX)
    pthread_attr_setstacksize(&codecAttr, CODEC2_THREAD_STKSIZE);

    // Maximum priority, the same as the RTX thread
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&codecAttr, &param);
#endif

    threadUp = (pthread_create(&codecThread, &codecAttr, codecLoop, NULL) == 0);
    return threadUp;
}
#endif

void codec_init()
{
    pthread_mutex_lock(&init_mutex);
    initCnt += 1;
#ifdef CONFIG_CODEC_KEEP_THREAD
    // At power-on, before anything else can split the heap
    createThread();
#endif
    pthread_mutex_unlock(&init_mutex);

    if (initCnt > 0)
        return;

    running = false;
    readPos = 0;
    writePos = 0;
    numElements = 0;
}

void codec_terminate()
{
    pthread_mutex_lock(&init_mutex);
    initCnt -= 1;
    pthread_mutex_unlock(&init_mutex);

    if (initCnt > 0)
        return;

    if (running)
        stopThread();
}

bool codec_startEncode(const pathId path)
{
    return startThread(path, encodeFunc, 1);
}

bool codec_startDecode(const pathId path, const uint8_t gain,
                       const bool rxConfig)
{
    decodeRxConfig = rxConfig;
    return startThread(path, decodeFunc, gain);
}

void codec_stop(const pathId path)
{
    if (running == false)
        return;

    if (audioPath != path)
        return;

    stopThread();
}

bool codec_running()
{
    return running;
}

uint32_t codec_encodedFrames()
{
    return encodedFrames;
}

uint32_t codec_droppedFrames()
{
    return droppedFrames;
}

static float dbToLinear(const float db)
{
    return powf(10.0f, db / 20.0f);
}

void codec_setMicConfig(const int8_t gainDb, const bool filter,
                        const int8_t bassDb, const int8_t trebleDb)
{
    micGain = (gainDb <= 0) ? (float)CONFIG_MIC_GAIN : dbToLinear(gainDb);
    micFilter = filter;
    micBass = bassDb;
    micTreble = trebleDb;
    cfgVersion += 1;
}

void codec_setMicSourceLevel(const int8_t levelDb)
{
    micSourceGain = dbToLinear(-levelDb);
}

void codec_setRxConfig(const int8_t levelDb, const int8_t bassDb,
                       const int8_t trebleDb)
{
    rxGain = dbToLinear(levelDb);
    rxBass = bassDb;
    rxTreble = trebleDb;
    cfgVersion += 1;
}

int8_t codec_micLevelDb()
{
    return micLevelDb;
}

int8_t codec_micGainDefaultDb()
{
    return (int8_t)lrintf(20.0f * log10f((float)CONFIG_MIC_GAIN));
}

uint32_t codec_clippedFrames()
{
    return clippedFrames;
}

uint32_t codec_overdrivenFrames()
{
    return overdrivenFrames;
}

uint32_t codec_underruns()
{
    return underruns;
}

bool codec_queueEmpty(const pathId path)
{
    if ((running == false) || (audioPath != path))
        return true;

    return numElements == 0;
}

int codec_popFrame(uint8_t *frame, const bool blocking)
{
    if (running == false)
        return -EPERM;

    uint64_t element;

    // No data available and non-blocking call: just return false.
    if ((numElements == 0) && (blocking == false))
        return -EAGAIN;

    // Blocking call: wait until some data is pushed
    pthread_mutex_lock(&data_mutex);
    while (numElements == 0) {
        // The encoder gave up, e.g. its microphone stream stopped
        if (running == false) {
            pthread_mutex_unlock(&data_mutex);
            return -EPERM;
        }

        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }

    element = dataBuffer[readPos];
    readPos = (readPos + 1) % BUF_SIZE;
    numElements -= 1;
    pthread_mutex_unlock(&data_mutex);

    // Do memcpy after mutex unlock to reduce execution time spent inside the
    // critical section
    memcpy(frame, &element, 8);

    return 0;
}

int codec_pushFrame(const uint8_t *frame, const bool blocking)
{
    if (running == false)
        return -EPERM;

    // Copy data to a temporary variable before mutex lock to reduce execution
    // time spent inside the critical section
    uint64_t element;
    memcpy(&element, frame, 8);

    // No space available and non-blocking call: return
    if ((numElements >= BUF_SIZE) && (blocking == false)) {
        droppedFrames += 1;
        return -EAGAIN;
    }

    // Blocking call: wait until there is some free space
    pthread_mutex_lock(&data_mutex);
    while (numElements >= BUF_SIZE) {
        pthread_cond_wait(&wakeup_cond, &data_mutex);
    }

    // There is free space, push data into the queue
    dataBuffer[writePos] = element;
    writePos = (writePos + 1) % BUF_SIZE;
    numElements += 1;

    pthread_mutex_unlock(&data_mutex);
    return 0;
}

static void *encodeFunc(void *arg)
{
    streamId iStream;
    pathId iPath = *((pathId *)arg);
    struct CODEC2 *codec2;
    struct dcBlock dcBlock;
    struct micFilter voiceFilter;
    struct audioEq eq;
    uint8_t eqVersion;

#if CONFIG_MIC_OVERSAMPLE > 1
    // Decimate through a low pass filter, so mic audio above 4 kHz does not
    // fold into the band. Set up first: the exit path terminates it.
    struct lowPassDecimator lowPass;
    if (dsp_lowPassInit(&lowPass, CONFIG_MIC_OVERSAMPLE) < 0)
        goto exit;
#endif

    // Allocate on the heap, as the stack isn't big enough for oversampling
    // above 2 or so.
    stream_sample_t *adcBuf = malloc(DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE
                                     * sizeof(stream_sample_t));
    if (adcBuf == NULL)
        goto exit_free;

    iStream = audioStream_start(iPath, adcBuf,
                                DMA_BUF_SAMPLES * CONFIG_MIC_OVERSAMPLE,
                                8000 * CONFIG_MIC_OVERSAMPLE,
                                STREAM_INPUT | BUF_CIRC_DOUBLE);
    if (iStream < 0)
        goto exit_free;

    dsp_resetState(dcBlock);
    dsp_resetState(voiceFilter);
    eqVersion = cfgVersion;
    dsp_eqInit(&eq, micBass, micTreble);
    codec2 = codec2_create(CODEC2_MODE_3200);

    while (reqStop == false) {
        // Invalid audio path, quit
        if (audioPath_getStatus(iPath) != PATH_OPEN)
            break;

        dataBlock_t audio = inputStream_getData(iStream);
        if (audio.data == NULL || audio.len == 0)
            break;

        // Each inputStream_getData call returns exactly
        // CODEC2_FRAME_SAMPLES * CONFIG_MIC_OVERSAMPLE raw samples
        // (one half of the double-buffered DMA transfer).  Decimate
        // by CONFIG_MIC_OVERSAMPLE.
        size_t outIdx = 0;
        bool clipped = false;
        bool overdriven = false;
        int16_t peak = 0;
        const float gain = micGain * micSourceGain;
        const bool filter = micFilter;
        if (eqVersion != cfgVersion) {
            eqVersion = cfgVersion;
            dsp_eqInit(&eq, micBass, micTreble);
        }
        for (size_t i = 0; i < audio.len; i++) {
            int16_t sample = audio.data[i];

#if CONFIG_MIC_OVERSAMPLE > 1
            if (!dsp_lowPassDecimate(&lowPass, &sample))
                continue;
#endif

            usbTest_micSample(sample);
            sample = dsp_dcBlockFilter(&dcBlock, sample);
            if (filter)
                sample = dsp_micFilter(&voiceFilter, sample);
            // Soft limiter instead of hard clipping before Codec2: a frame
            // counts as clipped when the limiter had to act
            float level = dsp_eqProcess(&eq, (float)sample) * gain;
            if (fabsf(level) > OVERDRIVE_LEVEL)
                overdriven = true;
            sample = dsp_softLimit(level, &clipped);

            int16_t mag = (sample < 0) ?
                              ((sample == INT16_MIN) ? INT16_MAX : -sample) :
                              sample;
            if (mag > peak)
                peak = mag;

            audio.data[outIdx++] = sample;
        }

        if (clipped)
            clippedFrames += 1;
        if (overdriven)
            overdrivenFrames += 1;

        // Peak of this frame, for the mic level bar
        float db = (peak > 0) ? 20.0f * log10f((float)peak / 32767.0f) : -90.0f;
        micLevelDb = (int8_t)((db < -90.0f) ? -90.0f : db);

        // CODEC2 encodes 160 speech samples (20 ms), into 8 bytes: here we
        // write the new encoded data into a buffer of 16 bytes, writing the
        // first half and then the second one, sequentially.
        // Data ready flag is rised once all the 16 bytes contain new data.
        uint64_t frame = 0;
        codec2_encode(codec2, ((uint8_t *)&frame), audio.data);
        encodedFrames += 1;

        pthread_mutex_lock(&data_mutex);

        // If buffer is full erase the oldest frame
        if (numElements >= BUF_SIZE) {
            readPos = (readPos + 1) % BUF_SIZE;
            droppedFrames += 1;
        }

        dataBuffer[writePos] = frame;
        writePos = (writePos + 1) % BUF_SIZE;

        if (numElements == 0)
            pthread_cond_signal(&wakeup_cond);

        if (numElements < BUF_SIZE)
            numElements += 1;

        pthread_mutex_unlock(&data_mutex);
    }

    audioStream_terminate(iStream);
    codec2_destroy(codec2);

exit_free:
    free(adcBuf);
#if CONFIG_MIC_OVERSAMPLE > 1
    dsp_lowPassTerminate(&lowPass);
exit:
#endif

    // In case thread terminates due to invalid path or stream error, detach it
    // to ensure that its memory gets freed by the OS.
    if (reqStop == false)
        detachThread();

    micLevelDb = -90;

    // Wake up a thread waiting for a frame that will never come
    pthread_mutex_lock(&data_mutex);
    running = false;
    pthread_cond_broadcast(&wakeup_cond);
    pthread_mutex_unlock(&data_mutex);
    return NULL;
}

#ifdef CONFIG_SW_VOLUME
/**
 * Apply the volume knob to a block of decoded audio. The gain follows the square
 * of the position, half way being -12dB, and slides to a new value over the
 * block, so that turning the knob makes no steps.
 */
static void applyVolume(stream_sample_t *audio, float *gain)
{
    const float pos = (float)state.volume / 255.0f;
    const float step = ((pos * pos) - *gain) / CODEC2_FRAME_SAMPLES;

    for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++) {
        *gain += step;
        audio[i] = (stream_sample_t)lrintf((float)audio[i] * *gain);
    }
}
#endif

static void *decodeFunc(void *arg)
{
    streamId oStream;
    pathId oPath = *((pathId *)arg);
    int16_t audioBuf[DMA_BUF_SAMPLES];
    struct CODEC2 *codec2;
    struct audioEq eq;
    uint8_t eqVersion = cfgVersion;
    const bool rxConfig = decodeRxConfig;

    dsp_eqInit(&eq, rxBass, rxTreble);

    // Open output stream
    memset(audioBuf, 0x00, DMA_BUF_SAMPLES * sizeof(stream_sample_t));
    oStream = audioStream_start(oPath, audioBuf, DMA_BUF_SAMPLES, 8000,
                                STREAM_OUTPUT | BUF_CIRC_DOUBLE);
    if (oStream < 0) {
        detachThread();
        running = false;
        return NULL;
    }

    codec2 = codec2_create(CODEC2_MODE_3200);

    // Ensure that thread start is correctly synchronized with the output
    // stream to avoid having the decode function writing in a memory area
    // being read at the same time by the output stream system causing cracking
    // noises at speaker output. Behaviour observed on both Module17 and MD-UV380
    outputStream_sync(oStream, false);

    /*
     * Received frames come in pairs every 40ms, at the end of the demodulator
     * block that completed them, while frames are taken out on the 20ms grid
     * of the output stream. Starting playback right on the first pair leaves
     * no margin: if the next pair lands just after the third frame was due,
     * the queue runs empty and 20ms of silence are cut into the speech.
     * Play one more 20ms block of silence first, to start with one frame of
     * margin. The queue then holds between one and three frames.
     */
    outputStream_sync(oStream, false);

    bool gap = false;
    bool hadData = false;
#ifdef CONFIG_SW_VOLUME
    float volume = 0.0f;
#endif

    while (reqStop == false) {
        // Invalid path, quit
        if (audioPath_getStatus(oPath) != PATH_OPEN)
            break;

        // Try popping data from the queue
        uint64_t frame = 0;
        bool newData = false;

        pthread_mutex_lock(&data_mutex);

        if (numElements != 0) {
            frame = dataBuffer[readPos];
            readPos = (readPos + 1) % BUF_SIZE;
            if (numElements >= BUF_SIZE)
                pthread_cond_signal(&wakeup_cond);

            numElements -= 1;
            newData = true;
        }

        pthread_mutex_unlock(&data_mutex);

        stream_sample_t *audioBuf = outputStream_getIdleBuffer(oStream);
        if (audioBuf == NULL)
            break;

        // A gap followed by more data, within one stream, is an underrun:
        // the gap played silence in the middle of the speech.
        if (newData) {
            if (gap)
                underruns += 1;

            gap = false;
            hadData = true;
        } else if (hadData) {
            gap = true;
        }

        if (newData) {
            codec2_decode(codec2, audioBuf, ((uint8_t *)&frame));

            if (rxConfig) {
                // Received speech: equalizer, then platform gain and level
                if (eqVersion != cfgVersion) {
                    eqVersion = cfgVersion;
                    dsp_eqInit(&eq, rxBass, rxTreble);
                }

                float gain = (float)decodeGain * rxGain;
#ifdef CONFIG_SW_VOLUME
                float outGain = 1.0f;
#ifdef CONFIG_C5000_SPEAKER
                if (C5000speaker_active()) {
                    gain /= C5000_SPEAKER_GAIN_DIV;
                    outGain = 1.0f / C5000_SPEAKER_LEVEL_DIV;
                }
#endif
#endif
                for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++) {
                    float smp = dsp_eqProcess(&eq, (float)audioBuf[i]);
#ifdef CONFIG_SW_VOLUME
                    // The weak output needs more gain than speech peaks allow
                    bool limited;
                    smp = dsp_softLimit(smp * gain, &limited);
                    audioBuf[i] = (stream_sample_t)(smp * outGain);
#else
                    audioBuf[i] = dsp_saturate(smp * gain);
#endif
                }
            } else if (decodeGain > 1) {
                for (size_t i = 0; i < CODEC2_FRAME_SAMPLES; i++)
                    audioBuf[i] = s16_mulSat(audioBuf[i], decodeGain);
            }

#ifdef CONFIG_SW_VOLUME
#ifdef CONFIG_C5000_SPEAKER
            // This output passes the volume knob itself
            if (C5000speaker_active() == false)
#endif
                applyVolume(audioBuf, &volume);
#endif

        } else {
            memset(audioBuf, 0x00, CODEC2_FRAME_SAMPLES * sizeof(int16_t));
        }

        outputStream_sync(oStream, true);
    }

    // Stop stream and wait until its effective termination
    audioStream_stop(oStream);
    codec2_destroy(codec2);

    // In case thread terminates due to invalid path or stream error, detach it
    // to ensure that its memory gets freed by the OS.
    if (reqStop == false)
        detachThread();

    running = false;
    return NULL;
}

static bool startThread(const pathId path, void *(*func)(void *),
                        const uint8_t gain)
{
    // Bad incoming path
    if (audioPath_getStatus(path) != PATH_OPEN)
        return false;

    // Handle access contention when starting the codec thread to ensure that
    // only one call at a time can effectively start the thread.
    pthread_mutex_lock(&init_mutex);
    if (running) {
        // Same path as before, path open, codec already running: all good.
        if (path == audioPath) {
            pthread_mutex_unlock(&init_mutex);
            return true;
        }

        // New path takes over the current one only if it has an higher priority
        // or the current one is closed/suspended.
        pathInfo_t newPath = audioPath_getInfo(path);
        pathInfo_t curPath = audioPath_getInfo(audioPath);
        if ((curPath.status == PATH_OPEN) && (curPath.prio >= newPath.prio)) {
            pthread_mutex_unlock(&init_mutex);
            return false;
        } else {
            stopThread();
        }
    }

#ifdef CONFIG_CODEC_KEEP_THREAD
    if (createThread() == false) {
        pthread_mutex_unlock(&init_mutex);
        return false;
    }

    // A function that ended by itself clears the flag shortly before it returns
    waitJobDone();
#endif

    running = true;
    audioPath = path;
    decodeGain = gain;
    pthread_mutex_unlock(&init_mutex);

    readPos = 0;
    writePos = 0;
    numElements = 0;
    droppedFrames = 0;
    encodedFrames = 0;
    clippedFrames = 0;
    overdrivenFrames = 0;
    underruns = 0;
    reqStop = false;

#ifdef CONFIG_CODEC_KEEP_THREAD
    pthread_mutex_lock(&jobMutex);
    job = func;
    pthread_cond_broadcast(&jobCond);
    pthread_mutex_unlock(&jobMutex);

    return true;
#else
    pthread_attr_init(&codecAttr);

#if defined(_MIOSIX)
    // Set stack size of CODEC2 thread to 16kB.
    pthread_attr_setstacksize(&codecAttr, CODEC2_THREAD_STKSIZE);

    // Set priority of CODEC2 thread to the maximum one, the same of RTX thread.
    struct sched_param param;
    param.sched_priority = THREAD_PRIO_HIGH;
    pthread_attr_setschedparam(&codecAttr, &param);
#elif defined(__ZEPHYR__)
    // Allocate and set the stack for CODEC2 thread
    void *codec_thread_stack = malloc(CODEC2_THREAD_STKSIZE * sizeof(uint8_t));
    pthread_attr_setstack(&codecAttr, codec_thread_stack,
                          CODEC2_THREAD_STKSIZE);
#endif

    // Start thread
    int ret = pthread_create(&codecThread, &codecAttr, func, &audioPath);
    if (ret < 0)
        running = false;

    return running;
#endif
}

/**
 * \internal
 * To be called by the codec thread when it ends without a request to stop:
 * nobody is going to join it.
 */
static void detachThread()
{
#ifndef CONFIG_CODEC_KEEP_THREAD
    pthread_detach(pthread_self());
#endif
}

static void stopThread()
{
    reqStop = true;
#ifdef CONFIG_CODEC_KEEP_THREAD
    waitJobDone();
#else
    pthread_join(codecThread, NULL);
#endif
    running = false;

#ifdef __ZEPHYR__
    void *addr;
    size_t size;

    pthread_attr_getstack(&codecAttr, &addr, &size);
    free(addr);
#endif
}
