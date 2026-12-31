/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 * 
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef BACKUP_H
#define BACKUP_H

#include <stdint.h>
#include <stdbool.h>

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
 *  "ORTX-BOOTLOADER" switch to the TYT bootloader (firmware update mode,
 *                 USB DFU 0483:df11), only MD-UV3x0 (capability "BOOT").
 *                 The radio first asks on its display: reply "OK ASK", then
 *                 "OK BOOTLOADER" when the user confirms with ENTER (the radio
 *                 then leaves USB and comes back in DFU mode), "ERR CANCELLED"
 *                 on ESC or PTT, "ERR TIMEOUT" after 30 seconds without an
 *                 answer. See eflash_bootloaderTask() for what it does to the
 *                 MCU flash.
 *  "ORTX-BATT"    reply "BATT mv=<millivolt> pct=<percent>": the filtered
 *                 battery voltage and the charge the radio shows in its
 *                 battery icon (capability "BATT"). Read only. Host tools
 *                 use it to check the charge before flashing.
 *  "ORTX-STAT"    reply one line "STAT key=value ...", the live values of the
 *                 test page (capability "STAT"). Read only, also allowed
 *                 while transmitting. Keys: up (seconds), mode (fm, nfm, m17,
 *                 dmr, none), tx, ptt, rx, txf (Hz), rssi (dBm), sql, ctcss
 *                 (-1 no tone set, 0, 1), mic (dB below full scale, only
 *                 while transmitting), m17sync, ber (per mille, -1 none),
 *                 frames, bad, bert_bits, bert_err, clip (M17 mic clipped
 *                 frames), rssi_raw, noise_raw, pll, mv, pct, mv_raw
 *                 (unfiltered, as raw in ORTX-BATT), temp (degrees C, MCU),
 *                 vol. Keys a radio cannot measure are left out;
 *                 host tools ignore unknown keys. Poll at most a few times a
 *                 second: the radio waits for the host to read each reply.
 *  "ORTX-WRITE"   start a flash restore (XMODEM receive), like the menu entry.
 *  "ORTX-GET"     list the radio settings, one "key=value" line each, then
 *                 "END" (capability "SET").
 *  "ORTX-DEFAULTS" list the default values of this firmware on this radio,
 *                 in the format of "ORTX-GET" (capability "DEF"). Texts are
 *                 left out; m17_mic_db is the gain in dB used when the
 *                 setting is 0. fm_mic_att_nfm_min and fm_mic_att_fm_min
 *                 are no settings: the lowest fm_mic_att_nfm and
 *                 fm_mic_att_fm this radio can use, negative for a gain
 *                 above 0 dB, left out if 0. Read only.
 *  "ORTX-SETTINGS" describe the settings of this radio, one line
 *                 "key=kind,scope,min,max,label" each, then "END" (capability
 *                 "TABLE"). kind is int, bool or text (max is its length);
 *                 scope is all, fm or m17, the mode in which the setting has
 *                 an effect: reading and changing it works in any mode.
 *  "ORTX-SET key=value" change one radio setting, reply "OK", "ERR KEY",
 *                 "ERR VALUE" or "ERR SYNTAX". The radio stores the change
 *                 like a change made in the menu. Keys: callsign, locator,
 *                 brightness, standby, contrast, timer, battery_icon,
 *                 timezone (half hours), gps, gps_time, voice, phonetic,
 *                 macro_latch, auto_shift, step, tx_timeout, m17_can_rx,
 *                 m17_mic_db, m17_mic_filter, m17_send_loc,
 *                 standby_led (green LED flash when idle, 1 = on),
 *                 m17_refl_once (M17 reflector as destination for one
 *                 transmission, then ALL, 1 = on), dtmf1 to dtmf4 (DTMF
 *                 memories, A to D also in lower case), battery_num (with
 *                 battery_icon: percentage inside the icon). The whole list is
 *                 in core/settings_table.c.
 *
 * The commands contain no 'C': firmware without this function waits for 'C'
 * (XMODEM CRC request) in its backup menu and must not mistake a command for it.
 *
 * Backup and restore are refused with "BUSY" while transmitting. When accepted
 * the radio replies "OK BACKUP" or "OK RESTORE" and sets the request flag in
 * the state, the main thread then runs the transfer.
 */
void eflash_pollUsbCommand();

#if defined(PLATFORM_MDUV3x0) || defined(PLATFORM_MD3x0) \
    || defined(PLATFORM_DM1701)
#define BOOTLOADER_ENTRY 1

/**
 * States of a bootloader request made over USB ("ORTX-BOOTLOADER").
 */
enum BootloaderRequest
{
    BOOTREQ_IDLE = 0,   ///< No request
    BOOTREQ_ASK,        ///< The UI asks the user to confirm
    BOOTREQ_GO,         ///< Confirmed, the radio is about to switch
    BOOTREQ_CANCEL      ///< Refused by the user, reply still to be sent
};

/**
 * Current state of the bootloader request, read by the UI to show the
 * confirmation screen.
 */
uint8_t eflash_bootloaderRequest();

/**
 * Answer of the user to the confirmation screen. Ignored if no question is
 * pending.
 *
 * @param confirmed: true to switch to the bootloader, false to cancel.
 */
void eflash_bootloaderAnswer(bool confirmed);

/**
 * Bootloader request handling, called periodically by the device thread.
 * Sends the replies to the host and, once the user has confirmed, switches to
 * the TYT bootloader. The TYT bootloader stays in its update mode when the
 * firmware at 0x0800C000 has no valid vector table, so the first MCU flash
 * sector of the firmware (sector 3, 0x0800C000 - 0x0800FFFF, 16 kB) is erased
 * and the MCU reset. The bootloader itself (sectors 0 - 2) is never touched:
 * the radio has no firmware until a new one is flashed, it starts in update
 * mode at every power on and can always be flashed again.
 */
void eflash_bootloaderTask();
#endif

#ifdef __cplusplus
}
#endif


#endif /* BACKUP_H */
