/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef C5000_PROBE_H
#define C5000_PROBE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Measurement commands for the MD-3x0 ("ORTX-PROBE ..." over USB), made for a
 * bench radio and not meant for a release:
 *
 *   rd <page> <addr> <len>     read HR_C5000 registers, 8 bit address
 *   rx <page> <addr> <len>     the same with the 16 bit addressing of the
 *                              HR_C6000, unknown on the HR_C5000
 *   wr <addr> <value>          write a configuration register of an allow-list
 *   dmrsw 0|1                  IF signal to the HR_C5000 (DMR_SW)
 *   rec <ms>                   record PC3 and PA2, 24 kHz each
 *   state                      transmission lock and radio status
 *
 * Page, address and value are hexadecimal in lower case (an upper case C would
 * start an XMODEM transfer), the length is decimal, at most 64.
 * "wr" and "dmrsw" work only in FM receive and lock the transmitter until
 * power-off. The chip registers are volatile and the radio driver writes its
 * own values again on each change of its state.
 *
 * "rec" replies "OK rec <blocks>" and then sends the blocks: the characters
 * "PRB1", sequence number, blocks lost so far, number of sample
 * pairs (uint16, little endian), one reserved uint16, then the pairs PC3, PA2
 * as uint16 raw ADC values. PA2 is converted right after PC3.
 */

/**
 * Handle a command.
 *
 * @param arg: text after "ORTX-PROBE".
 */
void c5000Probe_command(const char *arg);

/**
 * @return true if the transmitter is locked until power-off.
 */
bool c5000Probe_txLocked();

#ifdef __cplusplus
}
#endif

#endif /* C5000_PROBE_H */
