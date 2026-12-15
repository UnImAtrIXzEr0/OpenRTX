/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BACKUP_H
#define BACKUP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Start a dump of the external flash memory content via xmodem transfer,
 * blocking function.
 */
void eflash_dump();

/**
 * Start a restore of the external flash memory content via xmodem transfer,
 * blocking function.
 */
void eflash_restore();

/**
 * Poll the USB serial port for a host command, without blocking. Commands are
 * single lines terminated by CR or LF:
 *
 *  "ORTX?"        reply "OpenRTX <platform> <version> ORTXSEG1 [caps]", used
 *                 by host tools to identify the radio. Capabilities: "FULL"
 *                 (ORTX-READ-FULL available), "WL" (segmented restores
 *                 only write the codeplug areas).
 *  "ORTX-READ"    start a flash backup (XMODEM send), like the menu entry.
 *  "ORTX-READ-FULL" full device backup: like ORTX-READ, but the transfer
 *                 starts with one 1 kB block holding the SPI flash security
 *                 registers (calibration data and hardware information,
 *                 3 x 256 bytes, then 0xFF). Reply "OK FULL". Read only.
 *  "ORTX-READ-FW" firmware backup: the MCU flash (TYT bootloader and
 *                 firmware, 1 MB at 0x08000000) behind one 1 kB header block
 *                 ("ORTXFW01", start address, length, identification).
 *                 Reply "OK FW". Read only, MD-UV3x0 and MD-3x0 (capability
 *                 "FW").
 *  "ORTX-READ-RANGE <address> <length>" read only a part of the flash:
 *                 address and length in decimal, within the flash. Reply
 *                 "OK RANGE" and an XMODEM transfer of exactly that part,
 *                 or "ERR RANGE" (capability "RANGE"). Read only. The radio
 *                 restarts afterwards, like after every transfer.
 *  "ORTX-WRITE"   start a flash restore (XMODEM receive), like the menu entry.
 *  "ORTX-GET"     list the radio settings, one "key=value" line each, then
 *                 "END" (capability "SET").
 *  "ORTX-SET key=value" change one radio setting, reply "OK", "ERR KEY",
 *                 "ERR VALUE" or "ERR SYNTAX". The radio stores the change
 *                 like a change made in the menu. Keys: callsign, locator,
 *                 brightness, standby, contrast, timer, battery_icon,
 *                 timezone (half hours), gps, gps_time, voice, phonetic,
 *                 macro_latch, auto_shift, step, tx_timeout, m17_can_rx,
 *                 m17_mic_gain, m17_mic_filter, m17_send_loc.
 *
 * The commands contain no 'C': firmware without this function waits for 'C'
 * (XMODEM CRC request) in its backup menu and must not mistake a command for it.
 *
 * Backup and restore are refused with "BUSY" while transmitting. When accepted
 * the radio replies "OK BACKUP" or "OK RESTORE" and sets the request flag in
 * the state, the main thread then runs the transfer.
 */
void eflash_pollUsbCommand();

#ifdef __cplusplus
}
#endif


#endif /* BACKUP_H */
