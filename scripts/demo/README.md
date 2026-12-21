<!--
SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors

SPDX-License-Identifier: GPL-3.0-or-later
-->

# Demo recordings from the Linux emulator

Records GIF clips and an overview video of the default UI (160x128) with
simulated M17 traffic. Nothing in the radio firmware is changed for it: the
emulator already reads its receive baseband from `/tmp/baseband.raw`, so the
scripts turn that path into a FIFO and feed it real M17 baseband made with the
firmware's own encoder.

Host tools (built with the Linux target):

- `m17_demo_signal` (`tests/platform/m17_demo_signal.cpp`): writes one M17
  voice transmission or SMS packet as 24 kHz baseband, with source,
  destination, relay, reflector, meta text and position.
- `demo_codeplug` (`tests/platform/demo_codeplug.c`): writes a small codeplug
  with FM and M17 channels, two banks, reflectors and stations.

Scripts:

- `director.py`: runs the emulator headless (`SDL_VIDEODRIVER=dummy`), feeds
  the baseband FIFO, presses keys, types text by multitap and records timed
  screenshots.
- `scenes.py`: the scenes. The first run sets up the radio (M17 mode,
  callsign DB2OE, locator JO62QM) and keeps that state as the base of every
  scene. `python3 scenes.py 04 07` records only some scenes.
- `make_all.py`: one GIF per scene (3x, captions below the screen), an
  overview MP4 (4x, H.264) and an overview GIF (2x).

```bash
meson setup build_linux
meson compile -C build_linux openrtx_linux m17_demo_signal demo_codeplug
python3 scripts/demo/scenes.py
python3 scripts/demo/make_all.py      # output in /tmp/demo/out
```

Needs Python 3 with Pillow and ffmpeg; gifsicle is optional (smaller GIFs). `DEMO_WORK` changes the work directory, `OPENRTX_BUILD` the build
directory, `DEMO_SPLASH` points to a 160x128 picture of the boot splash
(the splash is drawn before the emulator display is up, so it cannot be
captured).
