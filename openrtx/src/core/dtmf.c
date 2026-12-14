/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "interfaces/platform.h"
#include "core/audio_path.h"
#include "core/dtmf.h"
#include "core/state.h"
#include "core/utils.h"
#include "hwconfig.h"
#include <string.h>
#include <errno.h>

// Tone and pause durations, ITU-T Q.24 asks for at least 40 ms each
#define DTMF_TONE_MS 100
#define DTMF_GAP_MS 100

enum dtmfMode {
    DTMF_IDLE = 0, ///< No tone
    DTMF_KEY,      ///< Digit sent while its key is held
    DTMF_SEQ_TONE, ///< Sequence, sending a digit
    DTMF_SEQ_GAP,  ///< Sequence, pause between digits
};

static const char dtmfKeys[] = "123A456B789C*0#D";
static const uint16_t dtmfRowFreq[] = { 697, 770, 852, 941 };
static const uint16_t dtmfColFreq[] = { 1209, 1336, 1477, 1633 };

static enum dtmfMode mode = DTMF_IDLE;
static char activeCode;   // Digit being sent, 0 = none
static char sentCode;     // Digit reported by the last dtmf_task() call
static bool keyHeld;      // Key of a DTMF_KEY digit still held
static long long toneEnd; // Earliest end of the current tone or pause
static char sequence[DTMF_SEQ_LEN + 1];
static size_t seqPos;
static pathId sidetonePath;
static char txDigits[DTMF_SEQ_LEN + 1]; // Digits sent in this transmission
static bool txWas;                      // Transmitting at the last task run

bool dtmf_isDigit(const char c)
{
    return (c != '\0') && (strchr(dtmfKeys, c) != NULL);
}

static void sidetoneStart(const char c)
{
#ifdef CONFIG_DTMF
    uint8_t level = state.settings.dtmfSidetone;
    if (level == 0)
        return;

    if (audioPath_getStatus(sidetonePath) == PATH_CLOSED)
        sidetonePath = audioPath_request(SOURCE_MCU, SINK_SPK, PRIO_PROMPT);

    size_t idx = strchr(dtmfKeys, c) - dtmfKeys;
    platform_dualBeepStart(dtmfRowFreq[idx / 4], dtmfColFreq[idx % 4],
                           DTMF_SIDETONE_LEVELS - level);
#else
    (void)c;
#endif
}

static void sidetoneStop()
{
#ifdef CONFIG_DTMF
    if (audioPath_getStatus(sidetonePath) == PATH_CLOSED)
        return;

    platform_beepStop();
    audioPath_release(sidetonePath);
#endif
}

void dtmf_keyDown(const char c, const long long now)
{
    if (!dtmf_isDigit(c))
        return;

    mode = DTMF_KEY;
    activeCode = c;
    keyHeld = true;
    toneEnd = now + DTMF_TONE_MS;
}

void dtmf_keyUp()
{
    keyHeld = false;
}

int dtmf_sendSequence(const char *seq, const long long now)
{
    size_t len = 0;

    for (size_t i = 0; (seq[i] != '\0') && (len < DTMF_SEQ_LEN); i++) {
        if (dtmf_isDigit(seq[i]))
            sequence[len++] = seq[i];
    }

    sequence[len] = '\0';
    if (len == 0)
        return -EINVAL;

    // Start with a pause, so that the first digit is not cut by a tone or
    // a key release still in progress
    mode = DTMF_SEQ_GAP;
    activeCode = 0;
    keyHeld = false;
    seqPos = 0;
    toneEnd = now + DTMF_GAP_MS;

    return 0;
}

void dtmf_stop()
{
    mode = DTMF_IDLE;
    activeCode = 0;
    keyHeld = false;
}

static void updateSequence(const long long now)
{
    if (now < toneEnd)
        return;

    if (mode == DTMF_SEQ_TONE) {
        mode = DTMF_SEQ_GAP;
        activeCode = 0;
        toneEnd = now + DTMF_GAP_MS;
        return;
    }

    // End of a pause: next digit, or done
    if (sequence[seqPos] == '\0') {
        dtmf_stop();
        return;
    }

    mode = DTMF_SEQ_TONE;
    activeCode = sequence[seqPos++];
    toneEnd = now + DTMF_TONE_MS;
}

bool dtmf_task(const bool txOngoing, const long long now)
{
    if (!txOngoing)
        dtmf_stop();

    // A new transmission starts with an empty list of sent digits
    if (txOngoing && !txWas)
        txDigits[0] = '\0';
    txWas = txOngoing;

    switch (mode) {
        case DTMF_KEY:
            if ((!keyHeld) && (now >= toneEnd))
                dtmf_stop();
            break;

        case DTMF_SEQ_TONE:
        case DTMF_SEQ_GAP:
            updateSequence(now);
            break;

        default:
            break;
    }

    if (activeCode == sentCode)
        return false;

    sidetoneStop();
    if (activeCode != 0) {
        sidetoneStart(activeCode);

        // Keep the latest digits, dropping the oldest one when full
        size_t len = strlen(txDigits);
        if (len >= DTMF_SEQ_LEN) {
            memmove(txDigits, txDigits + 1, len);
            len--;
        }
        txDigits[len] = activeCode;
        txDigits[len + 1] = '\0';
    }

    sentCode = activeCode;

    return true;
}

void dtmf_getTones(uint16_t *low, uint16_t *high)
{
    if (sentCode == 0) {
        *low = 0;
        *high = 0;
        return;
    }

    size_t idx = strchr(dtmfKeys, sentCode) - dtmfKeys;
    *low = dtmfRowFreq[idx / 4];
    *high = dtmfColFreq[idx % 4];
}

const char *dtmf_txDigits()
{
    return txDigits;
}
