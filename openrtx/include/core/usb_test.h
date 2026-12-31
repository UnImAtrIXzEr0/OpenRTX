/*
 * SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef USB_TEST_H
#define USB_TEST_H

#include <stdint.h>
#include "hwconfig.h"
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Test mode for host tools ("ORTX-TEST ..." over USB): a test bench on a PC
 * sets frequency, mode, power, CTCSS and test signal and lets the radio
 * transmit for a limited time, measuring the signal with an SDR.
 *
 * The test mode starts only after a confirmation with ENTER on the radio,
 * asked once until the next power-on. All its values live in RAM only: the
 * channel and the related state are restored when the test mode ends, also
 * before the VFO is saved at power-off. The test mode starts at the lowest
 * power and the host can set at most 1 W.
 *
 * A transmission requested by the host ends:
 *  - after the time given with "ORTX-TEST tx <s>", at most USB_TEST_TX_MAX_S;
 *  - on "ORTX-TEST stop" or "ORTX-TEST off";
 *  - when the host sends no command for USB_TEST_KEEPALIVE_MS (every
 *    "ORTX-TEST ..." and "ORTX-STAT" counts);
 *  - on any key press or the PTT on the radio;
 *  - on a hard TX lockout (rx-only channel, transmit time limit).
 * It ends the same way as releasing the PTT, so the CTCSS tail elimination
 * still works. A stopped transmission never restarts by itself. The test mode
 * ends after USB_TEST_IDLE_MS without any command, and at once (stop=usb) on
 * a USB bus reset (host reset the port, cable plugged in again, host woke up)
 * where CONFIG_USB_BUS_EVENTS is set: then "on" needs ENTER again.
 */

#define USB_TEST_TX_MAX_S 30
#define USB_TEST_KEEPALIVE_MS 2000
#define USB_TEST_IDLE_MS (10 * 60 * 1000)
#define USB_TEST_ASK_TIMEOUT_MS 30000
#define USB_TEST_REPLY_MAX 160

#ifdef CONFIG_USB_TEST

/**
 * Commands, all lower case: the host must never send an upper case 'C', which
 * a firmware waiting in its XMODEM backup menu takes as a CRC request:
 *   on | state | off | ping | stop | freq <Hz> | mode nfm|fm|m17 |
 *   power <mW> | ctcss <0 or Hz * 10> | rxctcss <0 or Hz * 10> |
 *   rxtrim <Hz> | reg <addr hex> <value hex> | reg clear | m17eq 0|1 |
 *   m17chip 0|1 | m17mic 0|1 | m17dev <500..1500> | m17stat |
 *   fmlimit on|off|<0..255>|state |
 *   micrec 0|1|2 | micrec state | micpcm <first sample> |
 *   sig <name> | tx <s>
 * ("ctcss" is the TX tone, "rxctcss" the tone squelch of the receiver)
 * with the signal names off, fm_1k, fm_2tone, fm_carrier, m17_cal, m17_mute,
 * m17_outer, m17_inner, m17_bert. Replies are "OK <command> [value]" or
 * "ERR NOT ON|SYNTAX|VALUE|BUSY|INHIBIT". FM signals are refused in M17 and
 * M17 signals in FM (ERR VALUE); a mode change drops a signal of the other
 * mode. Values sent right after "on" are kept when the radio applies the
 * test mode.
 *
 * Handle a "ORTX-TEST" command. Called by the USB command parser in the main
 * thread.
 *
 * @param arg: the text after "ORTX-TEST", without leading spaces (may be
 * empty).
 * @param reply: buffer for the answer line, without line end.
 * @param len: size of the buffer.
 */
void usbTest_command(const char *arg, char *reply, size_t len);

/**
 * Note a command of the host ("ORTX-STAT"), keeping a transmission alive.
 */
void usbTest_touch();

/**
 * Time limits and stop conditions, called by the main thread every 5 ms.
 */
void usbTest_mainTask();

/**
 * Apply the values requested by the host to the radio state. Called by the
 * UI thread with the state mutex held.
 *
 * @param keyEvent: a key was newly pressed since the last call (not a release
 * or a long press of a key held down).
 * @return true when the RTX configuration has to be updated.
 */
bool usbTest_uiTask(bool keyEvent);

/**
 * @return true while the test mode is on.
 */
bool usbTest_active();

/**
 * @return true while state.channel is the one of the test mode. Also for a
 * moment after its end, until the UI thread has restored the user's channel. To
 * be called with the state mutex held.
 */
bool usbTest_ownsChannel();

/**
 * @return true while the confirmation of the test mode is asked on the radio.
 */
bool usbTest_asking();

/**
 * Answer of the user to the confirmation.
 *
 * @param yes: true to start the test mode.
 */
void usbTest_answer(bool yes);

/**
 * @return true while a transmission requested by the host is running.
 */
bool usbTest_transmitting();

/**
 * Append the test mode keys to an "ORTX-STAT" line, among them mic_pk, the
 * highest mic level in dB of all transmissions since the last call (-90 if
 * none), which is then reset, and the values of the last transmission that
 * ended, of any kind: last_mic_pk (its mic peak in dB), last_ms (its length),
 * last_frames and last_clip (M17 voice frames encoded and clipped, 0 in FM).
 *
 * @param buf: where to write, starting with a space.
 * @param len: space left in the buffer.
 * @return the number of characters written.
 */
size_t usbTest_statFields(char *buf, size_t len);

