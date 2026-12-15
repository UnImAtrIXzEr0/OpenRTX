/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef MSGTEMPLATES_H
#define MSGTEMPLATES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Text templates for messages, picked from the compose screen.
 *
 * They are written by the programming software into one 4 kB sector of the
 * external flash (CONFIG_MSG_TEMPLATES_ADDR); when that sector holds no valid
 * list, a built-in list is used. Layout, little endian:
 *   u16 magic 0x544D ("MT"), u16 CRC-CCITT (XMODEM, init 0) of everything
 *   after it, u8 count, then MSGTEMPLATES_MAX records of MSGTEMPLATES_LEN
 *   bytes, NUL-padded printable ASCII.
 * A template can hold placeholders, replaced when it is inserted:
 *   {CALL} own callsign, {DEST} M17 destination of the channel,
 *   {QRG} receive frequency in MHz, {LOC} own locator.
 */

#define MSGTEMPLATES_MAX 16 ///< Maximum number of templates
#define MSGTEMPLATES_LEN 64 ///< Template buffer size, terminator included

/**
 * @return number of templates.
 */
uint8_t msgtemplates_count();

/**
 * Get a template, placeholders not replaced.
 *
 * @param index: template number, from 0.
 * @param buf: buffer of at least MSGTEMPLATES_LEN bytes.
 * @return 0 on success, -1 if there is no such template.
 */
int msgtemplates_get(uint8_t index, char *buf);

/**
 * Replace the placeholders of a template.
 *
 * @param tmpl: template text.
 * @param call: own callsign.
 * @param dest: M17 destination.
 * @param qrg: receive frequency in Hz.
 * @param loc: own locator, may be empty.
 * @param out: output buffer.
 * @param len: size of the output buffer.
 * @return length of the text written to out.
 */
size_t msgtemplates_expand(const char *tmpl, const char *call, const char *dest,
                           uint32_t qrg, const char *loc, char *out,
                           size_t len);

#ifdef __cplusplus
}
#endif

#endif // MSGTEMPLATES_H
