# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw, ImageFont
from render import build, write_gif, write_mp4, FONT, FONT_B, BG, FG, ACC
from scenes import SCENES, OUT as REC
from director import WORK

OUT = os.path.join(WORK, 'out')
os.makedirs(OUT, exist_ok=True)


def card(size, title, sub, scale):
    img = Image.new('RGB', size, BG)
    d = ImageDraw.Draw(img)
    ft = ImageFont.truetype(FONT_B, 9 * scale)
    fs = ImageFont.truetype(FONT, 5 * scale + 2)
    w = d.textlength(title, font=ft)
    d.text(((size[0] - w) / 2, size[1] * 0.36), title, font=ft, fill=ACC)
    y = size[1] * 0.36 + 13 * scale
    for line in sub.split('\n'):
        w = d.textlength(line, font=fs)
        d.text(((size[0] - w) / 2, y), line, font=fs, fill=FG)
        y += 7 * scale
    return img


metas = {n: json.load(open(os.path.join(REC, n, 'meta.json'))) for n, _, _ in SCENES}

# per-scene GIFs (README) at 3x
for n, t, _ in SCENES:
    seq = build(metas[n], 3, 76)
    write_gif(seq, f'{OUT}/{n}.gif')
    print(n, os.path.getsize(f'{OUT}/{n}.gif') // 1024, 'kB')

# overview MP4 (Telegram) at 4x with section cards
seq_all = []
scale = 4
first = build(metas[SCENES[0][0]], scale, 96)
size = first[0][0].size
seq_all.append([card(size, 'OpenRTX DB2OE Edition',
                     'Retevis RT3S, TYT MD-UV380 and MD-380\nM17 and FM, a tour of the user interface\n'
                     'Simulated on-air traffic in the emulator', scale), 4.0])
for i, (n, t, _) in enumerate(SCENES):
    seq_all.append([card(size, t, f'{i + 1} / {len(SCENES)}', scale), 1.6])
    seq_all += build(metas[n], scale, 96)
seq_all.append([card(size, '73 de DB2OE', 'github.com/UnImAtrIXzEr0/OpenRTX\n'
                     'Other stations and messages are made up', scale), 4.0])
write_mp4(seq_all, f'{OUT}/openrtx-db2oe-demo.mp4')
print('mp4', os.path.getsize(f'{OUT}/openrtx-db2oe-demo.mp4') // 1024, 'kB',
      round(sum(s[1] for s in seq_all), 1), 's', size)

# overview GIF at 2x
seq_g = []
s2 = build(metas[SCENES[0][0]], 2, 62)[0][0].size
seq_g.append([card(s2, 'OpenRTX DB2OE Edition', 'RT3S, MD-UV380 and MD-380\nM17 and FM at a glance', 2), 3.0])
for i, (n, t, _) in enumerate(SCENES):
    seq_g.append([card(s2, t, f'{i + 1} / {len(SCENES)}', 2), 1.4])
    seq_g += build(metas[n], 2, 62)
write_gif(seq_g, f'{OUT}/openrtx-db2oe-demo.gif')
print('gif', os.path.getsize(f'{OUT}/openrtx-db2oe-demo.gif') // 1024, 'kB')
