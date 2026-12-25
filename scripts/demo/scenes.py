#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Demo scenes for the OpenRTX DB2OE edition (RT3S, MD-380), recorded in
the emulator with simulated M17 traffic. Own station DB2OE, relay DB0WIZ,
other callsigns are invented."""
import json, os, shutil, sys, time

from PIL import Image
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from director import Emu, gen, type_text, WORK

BASE = os.path.join(WORK, 'state_base')
OUT = os.path.join(WORK, 'rec')
SPLASH = os.environ.get('DEMO_SPLASH', os.path.join(WORK, 'splash.png'))
GAP = 0.75

# Main menu of the emulator in M17 mode (sorted by use; no Save Channel,
# the emulator has no device memory)
MENU = ['Channel Setup', 'Destinations', 'Messages', 'Last Heard', 'Channels',
        'Memory Banks', 'Scan', 'GPS', 'Settings', 'Info']


def keys(e, *ks, gap=GAP):
    for k in ks:
        e.key(k, gap=gap)


def selected_row(e):
    """Row of the highlighted menu entry (dark bar, rows of 16 px from y 24)."""
    path = e.shot('menu_probe.bmp')
    if not path:
        return 0
    im = Image.open(path).convert('RGB')
    for y in range(24, 128):
        r, g, b = im.getpixel((150, y))
        if 20 < max(r, g, b) < 90:
            return (y - 24) // 16
    return 0


def open_menu(e, item):
    keys(e, 'ENTER')
    # The menu opens on the last list position used (also of other lists),
    # so find the highlighted row first; the menu wraps around, so take the
    # shorter way.
    time.sleep(0.5)
    start = selected_row(e)
    diff = (MENU.index(item) - start) % len(MENU)
    if diff <= len(MENU) // 2:
        steps = ['DOWN'] * diff
    else:
        steps = ['UP'] * (len(MENU) - diff)
    for k in steps:
        keys(e, k, gap=0.5)
    time.sleep(0.8)
    keys(e, 'ENTER')


def clips():
    c = {}
    c['voice_wiz'] = gen('voice_wiz', 'voice', src='DL3XYZ', dst='ALL', link='DB0WIZ',
                         refl='M17-DEU A', text='Gruss aus Leipzig', pos='51.34,12.37',
                         seconds=9)
    c['voice_direct'] = gen('voice_direct', 'voice', src='DO1ABC', dst='DB2OE',
                            text='Hallo Dennis, hoerst du mich?', pos='52.39,13.06',
                            seconds=7)
    c['sms_in'] = gen('sms_in', 'sms', src='DL3XYZ', dst='DB2OE',
                      text='Hallo Dennis, treffen wir uns um 18 Uhr auf M17-DEU A?')
    c['sms_refl'] = gen('sms_refl', 'sms', src='DK7QRS', dst='ALL',
                        refl='M17-DEU A', text='CQ CQ von DK7QRS, wer ist QRV?')
    c['echo'] = gen('echo', 'sms', src='DB2OE', dst='ECHO',
                    text='Test Echo 1 2 3')
    return c


# ---------------------------------------------------------------- scenes

def s01_start(e, c):
    e.label('Main screen in VFO mode: M17 mode, time, battery, frequency, power and destination (Dest)')
    time.sleep(3.5)


def s02_menu(e, c):
    e.label('ENT opens the main menu')
    keys(e, 'ENTER')
    e.label('Main menu sorted by use: M17 entries first, Settings and Info last')
    for _ in range(9):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.6)
    e.label('Settings: display, radio, audio, M17, GPS, time, accessibility')
    keys(e, 'UP', 'ENTER')
    for _ in range(6):
        keys(e, 'DOWN', gap=0.55)
    time.sleep(0.5)
    e.label('ESC goes back, all the way to the main screen')
    keys(e, 'ESC', 'ESC')
    time.sleep(1)


def s03_channels(e, c):
    e.label('Channels from the codeplug (qRTX)')
    open_menu(e, 'Channels')
    keys(e, 'DOWN', 'UP')
    e.label('ENT selects the channel: name, frequency and destination on the main screen')
    keys(e, 'ENTER')
    time.sleep(1.5)
    e.label('Memory banks: channels in groups, here the M17 bank')
    open_menu(e, 'Memory Banks')
    keys(e, 'DOWN')
    keys(e, 'ENTER')
    time.sleep(1.2)
    e.label('The knob changes the channel within the bank')
    for k in ['KNOB_RIGHT', 'KNOB_RIGHT', 'KNOB_LEFT']:
        keys(e, k, gap=1.3)
    time.sleep(1)


def s04_m17_receive(e, c):
    e.cmd('rssi -78')
    e.label('M17 reception via repeater DB0WIZ: DL3XYZ calls ALL')
    e.play(c['voice_wiz'], wait=False)
    time.sleep(3)
    e.label('Shown: callsign, destination, repeater (via), distance and bearing from the transmitted position')
    time.sleep(3.5)
    e.label('The meta text line scrolls: "Gruss aus Leipzig" (greetings from Leipzig)')
    time.sleep(3.5)
    e.cmd('rssi -120')
    e.label('After the over the caller stays on screen in grey, with seconds since the end')
    time.sleep(5)
    e.cmd('rssi -76')
    e.label('Direct call from DO1ABC to DB2OE (no repeater)')
    e.play(c['voice_direct'], wait=False)
    time.sleep(6)
    e.cmd('rssi -120')
    time.sleep(2)
    e.label('Last Heard menu: the stations heard recently')
    open_menu(e, 'Last Heard')
    time.sleep(1)
    keys(e, 'DOWN', 'UP')
    time.sleep(1.5)
    keys(e, 'ESC', 'ESC')


def s05_destinations(e, c):
    e.label('Destinations: choose where your own transmission goes')
    open_menu(e, 'Destinations')
    e.label('Reflectors tab: reflectors from the codeplug')
    keys(e, 'DOWN', 'UP')
    e.label('Stations tab: station callsigns')
    keys(e, 'RIGHT')
    keys(e, 'DOWN')
    e.label('ENT sets the destination: Dest DO1ABC on the main screen')
    keys(e, 'ENTER')
    time.sleep(2)
    e.label('Back to reflector M17-DEU A')
    open_menu(e, 'Destinations')
    keys(e, 'LEFT')
    keys(e, 'ENTER')
    time.sleep(2)


def pre_hotspot(e):
    open_menu(e, 'Channels')
    keys(e, 'DOWN', 'ENTER', gap=0.4)
    time.sleep(0.5)


def s06_transmit(e, c):
    e.label('Channel Hotspot, destination M17-DEU A: pressing PTT transmits in M17')
    e.cmd('ptt')
    time.sleep(0.5)
    e.label('TX screen: duration, destination, power and frequency')
    time.sleep(4)
    e.cmd('ptt')
    e.label('Release PTT: back to receive')
    time.sleep(2)
    e.label('PTT in a menu: the menu closes and the radio transmits at once')
    open_menu(e, 'Settings')
    keys(e, 'DOWN')
    time.sleep(0.8)
    e.cmd('ptt')
    time.sleep(3)
    e.cmd('ptt')
    time.sleep(2)


def s07_sms(e, c):
    e.cmd('rssi -80')
    e.label('An M17 SMS arrives: notice with sender and start of the text')
    e.play(c['sms_in'], wait=False)
    time.sleep(3)
    e.cmd('rssi -120')
    e.label('ENT reads the message: time, path (RF direct) and text')
    keys(e, 'ENTER')
    time.sleep(2.5)
    e.label('ENT opens the actions: Reply, Forward, Delete')
    keys(e, 'ENTER')
    time.sleep(1)
    e.label('Reply: text entry with the number keys (multi-tap)')
    keys(e, 'ENTER')
    type_text(e, 'Ja gerne, bis dann.', gap=0.18)
    time.sleep(0.8)
    e.label('ENT, ENT sends (the channel is checked to be free first)')
    keys(e, 'ENTER', gap=1.2)
    keys(e, 'ENTER', gap=0.2)
    time.sleep(3)
    e.label('Inbox: newest message on top, > marks sent ones')
    time.sleep(2.5)
    keys(e, 'ESC', 'ESC')
    time.sleep(1)
    e.cmd('rssi -82')
    e.label('Broadcast to ALL from DK7QRS via reflector M17-DEU A')
    e.play(c['sms_refl'], wait=False)
    time.sleep(3.5)
    e.cmd('rssi -120')
    e.label('ENT reads it, the header line shows the path via the reflector')
    keys(e, 'ENTER')
    time.sleep(3.5)
    keys(e, 'ESC', 'ESC', 'ESC')


def s08_echo(e, c):
    e.label('New message to ECHO: test through hotspot or repeater')
    open_menu(e, 'Messages')
    keys(e, 'ENTER')
    type_text(e, 'Test Echo 1 2 3', gap=0.18)
    time.sleep(0.5)
    e.label('ENT opens the menu, Change recipient selects ECHO')
    keys(e, 'ENTER', 'DOWN', 'DOWN', 'ENTER')
    time.sleep(1.2)
    # recipient picker: try to find ECHO
    keys(e, 'DOWN')
    keys(e, 'ENTER')
    time.sleep(1)
    e.label('ENT, ENT sends')
    keys(e, 'ENTER', gap=1.2)
    keys(e, 'ENTER', gap=0.2)
    time.sleep(3)
    e.cmd('rssi -80')
    e.label('ECHO sends the message back: the entry is marked as confirmed (+)')
    e.play(c['echo'], wait=False)
    time.sleep(4)
    e.cmd('rssi -120')
    time.sleep(2)
    keys(e, 'ESC', 'ESC')


def s09_settings(e, c):
    e.label('Settings > M17: callsign DB2OE, locator, meta text')
    open_menu(e, 'Settings')
    keys(e, 'DOWN', 'DOWN', 'DOWN', 'ENTER')
    for _ in range(6):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.5)
    keys(e, 'ESC')
    e.label('Settings > Display: brightness, standby, LED, battery display')
    keys(e, 'ENTER')
    for _ in range(4):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.5)
    keys(e, 'ESC')
    e.label('Settings > Radio: step, automatic shift, TX timeout')
    keys(e, 'DOWN', 'ENTER')
    for _ in range(3):
        keys(e, 'DOWN', gap=0.7)
    time.sleep(0.8)
    keys(e, 'ESC')
    e.label('Settings > Audio > Microphone: M17 gain, filter, bass and treble')
    keys(e, 'DOWN', 'DOWN', 'ENTER', 'ENTER')
    for _ in range(6):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.8)
    keys(e, 'ESC', 'ESC', 'ESC', 'ESC')


def s10_info(e, c):
    e.label('Info: firmware version, source commit, build time, frequency bands')
    open_menu(e, 'Info')
    time.sleep(1)
    for _ in range(6):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.5)
    e.label('About, the last entry: DB2OE Edition and the OpenRTX authors')
    keys(e, 'DOWN', 'DOWN', 'DOWN')
    keys(e, 'ENTER')
    time.sleep(3)
    keys(e, 'ESC', 'ESC')


SCENES = [
    ('01-start', 'Power on and main screen', s01_start),
    ('02-menu', 'Menu and settings', s02_menu),
    ('03-channels', 'Channels and memory banks', s03_channels),
    ('04-m17-receive', 'M17 reception and Last Heard', s04_m17_receive),
    ('05-destinations', 'Choosing a destination', s05_destinations),
    ('06-transmit', 'Transmit and PTT in a menu', s06_transmit),
    ('07-sms', 'M17 SMS: receive and reply', s07_sms),
    ('08-echo', 'SMS test via ECHO', s08_echo),
    ('09-settings', 'Settings', s09_settings),
    ('10-info', 'Info and About', s10_info),
]


def record(name, title, fn, c, fps=10):
    wd = os.path.join(OUT, name)
    shutil.rmtree(wd, ignore_errors=True)
    e = Emu(wd, state_dir=BASE)
    time.sleep(3.5)
    if fn is s06_transmit:
        pre_hotspot(e)
    e.start_rec(fps)
    time.sleep(0.3)
    try:
        fn(e, c)
        time.sleep(0.8)
    finally:
        frames = e.stop_rec()
        end = time.time() - e.t0
        e.quit()
    labels = e.labels
    if name == '01-start' and os.path.exists(SPLASH):
        # The boot splash is drawn before the emulator display is up: show
        # the splash as rendered from the firmware source instead
        SPL = 3.0
        frames = [(0.0, SPLASH)] + [(t + SPL, p) for t, p in frames]
        labels = [(0.0, 'Power on: DB2OE Edition boot screen with your own callsign')] + \
                 [(t + SPL, x) for t, x in labels]
        end += SPL
    meta = {'title': title, 'frames': frames, 'labels': labels, 'end': end}
    with open(os.path.join(wd, 'meta.json'), 'w') as f:
        json.dump(meta, f)
    print(name, len(frames), 'frames', round(end, 1), 's')
    return meta


def make_base():
    """Fresh radio settings: M17 mode, callsign DB2OE, locator JO62QM."""
    wd = os.path.join(WORK, 'setup')
    shutil.rmtree(wd, ignore_errors=True)
    shutil.rmtree(BASE, ignore_errors=True)
    e = Emu(wd, feeder=False)
    time.sleep(3)
    # Channel Setup > Mode: the knob changes the value directly
    keys(e, 'ENTER', 'ENTER', 'KNOB_RIGHT', 'ESC', 'ESC', gap=0.5)
    open_menu(e, 'Settings')
    keys(e, 'DOWN', 'DOWN', 'DOWN', 'ENTER', 'ENTER', gap=0.5)
    type_text(e, 'DB2OE', callsign=True)
    keys(e, 'ENTER', 'DOWN', 'ENTER', gap=0.6)
    type_text(e, 'JO62QM', callsign=True)
    keys(e, 'ENTER', 'ESC', 'ESC', 'ESC', gap=0.6)
    time.sleep(1)
    e.quit()
    shutil.copytree(e.state, BASE)


if __name__ == '__main__':
    want = sys.argv[1:]
    if (not os.path.exists(BASE)) or ('--setup' in want):
        make_base()
        want = [w for w in want if w != '--setup']
    c = clips()
    for name, title, fn in SCENES:
        if want and not any(name.startswith(w) for w in want):
            continue
        record(name, title, fn, c)
