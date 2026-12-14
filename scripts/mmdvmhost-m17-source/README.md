<!--
SPDX-FileCopyrightText: 2026 DB2OE
SPDX-License-Identifier: GPL-2.0-or-later
-->

# Show the real M17 sender behind an MMDVMHost hotspot

## Problem

When MMDVMHost sends reflector (network) M17 traffic on RF, it replaces the
LSF source field with the hotspot's own callsign
(`m_netLSF.setSource(m_callsign)` in `CM17Control::writeNetwork()`). Radios in
range of the hotspot therefore only ever see the hotspot callsign, never the
station that is actually talking. The original sender only reaches the
hotspot's log and display.

For RF repeats MMDVMHost already keeps the sender as *extended callsign* META
data (`createRFLSF()`), as described in the M17 specification. Network traffic
does not get it.

This affects Pi-Star and WPSD alike. The M17 Project's WPSD builds its
MMDVMHost from [M17-Project/MMDVMHost](https://github.com/M17-Project/MMDVMHost),
branch `v1.0`, which the patch is made against.

## Fix

[`mmdvmhost-m17-source-callsign.patch`](mmdvmhost-m17-source-callsign.patch)
adds `CM17Control::addNetSourceMeta()`, called wherever `writeNetwork()` puts
the hotspot callsign into the LSF:

- Unencrypted stream without META data of its own: the META field carries
  extended callsign data, callsign 1 = original sender, callsign 2 =
  destination (the reflector).
- Stream with META text or GPS from the sender: that META data and the
  extended callsign data are sent in turn, one LSF cycle (six frames, 240 ms)
  each. The link setup frame at the start always carries the callsigns.
- Encrypted streams and streams that already carry extended callsign data are
  left alone.

Radios that understand extended callsign data (OpenRTX does) then show the
sender, with the hotspot as the relay. OpenRTX keeps the sender for the rest
of the stream once it has seen it, so alternating META data does not make the
display flicker. Radios that ignore it still see the hotspot callsign as before.

## Installing on a WPSD / Pi-Star hotspot

[`m17-srccall.sh`](m17-srccall.sh) builds MMDVMHost with the patch on the Pi
and keeps it installed across WPSD updates:

```
sudo bash m17-srccall.sh install     # build and install (10-20 min on a Pi Zero)
sudo bash /opt/m17-srccall/m17-srccall.sh status
sudo bash /opt/m17-srccall/m17-srccall.sh uninstall
```

- Builds from M17-Project/MMDVMHost `v1.0` with the same flags as WPSD's own
  build (OLED/HD44780/PCF8574 support only when such a display is configured
  in `/etc/mmdvmhost`).
- Saves the original binary in `/opt/m17-srccall/backup/`.
- A systemd path unit watches `/usr/local/bin/MMDVMHost`. When an update
  replaces it, the update's binary is saved and the patched one is put back,
  then `mmdvmhost.service` is restarted. Run `install` again to rebuild from
  newer sources.

The script carries the patch inline, so it is the only file needed on the Pi.

## Upstream

The proper home for this change is MMDVMHost itself (M17-Project/MMDVMHost,
from where WPSD's binaries are built). Feel free to submit it there.
