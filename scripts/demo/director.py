#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Drive the OpenRTX Linux emulator headless, feed simulated M17 receptions
through the baseband FIFO and record timed screenshots."""
import fcntl, os, queue, random, shutil, struct, subprocess, sys, threading, time

BUILD = os.environ.get('OPENRTX_BUILD', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'build_linux'))
EMU = os.environ.get('OPENRTX_EMU', os.path.join(BUILD, 'openrtx_linux'))
GEN = os.path.join(BUILD, 'm17_demo_signal')
CODEPLUG_TOOL = os.path.join(BUILD, 'demo_codeplug')
WORK = os.environ.get('DEMO_WORK', '/tmp/demo')
FIFO = '/tmp/baseband.raw'
BMP_SIZE = 82042
F_SETPIPE_SZ = 1031


class Feeder(threading.Thread):
    """Writes 24 kHz s16 baseband into the FIFO: low noise when idle, clips
    when queued. The pipe is kept small so a clip starts within ~0.1 s."""

    def __init__(self):
        super().__init__(daemon=True)
        if os.path.exists(FIFO):
            os.remove(FIFO)
        os.mkfifo(FIFO)
        self.q = queue.Queue()
        self.stop = False
        self.busy = threading.Event()
        rnd = random.Random(7)
        self.noise = struct.pack('<480h', *[int(rnd.gauss(0, 60)) for _ in range(480)])

    def play(self, raw_path):
        with open(raw_path, 'rb') as f:
            self.q.put(f.read())

    def run(self):
        while not self.stop:
            try:
                fd = os.open(FIFO, os.O_WRONLY)  # blocks until the emulator opens it
            except OSError:
                time.sleep(0.05)
                continue
            try:
                fcntl.fcntl(fd, F_SETPIPE_SZ, 4096)
            except OSError:
                pass
            try:
                while not self.stop:
                    try:
                        data = self.q.get_nowait()
                        self.busy.set()
                        for i in range(0, len(data), 960):
                            os.write(fd, data[i:i + 960])
                        self.busy.clear()
                    except queue.Empty:
                        os.write(fd, self.noise)
            except (BrokenPipeError, OSError):
                self.busy.clear()
            finally:
                try:
                    os.close(fd)
                except OSError:
                    pass


def gen(name, mode, **kw):
    """Generate a clip with m17_demo_signal, return its path."""
    path = os.path.join(WORK, 'clips', name + '.raw')
    os.makedirs(os.path.dirname(path), exist_ok=True)
    args = [GEN, mode, '-o', path]
    for k, v in kw.items():
        args += ['--' + k, str(v)]
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
    return path


class Emu:
    def __init__(self, workdir, state_dir=None, feeder=True, codeplug=None):
        self.dir = workdir
        os.makedirs(workdir, exist_ok=True)
        if not os.path.exists(os.path.join(workdir, 'default.rtxc')):
            if codeplug:
                shutil.copy(codeplug, os.path.join(workdir, 'default.rtxc'))
            else:
                subprocess.run([CODEPLUG_TOOL, os.path.join(workdir, 'default.rtxc')],
                               check=True, stdout=subprocess.DEVNULL)
        self.state = os.path.join(workdir, 'state')
        if state_dir and not os.path.exists(self.state):
            shutil.copytree(state_dir, self.state)
        os.makedirs(self.state, exist_ok=True)
        self.feeder = Feeder() if feeder else None
        if self.feeder:
            self.feeder.start()
        env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy',
                   XDG_STATE_HOME=self.state)
        self.log = open(os.path.join(workdir, 'emu.log'), 'w')
        self.p = subprocess.Popen([EMU], stdin=subprocess.PIPE, stdout=self.log,
                                  stderr=subprocess.STDOUT, cwd=workdir, env=env,
                                  text=True, bufsize=1)
        self.lock = threading.Lock()
        self.n = 0
        self.frames = []  # (time, path)
        self.t0 = time.time()
        self.rec = None
        self.labels = []  # (time, text)

    def cmd(self, line):
        with self.lock:
            self.p.stdin.write(line + '\n')
            self.p.stdin.flush()

    def shot(self, name=None):
        self.n += 1
        path = os.path.join(self.dir, name or f'f{self.n:05d}.bmp')
        if os.path.exists(path):
            os.remove(path)
        self.cmd(f'screenshot {path}')
        t = time.time()
        while time.time() - t < 3:
            if os.path.exists(path) and os.path.getsize(path) >= BMP_SIZE:
                return path
            time.sleep(0.005)
        return None

    # continuous recording
    def _rec_loop(self, fps):
        period = 1.0 / fps
        while self.rec:
            t = time.time()
            p = self.shot()
            if p:
                self.frames.append((t - self.t0, p))
            dt = period - (time.time() - t)
            if dt > 0:
                time.sleep(dt)

    def start_rec(self, fps=10):
        self.t0 = time.time()
        self.frames = []
        self.labels = []
        self.rec = True
        self.rt = threading.Thread(target=self._rec_loop, args=(fps,), daemon=True)
        self.rt.start()

    def stop_rec(self):
        self.rec = False
        self.rt.join()
        return self.frames

    def label(self, text):
        self.labels.append((time.time() - self.t0, text))

    def key(self, *keys, gap=0.35):
        for k in keys:
            if k.startswith('long:'):
                for _ in range(60):
                    self.cmd(f'keycombo {k[5:]}')
            else:
                self.cmd(f'key {k}')
            time.sleep(gap)

    def wait(self, s):
        time.sleep(s)

    def play(self, clip, wait=True):
        self.feeder.play(clip)
        if wait:
            time.sleep(0.2)
            while self.feeder.busy.is_set() or not self.feeder.q.empty():
                time.sleep(0.05)

    def quit(self):
        try:
            self.cmd('quit')
            self.p.wait(timeout=10)
        except Exception:
            self.p.kill()
        if self.feeder:
            self.feeder.stop = True
            # unblock a feeder waiting in open()
            try:
                fd = os.open(FIFO, os.O_RDONLY | os.O_NONBLOCK)
                os.close(fd)
            except OSError:
                pass


SYM_TEXT = [" 0", ",.?1", "abc2ABC", "def3DEF", "ghi4GHI", "jkl5JKL", "mno6MNO",
            "pqrs7PQRS", "tuv8TUV", "wxyz9WXYZ", "-/*", "#"]
SYM_CALL = ["0 ", "1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8",
            "WXYZ9", "-/", ""]
KEYNAMES = [str(i) for i in range(10)] + ['STAR', 'HASH']


def keyseq(text, table):
    """Return [(keyname, presses)] for multitap entry of text."""
    out = []
    for ch in text:
        for i, s in enumerate(table):
            if ch in s:
                out.append((KEYNAMES[i], s.index(ch) + 1))
                break
        else:
            raise ValueError(f'cannot type {ch!r}')
    return out


def type_text(e, text, callsign=False, gap=0.12, pause=1.6):
    seq = keyseq(text, SYM_CALL if callsign else SYM_TEXT)
    prev = None
    for k, n in seq:
        if k == prev:
            time.sleep(pause)  # let the multitap timer expire
        e.cmd('key ' + ' '.join([k] * n))
        time.sleep(gap)
        prev = k
