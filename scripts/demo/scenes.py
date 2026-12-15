#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Demo scenes for the OpenRTX DB2OE edition (MD-UV380/RT3S), recorded in
the emulator with simulated M17 traffic. Own station DB2OE, relay DB0WIZ,
other callsigns are invented."""
import json, os, shutil, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from director import Emu, gen, type_text, WORK

BASE = os.path.join(WORK, 'state_base')
OUT = os.path.join(WORK, 'rec')
SPLASH = os.environ.get('DEMO_SPLASH', os.path.join(WORK, 'splash.png'))
GAP = 0.75

MENU = ['Channel Setup', 'Scan', 'Channels', 'Memory Banks', 'Last Heard',
        'Destinations', 'Messages', 'GPS', 'Settings', 'Info']


def keys(e, *ks, gap=GAP):
    for k in ks:
        e.key(k, gap=gap)


def open_menu(e, item):
    keys(e, 'ENTER')
    for _ in range(MENU.index(item)):
        keys(e, 'DOWN', gap=0.35)
    time.sleep(0.4)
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
    e.label('Hauptbildschirm im VFO-Modus: Betriebsart M17, Uhrzeit, Akku, Frequenz, Leistung und Ziel (Dest)')
    time.sleep(3.5)


def s02_menue(e, c):
    e.label('ENT öffnet das Hauptmenü')
    keys(e, 'ENTER')
    e.label('Hoch/Runter blättert durch alle Menüpunkte')
    for _ in range(9):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.6)
    e.label('Einstellungen: Display, Funk, M17, GPS, Zeit, Bedienhilfen')
    keys(e, 'UP', 'ENTER')
    for _ in range(6):
        keys(e, 'DOWN', gap=0.55)
    time.sleep(0.5)
    e.label('ESC geht zurück, bis zum Hauptbildschirm')
    keys(e, 'ESC', 'ESC', 'ESC')
    time.sleep(1)


def s03_kanaele(e, c):
    e.label('Kanäle aus dem Codeplug (qRTX)')
    open_menu(e, 'Channels')
    keys(e, 'DOWN', 'UP')
    e.label('ENT wählt den Kanal: Kanalname, Frequenz und Ziel stehen im Hauptbildschirm')
    keys(e, 'ENTER')
    time.sleep(1.5)
    e.label('Speicherbänke: Kanäle in Gruppen, hier die Bank M17')
    open_menu(e, 'Memory Banks')
    keys(e, 'DOWN')
    keys(e, 'ENTER')
    time.sleep(1.2)
    e.label('Drehknopf wechselt den Kanal innerhalb der Bank')
    for k in ['KNOB_RIGHT', 'KNOB_RIGHT', 'KNOB_LEFT']:
        keys(e, k, gap=1.3)
    time.sleep(1)


def s04_m17_empfang(e, c):
    e.cmd('rssi -78')
    e.label('M17-Empfang über das Relais DB0WIZ: DL3XYZ ruft ALL')
    e.play(c['voice_wiz'], wait=False)
    time.sleep(3)
    e.label('Angezeigt: Rufzeichen, Ziel, Relais (via), Entfernung und Richtung aus der übertragenen Position')
    time.sleep(3.5)
    e.label('Die Meta-Textzeile läuft durch: "Gruss aus Leipzig"')
    time.sleep(3.5)
    e.cmd('rssi -120')
    e.label('Nach dem Durchgang bleibt der Anrufer grau stehen, mit Sekunden seit Ende')
    time.sleep(5)
    e.cmd('rssi -76')
    e.label('Direktruf von DO1ABC an DB2OE (ohne Relais)')
    e.play(c['voice_direct'], wait=False)
    time.sleep(6)
    e.cmd('rssi -120')
    time.sleep(2)
    e.label('Menü Last Heard: die zuletzt gehörten Stationen')
    open_menu(e, 'Last Heard')
    time.sleep(1)
    keys(e, 'DOWN', 'UP')
    time.sleep(1.5)
    keys(e, 'ESC', 'ESC')


def s05_ziel(e, c):
    e.label('Destinations: Ziel für die eigene Aussendung wählen')
    open_menu(e, 'Destinations')
    e.label('Reiter Reflectors: Reflektoren aus dem Codeplug')
    keys(e, 'DOWN', 'UP')
    e.label('Reiter Stations: Rufzeichen von Stationen')
    keys(e, 'RIGHT')
    keys(e, 'DOWN')
    e.label('ENT setzt das Ziel: Dest DO1ABC im Hauptbildschirm')
    keys(e, 'ENTER')
    time.sleep(2)
    e.label('Zurück auf den Reflektor M17-DEU A')
    open_menu(e, 'Destinations')
    keys(e, 'LEFT')
    keys(e, 'ENTER')
    time.sleep(2)


def pre_hotspot(e):
    open_menu(e, 'Channels')
    keys(e, 'DOWN', 'ENTER', gap=0.4)
    time.sleep(0.5)


def s06_senden(e, c):
    e.label('Kanal Hotspot, Ziel M17-DEU A: PTT drücken sendet in M17')
    e.cmd('ptt')
    time.sleep(0.5)
    e.label('Sendeanzeige: Dauer, Ziel, Leistung und Frequenz')
    time.sleep(4)
    e.cmd('ptt')
    e.label('PTT loslassen: zurück auf Empfang')
    time.sleep(2)
    e.label('PTT im Menü: das Menü wird verlassen und sofort gesendet')
    open_menu(e, 'Settings')
    keys(e, 'DOWN')
    time.sleep(0.8)
    e.cmd('ptt')
    time.sleep(3)
    e.cmd('ptt')
    time.sleep(2)


def s07_sms(e, c):
    e.cmd('rssi -80')
    e.label('M17-SMS kommt an: Hinweisfenster mit Absender und Textanfang')
    e.play(c['sms_in'], wait=False)
    time.sleep(3)
    e.cmd('rssi -120')
    e.label('ENT liest die Nachricht: Uhrzeit, Weg (RF direkt) und Text')
    keys(e, 'ENTER')
    time.sleep(2.5)
    e.label('ENT öffnet die Aktionen: Antworten, Weiterleiten, Löschen')
    keys(e, 'ENTER')
    time.sleep(1)
    e.label('Antworten: Text über die Zifferntasten (Mehrfachdruck)')
    keys(e, 'ENTER')
    type_text(e, 'Ja gerne, bis dann.', gap=0.18)
    time.sleep(0.8)
    e.label('ENT, ENT sendet (Kanal wird vorher auf frei geprüft)')
    keys(e, 'ENTER', gap=1.2)
    keys(e, 'ENTER', gap=0.2)
    time.sleep(3)
    e.label('Posteingang: neueste Nachricht oben, > markiert gesendete')
    time.sleep(2.5)
    keys(e, 'ESC', 'ESC')
    time.sleep(1)
    e.cmd('rssi -82')
    e.label('Rundspruch an ALL von DK7QRS über den Reflektor M17-DEU A')
    e.play(c['sms_refl'], wait=False)
    time.sleep(3.5)
    e.cmd('rssi -120')
    e.label('ENT liest, die Zeile zeigt den Weg über den Reflektor')
    keys(e, 'ENTER')
    time.sleep(3.5)
    keys(e, 'ESC', 'ESC', 'ESC')


def s08_echo(e, c):
    e.label('Neue Nachricht an ECHO: Test über Hotspot/Relais')
    open_menu(e, 'Messages')
    keys(e, 'ENTER')
    type_text(e, 'Test Echo 1 2 3', gap=0.18)
    time.sleep(0.5)
    e.label('ENT öffnet das Menü, Change recipient wählt das Ziel ECHO')
    keys(e, 'ENTER', 'DOWN', 'DOWN', 'ENTER')
    time.sleep(1.2)
    # recipient picker: try to find ECHO
    keys(e, 'DOWN')
    keys(e, 'ENTER')
    time.sleep(1)
    e.label('ENT, ENT sendet')
    keys(e, 'ENTER', gap=1.2)
    keys(e, 'ENTER', gap=0.2)
    time.sleep(3)
    e.cmd('rssi -80')
    e.label('ECHO schickt die Nachricht zurück: Eintrag wird als bestätigt markiert')
    e.play(c['echo'], wait=False)
    time.sleep(4)
    e.cmd('rssi -120')
    time.sleep(2)
    keys(e, 'ESC', 'ESC')


def s09_einstellungen(e, c):
    e.label('Einstellungen > M17: Rufzeichen DB2OE, Locator, Meta-Text, Mikrofon')
    open_menu(e, 'Settings')
    keys(e, 'DOWN', 'DOWN', 'ENTER')
    for _ in range(6):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.5)
    keys(e, 'ESC')
    e.label('Einstellungen > Display: Helligkeit, Kontrast, Abschaltzeit')
    keys(e, 'ENTER')
    for _ in range(4):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.5)
    keys(e, 'ESC')
    e.label('Einstellungen > Radio: Schrittweite, automatische Ablage, Sendezeitbegrenzung')
    keys(e, 'DOWN', 'ENTER')
    for _ in range(3):
        keys(e, 'DOWN', gap=0.7)
    time.sleep(0.8)
    keys(e, 'ESC', 'ESC', 'ESC')


def s10_info(e, c):
    e.label('Info: Firmware-Stand, Akku, Empfangspegel, Frequenzbereiche')
    open_menu(e, 'Info')
    time.sleep(1)
    for _ in range(6):
        keys(e, 'DOWN', gap=0.6)
    time.sleep(0.5)
    e.label('About: DB2OE Edition und die OpenRTX-Autoren')
    keys(e, 'ESC')
    keys(e, 'UP')
    keys(e, 'ENTER')
    time.sleep(3)
    keys(e, 'ESC', 'ESC')


SCENES = [
    ('01-start', 'Start und Hauptbildschirm', s01_start),
    ('02-menue', 'Menü und Einstellungen', s02_menue),
    ('03-kanaele', 'Kanäle und Speicherbänke', s03_kanaele),
    ('04-m17-empfang', 'M17-Empfang und Last Heard', s04_m17_empfang),
    ('05-ziel', 'Ziel wählen (Destinations)', s05_ziel),
    ('06-senden', 'Senden und PTT im Menü', s06_senden),
    ('07-sms', 'M17-SMS empfangen und antworten', s07_sms),
    ('08-echo', 'SMS-Test über ECHO', s08_echo),
    ('09-einstellungen', 'Einstellungen', s09_einstellungen),
    ('10-info', 'Info und About', s10_info),
]


def record(name, title, fn, c, fps=10):
    wd = os.path.join(OUT, name)
    shutil.rmtree(wd, ignore_errors=True)
    e = Emu(wd, state_dir=BASE)
    time.sleep(3.5)
    if fn is s06_senden:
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
        labels = [(0.0, 'Einschalten: Startbild der DB2OE Edition mit eigenem Rufzeichen')] + \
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
    keys(e, 'ENTER', 'ENTER', 'ENTER', 'DOWN', 'ENTER', 'ESC', 'ESC', gap=0.5)
    open_menu(e, 'Settings')
    keys(e, 'DOWN', 'DOWN', 'ENTER', 'ENTER', gap=0.5)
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
