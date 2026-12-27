#!/usr/bin/env python3
"""The pictures of the shortcut cross (runtime/shortcuts.cpp; DevJunior, 27.12.2026): the weapons as white shapes, and figures.

  shortcut_icons.py ROBOTO_CONDENSED_BOLD.ttf OUT [FOLDER] [PREVIEW.png]

Without FOLDER: plain shapes of our own (port/whole/data/shortcut-icons.bin, in the core). With one: a mod's pictures,
"<item number>_<name>.png", 2:1, white with their shape in alpha: OUT is then the mod pack's file ui/shortcuts.dat, and
nothing of them comes into this repository. "TSI1", the number of items (u32 little-endian), per item its number and its
cell (u16 each), the picture's bytes packed (u32), then the picture: 1024 x 256, I4 as the graphics chip reads it,
deflated: 8 x 4 cells of 128 x 64, the figures 0..9, "/" and a line in cells 28 to 30, 32 x 64 each.
"""
import glob
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont

KIND = {
    "pistol": [0x23, 0x24, 0x21, 0x22, 0x40, 0x25, 0x26, 0x27, 0x28, 0x03], "revolver": [0x29, 0x2A, 0x2B, 0x37, 0x41],
    "shotgun": [0x2C, 0x94, 0x2D, 0x47], "smg": [0x30, 0x31, 0x32, 0x33, 0x53, 0x3E, 0x34], "mine": [0x36, 0xAB],
    "rocket": [0x35, 0x17, 0x6D], "rifle": [0x2E, 0x6B, 0x99], "auto": [0x2F, 0x6C, 0x51], "bow": [0x52, 0x10],
    "grenade": [0x01], "fire": [0x02], "flash": [0x0E], "egg": [0x08, 0x09, 0x0A],
}
# boxes (x0, y0, x1, y1) and outlines, in a field of 128 x 64
SHAPE = {
    "pistol": [[(36, 14), (96, 14), (96, 28), (62, 28), (58, 56), (40, 56), (46, 28), (36, 26)], [(62, 30), (74, 30), (74, 38), (62, 38)]],
    "revolver": [[(26, 22), (52, 16), (58, 14), (108, 14), (108, 21), (72, 21), (70, 31), (48, 31), (38, 56), (22, 52), (32, 30)], [(50, 32), (62, 32), (60, 40), (50, 40)]],
    "shotgun": [[(8, 28), (34, 22), (120, 22), (120, 28), (92, 29), (92, 35), (66, 35), (66, 30), (44, 32), (38, 44), (28, 44), (30, 32), (10, 42)]],
    "smg": [[(22, 20), (90, 20), (90, 24), (108, 24), (108, 28), (90, 28), (90, 34), (72, 34), (70, 56), (58, 56), (58, 34), (46, 34), (42, 46), (30, 46), (34, 34), (22, 32)]],
    "mine": [[(16, 24), (60, 20), (62, 14), (84, 14), (84, 20), (104, 22), (118, 30), (104, 38), (84, 40), (60, 40), (56, 52), (44, 52), (46, 38), (16, 40)]],
    "rocket": [[(4, 24), (20, 28), (90, 28), (104, 22), (124, 32), (104, 42), (90, 36), (62, 36), (58, 50), (48, 50), (50, 36), (20, 36), (4, 40)], [(54, 18), (72, 18), (72, 27), (54, 27)]],
    "rifle": [[(6, 32), (38, 26), (124, 26), (124, 30), (76, 31), (60, 36), (46, 36), (40, 44), (32, 42), (34, 36), (8, 44)], [(44, 16), (82, 16), (82, 23), (44, 23)], [(56, 22), (62, 22), (62, 27), (56, 27)]],
    "auto": [[(6, 28), (36, 24), (92, 24), (92, 28), (124, 28), (124, 32), (92, 32), (92, 36), (74, 36), (72, 52), (62, 52), (62, 36), (48, 36), (44, 48), (34, 48), (38, 36), (24, 36), (8, 44)], [(40, 12), (84, 12), (84, 20), (40, 20)], [(56, 19), (64, 19), (64, 25), (56, 25)]],
    "bow": [[(14, 34), (46, 30), (112, 30), (112, 34), (52, 36), (44, 48), (34, 46), (38, 38), (16, 44)], [(88, 6), (100, 16), (104, 32), (100, 48), (88, 58), (85, 55), (95, 45), (98, 32), (95, 19), (85, 9)]],
    "grenade": [[(54, 14), (74, 14), (78, 20), (84, 40), (80, 40), (74, 22), (54, 22)]], "fire": [[(52, 8), (74, 8), (80, 30), (75, 30), (71, 16), (52, 16)], [(50, 19), (76, 19), (76, 58), (50, 58)]],
    "flash": [[(52, 8), (74, 8), (80, 30), (75, 30), (71, 16), (52, 16)], [(53, 19), (73, 19), (73, 58), (53, 58)]], "egg": [],
}


