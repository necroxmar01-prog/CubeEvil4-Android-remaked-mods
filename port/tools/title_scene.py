#!/usr/bin/env python3
"""Packs the title menu's forest (port/tools/title_forest.cpp, an own work of this project) for runtime/title_scene.cpp.

  title_scene.py DIR_WITH_THE_BINS OUT.bin LOGO.png      (the lettering: port/tools/title_logo.py)

The file: "TSC2", the number of pictures (u32 little-endian), then per picture its GameCube texture format u16, width u16, height
u16, 0 u16, the bytes u32, the packed bytes u32, and those: the texels as the graphics chip reads them, deflated. Pictures:
  0     the far wood's detail (CMPR): the picture through twice picture 1
  1     the far wood without its detail (RGBA8): its soft light in fine steps
  2, 3  four trunks: their colour (CMPR), how much they cover (I4); 4, 5  crowns, bushes, fern, grass, the same way
  6     the ground (CMPR), goes on along the path
  7, 8  the moonlight in the mist, two patterns (I8); 9  mist (I8), goes on at its edges
  10, 11  the lettering's colour (CMPR) and shape (I4)
"""
import struct
import sys
import zlib

import cv2
import numpy as np


def tiled(a, bw, bh):  # h x w (x c) in blocks of bw x bh, each row by row
    h, w = a.shape[:2]
    a = a.reshape(h // bh, bh, w // bw, bw, *a.shape[2:])
    return np.moveaxis(a, 2, 1).reshape(-1, bh, bw, *a.shape[4:])


def i8(m):
    return tiled(np.rint(np.clip(m, 0, 1) * 255).astype(np.uint8), 8, 4).tobytes()


def i4(m):
    b = tiled(np.rint(np.clip(m, 0, 1) * 15).astype(np.uint8), 8, 8)
    return (b[..., 0::2] << 4 | b[..., 1::2]).tobytes()


def rgba8(m):
    c = np.rint(np.clip(m, 0, 1) * 255).astype(np.uint8)
    b = tiled(np.dstack([np.full(c.shape[:2], 255, np.uint8), c]), 4, 4)  # A R, then G B
    return np.concatenate([b[..., :2].reshape(len(b), 32), b[..., 2:].reshape(len(b), 32)], 1).tobytes()


def cmpr(m):
    """DXT1 blocks in the GameCube's order (four to an 8 x 8 block, big-endian), the ends on each block's main axis."""
    p = tiled(tiled_pairs(np.clip(m, 0, 1).astype(np.float32) * 255), 4, 4).reshape(-1, 16, 3)
    mid = p.mean(1, keepdims=True)
    d = p - mid
    cov = np.einsum("nij,nik->njk", d, d)
    v = np.ones((len(p), 3), np.float32) * np.array([.4, .7, .6], np.float32)
    for _ in range(8):
        v = np.einsum("njk,nk->nj", cov, v)
        v /= np.maximum(np.linalg.norm(v, axis=1, keepdims=True), 1e-9)
    t = np.einsum("nij,nj->ni", d, v)
    ends = [mid[:, 0] + v * t.max(1, keepdims=True) * .94, mid[:, 0] + v * t.min(1, keepdims=True) * .94]

    def packed(c):
        c = np.clip(c, 0, 255)
        r, g, b = np.rint(c[:, 0] * 31 / 255).astype(int), np.rint(c[:, 1] * 63 / 255).astype(int), np.rint(c[:, 2] * 31 / 255).astype(int)
        return r << 11 | g << 5 | b

    a, b = packed(ends[0]), packed(ends[1])
    a, b = np.maximum(a, b), np.minimum(a, b)
    same = a == b
    b = np.where(same & (b > 0), b - 1, b)
    a = np.where(a == b, a + 1, a)  # (the first larger: four colours, none see-through)

    def opened(c):
        r, g, bl = c >> 11, c >> 5 & 63, c & 31
        return np.stack([r << 3 | r >> 2, g << 2 | g >> 4, bl << 3 | bl >> 2], 1).astype(np.float32)

    ca, cb = opened(a), opened(b)
    pal = np.stack([ca, cb, (ca * 5 + cb * 3) / 8, (ca * 3 + cb * 5) / 8], 1)
    near = ((p[:, :, None] - pal[:, None]) ** 2).sum(-1).argmin(-1).astype(np.uint32)
    bits = np.zeros(len(p), np.uint32)
    for k in range(16):
        bits |= near[:, k] << (30 - 2 * k)
    out = np.zeros(len(p), np.dtype([("a", ">u2"), ("b", ">u2"), ("i", ">u4")]))
    out["a"], out["b"], out["i"] = a, b, bits
    return out.tobytes()


def tiled_pairs(m):  # the 8 x 8 blocks one under another, so that 4 x 4 blocks follow in the chip's order
    b = tiled(m, 8, 8)
    return b.reshape(-1, 8, 3)


def tone(c):
    v = np.clip(c, 0, None) * 2.15
    v = v / (1 + v * .55)
    return np.clip(v, 0, 1) ** (1 / 1.70)


def spread(c, a):  # the colour goes on under what is not covered, or the edges would darken
    k, f = a.copy(), c * a
    out = np.where(a > .02, c, 0)
    todo = a <= .02
    for s in (2, 6, 18, 60):
        w = cv2.GaussianBlur(k[..., 0], (0, 0), s)[..., None]
        g = cv2.GaussianBlur(f, (0, 0), s) / np.maximum(w, 1e-6)
        use = todo & (w > 1e-3)
        out = np.where(use, g, out)
        todo &= ~use
    return out


def noise(w, h, cells, octaves, seed):  # goes on at its edges
    r = np.random.default_rng(seed)
    out, a = np.zeros((h, w), np.float32), 1.
    for o in range(octaves):
        cx, cy = cells[0] * 2 ** o, cells[1] * 2 ** o
        g = np.pad(r.random((cy, cx)).astype(np.float32), 2, mode="wrap")
        x, y = np.meshgrid((np.arange(w, dtype=np.float32) + .5) / w * cx + 1.5, (np.arange(h, dtype=np.float32) + .5) / h * cy + 1.5)
        out += a * cv2.remap(g, x, y, cv2.INTER_CUBIC)
        a *= .52
    lo, hi = np.percentile(out, (2, 98))
    return np.clip((out - lo) / (hi - lo), 0, 1)


def main():
    d, name = sys.argv[1], sys.argv[2]
    load = lambda n, h, w, c: np.fromfile("%s/%s.bin" % (d, n), np.float32).reshape(h, w, c)
    pics = []
    far = tone(load("far", 424, 1024, 3) * 1.22)
    soft = cv2.resize(cv2.GaussianBlur(far, (0, 0), 4), (512, 208), interpolation=cv2.INTER_AREA)
    soft = np.maximum(np.rint(soft * 255), 2) / 255
    pics += [(0xE, far / (2 * np.maximum(cv2.resize(soft, (1024, 424), interpolation=cv2.INTER_LINEAR), 1e-3))), (6, soft)]
    for n, cells in (("stems", ((0, 1024),)), ("leaves", ((0, 512), (512, 256), (768, 256)))):
        m = load(n, 1024, 1024, 4)
        cover = m[..., 3:].copy()
        for top, high in cells:  # the feet run out in the grass and the earth
            cover[top + high - 26:top + high] *= np.linspace(1, 0, 26)[:, None, None]
        cover[:3] = cover[:, :2] = cover[:, -2:] = 0
        pics += [(0xE, spread(tone(m[..., :3] * 1.45), m[..., 3:])), (0, cover[..., 0])]
    pics.append((0xE, tone(load("ground", 1024, 1024, 3) * .80)))
    for n in ("shaft0", "shaft1"):
        s = load(n, 212, 512, 1)[..., 0]
        s = np.clip(s - .78 * cv2.GaussianBlur(s, (0, 0), 57), 0, None)
        s = cv2.resize(cv2.GaussianBlur(s, (0, 0), 1.2), (512, 208), interpolation=cv2.INTER_CUBIC)
        pics.append((1, np.clip(s / np.percentile(s, 99.7), 0, 1)))
    pics.append((1, np.clip(noise(256, 128, (5, 6), 5, 40) * 1.35 - .15, 0, 1)))
    logo = cv2.cvtColor(cv2.imread(sys.argv[3], cv2.IMREAD_UNCHANGED), cv2.COLOR_BGRA2RGBA).astype(np.float32) / 255
    pics += [(0xE, logo[..., :3]), (0, logo[..., 3])]
    out = bytearray(b"TSC2" + struct.pack("<I", len(pics)))
    for f, m in pics:
        raw = {0: i4, 1: i8, 6: rgba8, 0xE: cmpr}[f](m)
        z = zlib.compressobj(9, zlib.DEFLATED, -15)
        z = z.compress(raw) + z.flush()
        out += struct.pack("<HHHHII", f, m.shape[1], m.shape[0], 0, len(raw), len(z)) + z
        print("%2x %4d x %3d %8d -> %7d" % (f, m.shape[1], m.shape[0], len(raw), len(z)))
    open(name, "wb").write(out)
    print(len(out), "bytes")


main()
