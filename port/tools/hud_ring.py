#!/usr/bin/env python3
"""The picture of a mod's life ring as a pack's ui/hud.dat (runtime/hud_ring.cpp; DevJunior, 31.12.2026).

    hud_ring.py RING.png OUT/ui/hud.dat

RING.png: 512 x 512 with the ring's middle at (276, 248). "HUD1", x, y, width, height of the part kept, the texture's width
and height (all 16 bit), the size of the pixels as the graphics chip reads them (RGBA8, blocks of 4 x 4), their deflated size,
the pixels. Mod files never go into the repository."""
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

src, out = sys.argv[1:]
a = np.asarray(Image.open(src).convert("RGBA"))
assert a.shape == (512, 512, 4), a.shape
ys, xs = np.nonzero(a[..., 3] > 2)
x0, y0, x1, y1 = xs.min() // 8 * 8, ys.min() // 8 * 8, -(-(xs.max() + 1) // 8) * 8, -(-(ys.max() + 1) // 8) * 8
x0, y0, x1, y1 = max(0, x0 - 8), max(0, y0 - 8), min(512, x1 + 8), min(512, y1 + 8)
a = a[y0:y1, x0:x1].copy()
h, w = a.shape[:2]
clear = a[..., 3] == 0  # the colour under nothing: the ring's own, no rim when it is filtered
if clear.any():
    from scipy.ndimage import distance_transform_edt
    j = distance_transform_edt(clear, return_distances=False, return_indices=True)
    a[..., :3] = a[j[0], j[1], :3]
b = a.reshape(h // 4, 4, w // 4, 4, 4).swapaxes(1, 2).reshape(-1, 16, 4)
raw = np.concatenate([b[..., [3, 0]].reshape(-1, 32), b[..., [1, 2]].reshape(-1, 32)], 1).tobytes()
z = zlib.compress(raw, 9)[2:-4]
os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
open(out, "wb").write(b"HUD1" + struct.pack("<6H2I", x0, y0, w, h, w, h, len(raw), len(z)) + z)
print("ring %d x %d at (%d, %d), %d bytes" % (w, h, x0, y0, os.path.getsize(out)))
