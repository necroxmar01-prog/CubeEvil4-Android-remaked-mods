"""data/card-scene.bin: the desk with the typewriter behind the list of saved games (runtime/card_list.cpp; DevJunior's own picture,
27.12.2026: "Por si te sirve"), 1024 x 472, as the graphics chip reads RGB565; a deflate stream alone.
    python card_scene.py DESK.jpg OUT.bin
"""
import struct
import sys
import zlib

import numpy as np
from PIL import Image


def chip(im):
    a = np.asarray(im, np.float32).copy()
    h, w, _ = a.shape
    steps = np.array([255 / 31, 255 / 63, 255 / 31], np.float32)
    q = np.zeros(a.shape, np.uint16)
    for y in range(h):  # (the dark wall behind the machine would show the steps of 5 bits)
        for x in range(w):
            v = np.clip(np.rint(a[y, x] / steps), 0, (31, 63, 31))
            e = a[y, x] - v * steps
            q[y, x] = v
            if x + 1 < w:
                a[y, x + 1] += e * (7 / 16)
            if y + 1 < h:
                if x:
                    a[y + 1, x - 1] += e * (3 / 16)
                a[y + 1, x] += e * (5 / 16)
                if x + 1 < w:
                    a[y + 1, x + 1] += e / 16
    v = (q[..., 0] << 11 | q[..., 1] << 5 | q[..., 2]).astype(">u2")
    return v.reshape(h // 4, 4, w // 4, 4).swapaxes(1, 2).tobytes()


z = zlib.compress(chip(Image.open(sys.argv[1]).convert("RGB").resize((1024, 472), Image.LANCZOS)), 9)[2:-4]
open(sys.argv[2], "wb").write(b"CSC2" + struct.pack("<I", len(z)) + z)
print(len(z) + 8, "bytes")
