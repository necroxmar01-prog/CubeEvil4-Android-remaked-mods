#!/usr/bin/env python3
"""The lettering of the title menu (runtime/title_scene.cpp, 26.12.2026; DevJunior: "Se podrá con la tipografía de nuestro logo?"):
the letters of the app's own icon (CE4 MODS: narrow, rounded, worn, grey and red, a long flat shadow) for the app's name, in one
line ("no le hagas salto de línea"), the figure higher than the words. The outlines are the free typeface Bebas Neue (SIL Open Font License 1.1, Ryoichi
Tsunekawa), rounded and worn here; no logo of any game is used or followed.

  title_logo.py BEBAS_NEUE.ttf OUT.png     (1024 x 256, RGBA)
"""
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

K = 3
W, H = 1024 * K, 256 * K
RED, GREY, WHITE, SHADE = np.array([.66, .19, .17]), np.array([.80, .81, .81]), np.array([.95, .95, .94]), np.array([.020, .050, .075])


def noise(cells, octaves, seed):
    r = np.random.default_rng(seed)
    out, a, t = np.zeros((H, W), np.float32), 1., 0.
    for o in range(octaves):
        n = cells * 2 ** o
        out += a * cv2.resize(r.random((max(2, n * H // W) + 3, n + 3)).astype(np.float32), (W, H), interpolation=cv2.INTER_CUBIC)
        t += a
        a *= .55
    return out / t


def ease(a, b, v):
    v = np.clip((v - a) / (b - a), 0, 1)
    return v * v * (3 - 2 * v)


def word(text, x, top, bottom, gap, wide=1.):
    """`text` with its capitals from `top` to `bottom`, from `x` on; its mask and where it ends"""
    size = 400
    f = ImageFont.truetype(sys.argv[1], size)
    box = f.getbbox("H", anchor="ls")
    k = (bottom - top) * K / -box[1]
    im = Image.new("L", (W, H), 0)
    for c in text:
        l, t, r, b = f.getbbox(c, anchor="ls")
        g = Image.new("L", (r - l + 8, size + 8), 0)
        ImageDraw.Draw(g).text((4 - l, size - 40), c, font=f, fill=255, anchor="ls")
        g = g.resize((max(1, round(g.width * k * wide)), max(1, round(g.height * k))), Image.LANCZOS)
        im.paste(255, (round(x * K - 4 * k), round(bottom * K - (size - 40) * k)), g)
        x += (r - l) * k * wide / K + gap
    return np.asarray(im, np.float32) / 255, x - gap


def main():
    base = np.zeros((H, W, 3), np.float32)
    solid = np.zeros((H, W), np.float32)
    parts, x, wide = [], 40, 1.34
    m, end = word("CUBE", x, 62, 186, 12, wide)
    parts.append((m, GREY, 1))
    m, end = word("EVIL", end + 46, 62, 186, 12, wide)
    parts.append((m, GREY, 1))
    m, last = word("4", end + 40, 24, 186, 0, 1.30)  # (the figure higher than the words, on their line)
    parts.append((m, RED, 0))
    print("ends at", last, "of 1024")
    rough, fine, pits, dust = noise(110, 4, 3), noise(320, 2, 4), noise(120, 3, 5), noise(420, 2, 8)
    for m, colour, more in parts:
        m = cv2.GaussianBlur(m, (0, 0), 1.9 * K)                       # rounded corners
        m = ease(.44, .56, m + (rough - .5) * .16 + (fine - .5) * .10)  # and a worn edge
        m *= 1 - ease(.775, .795, pits + (dust - .5) * .16) * .94       # chips
        m *= 1 - ease(.78, .84, dust + (pits - .5) * (.55 if more else .35)) * .7
        tone = colour * (1 + ((rough - .5) * .26 + (fine - .5) * .16))[..., None]
        base = base * (1 - m[..., None]) + tone * m[..., None]
        solid = np.maximum(solid, m)
    shift = int((512 - (40 + last) / 2) * K)
    base, solid = np.roll(base, shift, 1), np.roll(solid, shift, 1)
    # the icon's long shadow, down to the right, thinning out
    shadow, one = np.zeros((H, W), np.float32), solid.copy()
    for i in range(1, 27 * K):
        a = cv2.warpAffine(one, np.float32([[1, 0, i], [0, 1, i]]), (W, H))
        shadow = np.maximum(shadow, a * (1 - i / (27 * K)) ** .7)
    soft = np.clip(cv2.GaussianBlur(solid, (0, 0), 7 * K) * .9, 0, .55)
    shade = np.maximum(shadow * .72, soft)
    alpha = solid + (1 - solid) * shade
    prem = base * solid[..., None] + SHADE * ((1 - solid) * shade)[..., None]
    prem, alpha = (cv2.resize(v.astype(np.float32), (1024, 256), interpolation=cv2.INTER_AREA) for v in (prem, alpha))
    rgb = np.clip(prem / np.maximum(alpha, 1e-3)[..., None], 0, 1)
    Image.fromarray((np.dstack([rgb, alpha]) * 255 + .5).astype(np.uint8)).save(sys.argv[2])


main()