def own(kind):
    k = 8
    im = Image.new("L", (128 * k, 64 * k))
    d = ImageDraw.Draw(im)
    for part in SHAPE[kind]:
        d.polygon([(x * k, y * k) for x, y in part], fill=255)
    if kind == "grenade":
        d.ellipse((46 * k, 22 * k, 80 * k, 60 * k), fill=255)
    if kind == "egg":
        d.ellipse((46 * k, 8 * k, 82 * k, 58 * k), fill=255)
    if kind == "fire":
        d.polygon([(x * k, y * k) for x, y in ((63, 26), (70, 40), (67, 50), (59, 50), (56, 40), (61, 36))], fill=0)
    if kind == "flash":
        for y in (27, 37, 47):
            for x in (58, 68):
                d.ellipse(((x - 2.5) * k, (y - 2.5) * k, (x + 2.5) * k, (y + 2.5) * k), fill=0)
    return im.resize((128, 64), Image.LANCZOS)


def main():
    font, out = sys.argv[1:3]
    folder = sys.argv[3] if len(sys.argv) > 3 else ""
    cells, table = [], []
    if folder:
        seen = {}
        for f in sorted(glob.glob(os.path.join(folder, "*.png"))):
            head = os.path.basename(f).split("_")[0]
            if not head.isdigit():
                continue
            a = Image.open(f).convert("RGBA").getchannel("A").resize((128, 64), Image.LANCZOS)
            key = a.tobytes()
            if key not in seen:
                seen[key] = len(cells)
                cells.append(a)
            table.append((int(head), seen[key]))
    else:
        for kind, ids in KIND.items():
            table += [(i, len(cells)) for i in ids]
            cells.append(own(kind))
    assert len(cells) <= 28, len(cells)
    im = Image.new("L", (1024, 256))
    for i, c in enumerate(cells):
        im.paste(c, (i % 8 * 128, i // 8 * 64))
    d, f = ImageDraw.Draw(im), ImageFont.truetype(font, 50)
    for i, ch in enumerate("0123456789/-"):
        d.text((4 * 128 + i * 32 + 16, 192 + 49), ch, font=f, fill=255, anchor="ms")
    a = np.rint(np.asarray(im, np.float32) / 17).astype(np.uint8)
    b = a.reshape(32, 8, 128, 8).swapaxes(1, 2).reshape(-1, 8, 8)
    z = zlib.compress((b[..., 0::2] << 4 | b[..., 1::2]).tobytes(), 9)[2:-4]
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    open(out, "wb").write(b"TSI1" + struct.pack("<I", len(table)) + b"".join(struct.pack("<HH", *t) for t in table) + struct.pack("<I", len(z)) + z)
    print(len(cells), "pictures for", len(table), "items,", os.path.getsize(out), "bytes")
    if len(sys.argv) > 4:
        im.save(sys.argv[4])


main()
