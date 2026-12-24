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
 *   sym <reg> <value>          change one register of the set-up written when an
 *                              M17 transmission through the chip's own modem
 *                              starts ("ORTX-TEST m17chip 1")
 *   sym half 0|1               write the symbols of a slot to both halves of
 *                              the data RAM in turn (0) or to the first (1)
 *   sym reset                  default set-up
 *   eq <index> <millionths>    one coefficient of the M17 receive filters over
 *                              PC3 (0 to 60) and PA2 (61 to 121), decimal,
 *                              newest sample first
 *   eq 0|1                     M17 reception from PC3 alone (0) or from both
 *                              inputs through the filters (1, after power-on)
 *   spk 0|1                    speech through the PWM output (0) or, in M17,
 *                              through the codec of the HR_C5000 (1, after
 *                              power-on)
 *   spk <reg> <value>          change one register of the set-up written when a
 *                              stream to that codec starts
 *   spk test <ms>              play 1 kHz at -12 dBFS, in M17 receive; replies
 *                              with the time it took and the counters
 *   spk stat                   counters since power-on
 *   spk sweep <delay>          after a delay of 0 to 120 s, play 1 kHz through
 *                              the codec in four variants: I2S clock idle high,
 *                              idle low, then both 12 dB lower. Each is
 *                              announced by as many beeps as its number. Needs
 *                              the transmitter locked and M17 receive, for a
 *                              listener without the USB cable. Switch the
 *                              radio off afterwards
 *   spk one <number>           the same for one variant, without beeps; replies
 *                              with the result and the counters
 *   spk compare 0|1            use the next variant for each transmission
 *                              received that is longer than 3 s (1), or the
 *                              default one (0)
 *   ref <steps>                shift the control voltage of the reference
 *                              oscillator by DAC steps (0.8 mV), decimal, -1000
 *                              to 1000, from the next start of reception or
 *                              transmission on; replies with the DAC value now
 *   pins                       level changes within 100 ms of the interrupt and
 *                              I2S lines between chip and MCU, also while
 *                              transmitting
 *   state                      transmission lock, radio status, free heap now and
 *                              at its lowest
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

/**
 * @return shift of the reference oscillator's control voltage, in DAC steps.
 */
int c5000Probe_refOffset();

#ifdef __cplusplus
}

#include "drivers/baseband/HR_C5000.h"

/**
 * Tell the module which chip object "sym" acts on.
 *
 * @param device: the HR_C5000 of the radio driver.
 */
void c5000Probe_init(HR_C5000 *device);
#endif

#endif /* C5000_PROBE_H */
