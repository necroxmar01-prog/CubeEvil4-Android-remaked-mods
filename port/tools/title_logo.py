#!/usr/bin/env python3
"""The lettering of the title menu (runtime/title_scene.cpp, 26.12.2026; DevJunior: "hay que rediseñar las letras del logo"): the
app's own name, CubeEvil4, as letters of old worn metal in moonlight, the figure in a lantern's amber. An own design; the letters'
outlines are the free typeface Cinzel (SIL Open Font License 1.1, Natanael Gama), no logo of any game is used or followed.

  title_logo.py CINZEL_700.ttf CINZEL_900.ttf OUT.png     (1024 x 256, RGBA)
"""
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw, ImageFont

K = 3
W, H = 1024 * K, 256 * K


def noise(cells, octaves, seed, stretch=1.):
    r = np.random.default_rng(seed)
    out, a, t = np.zeros((H, W), np.float32), 1., 0.
    for o in range(octaves):
        n = cells * 2 ** o
        g = r.random((max(2, int(n * H / W * stretch)) + 3, n + 3)).astype(np.float32)
        out += a * cv2.resize(g, (W, H), interpolation=cv2.INTER_CUBIC)
        t += a
        a *= .55
    return out / t


def ease(a, b, v):
    v = np.clip((v - a) / (b - a), 0, 1)
    return v * v * (3 - 2 * v)


def main():
    text, fig = Image.new("L", (W, H), 0), Image.new("L", (W, H), 0)
    d, e = ImageDraw.Draw(text), ImageDraw.Draw(fig)
    big, small, four = ImageFont.truetype(sys.argv[1], 178 * K), ImageFont.truetype(sys.argv[1], 137 * K), ImageFont.truetype(sys.argv[2], 226 * K)
    base, x, gap = 182 * K, 0, 5 * K
    run = [("C", big), ("U", small), ("B", small), ("E", small), ("E", big), ("V", small), ("I", small), ("L", small)]
    width = sum(f.getlength(c) + gap for c, f in run) + 26 * K + four.getlength("4")
    x = (W - width) / 2
    for i, (c, f) in enumerate(run):
        if i == 4:
            x += 5 * K
        d.text((x, base), c, font=f, fill=255, anchor="ls")
        x += f.getlength(c) + gap
    x += 18 * K
    e.text((x, base + 20 * K), "4", font=four, fill=255, anchor="ls")
    at, af = np.asarray(text, np.float32) / 255, np.asarray(fig, np.float32) / 255

    # eaten edges and pits
    rough, fine, pits = noise(90, 4, 3), noise(260, 3, 4), noise(60, 5, 5)
    streak = noise(200, 3, 6, .16)
    shape = np.maximum(at, af)
    soft = cv2.GaussianBlur(shape, (0, 0), 1.6 * K)
    solid = ease(.42, .58, soft + (rough - .5) * .42 + (fine - .5) * .22)
    solid *= 1 - ease(.70, .75, pits + (fine - .5) * .20) * .85
    amber = cv2.GaussianBlur((af > at).astype(np.float32), (0, 0), 1.)
    # a bevel: height from the way to the edge, light from the upper right
    dist = cv2.distanceTransform((solid > .5).astype(np.uint8), cv2.DIST_L2, 5)
    high = np.minimum(dist, 7 * K) / (7 * K)
    high = cv2.GaussianBlur(np.sqrt(high), (0, 0), .8 * K) * 7 * K * .62 + (rough - .5) * 9 * K * .11 + (fine - .5) * 4 * K * .07
    gx, gy = cv2.Sobel(high, cv2.CV_32F, 1, 0, ksize=3) / 8, cv2.Sobel(high, cv2.CV_32F, 0, 1, ksize=3) / 8
    n = np.dstack([-gx, gy, np.ones_like(gx)])
    n /= np.linalg.norm(n, axis=2, keepdims=True)
    l = np.array([.50, .62, .60])
    l /= np.linalg.norm(l)
    dif = np.clip(n @ l, 0, 1)
    half = l + [0, 0, 1]
    half /= np.linalg.norm(half)
    spec = np.clip(n @ half, 0, 1) ** 26
    yy = np.mgrid[0:H, 0:W][0] / H
    fall = 1.10 - .46 * ease(.28, .78, yy)
    wear = 1.12 + .75 * (streak - .5) + .60 * (pits - .5)
    steel = np.array([.84, .90, .95]) * (.20 + .86 * dif * wear)[..., None] * fall[..., None] + np.array([.85, .95, 1.]) * (spec * .46)[..., None]
    gold = np.array([1.0, .62, .26]) * (.14 + .92 * dif * wear)[..., None] * fall[..., None] + np.array([1., .86, .60]) * (spec * .50)[..., None]
    rust = ease(.58, .72, pits + (streak - .5) * .4)[..., None] * .38
    steel = steel * (1 - rust) + np.array([.20, .19, .20]) * rust
    col = steel * (1 - amber[..., None]) + gold * amber[..., None]
    # a dark breath round the letters, so that they stand on any part of the wood
    shade = np.clip(cv2.GaussianBlur(shape, (0, 0), 2.2 * K) * 1.2 + cv2.GaussianBlur(shape, (0, 0), 9 * K) * .75, 0, .80)
    alpha = solid + (1 - solid) * shade
    prem = col * solid[..., None]
    prem, alpha = (cv2.resize(v.astype(np.float32), (1024, 256), interpolation=cv2.INTER_AREA) for v in (prem, alpha))
    rgb = np.clip(prem / np.maximum(alpha, 1e-3)[..., None], 0, 1)
    Image.fromarray((np.dstack([rgb, alpha]) * 255 + .5).astype(np.uint8)).save(sys.argv[3])


main()
