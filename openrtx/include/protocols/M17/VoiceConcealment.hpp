/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef M17_VOICECONCEALMENT_H
#define M17_VOICECONCEALMENT_H

#ifndef __cplusplus
#error This header is C++ only!
#endif

#include <cstdint>

namespace M17
{

/**
 * Loss concealment for the voice of a stream (M17 spec, lost frames): a
 * stream frame that could not be decoded is replaced by the previous one, a
 * few times at most, then by silence, so that a fade neither repeats the
 * last syllable for its whole length nor leaves the voice decoder without
 * frames.
 */
class VoiceConcealment
{
public:
    /**
     * What to play for a stream frame.
     */
    enum class Action : uint8_t {
        PLAY,    ///< Play the frame received.
        REPEAT,  ///< Play the last frame received again.
        SILENCE, ///< Play silence.
    };

    /** Frames replaced by the previous one before silence, 80 ms. */
    static constexpr uint8_t MAX_REPEATS = 2;

    VoiceConcealment()
    {
        reset();
    }

    /**
     * Start a new stream.
     */
    void reset()
    {
        lost = 0;
    }

    /**
     * Choose what to play for the next stream frame.
     *
     * @param decoded: the frame was decoded and accepted.
     * @return the action.
     */
    Action next(const bool decoded)
    {
        if (decoded) {
            lost = 0;
            return Action::PLAY;
        }

        if (lost < UINT8_MAX)
            lost++;

        return (lost <= MAX_REPEATS) ? Action::REPEAT : Action::SILENCE;
    }

private:
    uint8_t lost; ///< Consecutive frames not decoded.
};

} // namespace M17

#endif // M17_VOICECONCEALMENT_H