/**
 * Receiver experiments of the host ("rxtrim", "reg"), for the radio driver
 * when it enters RX. Empty while the test mode is off.
 *
 * @param trimHz: receive frequency offset in Hz.
 * @param addr: register addresses (0x100 + reg for AT1846S page 1), room for
 * 8 entries.
 * @param val: register values, room for 8 entries.
 * @param count: number of registers.
 * @return true if there is anything to apply.
 */
bool usbTest_rxTweaks(int32_t *trimHz, uint16_t *addr, uint16_t *val,
                      uint8_t *count);

/**
 * Tell whether a register from usbTest_rxTweaks() is a TX gain register, to
 * be written while transmitting FM instead of while receiving.
 *
 * @param addr: register address as returned by usbTest_rxTweaks().
 * @return true for a TX register.
 */
bool usbTest_regIsTx(uint16_t addr);

/**
 * Raw TX power control set by the host ("drive", "apc") instead of the
 * power table, for measuring a new table.
 *
 * @param drive: AT1846S PA drive 0..15, -1 = from the table.
 * @param apc: APC set point on the factory calibration line, mW, at most
 * 1000 (the 1 W point), -1 = from the table.
 * @param dac: raw 12 bit APC DAC value, at most the 1 W point, -1 = from the
 * table or apc.
 */
void usbTest_paRaw(int8_t *drive, int16_t *apc, int16_t *dac);

/**
 * Wait before the output power rises, set by the host ("txwait").
 *
 * @return time in ms, -1 = as in the radio driver.
 */
int usbTest_txWait();

/**
 * M17 transmit low shelf correction set by the host ("m17eq"), overriding
 * the m17TxEq setting while the test mode is on.
 *
 * @return 1 or 0 when set by the host, -1 to follow the setting.
 */
int8_t usbTest_m17TxEq();

/**
 * M17 through the baseband chip's own modem instead of the analog paths
 * ("m17chip"), overriding the stored setting. Unlike the other values it is
 * kept when the test mode ends, for transmissions with the PTT, until the power
 * is switched off.
 *
 * @param stored: the path in the settings (settings_m17Chip()), used until the
 * host picks one.
 * @return true for the chip's modem.
 */
bool usbTest_m17Chip(const bool stored);

/**
 * Deviation of the chip's modem ("m17dev"), kept like usbTest_m17Chip().
 *
 * @return factor on the DMR modulation calibration, in thousandths.
 */
uint16_t usbTest_m17ChipDev();

/** Values of usbTest_fmLimit() for the firmware's limiter and for none */
#define FM_LIMIT_DEFAULT -1
#define FM_LIMIT_OFF 255

/**
 * FM deviation limiter of the baseband chip ("fmlimit"), kept like
 * usbTest_m17Chip() because the microphone only works without the USB cable.
 *
 * @return register value or FM_LIMIT_DEFAULT for that of the firmware.
 */
int16_t usbTest_fmLimit();

/**
 * M17 microphone from the baseband chip's codec instead of the ADC ("m17mic"),
 * with the chip's modem only. Overrides the stored setting and is kept like
 * usbTest_m17Chip().
 *
 * @param stored: the choice in the settings (not m17AdcMic), used until the
 * host picks one.
 * @return true for the chip's codec.
 */
bool usbTest_m17ChipMic(const bool stored);

/**
 * Count M17 voice frames sent as silence because the microphone encoder had
 * stopped, for "m17stat". Called by the RTX thread.
 */
void usbTest_countM17MicLost();

/**
 * Record the microphone for the test bench: "micrec 1" arms the recording of
 * MIC_REC_SAMPLES samples at 8 kHz of the next voice transmission, from
 * MIC_REC_SKIP samples after its start, "micrec 2" from its start. "micrec
 * state" replies with the number of samples recorded, "micpcm" reads 32 of them
 * as hex, and "micrec 0" discards them. The first recording since power-on
 * allocates the buffer.
 *
 * Called by the codec thread for each sample, as it comes from the microphone
 * path, before DC removal, filters and gain.
 *
 * @param sample: the sample.
 */
void usbTest_micSample(const int16_t sample);

/**
 * Count the symbol slots of the chip's modem, for "m17stat". Called by one
 * thread only.
 *
 * @param served: slots given to the chip.
 * @param missed: slots that got no symbols in time.
 */
void usbTest_countM17Slots(uint32_t served, uint32_t missed);

/**
 * Count M17 glitches since power-on, for "m17stat". Called by the RTX thread.
 *
 * @param underruns: times the voice decoder had no frame to play.
 * @param late: transmit baseband blocks that were not ready in time.
 */
void usbTest_countM17Glitches(uint32_t underruns, uint32_t late);

/**
 * End the test mode and restore the radio state before it is saved at
 * power-off; the next power-on asks for the confirmation again. Called with
 * the state mutex held or after the other threads stopped.
 */
void usbTest_shutdown();

#else

static inline bool usbTest_active()
{
    return false;
}
static inline bool usbTest_ownsChannel()
{
    return false;
}
static inline bool usbTest_asking()
{
    return false;
}
static inline bool usbTest_transmitting()
{
    return false;
}
static inline void usbTest_answer(bool yes)
{
    (void)yes;
}
static inline void usbTest_shutdown()
{
}
static inline void usbTest_micSample(const int16_t sample)
{
    (void)sample;
}

#endif /* CONFIG_USB_TEST */

#ifdef __cplusplus
}
#endif

#endif /* USB_TEST_H */
