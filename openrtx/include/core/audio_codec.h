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
 * @return true on success, false on failure.
 */
bool codec_startDecode(const pathId path, const uint8_t gain);

/**
 * Stop an ongoing encoding or decoding operation.
 *
 * @param path: audio path on which the encoding or decoding operation was
 * started.
 */
void codec_stop(const pathId path);

/**
 * Set the mic processing used by the next and by a running encoder: the gain
 * applied after decimation and DC removal, and the optional voice filter.
 * Takes effect from the next 20 ms frame.
 *
 * @param gain: linear mic gain, 0 for the platform default.
 * @param filter: true to run the mic voice filter (dsp_micFilter).
 */
void codec_setMicConfig(const uint8_t gain, const bool filter);

/**
 * Translate the stored M17 mic gain setting into a linear gain.
 *
 * @param step: setting value, 0 for the platform default, 1 to
 * CODEC_MIC_GAIN_STEPS for the steps 4, 8, 16, 24, 32.
 * @return linear mic gain.
 */
uint8_t codec_micGainFromSetting(const uint8_t step);

/**
 * Number of selectable mic gain steps, see codec_micGainFromSetting().
 */
#define CODEC_MIC_GAIN_STEPS 5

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
 * Get the number of encoded frames whose mic audio clipped, since the codec
 * was last started: at least one sample hit full scale after the mic gain.
 * Clipped speech makes codec2 sound harsh and warbly.
 *
 * @return number of clipped frames.
 */
uint32_t codec_clippedFrames();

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
