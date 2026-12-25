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
  [1.0.0-beta.3](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases/tag/v1.0.0-beta.3);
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
| TYT MD-380, UHF (MD-3x0, without hardware mod) | **Tested** on one radio, since 1.0.0-beta.3, see [MD-380](#md-380--md-390--rt3-1). Not supported by qRTX yet |
| TYT MD-390 / Retevis RT3, VHF versions of the MD-380 | Same firmware image as the MD-380; not tested |
| Baofeng DM-1701 / Retevis RT84 | **Experimental**: shares the MD-UV3x0 radio and audio drivers and most features that use them. Only a first test by one tester, who reports a frequency several 100 Hz too low (see [Known limitations](#known-limitations)) |
| All other OpenRTX targets | Built by CI only, untested. Prefer the [official OpenRTX releases](https://github.com/OpenRTX/OpenRTX/releases) |

## Features of this fork

What this fork adds to OpenRTX v0.5.0 on the **MD-UV380 / MD-UV390 / RT3S**, as of 1.0.0-beta.3.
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
- **Last Heard log** kept in flash: time, duration, level, destination. 🔧
- **Microphone and speaker settings**: gain up to 42 dB with soft limiter, voice filter, bass and
  treble for both directions. ✅ / 🔧 (microphone side tested, speaker side not)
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

- Codeplug, device settings, full backup including calibration data, restore, firmware backup and
  firmware update with [qRTX](#qrtx), started from the PC without a menu on the radio.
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
- Control over USB and switching to the bootloader over USB. qRTX does not support this radio yet.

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
| *Backup & Restore* did nothing on this radio | Works over USB with qRTX | ✅ |

Fixes for bugs that only existed in test builds of this fork are not listed.

## Test status in detail

<!--
  Status table: update this section when a feature is tested or changes.
  Keep one row per feature, and always name the build and date of a test.
-->

**Status as of 1.0.0-beta.3 (`95f53fd`, 25 Dec 2026).** The bench tests and the test of both radios
against each other were made on 25 Dec with the test builds `d117b70` and `8b2f756`. The beta adds
two level changes to `8b2f756` (M17 microphone gain default 30 dB on the MD-UV3x0, quieter received
M17 speech on the MD-380), checked by ear. The published files were checked on both radios: version
shown, M17 voice in both directions and a message. Older rows keep the build and date of their test.

At a glance (rows of the tables below):

| Area | ✅ Tested | ✅ / 🔧 Partly tested | ⚠️ Limited | 🔧 Built only |
| --- | :---: | :---: | :---: | :---: |
| M17 | 11 | 6 | 0 | 4 |
| FM | 8 | 1 | 2 | 3 |
| Radio, display, battery | 13 | 3 | 0 | 1 |
| MD-380 / MD-390 / RT3 | 8 | 1 | 0 | 1 |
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
| M17 mic gain (6-42 dB, default 30 on the MD-UV3x0, MD-3x0 and DM-1701) with soft limiter, and mic filter | ✅ | 21 Dec, one voice, RT3S by cable into a USRP B210: 36 dB is about 4 dB louder than 30 dB, no clipping; 22 Dec (test74): four voice transmissions without clipping. Gains above 36 dB not tested |
| Transmit equalizer for the analog path (`m17_tx_eq`, on by default) | ✅ | 21 Dec, by cable into a USRP B210: symbol EVM 9.0-9.8 % without, 5.2-6.3 % with. Values measured on **one** radio |
| TX LED: red, yellow only on strong microphone overdrive | 🔧 | test75. Yellow not triggered on the test bench |
| M17 carrier correction (`m17_dc`, default -33) | ✅ | test61, 20 Dec, M17 carrier vs FM carrier: +4/+5/+7 Hz at 435 MHz, 0/+5/-14 Hz at 145.5 MHz (before: about +330..+380 Hz). Default measured on **one** radio only |
| M17 through the HR_C6000's own modem (USB setting `m17_chip`, on by default; port of upstream draft PR 596 by Ryan Turner) | ✅ / 🔧 | test73/74, 22 Dec, one RT3S by cable into a USRP B210, analog / chip: symbol EVM 5.6-6.1 / 3.6-3.8 % at 435 MHz, 6.1-6.5 / 3.9-4.3 % at 145.5 MHz; 5 % bit error point equal within 0.3 dB; carrier within 16 Hz of the FM carrier; voice decoded without gaps. Test75, 23 Dec: also as the default, with SMS in both directions and BERT; carrier within 23 Hz. 25 Dec (8b2f756): voice five times in each direction to and from an MD-380, SMS both ways. Voice over a hotspot or repeater, longer listening and other radios not tested |
| M17 microphone through the HR_C6000's codec (USB setting `m17_chip_mic`, or code 17642 typed on Info > About; on by default, with the chip's modem only; from upstream draft PR 596 by Ryan Turner) | ✅ / 🔧 | 23 Dec, one RT3S **with** the microphone modification, test builds a474ff60 and c1e5ec7b: speech over pauses 41.6 dB against 34.4 dB through the ADC (one take each), preferred in a blind test by its speaker; symbol EVM as before; no lost voice frames; normal speech 2-3 cm from the microphone 14 dB below the codec's full scale (one second evaluated). Setting and code checked on the radio. Very loud speech and a radio without the modification not tested. In one of the takes a gap and a spike in the last samples, cause unknown |
| No restart from used-up memory: Codec 2 in its own fixed memory, one voice thread kept from power-on | ✅ / 🔧 | 25 Dec: 28 transmissions with SMS without restart (4d10f25); free memory stable over two rounds of voice, SMS and FM/M17 changes (8b2f756). One earlier restart while transmitting on the analog path fits this cause, but that it is cured is not proven |
| HR_C6000 M17 input kept on in RX (TX start offset roughly halved) | ✅ | test25, 14 Dec: no RX noise, start offset roughly halved |
| Remote callsign hold, FROM label, meta text | ✅ | Daily use with the test builds, 14-20 Dec (owner's check, no single dated test) |
| Position: locator, distance, sending own locator | ✅ | Dec 14 (PR #19), via ECHO |
| Destinations: reflectors and stations, link/unlink/ECHO/INFO from the radio | ✅ / 🔧 | Destination selection tested via hotspot (test30, 15 Dec). F1 + knob shortcut and Destinations tabs: built, not tested |
| M17 SMS: channel access, 480 ms packet preamble, templates, echo mark, inbox in flash | ✅ / 🔧 | Sending and echo via hotspot tested (test34, 15 Dec), both directions with umlauts on the test bench (test71, 21 Dec). Power-fail safe storage (PR #52): built |
| Persistent Last Heard log in flash (time, duration, dBm, destination) | 🔧 | Built (test53+), not tested |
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
| Mic gain NFM / FM (0 to -15 dB, defaults -9 / -6) | ✅ / ⚠️ | test61, 20 Dec, speech sample at 6-7 cm, peak (p99.9) deviation: NFM -9 dB 1.36 kHz, -3 dB 2.70 kHz (limiter at 2.5 kHz reached); FM 25 kHz -6 dB 1.63 kHz, 0 dB 3.48 kHz. Recommendation for NFM: -6 to -4 dB. FM 25 kHz never reaches 5 kHz |
| 200 ms TX pre-roll + mic band-pass (TX start) | ✅ | IQ test39/40, 16 Dec |
| CTCSS | ✅ | IQ test34, 15 Dec: 67.0 Hz, 363 Hz deviation, clean |
| DTMF send (A-D on keys, stored sequences) | ✅ | IQ test34, 15 Dec: tone frequencies exact. DTMF receive display: not verified |
| Pre-/de-emphasis setting (double / single / off), default **single** | ✅ / 🔧 | Measurement (test34) recommends single. New default since test67 (stored values are kept; double stays selectable): built |
| VFO repeater shift, auto shift | ✅ | FM via repeater during the test builds, 14-20 Dec (owner's check, no single dated test) |
| Settings > Audio: FM compressor, mic AGC | ✅ | test61, 20 Dec, same speech sample: compressor point 11 gives 1.75 kHz with quiet parts strongly raised; AGC level 4 gives 1.21 kHz, hardly any effect |
| CTCSS hold (`ctcss_hold`, default 200 ms) | 🔧 | test75. No test of its own yet |
| 1750 Hz tone burst and monitor on the function key | 🔧 | Built |
| CTCSS tail elimination, TX (phase shift in the last 200 ms) | ✅ | test63, 20 Dec, bench: tone present for the whole transmission, shift 200 ms before the end at all settings (120/180/240) |
| CTCSS tail elimination, RX (mute on the shift of the received tone, max 400 ms) | ✅ / ⚠️ | test66, 20 Dec, B210 as station: squelch closes 170-290 ms before the carrier ends at 180° and 120°, following transmissions normal, 435 and 145.5 MHz. On a real repeater (438.450 MHz, which sends no phase shift but drops CTCSS ~0.4 s before the carrier) no noise tail with Off/180/240. A repeater that really sends a phase shift is not tested |
| Squelch off opens the squelch | ✅ | 25 Dec (4d10f25), by ear |
| Tone squelch mutes when the carrier ends | ✅ | 25 Dec (8b2f756), CTCSS 88.5 Hz between RT3S and MD-380, tail elimination off, by ear |
| Mic level bar while transmitting | 🔧 | FM bar fix not confirmed on hardware |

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
| Fork version from the release tag (`1.0.0-beta.N`) in Info > Build, About and the `ORTX?` ident | ✅ | `ORTX?` checked on the test bench (test72, 21 Dec). Info > Build on both radios with 1.0.0-beta.3, 25 Dec |
| Main menu sorted by use, entries of the other mode hidden, `*` shortcuts (short: scan, long: Save Channel) | ✅ | test71, 21 Dec: owner's check, regression run passed |

### MD-380 / MD-390 / RT3

One UHF MD-380 without hardware modification, 24 and 25 Dec, at 435 MHz unless noted.

| Feature | Status | Evidence |
| --- | --- | --- |
| M17 transmit through the HR_C5000's own modem and codec | ✅ | Symbol EVM 6.1-6.2 %; 30 s without bit errors in 146 757 bits; voice received by the RT3S five times |
| M17 receive, speech on the speaker with the volume knob | ✅ | Voice from the RT3S five times (8b2f756). Level lowered afterwards, clean by ear (c15c604) |
| M17 SMS in both directions | ✅ | With the RT3S (8b2f756) |
| TX power 0.1 / 0.2 / 0.5 / 1 / 2.5 / 5 W | ✅ / 🔧 | 1 / 2.5 / 5 W give 0.99 / 2.26 / 4.58 W (f7e53da). Steps below 1 W measured and set at 431, 435 and 439 MHz. Harmonics at 0.1 W not measured |
| FM deviation including CTCSS | ✅ | 2.45 / 4.58 kHz at 12.5 / 25 kHz (d117b70) |
| CTCSS receive, DTMF receive, tail elimination | ✅ | Opens with 88.5 Hz only, digits 0-9 shown, tail elimination at 180° (4d10f25) |
| Signal meter in dBm | ✅ | Within 2 dB from 400.5 to 479.5 MHz against the B210 |
| Frequency trim (`ref_trim`) | ✅ | 13.8 Hz per step at 435 MHz, linear (b48ce4f) |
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
- **Absolute frequency** is not verified against a calibrated reference. The RTL-SDR measurements
  only give differences; the settled carrier was ~75 Hz (0.17 ppm) below a Hytera DP4801e
  reference on 14 Dec.
- **FM 25 kHz** reaches only about **3.5 kHz deviation**, not 5 kHz, even at 0 dB mic gain
  (measured test61, 20 Dec).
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
  log (not seen on the tested radio). There is no qRTX support yet: program it on the radio.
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
  the stock firmware is correct. The cause is open; the frequency trim corrects it by hand. Built in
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
