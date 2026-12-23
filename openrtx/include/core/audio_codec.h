/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef AUDIO_CODEC_H
#define AUDIO_CODEC_H

#include "core/audio_path.h"
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Initialise audio codec manager, allocating data buffers.
 *
 * This function allows recursive calls. However the number of times this
 * function is called must be balanced by an equal number of calls to the
 * terminate() function.
 */
void codec_init();

/**
 * Shutdown audio codec manager and deallocate data buffers.
 */
void codec_terminate();

/**
 * Start encoding of audio data from a given audio source.
 * Only an encoding or decoding operation at a time is possible: in case there
 * is already an operation in progress, this function returns false.
 *
 * @param path: audio path for encoding source.
 * @return true on success, false on failure.
 */
bool codec_startEncode(const pathId path);

/**
 * Start dencoding of audio data sending the uncompressed samples to a given
 * audio destination.
 * Only an encoding or decoding operation at a time is possible: in case there
 * is already an operation in progress, this function returns false.
 *
 * @param path: audio path for decoded audio.
 * @param gain: integer gain applied to the decoded samples, saturating; 1 for
 * none.
 * @param rxConfig: true to also apply the speech level and equalizer set with
 * codec_setRxConfig() (received M17 voice), false for other audio such as
 * voice prompts.
 * @return true on success, false on failure.
 */
bool codec_startDecode(const pathId path, const uint8_t gain,
                       const bool rxConfig);

/**
 * Stop an ongoing encoding or decoding operation.
 *
 * @param path: audio path on which the encoding or decoding operation was
 * started.
 */
void codec_stop(const pathId path);

/**
 * Set the mic processing used by the next and by a running encoder: the
 * optional voice filter, the equalizer and the gain, applied in this order
 * after decimation and DC removal. Takes effect from the next 20 ms frame.
 *
 * @param gainDb: mic gain in dB, 0 or less for the platform default.
 * @param filter: true to run the mic voice filter (dsp_micFilter).
 * @param bassDb: bass shelf gain in dB (300 Hz), 0 for flat.
 * @param trebleDb: treble shelf gain in dB (2 kHz), 0 for flat.
 */
void codec_setMicConfig(const int8_t gainDb, const bool filter,
                        const int8_t bassDb, const int8_t trebleDb);

/**
 * Tell how much louder the samples of the current mic source are than those
 * the mic gain is meant for. The gain is lowered by it, from the next 20 ms
 * frame on.
 *
 * @param levelDb: level difference in dB, 0 for the platform's normal source.
 */
void codec_setMicSourceLevel(const int8_t levelDb);

/**
 * Set the processing of decoded speech started with rxConfig = true:
 * equalizer, then level. Takes effect from the next 20 ms frame.
 *
 * @param levelDb: extra gain in dB, saturating.
 * @param bassDb: bass shelf gain in dB (300 Hz), 0 for flat.
 * @param trebleDb: treble shelf gain in dB (2 kHz), 0 for flat.
 */
void codec_setRxConfig(const int8_t levelDb, const int8_t bassDb,
                       const int8_t trebleDb);

/**
 * Platform default mic gain, in dB rounded to the nearest integer.
 *
 * @return default mic gain in dB.
 */
int8_t codec_micGainDefaultDb();

/**
 * Range of the mic gain that can be set, in dB.
 */
#define CODEC_MIC_GAIN_MIN_DB 6
#define CODEC_MIC_GAIN_MAX_DB 42

/**
 * Get current oprational status of the codec thread.
 *
 * @return true if the codec thread is active.
 */
bool codec_running();

/**
 * Get the number of frames dropped because the queue was full, since the
 * codec was last started. A dropped frame is a 20ms gap in the speech.
 *
 * @return number of dropped frames.
 */
uint32_t codec_droppedFrames();

/**
 * Get the number of frames encoded since the codec was last started, 20 ms
 * of speech each.
 *
 * @return number of encoded frames.
 */
uint32_t codec_encodedFrames();

/**
 * Get the number of encoded frames whose mic audio clipped, since the codec
 * was last started: at least one sample hit full scale after the mic gain.
 * Clipped speech makes codec2 sound harsh and warbly.
 *
 * @return number of clipped frames.
 */
uint32_t codec_clippedFrames();

/**
 * Get the number of encoded frames whose mic audio was strongly overdriven,
 * since the codec was last started: at least one sample reached twice full
 * scale (+6 dBFS) after the mic gain, before the soft limiter. Normal loud
 * speech that the limiter only shapes does not count.
 *
 * @return number of overdriven frames.
 */
uint32_t codec_overdrivenFrames();

/**
 * Mic level of the last encoded 20 ms frame, after gain: the peak in dB
 * relative to full scale (0 = clipping), 0 to -90. Reads -90 when the
 * encoder is not running.
 *
 * @return peak level of the last frame in dBFS.
 */
int8_t codec_micLevelDb();

/**
 * Get the number of times the decoder ran out of frames in the middle of a
 * stream, since the codec was last started: each one played 20ms of silence
 * between two received frames.
 *
 * @return number of decoder underruns.
 */
uint32_t codec_underruns();

/**
 * Check if the codec has no frames queued for a given audio path.
 *
 * @param path: audio path on which the operation was started.
 * @return true if the codec is not running on that path or its queue is empty.
 */
bool codec_queueEmpty(const pathId path);

/**
 * Get a compressed audio frame from the internal queue. Each frame is composed
 * of 8 bytes.
 *
 * @param frame: pointer to a destination buffer where to put the encoded frame.
 * @param blocking: if true the execution flow will be blocked whenever the
 * internal buffer is empty and resumed as soon as an encoded frame is available.
 * @return zero on success, -EAGAIN if the queue is empty and the function is
 * nonblocking or -EPERM if there is no encoding operation ongoing.
 */
int codec_popFrame(uint8_t *frame, const bool blocking);

/**
 * Push a a compressed audio frame to the internal queue for decoding.
 * Each frame is composed of 8 bytes.
 *
 * @param frame: frame to be pushed to the queue.
 * @param blocking: if true the execution flow will be blocked whenever the
 * internal buffer is full and resumed as soon as space for an encoded frame is
 * available.
 * @return zero on success, -EAGAIN if the queue is full and the function is
 * nonblocking or -EPERM if there is no decoding operation ongoing.
 */
int codec_pushFrame(const uint8_t *frame, const bool blocking);

#ifdef __cplusplus
}
#endif

#endif
