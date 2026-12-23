# OpenRTX, DB2OE Edition (unofficial fork)

This is a **fork of [OpenRTX](https://github.com/OpenRTX/OpenRTX)** with its own extensions for
**M17 and FM on the TYT MD-UV380 / MD-UV390 and Retevis RT3S** (target `MD-UV3x0`).

> [!IMPORTANT]
> **This is not an official OpenRTX release.** The changes in this fork were designed and tested
> on the air by Dennis, DB2OE, and written together with Claude (an AI coding assistant by
> Anthropic). They are not part of upstream OpenRTX, and the OpenRTX team does not support them.
> Please do not report problems with this fork to the OpenRTX project: open an
> [issue in the release repository](https://github.com/UnImAtrIXzEr0/openrtx-releases/issues).

> [!WARNING]
> **Experimental firmware, amateur radio use only.** You need an amateur radio licence to
> transmit. The firmware comes **without any warranty**; you flash it at your own risk. Keep the
> vendor firmware of your radio. M17 on the MD-UV3x0 needs a
> [hardware modification](https://openrtx.org/#/M17/m17?id=hardware-modifications).

<p align="center">
  <img src="https://raw.githubusercontent.com/UnImAtrIXzEr0/openrtx-releases/main/assets/openrtx-db2oe-demo.gif" alt="Demo of the firmware: start, menu, channels, M17 receive, destinations, transmit, SMS, echo, settings, info" width="328"><br>
  <sub>Recorded in the OpenRTX Linux emulator with simulated M17 traffic (callsigns other than
  DB2OE are made up). The scripts are in <code>scripts/demo/</code>.</sub>
</p>

## Contents

- [Where to get it](#where-to-get-it)
- [Supported radios](#supported-radios)
- [What this fork adds, and what is tested](#what-this-fork-adds-and-what-is-tested)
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

- [Releases](https://github.com/UnImAtrIXzEr0/openrtx-releases/releases) (test builds are
  pre-releases named `test-<date>-<commit>`; there is no stable release yet)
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

The fork is developed and tested **only on the MD-UV3x0** (Retevis RT3S). The automatic build
also produces images for the other OpenRTX radios, and some of the shared code changes reach them
too, but nobody has tested them in this fork. The per-radio table is in the
[release repository](https://github.com/UnImAtrIXzEr0/openrtx-releases#supported-radios).

| Radio | Status in this fork |
| --- | --- |
| Retevis RT3S (MD-UV3x0, with M17 hardware mod; MD-UV380 type with GPS) | **Tested** on one radio, see the table below |
| TYT MD-UV380 / MD-UV390 | Same firmware image as the RT3S; not tested on these radios by us |
| Baofeng DM-1701 / Retevis RT84 | **Experimental**: builds, shares the MD-UV3x0 radio and audio drivers and, since test71, the features that use them; not tested on hardware |
| All other OpenRTX targets | Built by CI only, untested. Prefer the [official OpenRTX releases](https://github.com/OpenRTX/OpenRTX/releases) |

## What this fork adds, and what is tested

<!--
  Status table: update this section when a feature is tested or changes.
  Keep one row per feature, and always name the build and date of a test.
-->

**Status as of test build `test71` (`claude/test-build-all` at `5e9e4de`, 21 Dec 2026); regression run passed on 21 Dec.**

At a glance (rows of the tables below):

| Area | ✅ Tested | ✅ / 🔧 Partly tested | ⚠️ Limited | 🔧 Built only |
| --- | :---: | :---: | :---: | :---: |
| M17 | 9 | 3 | 0 | 4 |
| FM | 6 | 1 | 2 | 1 |
| Radio, display, battery | 7 | 2 | 1 | 3 |
| Measuring and USB | 8 | 1 | 0 | 2 |

Legend:

- ✅ **Tested**: tested on hardware (Retevis RT3S, one unit), with build and date.
- 🔧 **Built**: builds and passes CI (and unit tests where they exist), not tested on a radio yet.
- ⚠️ **Limited**: works, but with a known limitation (see [Known limitations](#known-limitations)).

Measurements were made with an RTL-SDR (IQ recordings, not level- or frequency-calibrated, so
only deviations, tones and frequency *differences* are meaningful), a tinySA Ultra and a
multimeter.

### M17

| Feature | Status | Evidence |
| --- | --- | --- |
| TX audio chain: exact mic sample rate, decimation filters, PWM/DAC buffer sync | ✅ | IQ recordings 13-14 Dec: own TX decoded without errors (406/406 frames), M17 cal deviation 3.22-3.37 kHz (spec 3394 Hz ±5 %), symbol rate 4799.97 Bd |
| M17 mic gain (6-42 dB, default 36 on the MD-UV3x0) with soft limiter, and mic filter | ✅ | 21 Dec, one voice, RT3S by cable into a USRP B210: 36 dB is about 4 dB louder than 30 dB, no clipping; 22 Dec (test74): four voice transmissions without clipping. Gains above 36 dB not tested |
| M17 carrier correction (`m17_dc`, default -33) | ✅ | test61, 20 Dec, M17 carrier vs FM carrier: +4/+5/+7 Hz at 435 MHz, 0/+5/-14 Hz at 145.5 MHz (before: about +330..+380 Hz). Default measured on **one** radio only |
| M17 through the HR_C6000's own modem (USB setting `m17_chip`, on by default; port of upstream draft PR 596 by Ryan Turner) | ✅ / 🔧 | test73/74, 22 Dec, one RT3S by cable into a USRP B210, analog / chip: symbol EVM 5.6-6.1 / 3.6-3.8 % at 435 MHz, 6.1-6.5 / 3.9-4.3 % at 145.5 MHz; 5 % bit error point equal within 0.3 dB; carrier within 16 Hz of the FM carrier; voice decoded without gaps. Hotspot, repeater and other radios not tested. The microphone modification is still needed |
| HR_C6000 M17 input kept on in RX (TX start offset roughly halved) | ✅ | test25, 14 Dec: no RX noise, start offset roughly halved |
| Remote callsign hold, FROM label, meta text | ✅ | Daily use with the test builds, 14-20 Dec (owner's check, no single dated test) |
| Position: locator, distance, sending own locator | ✅ | Dec 14 (PR #19), via ECHO |
| Destinations: reflectors and stations, link/unlink/ECHO/INFO from the radio | ✅ / 🔧 | Destination selection tested via hotspot (test30, 15 Dec). F1 + knob shortcut and Destinations tabs: built, not tested |
| M17 SMS: channel access, 480 ms packet preamble, templates, echo mark, inbox in flash | ✅ / 🔧 | Sending and echo via hotspot tested (test34, 15 Dec). Power-fail safe storage (PR #52): built |
| Persistent Last Heard log in flash (time, duration, dBm, destination) | 🔧 | Built (test53+), not tested |
| RX: LSF assembled only from LICH segments of one superframe (late entry fix) | 🔧 | test62+. Unit tests. Also proposed upstream (OpenRTX#627) |
| RX: stream end per spec (EOS, lock lost after 6 missed syncs) | 🔧 | test62+ |
| BERT receive (Test Page counts bit errors) | ✅ | test61, 20 Dec: USRP B210 as source over ~1 m of air, receiver locked from about -93 dBm (435 MHz) / -86 dBm (145.5 MHz), 0 errors in 39 373 bits after FEC. Lock only on an LSF at the start, so this is an acquisition threshold, not a sensitivity figure |
| BERT as in the spec (no LSF, preamble + BERT frames) | ✅ | test68/69, 20 Dec, USRP B210 as source at -84 dBm: entry in the middle of a BERT stream with 0 errors. Radio-to-radio not tested |
| Only Codec 2 3200 voice streams are played as voice | 🔧 | test62+ |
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
| CTCSS tail elimination, TX (phase shift in the last 200 ms) | ✅ | test63, 20 Dec, bench: tone present for the whole transmission, shift 200 ms before the end at all settings (120/180/240) |
| CTCSS tail elimination, RX (mute on the shift of the received tone, max 400 ms) | ✅ / ⚠️ | test66, 20 Dec, B210 as station: squelch closes 170-290 ms before the carrier ends at 180° and 120°, following transmissions normal, 435 and 145.5 MHz. On a real repeater (438.450 MHz, which sends no phase shift but drops CTCSS ~0.4 s before the carrier) no noise tail with Off/180/240. A repeater that really sends a phase shift is not tested |
| Mic level bar while transmitting | 🔧 | FM bar fix not confirmed on hardware |

### Radio, display, battery

| Feature | Status | Evidence |
| --- | --- | --- |
| TX power 0.1 / 0.2 / 0.5 / 1 / 2.5 / 5 W | ✅ | 14 Dec, 435 MHz, full battery: 0.11 / 0.18 / 0.49 / 1.00 / 2.50 / 4.80 W |
| Volume knob range, channel knob, FM gains after M17 | ✅ | Daily use, 14-20 Dec (owner's check, no single dated test) |
| RSSI calibrated per band, linear dBm meter, squelch in dBm | ✅ / 🔧 | Calibration against tinySA, 16-17 Dec (one radio). Squelch in dBm partly tested (test47) |
| Battery: measured Li-ion curve, voltage correction, icon / percent | ✅ | test55, 19 Dec: 8.31 V shown at 8.355 V (multimeter); ~45 mV pack-dependent offset |
| Backlight dimming and standby brightness | ⚠️ | 11 steps, lowest step 9.1 % (a finer IrDA-based dimming was tried and reverted, test56) |
| Standby LED heartbeat | 🔧 | Built (test35+) |
| Scan, channel lists without DMR channels, banks | ✅ | test27, 14 Dec |
| Device Memory: channels saved on the radio, editable | ✅ / 🔧 | test27, 14 Dec. Power-fail safe journal (PR #52): built |
| PTT inside a menu leaves the menu and transmits | 🔧 | Built (test32+) |
| Calm main screen, macro tiles, menus regrouped, knob changes values in settings | ✅ | Daily use, test24-test66 (14-20 Dec; owner's check, no single dated test) |
| Boot splash and About screen of this fork | ✅ | Shown on every test build, test17-test71 |
| Fork version from the release tag (`1.0.0-beta.N`) in Info > Build, About and the `ORTX?` ident | 🔧 | test71 |
| Main menu sorted by use, entries of the other mode hidden, `*` shortcuts (short: scan, long: Save Channel) | ✅ | test71, 21 Dec: owner's check, regression run passed |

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

- **One radio.** All tests and calibrations (RSSI, battery, M17 carrier correction) were made on
  one Retevis RT3S. Other units of the same model may differ.
- **Absolute frequency** is not verified against a calibrated reference. The RTL-SDR measurements
  only give differences; the settled carrier was ~75 Hz (0.17 ppm) below a Hytera DP4801e
  reference on 14 Dec.
- **FM 25 kHz** reaches only about **3.5 kHz deviation**, not 5 kHz, even at 0 dB mic gain
  (measured test61, 20 Dec).
- **M17 receive fixes** were measured only with a USRP B210 as the source, not radio to radio; the
  voice concealment has not been listened to, and the late-entry (LICH) and stream-end fixes have
  no hardware test of their own yet.
- **CTCSS tail elimination on receive** is not tested with a repeater that really sends a phase shift.
- **BERT** since test62 follows the spec and cannot be received by older builds of this fork.
- **Mic and USB share a jack**: the microphone does not work while the USB cable is plugged in.
- **SMS via hotspot** needs modem firmware that knows the M17 packet sync (for example
  `juribeparada/MMDVM_HS`); stock `g4klx/MMDVM_HS` does not pass M17 packets.
- **Display dimming** cannot go below 9.1 %.
- **Lowest volume step** is still fairly loud.
- **DM-1701** and all other radios are untested.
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
- **David Rowe VK5DGR** and contributors for [Codec 2](https://github.com/drowe67/codec2-dev).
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
