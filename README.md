# OpenRTX, DB2OE Edition (unofficial fork)

This is a **fork of [OpenRTX](https://github.com/OpenRTX/OpenRTX)** with its own extensions for
**M17 and FM on the TYT MD-UV380 / MD-UV390 and Retevis RT3S** (target `MD-UV3x0`) and, since
1.0.0-beta.3, on the **TYT MD-380 / MD-390 and Retevis RT3** (target `MD-3x0`).

> [!IMPORTANT]
> **This is not an official OpenRTX release.** The changes in this fork were designed and tested
> on the air by Dennis, DB2OE, and written together with Claude (an AI coding assistant by
> Anthropic). They are not part of upstream OpenRTX, and the OpenRTX team does not support them.
> Please do not report problems with this fork to the OpenRTX project: open an
> [issue in the release repository](https://github.com/UnImAtrIXzEr0/openrtx-releases/issues).

> [!WARNING]
> **Experimental firmware, amateur radio use only.** You need an amateur radio licence to
> transmit. The firmware comes **without any warranty**; you flash it at your own risk. Keep the
> vendor firmware of your radio. M17 no longer needs the
> [hardware modification](https://openrtx.org/#/M17/m17?id=hardware-modifications) of these radios:
> tested on an unmodified MD-380, on the MD-UV3x0 so far only with a modified radio.

<p align="center">
  <img src="https://raw.githubusercontent.com/UnImAtrIXzEr0/openrtx-releases/main/assets/openrtx-db2oe-demo.gif" alt="Demo of the firmware: start, menu, channels, M17 receive, destinations, transmit, SMS, echo, settings, info" width="328"><br>
  <sub>Recorded in the OpenRTX Linux emulator with simulated M17 traffic (callsigns other than
  DB2OE are made up). The scripts are in <code>scripts/demo/</code>.</sub>
</p>

## Contents

- [Where to get it](#where-to-get-it)
- [Supported radios](#supported-radios)
- [Features of this fork](#features-of-this-fork)
- [What was fixed](#what-was-fixed)
- [Measured on the bench](#measured-on-the-bench)
- [Test status in detail](#test-status-in-detail)
- [Known limitations](#known-limitations)
- [qRTX](#qrtx)
- [Building from source](#building-from-source)
- [Credits](#credits)
- [License](#license)
- [About upstream OpenRTX](#about-upstream-openrtx)

## Where to get it

Ready-to-flash builds, flashing guides and the list of supported radios are in the release
repository **[UnImAtrIXzEr0/openrtx-releases](https://github.com/UnImAtrIXzEr0/openrtx-releases)**.
This README does not repeat them:

- [Releases](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases): the current beta is
  [1.0.0-beta.6](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases/tag/v1.0.0-beta.6);
  automatic test builds are named `test-<date>-<commit>`. There is no stable release yet
- [Quick reference](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/quick-reference.md):
  all keys, shortcuts and settings on the radio
- [First installation](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/first-installation.md)
- [Bootloader mode](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/bootloader-mode.md)
- [Flashing with radio_tool](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/flash-with-radio_tool.md)
- [Troubleshooting](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/troubleshooting.md)

The easiest way to flash and back up the radio is [qRTX](#qrtx).

### Branches

| Branch | Content |
| --- | --- |
| `master` | Fork state after the hardware tests: upstream OpenRTX v0.5.0 (+2 upstream commits) plus the fork work. |
| `claude/test-build-all` | Integration branch. Every successful build is published as a test pre-release. |
| `claude/*` | Work branches of single features (pull requests). |

## Supported radios

The fork is developed and tested on the **MD-UV3x0** (Retevis RT3S) and the **MD-3x0** (TYT
MD-380), one radio of each. The automatic build also produces images for the other OpenRTX radios, and some of the shared code changes reach them
too, but nobody has tested them in this fork. The per-radio table is in the
[release repository](https://github.com/UnImAtrIXzEr0/openrtx-releases#supported-radios).

| Radio | Status in this fork |
| --- | --- |
| Retevis RT3S (MD-UV3x0, with M17 hardware mod; MD-UV380 type with GPS) | **Tested** on one radio, see the tables below |
| TYT MD-UV380 / MD-UV390 | Same firmware image as the RT3S; not tested on these radios by us |
| TYT MD-380, UHF (MD-3x0, without hardware mod) | **Tested** on one radio, since 1.0.0-beta.3, see [MD-380](#md-380--md-390--rt3-1). With qRTX since 1.0.0-beta.4 |
| TYT MD-390 / Retevis RT3, VHF versions of the MD-380 | Same firmware image as the MD-380; not tested |
| Baofeng DM-1701 / Retevis RT84 | **Experimental**: shares the MD-UV3x0 radio and audio drivers and most features that use them. Only a first test by one tester, who reports a frequency several 100 Hz too low (see [Known limitations](#known-limitations)) |
| All other OpenRTX targets | Built by CI only, untested. Prefer the [official OpenRTX releases](https://github.com/OpenRTX/OpenRTX/releases) |

## Features of this fork

What this fork adds to OpenRTX v0.5.0 on the **MD-UV380 / MD-UV390 / RT3S**, as of 1.0.0-beta.6.
The [MD-380 / MD-390 / RT3](#md-380--md-390--rt3) has its own section below.
Entries marked 🔧 are built in but not tested on a radio yet, ✅ / 🔧 means partly tested.
Everything without a mark was tested on one RT3S; builds, dates and measured values are in
[Test status in detail](#test-status-in-detail).

### M17

- **M17 through the radio's own baseband chip** (HR_C6000 modem) instead of the analog audio
  paths, on by default. The symbol error (EVM) drops from about 6 % to about 4 % at the same
  receive sensitivity. Port of upstream draft PR 596 by Ryan Turner. ✅ / 🔧 (measured on a test
  bench and used for voice between two radios, no longer voice test over a hotspot or repeater yet)
- **M17 without the hardware modification**: the microphone also goes through the baseband chip, on
  by default, with less noise than through the modified path. Also from PR 596. ✅ / 🔧 (tested on a
  modified RT3S only)
- **Destinations** on the radio: reflectors and stations in two lists, link, unlink, ECHO and INFO
  without a PC, saving a station from *Last Heard*, function key + channel knob as a shortcut.
  ✅ / 🔧 (choosing a destination tested, the shortcut and the two lists not)
- **Messages (SMS)**, on top of the upstream messages: waits for a free channel, templates,
  recipient list, reply and forward, a notice for new messages, and an inbox that survives
  power-off. ✅ / 🔧 (sending and receiving tested, protection against power loss not)
- **Who is talking**: callsign of the station held for 10 s after the over, also the real sender
  behind MMDVM hotspots that send it, with relay, reflector and meta text.
- **Distance and direction** to stations that send a position; your own locator can be sent
  without GPS.
- **Last Heard log** kept in flash and readable in FM too (both since 1.0.0-beta.6): date and time,
  duration, level, destination. ✅
- **Microphone and speaker settings**: gains relative to the default (0 dB), soft limiter, voice
  filter, bass and treble for both directions. ✅ / 🔧 (microphone side tested, speaker side not)
- **BERT** (bit error test) for transmit and receive, as in the M17 specification.

### FM

- **Repeater shift in the VFO**, by hand or automatically by band plan (IARU regions 1 to 3).
- **DTMF**: send with the keypad while PTT is held, four stored sequences; received digits are
  shown. ✅ / 🔧 (sending tested, receiving not)
- **1750 Hz tone burst** and monitor on the function key. 🔧
- **CTCSS tail elimination** when transmitting and receiving. ✅ / 🔧 (no repeater with phase
  reversal tested yet)
- **CTCSS hold**: a tone loss of up to 200 ms no longer interrupts the audio. 🔧
- **Squelch**: off really opens it, and with a tone squelch the audio mutes as soon as the carrier
  ends.
- **Microphone gain** set separately for 12.5 and 25 kHz, selectable pre-emphasis and
  de-emphasis, compressor and microphone AGC (the last two for experiments).

### Radio, display and operation

- **TX power 0.1 / 0.2 / 0.5 / 1 / 2.5 / 5 W**, from measured output, for example 100 mW next to a
  hotspot. 2 m has its own table for the steps up to 1 W.
- **Scan** of channels, memory banks or the VFO band.
- **Device Memory**: save up to 64 channels on the radio itself and edit them there.
- **Signal meter in dBm**, calibrated for each band, with the squelch set in dBm on the same scale.
- **Display dimming** down to a very dark level and an adjustable standby brightness; green LED flash in standby.
- **Battery display** from a measured discharge curve, as icon, percent or both.
- **Menu sorted by use**: entries that do nothing in the current mode are hidden, the channel knob
  changes values directly, `*` starts the scan (long: save the channel).
- **PTT works in menus**: it closes the menu and transmits at once.
- **Transmit timeout** of 3 minutes on fresh settings, against a stuck PTT.
- **Frequency trim** of the reference oscillator for RX and TX, set over USB.
- **Info > Test Page** with live values and test signals (FM tones, M17 patterns, BERT).

### With a PC (USB)

- Codeplug, device settings, full backup including calibration data (qRTX cannot write it back
  yet), firmware backup and firmware update with [qRTX](#qrtx), started from the PC without a menu on the radio.
- **Bootloader without key combination**: qRTX asks, you confirm on the radio.
- Live values, M17 messages and the Last Heard log can be read by qRTX. ✅ / 🔧 (the commands are
  tested on the test bench, the current message page of qRTX not with a radio)
- Test mode for a measuring setup: transmits only after confirmation on the radio, at most 1 W
  and 30 s.

### MD-380 / MD-390 / RT3

New in 1.0.0-beta.3: the same functions as on the RT3S except GPS, **without any hardware
modification**. Tested on one UHF MD-380.

- M17 voice and messages in both directions. Transmitting uses the modem of the HR_C5000 baseband
  chip, received speech comes from the speaker with the volume knob working.
- CTCSS and DTMF in both directions, CTCSS tail elimination.
- TX power 0.1 / 0.2 / 0.5 / 1 / 2.5 / 5 W, signal meter in dBm, frequency trim.
- Device Memory, M17 stations, message inbox and Last Heard log. 🔧 (no test of their own on this
  radio)
- Since 1.0.0-beta.4 it reads the OpenRTX codeplug (RTXC) that [qRTX](#qrtx) writes. Without one, the
  TYT codeplug on the radio is used as before.
- Settings, codeplug and backup over USB with qRTX, switching to the bootloader over USB. ✅ / 🔧
  (reading the settings and writing a channel tested, the rest not)

## What was fixed

Problems of OpenRTX v0.5.0 on these radios that this fork fixes. The status is the same as in the
[tables below](#test-status-in-detail). Values were measured on one RT3S.

### M17

| Problem | Now | Status |
| --- | --- | :---: |
| Clicks while transmitting: the microphone was sampled slightly too fast, so a 20 ms voice frame was lost about every 52 s | Exact 48 kHz sample rate, no lost frames in the recordings | ✅ |
| Noise bursts when an audio block was late (wrong half of the buffer was converted) | The right half is converted | ✅ |
| Hissing sounds above 4 kHz were partly folded back into the voice as whistling tones | Proper decimation filter for the microphone | ✅ |
| Carrier about 3 kHz off when the transmission starts | About 1 kHz, settling faster (analog path) | ✅ |
| M17 carrier 330 to 380 Hz above the FM carrier | Within about 25 Hz | ✅ |
| Transmit signal too strong at very low audio frequencies, symbol error 9 to 10 % | 5 to 6 % on the analog path, about 4 % with the chip modem | ✅ |
| The callsign of the other station vanished at the end of the over and during short fades | Held for 10 s | ✅ |
| No audio after joining a running transmission when its meta data changes (also proposed upstream, [PR 627](https://github.com/OpenRTX/OpenRTX/pull/627)) | Link setup data is collected correctly | ✅ |
| A message (SMS) was often not decoded by the hotspot, because the transmitter was still settling | Longer preamble (480 ms) before a message | ✅ |
| During a fade one syllable was repeated for the whole gap | At most 80 ms, then silence; short dropouts no longer lose the signal | ✅ / 🔧 |
| M17 receive stayed dead after pressing PTT while transmitting was blocked | Reception continues | 🔧 |
| With GPS on, the meta text was sent as wrong positions | Position and text are marked correctly | 🔧 |
| Data streams were played as noise | Only voice is played | 🔧 |

Chirping that is still heard over an MMDVM hotspot can come from the hotspot: on the hotspot used for
the tests it was caused by bit errors of the modem firmware, not by the radio.

### FM

| Problem | Now | Status |
| --- | --- | :---: |
| After using M17, FM kept wrong receive and transmit levels until the radio was restarted | FM levels are restored | ✅ |
| Speech far over the 12.5 kHz channel limit (peaks up to about 12 kHz deviation) | Default gain lowered, peaks at about 2.5 kHz | ✅ |
| Pre-emphasis was applied twice | Applied once by default (stored settings are kept) | ✅ / 🔧 |
| The repeater offset was lost with the next frequency typed into the VFO | The offset stays within the band | ✅ |
| The green LED lit on a carrier without the right CTCSS tone, although the speaker was muted | Green only when the squelch opens, green and red for a signal without the tone | 🔧 |

### Radio and operation

| Problem | Now | Status |
| --- | --- | :---: |
| Upper half of the volume knob distorted, with a jump in the middle | The knob covers only the clean range | ✅ |
| Steps of the channel knob were lost, or lagged 3 s after the last change | Every step counts, no lag | ✅ |
| Signal meter up to 11 dB wrong, and S-units on the HF scale (about 20 dB low on 2 m and 70 cm) | Calibrated for each band, VHF/UHF scale | ✅ |
| Battery showed about 50 % with only 15 to 20 % left, and dropped at every PTT press | Measured curve, value held while transmitting | ✅ |
| Holding the green key counted twice: it could clear the callsign or confirm *Default Settings* | A long press counts once | ✅ |
| A key in the macro menu (macro key + number) could act twice | Acts once | 🔧 |
| Channel selection stopped at DMR channels, which OpenRTX cannot use | Only FM and M17 channels are listed | ✅ |
| *Backup & Restore* did nothing on this radio | Backup over USB with qRTX; writing a full backup back is not in qRTX yet | ✅ |

Fixes for bugs that only existed in test builds of this fork are not listed.

## Measured on the bench

One RT3S and one MD-380, 31 Dec 2026, before and after the transmitter changes of 1.0.0-beta.6, by
cable into an SDR. Other units may differ. Method, uncertainties and all figures, including output
power, harmonics and M17: **[Bench measurements](meta/measurements/2026-12-31/README.md)**.

**FM deviation at the limit, with and without CTCSS.** A CTCSS tone used to come on top of the
limited voice, up to 2.78 kHz on a 12.5 kHz channel and 5.66 kHz on a 25 kHz channel (RT3S). Now
the test signal peaks at no more than 2.48 and 5.00 kHz. Very loud speech on the MD-380 reached
5.07 kHz once, for 0.03 ms.

![Highest peak deviation of both radios before and after, against 2.5 and 5 kHz](meta/measurements/2026-12-31/02-fm-deviation.png)

**The MD-380 waits until its frequency is settled before it raises the power.** The carrier used to
need about 10 ms on the air to come within 200 Hz; a plain carrier is now never more than 272 Hz off
(12 starts at 1 W). Not solved yet: with speech in FM it still starts 1 to 2.5 kHz low and settles
within about 20 ms.

![Power and carrier error of the MD-380 in the first 20 ms, before and after](meta/measurements/2026-12-31/03-md380-tx-start.png)

**The RT3S drifts less after pressing PTT.** In the first 3.5 s the carrier moves by 37 Hz at 435 MHz
(before 149 Hz) and 15 Hz at 145 MHz (before 31 Hz).

![Carrier frequency of the RT3S over 3.5 seconds, before and after](meta/measurements/2026-12-31/05-rt3s-drift.png)

## Test status in detail

<!--
  Status table: update this section when a feature is tested or changes.
  Keep one row per feature, and always name the build and date of a test.
-->

**Status as of 1.0.0-beta.6 (31 Dec 2026).** Beta.6 changed menus, messages, Last Heard, the start on the
last channel and the FM transmit audio of the DM-1701. Deleting messages, saved channels in *All
channels* and Last Heard were tested with the test builds of 29 and 30 Dec, the DM-1701 by ear on one
radio. The [release notes](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases/tag/v1.0.0-beta.6)
list the rest.

Beta.5 (`b6ecc4d`, 28 Dec) changed the FM transmit audio (gains,
pre-emphasis stage and limiter of the MD-UV3x0) and M17 reflector destinations. These were tested with
the test builds of 27 and 28 Dec, the published beta.5 itself only by a short check. The
rest was not tested again since 1.0.0-beta.4 (`33d745a`, 25 Dec). That firmware differs from 1.0.0-beta.3
(`95f53fd`) only in the codeplug format on the MD-3x0. The bench tests and the test of both radios
against each other were made on 25 Dec with the test builds `d117b70` and `8b2f756`. Beta.3 added
two level changes to `8b2f756` (M17 microphone gain default 30 dB on the MD-UV3x0, quieter received
M17 speech on the MD-380), checked by ear. The published files of beta.3 and beta.4 were checked on both
radios: version shown, M17 voice in both directions and a message. Older rows keep the build and date of their test.

At a glance (rows of the tables below):

| Area | ✅ Tested | ✅ / 🔧 Partly tested | ⚠️ Limited | 🔧 Built only |
| --- | :---: | :---: | :---: | :---: |
| M17 | 12 | 6 | 0 | 3 |
| FM | 9 | 2 | 2 | 2 |
| Radio, display, battery | 13 | 3 | 0 | 1 |
| MD-380 / MD-390 / RT3 | 9 | 1 | 0 | 1 |
| Measuring and USB | 8 | 1 | 0 | 2 |

Legend:

- ✅ **Tested**: tested on hardware (one Retevis RT3S; in the MD-380 table one MD-380), with build and date.
- 🔧 **Built**: builds and passes CI (and unit tests where they exist), not tested on a radio yet.
- ⚠️ **Limited**: works, but with a known limitation (see [Known limitations](#known-limitations)).

Measurements were made with an RTL-SDR (IQ recordings, not level- or frequency-calibrated, so
only deviations, tones and frequency *differences* are meaningful), a USRP B210, a LibreSDR, a
tinySA Ultra and a multimeter.

### M17

| Feature | Status | Evidence |
| --- | --- | --- |
| TX audio chain: exact mic sample rate, decimation filters, PWM/DAC buffer sync | ✅ | IQ recordings 13-14 Dec: own TX decoded without errors (406/406 frames), M17 cal deviation 3.22-3.37 kHz (spec 3394 Hz ±5 %), symbol rate 4799.97 Bd |
| M17 mic gain with soft limiter, and mic filter. The menu shows the gain relative to the default, -6 to +6 dB; 0 dB is a gain of 30 dB on the MD-UV3x0, MD-3x0 and DM-1701 | ✅ | 21 Dec, one voice, RT3S by cable into a USRP B210: 36 dB is about 4 dB louder than 30 dB, no clipping; 22 Dec (test74): four voice transmissions without clipping. Gains above 36 dB not tested |
| Transmit equalizer for the analog path (`m17_tx_eq`, on by default) | ✅ | 21 Dec, by cable into a USRP B210: symbol EVM 9.0-9.8 % without, 5.2-6.3 % with. Values measured on **one** radio |
| TX LED: red, yellow only on strong microphone overdrive | 🔧 | test75. Yellow not triggered on the test bench |
| M17 carrier correction (`m17_dc`, default -27, -33 up to 1.0.0-beta.5; DM-1701 since 1.0.0-beta.6: +35, from the measurements of one radio, not tested as a default) | ✅ | test61, 20 Dec, M17 carrier vs FM carrier: +4/+5/+7 Hz at 435 MHz, 0/+5/-14 Hz at 145.5 MHz (before: about +330..+380 Hz). 31 Dec, chip modem, against a GPSDO and the settled FM carrier: -67 / -52 Hz with -33, +13 / +16 Hz with -27 (435 / 145 MHz). Default measured on **one** radio only |
| M17 through the HR_C6000's own modem (USB setting `m17_chip`, on by default; port of upstream draft PR 596 by Ryan Turner) | ✅ / 🔧 | test73/74, 22 Dec, one RT3S by cable into a USRP B210, analog / chip: symbol EVM 5.6-6.1 / 3.6-3.8 % at 435 MHz, 6.1-6.5 / 3.9-4.3 % at 145.5 MHz; 5 % bit error point equal within 0.3 dB; carrier within 16 Hz of the FM carrier; voice decoded without gaps. Test75, 23 Dec: also as the default, with SMS in both directions and BERT; carrier within 23 Hz. 25 Dec (8b2f756): voice five times in each direction to and from an MD-380, SMS both ways. Voice over a hotspot or repeater, longer listening and other radios not tested |
| M17 microphone through the HR_C6000's codec (USB setting `m17_chip_mic`, or code 17642 typed on Info > About; on by default, with the chip's modem only; from upstream draft PR 596 by Ryan Turner) | ✅ / 🔧 | 23 Dec, one RT3S **with** the microphone modification, test builds a474ff60 and c1e5ec7b: speech over pauses 41.6 dB against 34.4 dB through the ADC (one take each), preferred in a blind test by its speaker; symbol EVM as before; no lost voice frames; normal speech 2-3 cm from the microphone 14 dB below the codec's full scale (one second evaluated). Setting and code checked on the radio. Very loud speech and a radio without the modification not tested. In one of the takes a gap and a spike in the last samples, cause unknown |
| No restart from used-up memory: Codec 2 in its own fixed memory, one voice thread kept from power-on | ✅ / 🔧 | 25 Dec: 28 transmissions with SMS without restart (4d10f25); free memory stable over two rounds of voice, SMS and FM/M17 changes (8b2f756). One earlier restart while transmitting on the analog path fits this cause, but that it is cured is not proven |
| HR_C6000 M17 input kept on in RX (TX start offset roughly halved) | ✅ | test25, 14 Dec: no RX noise, start offset roughly halved |
| Remote callsign hold, FROM label, meta text | ✅ | Daily use with the test builds, 14-20 Dec (owner's check, no single dated test) |
| Position: locator, distance, sending own locator | ✅ | Dec 14 (PR #19), via ECHO |
| Destinations: reflectors and stations, link/unlink/ECHO/INFO from the radio | ✅ / 🔧 | Destination selection tested via hotspot (test30, 15 Dec). F1 + knob shortcut and Destinations tabs: built, not tested |
| M17 SMS: channel access, 480 ms packet preamble, templates, echo mark, inbox in flash | ✅ / 🔧 | Sending and echo via hotspot tested (test34, 15 Dec), both directions with umlauts on the test bench (test71, 21 Dec). Power-fail safe storage (PR #52): built |
| Persistent Last Heard log in flash (time, duration, dBm, destination), shown in FM too | ✅ | Up to 1.0.0-beta.5 never stored on the radios (fixed after it). 29/30 Dec, owner's check: a station heard is still listed after off and on, in FM too, with date and time; read and cleared with qRTX |
| RX: late entry, link setup rebuilt from LICH segments also when META changes | ✅ | test75, 23 Dec, test bench: callsign shown after joining a running transmission. Unit tests. Also proposed upstream (OpenRTX#627) |
| RX: stream end per spec (EOS, lock lost after 6 missed syncs) | 🔧 | test62+ |
| BERT receive (Test Page counts bit errors) | ✅ | test61, 20 Dec: USRP B210 as source over ~1 m of air, receiver locked from about -93 dBm (435 MHz) / -86 dBm (145.5 MHz), 0 errors in 39 373 bits after FEC. Lock only on an LSF at the start, so this is an acquisition threshold, not a sensitivity figure |
| BERT as in the spec (no LSF, preamble + BERT frames) | ✅ | test68/69, 20 Dec, USRP B210 as source at -84 dBm: entry in the middle of a BERT stream with 0 errors. Radio-to-radio not tested |
| Only Codec 2 3200 voice streams are played as voice; reserved TYPE bits are ignored (1.0.0-beta.2 muted some gateway announcements because of them) | 🔧 | Unit tests and a simulation on the PC, 25 Dec. Not checked with a real announcement |
| RX fade handling: damaged sync decoded while locked, lost voice frames concealed (max 80 ms), BERT resync per spec | ✅ / 🔧 | test68/69, 20 Dec, B210 at -84 dBm: lock held through dropouts up to 200 ms (exactly 25 bit errors per dropout), 100 ms dip of 20 dB without errors. Sound of the voice concealment not yet listened to; radio-to-radio not tested |
| BERT totals since power-on in `ORTX-STAT` | ✅ | test69, 20 Dec, test bench |

### FM

| Feature | Status | Evidence |
| --- | --- | --- |
| Mic gain NFM / FM. The menu shows it relative to the default, -6 to +6 dB (on the MD-3x0 up to +1 for NFM and +3 for FM). 0 dB is -1 / -3 dB of the driver on the MD-UV3x0 and, not measured there yet, the DM-1701, -4 / -3 on the MD-3x0; it was -9 / -6 everywhere up to 1.0.0-beta.4, stored values are kept | ✅ / ⚠️ | Values of the driver, as over USB. test61, 20 Dec, speech sample at 6-7 cm, peak (p99.9) deviation: NFM -9 dB 1.36 kHz, -3 dB 2.70 kHz (limiter at 2.5 kHz reached); FM 25 kHz -6 dB 1.63 kHz, 0 dB 3.48 kHz. 27 Dec, compressor off: NFM -4 dB 2.65 kHz. 28 Dec, normal speech with the limiter, highest peak: FM 25 kHz -6 dB 1.87 kHz, -3 dB 3.70 kHz, 0 dB 4.10 kHz. All on an RT3S. MD-380, 28 Dec, with its limiter: NFM -4 dB 2.27 kHz with normal and 2.31 kHz with loud speech, FM 25 kHz -3 dB 4.42 kHz with normal speech |
| FM deviation limiter: MD-UV3x0 (since 1.0.0-beta.5), MD-3x0 and, since 1.0.0-beta.6, DM-1701 (values of the MD-UV3x0, not measured) | ✅ | RT3S, 28 Dec, loud speech with the highest gain, highest peak on 12.5 kHz channels 9.95 kHz without and 2.07 kHz with it. 25 kHz channels: 4.56 kHz with it |
| 200 ms TX pre-roll + mic band-pass (TX start) | ✅ | IQ test39/40, 16 Dec |
| FM deviation at the limit, with and without CTCSS (1.0.0-beta.6; DM-1701 with the values of the MD-UV3x0, not measured) | ✅ | 31 Dec, two tones at full scale, highest peak without / with CTCSS. RT3S 2.49 / 2.49 kHz (12.5 kHz) and 4.97 / 4.98 kHz (25 kHz), before 2.40 / 2.78 and 4.97 / 5.66. MD-380 2.44 / 2.47 and 4.96 / 4.99 kHz. Confirmed with the final values: at most 2.48 / 5.00 kHz (RT3S, 3759aec) and 2.48 / 4.97 kHz (MD-380, ecd1019) |
| Carrier steady from the start of a transmission, MD-UV3x0 (1.0.0-beta.6) | ✅ | 3759aec, 31 Dec, one RT3S: drift about 25 Hz at 435 MHz and 10 Hz at 145 MHz. Before, 31 Dec: about 150 Hz high at 435 MHz and 30 Hz at 145 MHz at the start, settled after 3 s |
| CTCSS | ✅ | IQ test34, 15 Dec: 67.0 Hz, 363 Hz deviation, clean |
| DTMF send (A-D on keys, stored sequences) | ✅ | IQ test34, 15 Dec: tone frequencies exact. DTMF receive display: not verified |
| Pre-/de-emphasis setting (double / single / off), default **single** | ✅ / 🔧 | Measurement (test34) recommends single. New default since test67 (stored values are kept): built. Since 1.0.0-beta.6 the MD-UV3x0 and the DM-1701 only have on and off, a stored double counts as on |
| Mode (VFO or channel), channel and bank kept over power-off, the VFO keeps its own frequency (since 1.0.0-beta.6) | ✅ / 🔧 | 29 Dec, one DM-1701: starts on the last channel. Unit tests; MD-UV3x0 and MD-3x0 not tested |
| VFO repeater shift, auto shift | ✅ | FM via repeater during the test builds, 14-20 Dec (owner's check, no single dated test) |
| Settings > Audio: FM compressor, mic AGC | ✅ | test61, 20 Dec, same speech sample: compressor point 11 gives 1.75 kHz with quiet parts strongly raised; AGC level 4 gives 1.21 kHz, hardly any effect |
| CTCSS hold (`ctcss_hold`, default 200 ms) | 🔧 | test75. No test of its own yet |
| 1750 Hz tone burst and monitor on the function key | 🔧 | Built |
| CTCSS tail elimination, TX (phase shift in the last 200 ms) | ✅ | test63, 20 Dec, bench: tone present for the whole transmission, shift 200 ms before the end at all settings (120/180/240) |
| CTCSS tail elimination, RX (mute on the shift of the received tone, max 400 ms) | ✅ / ⚠️ | test66, 20 Dec, B210 as station: squelch closes 170-290 ms before the carrier ends at 180° and 120°, following transmissions normal, 435 and 145.5 MHz. On a real repeater (438.450 MHz, which sends no phase shift but drops CTCSS ~0.4 s before the carrier) no noise tail with Off/180/240. A repeater that really sends a phase shift is not tested |
| Squelch off opens the squelch | ✅ | 25 Dec (4d10f25), by ear |
| Tone squelch mutes when the carrier ends | ✅ | 25 Dec (8b2f756), CTCSS 88.5 Hz between RT3S and MD-380, tail elimination off, by ear |
| Mic level bar while transmitting | ✅ M17 | Not in FM: the level the AT1846S reports on the MD-UV3x0 does not change with speech (RT3S, 28 Dec) |

### Radio, display, battery

| Feature | Status | Evidence |
| --- | --- | --- |
| TX power 0.1 / 0.2 / 0.5 / 1 / 2.5 / 5 W | ✅ | 14 Dec, 435 MHz, full battery: 0.11 / 0.18 / 0.49 / 1.00 / 2.50 / 4.80 W. 2 m with its own table (test75, 23 Dec): 0.1 / 0.5 / 1 W give 91 / 459 / 877 mW; 2.5 and 5 W not measured on 2 m |
| Frequency trim of the reference oscillator (`ref_trim`, RX and TX) | ✅ | test72, 21 Dec: 5 steps move FM and M17 by about 210 Hz at 435 MHz, back to 0 is exact |
| Receive trim per band (`rx_trim_vhf`, `rx_trim_uhf`, default 0) | ✅ / 🔧 | 21 Dec, test bench: the receive filter follows 1:1 at 435 MHz. The stored setting itself has no dated test |
| FM volume extended downwards | ✅ | 25 Dec (4d10f25), by ear |
| Transmit timeout 3 minutes on fresh settings (was off) | 🔧 | Built. Stored settings are kept |
| Volume knob range, channel knob, FM gains after M17 | ✅ | Daily use, 14-20 Dec (owner's check, no single dated test) |
| RSSI calibrated per band, linear dBm meter, squelch in dBm | ✅ / 🔧 | Calibration against tinySA, 16-17 Dec (one radio). Squelch in dBm partly tested (test47) |
| Battery: measured Li-ion curve, voltage correction, icon / percent | ✅ | test55, 19 Dec: 8.31 V shown at 8.355 V (multimeter); ~45 mV pack-dependent offset |
| Backlight dimming (1 kHz PWM, lowest level about 5 %) and standby brightness | ✅ | 25 Dec (4d10f25), by eye. A very faint whine at low levels can be heard |
| Standby LED heartbeat | ✅ | Reported 23 Dec on the RT3S (owner's check, build not noted) |
| Scan, channel lists without DMR channels, banks | ✅ | test27, 14 Dec |
| Device Memory: channels saved on the radio, editable | ✅ / 🔧 | test27, 14 Dec. Power-fail safe journal (PR #52): built |
| PTT inside a menu leaves the menu and transmits | ✅ | Reported 23 Dec on the RT3S (owner's check, build not noted) |
| Calm main screen, macro tiles, menus regrouped, knob changes values in settings | ✅ | Daily use, test24-test66 (14-20 Dec; owner's check, no single dated test) |
| Boot splash and About screen of this fork | ✅ | Shown on every test build, test17-test71 |
| Fork version from the release tag (`1.0.0-beta.N`) in Info > Build, About and the `ORTX?` ident | ✅ | `ORTX?` checked on the test bench (test72, 21 Dec). Info > Build on both radios with 1.0.0-beta.3 and beta.4, 25 Dec |
| Main menu sorted by use, entries of the other mode hidden, `*` shortcuts (short: scan, long: Save Channel) | ✅ | test71, 21 Dec: owner's check, regression run passed |

### MD-380 / MD-390 / RT3

One UHF MD-380 without hardware modification, 24 and 25 Dec, at 435 MHz unless noted.

| Feature | Status | Evidence |
| --- | --- | --- |
| M17 transmit through the HR_C5000's own modem and codec | ✅ | Symbol EVM 6.1-6.2 %; 30 s without bit errors in 146 757 bits; voice received by the RT3S five times |
| M17 receive, speech on the speaker with the volume knob | ✅ | Voice from the RT3S five times (8b2f756). Level lowered afterwards, clean by ear (c15c604) |
| M17 SMS in both directions | ✅ | With the RT3S (8b2f756) |
| TX power 0.1 / 0.2 / 0.5 / 1 / 2.5 / 5 W | ✅ / 🔧 | 1 / 2.5 / 5 W give 1.00 / 2.35 / 4.83 W (ecd1019, 31 Dec). Steps below 1 W measured and set at 431, 435 and 439 MHz. Harmonics at 0.1 W not measured |
| FM deviation including CTCSS | ✅ | 2.45 / 4.58 kHz at 12.5 / 25 kHz (d117b70) |
| CTCSS receive, DTMF receive, tail elimination | ✅ | Opens with 88.5 Hz only, digits 0-9 shown, tail elimination at 180° (4d10f25) |
| Signal meter in dBm | ✅ | Within 2 dB from 400.5 to 479.5 MHz against the B210 |
| Clean start and end of a transmission, same carrier with and without CTCSS (1.0.0-beta.6) | ✅ | ecd1019, 31 Dec, 430 to 440 MHz, repeater shift 0 and ±7.6 MHz: at most 0.3 kHz off the channel while the power rises, below 0.2 kHz after 1 ms, before more than 100 kHz. Carrier 4 to 7 Hz higher with a tone, before 125 Hz lower |
| Frequency trim (`ref_trim`) | ✅ | 13.8 Hz per step at 435 MHz, linear (b48ce4f) |
| OpenRTX codeplug (RTXC) and device settings over USB with qRTX | ✅ | Settings read, a channel written with qRTX on Linux and seen on the radio (`33d745a`, 25 Dec) |
| Memory use | ✅ | No restart in the tests, free memory stable over two rounds (8b2f756) |
| Device Memory, M17 stations, message store, Last Heard log, bootloader over USB | 🔧 | Same code as on the RT3S, no recorded test on this radio |

### Measuring and USB

| Feature | Status | Evidence |
| --- | --- | --- |
| Info > Test Page: RSSI, BER, sync, battery, MCU temperature and more | ✅ | Used during the bench tests, test58-test61 |
| Test signals: FM 1 kHz / two-tone / carrier, M17 cal / outer / inner / mute / BERT | ✅ / 🔧 | FM 1 kHz: 2403 Hz deviation on both bands (test58). M17 cal checked (test58-61). BERT: see M17 |
| USB host protocol for qRTX: codeplug, full backup/restore, firmware backup, `ORTX-GET` / `ORTX-SET`, `ORTX-BATT`, `ORTX-BOOTLOADER` | ✅ | Backup, firmware update and bootloader entry over qRTX tested (test34, 15 Dec) |
| Restore verified by read-back (PR #52) | 🔧 | Built |
| `ORTX-STAT` live values | ✅ | Read by the test bench scripts, test58-test61 |
| `ORTX-TEST` test mode for a test bench (lower-case commands, TX only after ENTER on the radio, max 1 W, max 30 s) | ✅ | test bench 20 Dec, test58-test61 |
| `ORTX-TEST`: a USB bus reset ends the test mode (`stop=usb`) | ✅ | test68/69, 20 Dec, test bench |
| Last transmission (`last_*`: mic peak, duration, frames, clipping) in `ORTX-STAT` | 🔧 | test67+ |
| `ORTX-TEST rxctcss`: tone squelch of the test channel | ✅ | Used for the RX tail tests, test63-test65, 20 Dec |
| `ORTX-SMS`: send an M17 SMS from a host tool | ✅ | test64, 20 Dec, bench: sent in 1.2-1.5 s |
| `ORTX-SMS list / info / read`: read the inbox over USB; received text kept as UTF-8 | ✅ | test68/69, 20 Dec, test bench: list/info/read incl. 110 characters, messages to other callsigns dropped, original UTF-8 text (test69) |

## Known limitations

- **One radio of each type.** All tests and calibrations (RSSI, battery, M17 carrier correction)
  were made on one Retevis RT3S and one MD-380. Other units of the same model may differ.
- **Absolute frequency** depends on the unit and has to be set per radio (`ref_trim`, in qRTX).
  Against a GPS-disciplined reference on 31 Dec, uncorrected at 435 MHz: RT3S 39 Hz low, MD-380
  978 Hz low. Temperature moves it by some 10 Hz ([measurements](meta/measurements/2026-12-31/README.md)).
- **MD-380, FM speech**: the carrier starts 1 to 2.5 kHz low and settles within about 20 ms, probably
  because the microphone path opens. Not seen in M17.
- **RT3S on 2 m**: the second harmonic is -18.7 dBm at 0.1 and 1 W. It meets EN 301 783 (-13 dBm) but
  not the stricter 60 dB guide value of the German BNetzA order 33/2007 (not checked whether it still
  applies).
- **M17 receive fixes** for fading signals were measured only with a USRP B210 as the source; the
  voice concealment has not been listened to, and the stream-end fix has no hardware test of its
  own yet.
- **M17 chip modem**: measured on one radio only. It uses the DMR calibration of each radio for the
  deviation; a radio with a stored value of 204 or more transmits with too little deviation. The
  analog path can be selected in qRTX (*Device Settings*, Ctrl+Shift+M, *M17 Modem*).
- **M17 without the hardware modification** on the MD-UV3x0 was measured on a modified radio only.
  The analog M17 path still needs the modification.
- **MD-380 / MD-390 / RT3**: plugging or unplugging the USB cable keys the radio for about 0.4 s,
  so keep an antenna or dummy load connected. VHF units, the MD-390 and the RT3 are not tested. A
  long DMR contact list of the vendor firmware could reach the flash area used for the Last Heard
  log (not seen on the tested radio). Writing a codeplug with qRTX replaces the flash area from
  0x110000 up to 0x1A0000, where some radios with md380tools keep a DMR user list: make a full
  device backup first.
- **CTCSS hold**: without tail elimination up to 200 ms of noise can follow the end of a
  transmission.
- **Going back to 1.0.0-beta.1 or older** resets all settings to defaults. Make a backup with qRTX first.
- **CTCSS tail elimination on receive** is not tested with a repeater that really sends a phase shift.
- **BERT** since test62 follows the spec and cannot be received by older builds of this fork.
- **Mic and USB share a jack**: the microphone does not work while the USB cable is plugged in.
- **SMS via hotspot** needs modem firmware that knows the M17 packet sync (for example
  `juribeparada/MMDVM_HS`); stock `g4klx/MMDVM_HS` does not pass M17 packets.
- **Lowest volume step** is still fairly loud in M17; in FM it is quieter since 1.0.0-beta.3.
- **DM-1701**: only a first test by one tester, who reports a frequency several 100 Hz too low while
  the stock firmware is correct. The cause is open. Since 1.0.0-beta.6 the default M17 carrier
  correction is +350 Hz, from that one radio; the frequency trim corrects others by hand. Built in
  but never tested on this radio: power below 1 W (shown with "~", the steps were measured on an
  RT3S), the chip modem for M17 (off, USB setting `m17_chip`), the M17 low shelf correction (off,
  `m17_tx_eq`), the USB test mode and switching to the bootloader over USB. If the bootloader does
  not start by itself after that switch, start it with the buttons. A settings backup must not be
  moved between a DM-1701 and an RT3S: the stored M17 modem choice means the opposite there.
- All other radios are untested.
- Not implemented from the M17 spec: ECDSA signatures, packet types other than SMS, Voice+Data,
  hashed addresses. Encryption is deliberately not implemented.

## qRTX

[**qRTX**](https://github.com/UnImAtrIXzEr0/qRTX) is the matching programming software for
Linux and Windows, based on [qdmr](https://github.com/hmatuschek/qdmr): codeplug, M17 reflectors
and stations, device settings, backups and firmware updates over USB. It only talks to radios
that run this fork. Its packages are published in the
[release repository](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases) too.

## Building from source

The build is the same as upstream OpenRTX; see the
[compilation instructions](https://openrtx.org/#/compiling). The CI workflow in
`.github/workflows/main.yml` builds all targets and runs the unit tests.

## Credits

This fork only exists because of the work of others:

- **The OpenRTX team** (Niccolò Izzo IU2KIN, Silvano Seva IU2KWO, Federico Amedeo Izzo IU2NUO,
  Frederik Saraci IU2NRO) and all
  [OpenRTX contributors](https://github.com/OpenRTX/OpenRTX/graphs/contributors), for example
  Joseph Stephen VK7JS (voice prompts) and Ryan Turner (M17 SMS, on which the fork's SMS work
  builds).
- **Wojciech Kaczmarski SP5WWP** and the [M17 Project](https://m17project.org) for the open M17
  protocol. The M17 logo on the boot splash is from the M17 Foundation wiki (Creative Commons
  Attribution, see `openrtx/include/ui/m17_logo.h`).
- **David Rowe VK5DGR** and contributors for [Codec 2](https://github.com/drowe67/codec2).
- **Travis Goodspeed** and the contributors of
  [md380tools](https://github.com/travisgoodspeed/md380tools) for reverse engineering these
  radios.
- **Roger Clark** and OpenGD77, which inspired OpenRTX.
- **[radio_tool](https://github.com/v0l/radio_tool)** (v0l and contributors) for the TYT
  firmware format and flashing.
- **Hannes Matuschek DM3MAT** for [qdmr](https://github.com/hmatuschek/qdmr), the base of qRTX.

## License

The firmware is free software under the **GNU General Public License, version 3 or later**
(`LICENSES/GPL-3.0-or-later.txt`), © OpenRTX contributors, plus the changes of this fork under the
same license. It comes **without any warranty**.

Some parts are under other licenses. The authoritative list is `REUSE.toml` and the `LICENSES/`
folder; in short:

| Part | License |
| --- | --- |
| Miosix kernel (`lib/miosix-kernel`) | GPL-2.0-or-later |
| minmea (`lib/minmea`) | WTFPL |
| QRCode (`lib/QRCode`), qdec (`lib/qdec`) | MIT |
| Adafruit fonts | Ubuntu Font Licence 1.0 |
| Pictogrammers icons, CMSIS headers | Apache-2.0 |
| STM32F405 USB driver | MCD-ST Liberty SW License Agreement V2 |
| NXP/Freescale and STM32 vendor headers | BSD-3-Clause; Artery headers BSD-3-Clause-Clear |
| `scripts/dfu-convert.py` | LGPL-3.0-only |
| `uf2conf.py` and related files | MIT (Microsoft Corporation) |
| M17 logo (`openrtx/include/ui/m17_logo.h`) | CC-BY-4.0 (M17 Foundation) |

Fetched at build time (meson subprojects, not part of this repository):
Codec 2 (LGPL-2.1), radio_tool (GPL-3.0, host tool), TinyUSB (MIT), XPowersLib (MIT).

"OpenRTX", "M17", "TYT", "Retevis" and other names are used only to describe compatibility; this
fork is not affiliated with or endorsed by their owners.

## About upstream OpenRTX

OpenRTX is a free and open source firmware for digital amateur radio devices, top-down designed
with modularity, flexibility and performance in mind. For the official firmware, documentation
and supported devices visit [openrtx.org](https://openrtx.org) and the
[upstream repository](https://github.com/OpenRTX/OpenRTX). To support the OpenRTX project, see
their [Liberapay page](https://liberapay.com/OpenRTX/donate) and
[translation on Weblate](https://hosted.weblate.org/projects/openrtx/).

The upstream disclaimer applies to this fork as well: this project was created for research and
amateur radio use only; the authors are not responsible for improper use of this code which
might lead to unauthorized transmission, reception or any patent infringements.

---

<!-- German version of the text above. Change both together. The evidence tables exist only in English. -->

# Deutsch: OpenRTX, DB2OE Edition (inoffizieller Fork)

Dies ist ein **Fork von [OpenRTX](https://github.com/OpenRTX/OpenRTX)** mit eigenen Erweiterungen für
**M17 und FM auf TYT MD-UV380 / MD-UV390 und Retevis RT3S** (Target `MD-UV3x0`) und seit
1.0.0-beta.3 auch auf **TYT MD-380 / MD-390 und Retevis RT3** (Target `MD-3x0`).

> [!IMPORTANT]
> **Das ist keine offizielle OpenRTX-Version.** Die Änderungen in diesem Fork hat Dennis, DB2OE,
> entworfen und auf dem Band getestet. Geschrieben wurden sie zusammen mit Claude (einem
> KI-Programmierassistenten von Anthropic). Sie sind nicht Teil des ursprünglichen OpenRTX, und das
> OpenRTX-Team leistet dafür keine Unterstützung. Bitte melde Probleme mit diesem Fork nicht beim
> OpenRTX-Projekt, sondern als
> [Issue im Release-Repository](https://github.com/UnImAtrIXzEr0/openrtx-releases/issues).

> [!WARNING]
> **Experimentelle Firmware, nur für den Amateurfunk.** Zum Senden brauchst du eine
> Amateurfunkzulassung. Die Firmware kommt **ohne jede Gewährleistung**, du flashst auf eigene
> Gefahr. Hebe die Hersteller-Firmware deines Funkgeräts auf. M17 braucht den
> [Hardware-Umbau](https://openrtx.org/#/M17/m17?id=hardware-modifications) dieser Geräte nicht mehr:
> getestet an einem nicht umgebauten MD-380, am MD-UV3x0 bisher nur mit einem umgebauten Gerät.

Die Demo oben wurde im Linux-Emulator von OpenRTX mit simuliertem M17-Verkehr aufgenommen
(Rufzeichen außer DB2OE sind erfunden).

## Inhalt

- [Wo du die Firmware bekommst](#wo-du-die-firmware-bekommst)
- [Unterstützte Funkgeräte](#unterstützte-funkgeräte)
- [Funktionen dieses Forks](#funktionen-dieses-forks)
- [Was behoben wurde](#was-behoben-wurde)
- [Am Messplatz gemessen](#am-messplatz-gemessen)
- [Teststand](#teststand)
- [Bekannte Einschränkungen](#bekannte-einschränkungen)
- [qRTX, die Programmiersoftware](#qrtx-die-programmiersoftware)
- [Aus dem Quellcode bauen](#aus-dem-quellcode-bauen)
- [Danksagung](#danksagung)
- [Lizenz](#lizenz)
- [Über das ursprüngliche OpenRTX](#über-das-ursprüngliche-openrtx)

## Wo du die Firmware bekommst

Fertige Firmware, Anleitungen zum Flashen und die Liste der unterstützten Funkgeräte stehen im
Release-Repository
**[UnImAtrIXzEr0/openrtx-releases](https://github.com/UnImAtrIXzEr0/openrtx-releases)** und werden
hier nicht wiederholt. Die Anleitungen sind auf Englisch:

- [Releases](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases): Die aktuelle Beta ist
  [1.0.0-beta.6](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases/tag/v1.0.0-beta.6),
  automatische Test-Builds heißen `test-<Datum>-<Commit>`. Eine stabile Version gibt es noch nicht
- [Kurzreferenz](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/quick-reference.md):
  alle Tasten, Kurzbefehle und Einstellungen am Funkgerät
- [Erstinstallation](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/first-installation.md)
- [Bootloader-Modus](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/bootloader-mode.md)
- [Flashen mit radio_tool](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/flash-with-radio_tool.md)
- [Fehlersuche](https://github.com/UnImAtrIXzEr0/openrtx-releases/blob/main/docs/troubleshooting.md)

Am einfachsten flashst und sicherst du das Funkgerät mit
[qRTX](#qrtx-die-programmiersoftware).

### Zweige im Repository

| Zweig | Inhalt |
| --- | --- |
| `master` | Stand des Forks nach den Hardware-Tests: OpenRTX v0.5.0 (+2 weitere Commits von dort) und die Arbeit dieses Forks. |
| `claude/test-build-all` | Integrationszweig. Jeder erfolgreiche Build wird als Test-Vorabversion veröffentlicht. |
| `claude/*` | Arbeitszweige einzelner Funktionen (Pull Requests). |

## Unterstützte Funkgeräte

Entwickelt und getestet wird der Fork auf dem **MD-UV3x0** (Retevis RT3S) und dem **MD-3x0** (TYT
MD-380), jeweils mit einem Gerät. Der automatische Build erzeugt auch Dateien für die übrigen
OpenRTX-Geräte. Ein Teil der Änderungen am gemeinsamen Code kommt dort ebenfalls an, in diesem Fork
hat das aber niemand getestet. Die Tabelle je Gerät steht im
[Release-Repository](https://github.com/UnImAtrIXzEr0/openrtx-releases#unterstützte-funkgeräte).

| Funkgerät | Stand in diesem Fork |
| --- | --- |
| Retevis RT3S (MD-UV3x0, mit M17-Umbau; Typ MD-UV380 mit GPS) | **Getestet** an einem Gerät |
| TYT MD-UV380 / MD-UV390 | Gleiche Firmware-Datei wie das RT3S, von uns auf diesen Geräten nicht getestet |
| TYT MD-380, UHF (MD-3x0, ohne Umbau) | **Getestet** an einem Gerät, seit 1.0.0-beta.3, siehe [MD-380](#md-380-md-390-und-rt3). Mit qRTX seit 1.0.0-beta.4 |
| TYT MD-390 / Retevis RT3, VHF-Ausführungen des MD-380 | Gleiche Firmware-Datei wie das MD-380, nicht getestet |
| Baofeng DM-1701 / Retevis RT84 | **Experimentell**: nutzt dieselben Funk- und Audiotreiber wie das MD-UV3x0 und die meisten Funktionen, die darauf aufbauen. Bisher nur ein erster Test durch einen Tester, der eine um einige 100 Hz zu tiefe Frequenz meldet (siehe [Bekannte Einschränkungen](#bekannte-einschränkungen)) |
| Alle anderen OpenRTX-Geräte | Nur automatisch gebaut, nicht getestet. Nimm dafür besser die [offiziellen OpenRTX-Versionen](https://github.com/OpenRTX/OpenRTX/releases) |

## Funktionen dieses Forks

Was dieser Fork gegenüber OpenRTX v0.5.0 auf **MD-UV380 / MD-UV390 / RT3S** ergänzt, Stand
1.0.0-beta.6. [MD-380, MD-390 und RT3](#md-380-md-390-und-rt3) haben weiter unten einen eigenen
Abschnitt. 🔧 heißt: eingebaut, aber noch nicht am Funkgerät getestet. ✅ / 🔧 heißt: teilweise
getestet. Alles ohne Zeichen wurde an einem RT3S getestet. Builds, Daten und Messwerte stehen in den
englischen Tabellen unter [Test status in detail](#test-status-in-detail).

### M17-Funktionen

- **M17 über den eigenen Basisbandchip des Funkgeräts** (Modem im HR_C6000) statt über die analogen
  Audiowege, ab Werk eingeschaltet. Der Symbolfehler (EVM) sinkt von etwa 6 % auf etwa 4 % bei
  gleicher Empfangsempfindlichkeit. Übernommen aus dem Entwurf PR 596 von Ryan Turner für OpenRTX.
  ✅ / 🔧 (am Messplatz gemessen und für Sprache zwischen zwei Geräten benutzt, noch kein längerer
  Sprachtest über Hotspot oder Relais)
- **M17 ohne Hardware-Umbau**: Auch das Mikrofon läuft über den Basisbandchip, ab Werk
  eingeschaltet und mit weniger Rauschen als über den umgebauten Weg. Ebenfalls aus PR 596. ✅ / 🔧
  (nur an einem umgebauten RT3S getestet)
- **Ziele** am Funkgerät: Reflektoren und Stationen in zwei Listen, Verbinden, Trennen, ECHO und
  INFO ohne PC, Station aus *Last Heard* speichern, Funktionstaste + Kanalknopf als Abkürzung.
  ✅ / 🔧 (Auswahl eines Ziels getestet, Abkürzung und die zwei Listen nicht)
- **Nachrichten (SMS)**, aufbauend auf den Nachrichten von OpenRTX: warten auf einen freien Kanal,
  Vorlagen, Empfängerliste, Antworten und Weiterleiten, Hinweis auf neue Nachrichten und ein
  Eingang, der das Ausschalten übersteht. ✅ / 🔧 (Senden und Empfangen getestet, Schutz bei
  Stromausfall nicht)
- **Wer spricht**: Das Rufzeichen bleibt nach dem Durchgang 10 s stehen, bei MMDVM-Hotspots, die es
  mitsenden, auch das des echten Absenders, dazu Relais, Reflektor und Meta-Text.
- **Entfernung und Richtung** zu Stationen, die ihre Position senden. Der eigene Locator lässt sich
  auch ohne GPS senden.
- **Last-Heard-Liste** im Flash-Speicher, auch in FM lesbar (beides seit 1.0.0-beta.6): Datum und
  Uhrzeit, Dauer, Pegel, Ziel. ✅
- **Einstellungen für Mikrofon und Lautsprecher**: Verstärkung relativ zum Standard (0 dB),
  weicher Begrenzer, Sprachfilter, Bässe und Höhen für beide Richtungen. ✅ / 🔧 (Mikrofonseite
  getestet, Lautsprecherseite nicht)
- **BERT** (Bitfehlertest) für Senden und Empfang nach der M17-Spezifikation.

### FM-Funktionen

- **Relaisablage im VFO**, von Hand oder automatisch nach Bandplan (IARU-Regionen 1 bis 3).
- **DTMF**: Senden über die Tastatur bei gedrückter PTT, vier gespeicherte Folgen; empfangene Ziffern
  werden angezeigt. ✅ / 🔧 (Senden getestet, Empfang nicht)
- **1750-Hz-Rufton** und Monitor auf der Funktionstaste. 🔧
- **Unterdrückung des Rauschens am Ende (CTCSS)** beim Senden und Empfangen. ✅ / 🔧 (noch an keinem
  Relais mit Phasendrehung getestet)
- **CTCSS-Haltezeit**: Ein Tonausfall bis 200 ms unterbricht den Empfang nicht mehr. 🔧
- **Rauschsperre**: „Aus“ öffnet sie wirklich, und mit Tonsperre wird stummgeschaltet, sobald der
  Träger endet.
- **Mikrofonverstärkung** getrennt für 12,5 und 25 kHz, wählbare Pre- und De-Emphasis, Kompressor
  und Mikrofon-AGC (die letzten beiden für Versuche).

### Funkgerät, Anzeige und Bedienung

- **Sendeleistung 0,1 / 0,2 / 0,5 / 1 / 2,5 / 5 W**, nach gemessener Ausgangsleistung, zum Beispiel
  100 mW neben einem Hotspot. 2 m hat für die Stufen bis 1 W eine eigene Tabelle.
- **Suchlauf** über Kanäle, Speicherbänke oder das VFO-Band.
- **Device Memory**: bis zu 64 Kanäle direkt am Funkgerät speichern und dort bearbeiten.
- **Signalanzeige in dBm**, je Band abgeglichen, die Rauschsperre wird auf derselben Skala in dBm
  eingestellt.
- **Display-Dimmung** bis auf eine sehr dunkle Stufe, einstellbare Helligkeit im Standby, grünes
  LED-Blinken im Standby.
- **Batterieanzeige** nach einer gemessenen Entladekurve, als Symbol, in Prozent oder beides.
- **Menü nach Häufigkeit sortiert**: Einträge ohne Wirkung in der aktuellen Betriebsart sind
  ausgeblendet, der Kanalknopf ändert Werte direkt, `*` startet den Suchlauf (lang: Kanal speichern).
- **PTT funktioniert im Menü**: Sie schließt das Menü und sendet sofort.
- **Sendezeitbegrenzung** von 3 Minuten bei frischen Einstellungen, gegen eine klemmende PTT.
- **Frequenzabgleich** des Referenzoszillators für Empfang und Senden, einstellbar über USB.
- **Info > Test Page** mit aktuellen Messwerten und Testsignalen (FM-Töne, M17-Muster, BERT).

### Am PC (USB)

- Codeplug, Geräteeinstellungen, Vollsicherung mit Kalibrierdaten (qRTX kann sie noch nicht
  zurückspielen), Firmware-Sicherung und Firmware-Update mit [qRTX](#qrtx-die-programmiersoftware), vom PC aus
  gestartet und ohne Menü am Funkgerät.
- **Bootloader ohne Tastenkombination**: qRTX fragt an, du bestätigst am Funkgerät.
- qRTX kann aktuelle Messwerte, M17-Nachrichten und die Last-Heard-Liste auslesen. ✅ / 🔧 (die
  Befehle sind am Messplatz getestet, die heutige Nachrichtenseite von qRTX nicht mit einem Gerät)
- Testmodus für einen Messaufbau: sendet nur nach Bestätigung am Funkgerät, höchstens 1 W und 30 s.

### MD-380, MD-390 und RT3

Neu in 1.0.0-beta.3: dieselben Funktionen wie am RT3S außer GPS, **ganz ohne Hardware-Umbau**.
Getestet an einem UHF-MD-380.

- M17-Sprache und -Nachrichten in beide Richtungen. Gesendet wird über das Modem im Basisbandchip
  HR_C5000, empfangene Sprache kommt aus dem Lautsprecher, der Lautstärkeknopf wirkt.
- CTCSS und DTMF in beide Richtungen, Unterdrückung des Rauschens am Ende (CTCSS).
- Sendeleistung 0,1 / 0,2 / 0,5 / 1 / 2,5 / 5 W, Signalanzeige in dBm, Frequenzabgleich.
- Device Memory, M17-Stationen, Nachrichteneingang und Last-Heard-Liste. 🔧 (auf diesem Gerät nicht
  eigens getestet)
- Seit 1.0.0-beta.4 liest es den OpenRTX-Codeplug (RTXC), den
  [qRTX](#qrtx-die-programmiersoftware) schreibt. Ohne einen solchen wird wie bisher der TYT-Codeplug
  im Gerät benutzt.
- Einstellungen, Codeplug und Sicherung über USB mit qRTX, Wechsel in den Bootloader über USB. ✅ / 🔧
  (Lesen der Einstellungen und Schreiben eines Kanals getestet, der Rest nicht)

## Was behoben wurde

Probleme von OpenRTX v0.5.0 auf diesen Funkgeräten, die dieser Fork behebt. Die Werte wurden an einem
RT3S gemessen.

### M17 behoben

| Problem | Jetzt | Stand |
| --- | --- | :---: |
| Knackser beim Senden: Das Mikrofon wurde etwas zu schnell abgetastet, dadurch fehlte etwa alle 52 s ein Sprachrahmen von 20 ms | Genau 48 kHz Abtastrate, keine fehlenden Rahmen in den Aufnahmen | ✅ |
| Störgeräusche, wenn ein Audioblock zu spät kam (die falsche Hälfte des Puffers wurde umgesetzt) | Die richtige Hälfte wird umgesetzt | ✅ |
| Zischlaute über 4 kHz landeten teilweise als Pfeiftöne in der Sprache | Richtiges Dezimationsfilter für das Mikrofon | ✅ |
| Träger lag beim Sendebeginn etwa 3 kHz daneben | Etwa 1 kHz und schneller eingeschwungen (analoger Weg) | ✅ |
| M17-Träger 330 bis 380 Hz über dem FM-Träger | Innerhalb von etwa 25 Hz | ✅ |
| Sendesignal bei sehr tiefen Tonfrequenzen zu stark, Symbolfehler 9 bis 10 % | 5 bis 6 % auf dem analogen Weg, etwa 4 % mit dem Modem im Chip | ✅ |
| Das Rufzeichen der Gegenstation verschwand am Ende des Durchgangs und bei kurzen Einbrüchen | Bleibt 10 s stehen | ✅ |
| Kein Ton beim Einstieg in eine laufende Aussendung, wenn sich deren Meta-Daten ändern (auch OpenRTX vorgeschlagen, [PR 627](https://github.com/OpenRTX/OpenRTX/pull/627)) | Die Verbindungsdaten werden richtig gesammelt | ✅ |
| Der Hotspot konnte eine Nachricht (SMS) oft nicht dekodieren, weil der Sender noch einschwang | Längere Präambel (480 ms) vor einer Nachricht | ✅ |
| Bei einem Einbruch wurde eine Silbe die ganze Lücke lang wiederholt | Höchstens 80 ms, dann Stille; kurze Aussetzer verlieren das Signal nicht mehr | ✅ / 🔧 |
| Der M17-Empfang blieb stumm, wenn die PTT bei gesperrtem Senden gedrückt wurde | Der Empfang läuft weiter | 🔧 |
| Bei eingeschaltetem GPS wurde der Meta-Text als falsche Position gesendet | Position und Text sind richtig gekennzeichnet | 🔧 |
| Datenströme wurden als Rauschen wiedergegeben | Nur Sprache wird wiedergegeben | 🔧 |

Zwitschern, das über einen MMDVM-Hotspot noch zu hören ist, kann vom Hotspot kommen: Beim Hotspot aus
den Tests lag es an Bitfehlern der Modem-Firmware, nicht am Funkgerät.

### FM behoben

| Problem | Jetzt | Stand |
| --- | --- | :---: |
| Nach M17-Betrieb behielt FM bis zum Neustart falsche Empfangs- und Sendepegel | Die FM-Pegel werden wiederhergestellt | ✅ |
| Sprache weit über der Grenze eines 12,5-kHz-Kanals (Spitzen bis etwa 12 kHz Hub) | Verstärkung ab Werk gesenkt, Spitzen bei etwa 2,5 kHz | ✅ |
| Die Pre-Emphasis wirkte doppelt | Ab Werk einfach (gespeicherte Einstellungen bleiben) | ✅ / 🔧 |
| Die Relaisablage ging mit der nächsten im VFO eingetippten Frequenz verloren | Die Ablage bleibt innerhalb des Bands erhalten | ✅ |
| Die grüne LED leuchtete bei einem Träger ohne passenden CTCSS-Ton, obwohl der Lautsprecher stumm war | Grün nur bei offener Rauschsperre, grün und rot bei Signal ohne den Ton | 🔧 |

### Funkgerät und Bedienung behoben

| Problem | Jetzt | Stand |
| --- | --- | :---: |
| Obere Hälfte des Lautstärkeknopfs verzerrt, mit einem Sprung in der Mitte | Der Knopf nutzt nur den sauberen Bereich | ✅ |
| Rasten des Kanalknopfs gingen verloren oder kamen bis 3 s nach der letzten Änderung zu spät | Jede Raste zählt, ohne Verzögerung | ✅ |
| Signalanzeige bis 11 dB falsch und S-Stufen nach der Kurzwellen-Skala (auf 2 m und 70 cm etwa 20 dB zu niedrig) | Je Band abgeglichen, Skala für VHF/UHF | ✅ |
| Batterie zeigte etwa 50 % bei nur noch 15 bis 20 % und fiel bei jedem Druck auf die PTT | Gemessene Kurve, Wert bleibt beim Senden stehen | ✅ |
| Langes Halten der grünen Taste zählte doppelt: Es konnte das Rufzeichen löschen oder *Default Settings* bestätigen | Ein langer Druck zählt einmal | ✅ |
| Eine Taste im Makromenü (Makrotaste + Ziffer) konnte doppelt wirken | Wirkt einmal | 🔧 |
| Die Kanalwahl blieb an DMR-Kanälen hängen, die OpenRTX nicht nutzen kann | Nur FM- und M17-Kanäle werden angezeigt | ✅ |
| *Backup & Restore* tat auf diesem Gerät nichts | Sicherung über USB mit qRTX; Zurückspielen einer Vollsicherung kann qRTX noch nicht | ✅ |

Fehler, die es nur in Test-Builds dieses Forks gab, sind nicht aufgeführt.

## Am Messplatz gemessen

Ein RT3S und ein MD-380, 31.12.2026, vor und nach den Änderungen am Sender in 1.0.0-beta.6, über Kabel
an einem SDR. Andere Geräte können abweichen. Methode, Unsicherheiten und alle Bilder, auch zu
Leistung, Oberwellen und M17, stehen auf Englisch unter **[Bench measurements](meta/measurements/2026-12-31/README.md)**.

**Der FM-Hub liegt mit und ohne CTCSS an der Grenze.** Früher kam der CTCSS-Ton zur begrenzten Sprache
dazu, bis 2,78 kHz bei 12,5 kHz und 5,66 kHz bei 25 kHz Kanalbreite (RT3S). Jetzt erreicht das
Testsignal höchstens 2,48 und 5,00 kHz. Sehr laute Sprache kam am MD-380 einmal auf 5,07 kHz, für
0,03 ms.

![Höchster Spitzenhub beider Geräte vorher und nachher, mit den Grenzen 2,5 und 5 kHz](meta/measurements/2026-12-31/02-fm-deviation.png)

**Der MD-380 wartet, bis die Frequenz steht, und fährt erst dann die Leistung hoch.** Früher war der
Träger erst nach etwa 10 ms auf 200 Hz genau. Ein reiner Träger liegt jetzt nie mehr als 272 Hz
daneben (12 Starts mit 1 W). Noch nicht gelöst: Mit Sprache in FM startet er 1 bis 2,5 kHz zu tief und
ist nach rund 20 ms ruhig.

![Leistung und Trägerfehler des MD-380 in den ersten 20 ms, vorher und nachher](meta/measurements/2026-12-31/03-md380-tx-start.png)

**Der RT3S driftet nach dem Tastendruck weniger.** In den ersten 3,5 s bewegt sich der Träger um 37 Hz
bei 435 MHz (vorher 149 Hz) und 15 Hz bei 145 MHz (vorher 31 Hz).

![Trägerfrequenz des RT3S über 3,5 Sekunden, vorher und nachher](meta/measurements/2026-12-31/05-rt3s-drift.png)

## Teststand

**Stand 1.0.0-beta.6 (31.12.2026).** Beta 6 änderte Menüs, Nachrichten, Last Heard, den Start auf dem
letzten Kanal und das FM-Sendeaudio des DM-1701. Nachrichten löschen, gespeicherte Kanäle in *All
channels* und Last Heard wurden mit den Test-Builds vom 29. und 30.12. getestet, der DM-1701 nach Gehör
an einem Gerät. Den Rest nennen die
[Release Notes](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases/tag/v1.0.0-beta.6).

Beta 5 (`b6ecc4d`, 28.12.) änderte das FM-Sendeaudio (Verstärkungen,
Preemphasis-Stufe und Begrenzer des MD-UV3x0) und die M17-Reflektorziele. Das wurde mit den Test-Builds
vom 27. und 28.12. getestet, die veröffentlichte Beta 5 selbst nur mit einer Kurzprüfung. Alles andere
wurde seit 1.0.0-beta.4 (`33d745a`, 25.12.) nicht erneut getestet. Deren Firmware unterscheidet sich von 1.0.0-beta.3
(`95f53fd`) nur beim Codeplug-Format auf dem MD-3x0. Die Messungen und der Test der beiden Funkgeräte
gegeneinander liefen am 25.12. mit den Test-Builds `d117b70` und `8b2f756`. Beta 3 änderte gegenüber
`8b2f756` zwei Pegel (M17-Mikrofonverstärkung am MD-UV3x0 ab Werk 30 dB, leisere empfangene
M17-Sprache am MD-380), beides nach Gehör geprüft. Die veröffentlichten Dateien von Beta 3 und 4 wurden auf
beiden Geräten geprüft: angezeigte Version, M17-Sprache in beide Richtungen und eine Nachricht.

| Bereich | ✅ Getestet | ✅ / 🔧 Teilweise getestet | ⚠️ Eingeschränkt | 🔧 Nur gebaut |
| --- | :---: | :---: | :---: | :---: |
| M17 | 12 | 6 | 0 | 3 |
| FM | 9 | 2 | 2 | 2 |
| Funkgerät, Display, Batterie | 13 | 3 | 0 | 1 |
| MD-380 / MD-390 / RT3 | 9 | 1 | 0 | 1 |
| Messen und USB | 8 | 1 | 0 | 2 |

Die einzelnen Nachweise mit Build, Datum und Messwerten stehen nur im englischen Teil unter
[Test status in detail](#test-status-in-detail).

## Bekannte Einschränkungen

- **Je Typ nur ein Gerät.** Alle Tests und Abgleiche (RSSI, Batterie, Korrektur des M17-Trägers)
  stammen von einem Retevis RT3S und einem MD-380. Andere Geräte desselben Modells können abweichen.
- **Die absolute Frequenz** hängt vom Gerät ab und muss je Funkgerät eingestellt werden (`ref_trim`, in
  qRTX). Gegen eine GPS-geregelte Referenz lagen am 31.12. bei 435 MHz ohne Korrektur der RT3S 39 Hz und
  der MD-380 978 Hz zu tief. Die Temperatur verschiebt sie um einige 10 Hz
  ([Messungen](meta/measurements/2026-12-31/README.md)).
- **MD-380, Sprache in FM**: Der Träger startet 1 bis 2,5 kHz zu tief und ist nach rund 20 ms ruhig,
  wahrscheinlich weil der Mikrofonweg öffnet. Bei M17 tritt das nicht auf.
- **RT3S auf 2 m**: Die zweite Oberwelle liegt bei 0,1 und 1 W bei -18,7 dBm. Das erfüllt EN 301 783
  (-13 dBm), aber nicht den strengeren 60-dB-Richtwert der BNetzA-Verfügung 33/2007 (ob sie noch gilt,
  ist nicht geprüft).
- **FM 25 kHz** erreicht mit normaler Sprache am RT3S etwa **3,7 kHz Spitzenhub** in der
  Standardeinstellung (gemessen am 28.12.), vorgesehen sind bis zu 5 kHz.
- **Die M17-Verbesserungen bei schwankendem Signal** wurden nur mit einem USRP B210 als Quelle
  gemessen. Die Überbrückung fehlender Sprache hat noch niemand angehört, und die Korrektur am Ende
  der Aussendung hat noch keinen eigenen Hardware-Test.
- **M17-Modem im Chip**: nur an einem Gerät gemessen. Der Hub richtet sich nach der DMR-Kalibrierung
  des jeweiligen Geräts; ist dort ein Wert von 204 oder mehr gespeichert, ist der Hub zu klein. Der
  analoge Weg lässt sich in qRTX wählen (*Device Settings*, Strg+Umschalt+M, *M17 Modem*).
- **M17 ohne Umbau** wurde am MD-UV3x0 nur an einem umgebauten Gerät gemessen. Der analoge M17-Weg
  braucht den Umbau weiterhin.
- **MD-380 / MD-390 / RT3**: Beim Ein- und Ausstecken des USB-Kabels sendet das Gerät etwa 0,4 s
  lang. Lass deshalb eine Antenne oder einen Abschlusswiderstand angeschlossen. VHF-Geräte, MD-390
  und RT3 sind nicht getestet. Eine lange DMR-Kontaktliste der Hersteller-Firmware könnte bis in den
  Speicherbereich der Last-Heard-Liste reichen (am getesteten Gerät nicht der Fall). Schreibst du
  mit qRTX einen Codeplug, ersetzt das den Flash-Bereich von 0x110000 bis 0x1A0000. Dort liegt bei
  manchen Geräten mit md380tools eine DMR-Benutzerliste: Mach vorher eine Vollsicherung.
- **CTCSS-Haltezeit**: Ohne Unterdrückung des Rauschens am Ende können nach einer Aussendung bis zu
  200 ms Rauschen folgen.
- **Der Wechsel zurück auf 1.0.0-beta.1 oder älter** setzt alle Einstellungen zurück. Mach vorher
  eine Sicherung mit qRTX.
- **Die Rauschunterdrückung am Ende (CTCSS) beim Empfang** ist nicht mit einem Relais getestet, das
  wirklich eine Phasendrehung sendet.
- **BERT** folgt seit test62 der Spezifikation und ist mit älteren Builds dieses Forks nicht zu
  empfangen.
- **Mikrofon und USB teilen sich eine Buchse**: Bei gestecktem USB-Kabel geht das Mikrofon nicht.
- **SMS über den Hotspot** braucht eine Modem-Firmware, die die Kennung der M17-Pakete kennt (zum
  Beispiel `juribeparada/MMDVM_HS`). Das normale `g4klx/MMDVM_HS` gibt M17-Pakete nicht weiter.
- **Die kleinste Lautstärke** ist in M17 noch recht laut, in FM seit 1.0.0-beta.3 leiser.
- **DM-1701**: Bisher nur ein erster Test durch einen Tester. Er meldet eine um einige 100 Hz zu tiefe
  Frequenz, mit der Hersteller-Firmware stimmt sie. Die Ursache ist offen. Seit 1.0.0-beta.6 ist die
  Korrektur des M17-Trägers ab Werk +350 Hz, von diesem einen Gerät; andere korrigiert der
  Frequenzabgleich von Hand. Eingebaut, aber auf diesem Gerät nie getestet: Leistung unter 1 W (mit „~“
  angezeigt, die Stufen wurden an einem RT3S gemessen), das Modem im Chip für M17 (aus,
  USB-Einstellung `m17_chip`), die Tiefenkorrektur für M17 (aus, `m17_tx_eq`), der USB-Testmodus und
  der Wechsel in den Bootloader über USB. Startet der Bootloader danach nicht von selbst, starte ihn
  mit den Tasten. Eine Sicherung der Einstellungen darf nicht zwischen DM-1701 und RT3S getauscht
  werden: Die gespeicherte Wahl des M17-Modems bedeutet dort das Gegenteil.
- Alle anderen Funkgeräte sind ungetestet.
- Aus der M17-Spezifikation nicht umgesetzt: ECDSA-Signaturen, andere Pakettypen als SMS, Sprache mit
  Daten, gehashte Adressen. Verschlüsselung ist absichtlich nicht eingebaut.

## qRTX, die Programmiersoftware

[**qRTX**](https://github.com/UnImAtrIXzEr0/qRTX) ist die passende Programmiersoftware für Linux und
Windows, auf Basis von [qdmr](https://github.com/hmatuschek/qdmr): Codeplug, M17-Reflektoren und
Stationen, Geräteeinstellungen, Sicherungen und Firmware-Updates über USB. Sie spricht nur mit
Funkgeräten, auf denen dieser Fork läuft. Die fertigen Pakete stehen ebenfalls im
[Release-Repository](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases).

## Aus dem Quellcode bauen

Gebaut wird wie beim ursprünglichen OpenRTX, siehe die
[Anleitung zum Kompilieren](https://openrtx.org/#/compiling) (Englisch). Der CI-Ablauf in
`.github/workflows/main.yml` baut alle Geräte und führt die Unit-Tests aus.

## Danksagung

Diesen Fork gibt es nur dank der Arbeit anderer:

- **Das OpenRTX-Team** (Niccolò Izzo IU2KIN, Silvano Seva IU2KWO, Federico Amedeo Izzo IU2NUO,
  Frederik Saraci IU2NRO) und alle
  [Mitwirkenden an OpenRTX](https://github.com/OpenRTX/OpenRTX/graphs/contributors), zum Beispiel
  Joseph Stephen VK7JS (Sprachansagen) und Ryan Turner (M17-SMS, auf der die SMS-Funktionen dieses
  Forks aufbauen).
- **Wojciech Kaczmarski SP5WWP** und das [M17 Project](https://m17project.org) für das offene
  M17-Protokoll. Das M17-Logo im Startbild stammt aus dem Wiki der M17 Foundation (Creative Commons
  Attribution, siehe `openrtx/include/ui/m17_logo.h`).
- **David Rowe VK5DGR** und Mitwirkende für [Codec 2](https://github.com/drowe67/codec2).
- **Travis Goodspeed** und die Mitwirkenden an
  [md380tools](https://github.com/travisgoodspeed/md380tools) für das Reverse Engineering dieser
  Funkgeräte.
- **Roger Clark** und OpenGD77, das OpenRTX inspiriert hat.
- **[radio_tool](https://github.com/v0l/radio_tool)** (v0l und Mitwirkende) für das Firmware-Format
  von TYT und das Flashen.
- **Hannes Matuschek DM3MAT** für [qdmr](https://github.com/hmatuschek/qdmr), die Grundlage von qRTX.

## Lizenz

Die Firmware ist freie Software unter der **GNU General Public License, Version 3 oder später**
(`LICENSES/GPL-3.0-or-later.txt`), © OpenRTX Contributors, dazu die Änderungen dieses Forks unter
derselben Lizenz. Sie kommt **ohne jede Gewährleistung**. Einige Teile stehen unter anderen Lizenzen:
Die Übersicht steht oben unter [License](#license), maßgeblich sind `REUSE.toml` und der Ordner
`LICENSES/`.

„OpenRTX“, „M17“, „TYT“, „Retevis“ und andere Namen dienen nur dazu, die Kompatibilität zu
beschreiben. Dieser Fork ist nicht mit den Inhabern verbunden und wird nicht von ihnen unterstützt.

## Über das ursprüngliche OpenRTX

OpenRTX ist eine freie, quelloffene Firmware für digitale Amateurfunkgeräte, von Grund auf modular,
flexibel und schnell angelegt. Die offizielle Firmware, die Dokumentation und die unterstützten Geräte
findest du auf [openrtx.org](https://openrtx.org) und im
[ursprünglichen Repository](https://github.com/OpenRTX/OpenRTX). Unterstützen kannst du das
OpenRTX-Projekt über [Liberapay](https://liberapay.com/OpenRTX/donate) und die
[Übersetzung auf Weblate](https://hosted.weblate.org/projects/openrtx/).

Der Haftungsausschluss von OpenRTX gilt auch für diesen Fork: Das Projekt dient nur der Forschung und
dem Amateurfunk. Die Autoren sind nicht verantwortlich für eine missbräuchliche Nutzung des Codes, die
zu unerlaubtem Senden oder Empfangen oder zu Patentverletzungen führen könnte.
