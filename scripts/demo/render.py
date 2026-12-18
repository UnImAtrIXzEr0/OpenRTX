#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turn recorded emulator frames + caption labels into a GIF and an MP4."""
import json, os, subprocess, sys
from PIL import Image, ImageDraw, ImageFont

FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
FONT_B = '/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf'
BG = (24, 26, 30)
FG = (235, 235, 235)
ACC = (255, 170, 0)


def wrap(draw, text, font, width):
    words, lines, cur = text.split(), [], ''
    for w in words:
        t = (cur + ' ' + w).strip()
        if draw.textlength(t, font=font) <= width:
            cur = t
        else:
            lines.append(cur)
            cur = w
    if cur:
        lines.append(cur)
    return lines


def compose(screen, caption, title, scale, cap_h):
    W, H = 160 * scale, 128 * scale
    pad = 4 * scale // 2
    img = Image.new('RGB', (W + 2 * pad, H + 2 * pad + cap_h), BG)
    img.paste(screen.resize((W, H), Image.NEAREST), (pad, pad))
    d = ImageDraw.Draw(img)
    fs = max(14, 5 * scale + 2)
    f = ImageFont.truetype(FONT, fs)
    fb = ImageFont.truetype(FONT_B, fs)
    y = H + 2 * pad + 4
    x = pad + 4
    if title:
        d.text((x, y), title, font=fb, fill=ACC)
        y += fs + 4
    for line in wrap(d, caption or '', f, W - 8)[:3]:
        d.text((x, y), line, font=f, fill=FG)
        y += fs + 3
    return img


def load_frames(meta):
    frames = []
    for t, p in meta['frames']:
        try:
            frames.append((t, Image.open(p).convert('RGB')))
        except Exception:
            pass
    return frames


def caption_at(labels, t):
    cur = ''
    for lt, txt in labels:
        if lt <= t + 1e-6:
            cur = txt
    return cur


def build(meta, scale, cap_h, max_gap=None):
    """Return [(image, duration_s)] with identical consecutive frames merged."""
    frames = load_frames(meta)
    if not frames:
        return []
    end = meta.get('end', frames[-1][0] + 1.0)
    out = []
    prev_key = None
    for i, (t, im) in enumerate(frames):
        t_next = frames[i + 1][0] if i + 1 < len(frames) else end
        cap = caption_at(meta['labels'], t)
        key = (im.tobytes(), cap)
        dur = max(0.02, t_next - t)
        if key == prev_key:
            out[-1][1] += dur
        else:
            out.append([compose(im, cap, meta.get('title'), scale, cap_h), dur])
            prev_key = key
    return out


def write_gif(seq, path):
    imgs = [s[0].convert('P', palette=Image.ADAPTIVE, colors=64) for s in seq]
    durs = [max(20, int(round(s[1] * 100)) * 10) for s in seq]
    imgs[0].save(path, save_all=True, append_images=imgs[1:], duration=durs,
                 loop=0, optimize=False, disposal=1)
    subprocess.run(['gifsicle', '-b', '-O3', '--lossy=20', path], check=False,
                   stderr=subprocess.DEVNULL)


def write_mp4(seq, path, fps=25):
    tmp = path + '.frames'
    os.makedirs(tmp, exist_ok=True)
    lst = []
    for i, (im, d) in enumerate(seq):
        p = os.path.join(tmp, f'{i:05d}.png')
        im.save(p)
        lst.append(f"file '{p}'\nduration {d:.3f}")
    lst.append(f"file '{os.path.join(tmp, f'{len(seq)-1:05d}.png')}'")
    with open(os.path.join(tmp, 'list.txt'), 'w') as f:
        f.write('\n'.join(lst) + '\n')
    subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-f', 'concat', '-safe', '0',
                    '-i', os.path.join(tmp, 'list.txt'), '-vf',
                    f'fps={fps},scale=trunc(iw/2)*2:trunc(ih/2)*2:flags=neighbor,format=yuv420p',
                    '-c:v', 'libx264', '-preset', 'slow', '-crf', '20', '-tune', 'animation',
                    '-movflags', '+faststart', path], check=True)
    subprocess.run(['rm', '-rf', tmp])


if __name__ == '__main__':
    meta = json.load(open(sys.argv[1]))
    out = sys.argv[2]
    seq = build(meta, 3, 70)
    write_gif(seq, out + '.gif')
    print(out + '.gif', os.path.getsize(out + '.gif'))
