#!/usr/bin/env python3
"""RE4 Remake strand hair (.strands.20, "STRD") as hair cards for the GameCube skins (DevJunior, 17.12.2026: romero's
"RE4 Classic Hair Strands" for Leon, "falta el cabello en ambas versiones").

    strands_to_cards.py STRANDS OUT_DIR [--count 2600] [--points 6] [--width 5] [--span 0.14] [--seed 7]

The file (read from its own bytes, no documentation): a header to 0xBC, then one 16-byte record per point (float x, y,
z in metres, the game's axes; u32: byte 3 a per-strand number, byte 2 the place along the strand 0 root .. 255 tip,
low half a width); a strand starts where the place is 0. The size of the point list is the u32 at 0x1C.

Out: a dump like port/android-decomp/tools/re_mesh_dump.cpp writes (OUT_DIR/index.txt, Hair00_Mat.P/.N/.T/.tri) for
skin_hair_fbx.py --re-mesh: `count` strands spread over the head, each resampled to `points` points and drawn as a
ribbon `width` mm wide lying along the scalp (its width across the strand and the way out of the head), its texture
coordinates a column `span` wide of a strand picture; and OUT_DIR/albedo.png, alpha.png: that picture (fine strands,
the colours of --ramp, tips thinning out). Skins and mod files never go into the repository.
"""
import argparse
import struct
from pathlib import Path

import numpy as np
from PIL import Image


def read_strands(path):
    d = Path(path).read_bytes()
    if d[:4] != b"STRD":
        raise SystemExit("not a strand file (STRD)")
    size = struct.unpack_from("<I", d, 0x1C)[0]
    raw = np.frombuffer(d[0xBC:0xBC + size], dtype="<f4").reshape(-1, 4)
    P = raw[:, :3].astype(np.float64)
    t = (raw.view("<u4")[:, 3] >> 16) & 0xFF
    starts = np.where(t == 0)[0]
    ends = np.append(starts[1:], len(P))
    return [P[a:b] for a, b in zip(starts, ends) if b - a >= 2]


def resample(q, k):
    seg = np.linalg.norm(np.diff(q, axis=0), axis=1)
    s = np.concatenate([[0], np.cumsum(seg)])
    if s[-1] <= 0:
        return None
    at = np.linspace(0, s[-1], k)
    return np.stack([np.interp(at, s, q[:, c]) for c in range(3)], 1)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("strands")
    ap.add_argument("out")
    ap.add_argument("--count", type=int, default=2600)
    ap.add_argument("--points", type=int, default=6)
    ap.add_argument("--width", type=float, default=5.0, help="mm")
    ap.add_argument("--span", type=float, default=0.14, help="share of the picture's width one ribbon shows")
    ap.add_argument("--seed", type=int, default=7)
    ap.add_argument("--ramp", default="42,34,29:102,88,76:172,158,142")
    a = ap.parse_args()
    rng = np.random.default_rng(a.seed)
    strands = read_strands(a.strands)
    lengths = np.array([np.linalg.norm(np.diff(q, axis=0), axis=1).sum() for q in strands])
    allP = np.concatenate(strands)
    centre = np.array([0.0, allP[:, 1].min() + 0.35 * np.ptp(allP[:, 1]), allP[:, 2].mean()])
    # spread: the longer strands a little more likely (they carry the shape), every part of the head reached
    w = lengths / lengths.sum()
    pick = rng.choice(len(strands), size=min(a.count, len(strands)), replace=False, p=w)
    P, N, T, tri = [], [], [], []
    half = a.width / 2000.0
    for i in pick:
        q = resample(strands[i], a.points)
        if q is None:
            continue
        tang = np.gradient(q, axis=0)
        tang /= np.maximum(np.linalg.norm(tang, axis=1, keepdims=True), 1e-9)
        out = q - centre
        out /= np.maximum(np.linalg.norm(out, axis=1, keepdims=True), 1e-9)
        side = np.cross(tang, out)
        side /= np.maximum(np.linalg.norm(side, axis=1, keepdims=True), 1e-9)
        nrm = np.cross(side, tang)
        nrm *= np.sign((nrm * out).sum(1, keepdims=True) + 1e-9)
        taper = np.linspace(1.0, 0.45, a.points)[:, None]  # thinner to the tip
        u0 = rng.uniform(0, 1 - a.span)
        base = len(P) and sum(len(p) for p in P)
        P.append(np.concatenate([q - side * half * taper, q + side * half * taper]))
        N.append(np.concatenate([nrm, nrm]))
        v = np.linspace(0, 1, a.points)
        T.append(np.concatenate([np.stack([np.full(a.points, u0), v], 1),
                                 np.stack([np.full(a.points, u0 + a.span), v], 1)]))
        for k in range(a.points - 1):
            l0, l1, r0, r1 = base + k, base + k + 1, base + a.points + k, base + a.points + k + 1
            tri += [[l0, r0, l1], [l1, r0, r1]]
    P, N, T = np.concatenate(P), np.concatenate(N), np.concatenate(T)
    tri = np.array(tri, np.int32)
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    P.astype(np.float32).tofile(out / "Hair00_Mat.P")
    N.astype(np.float32).tofile(out / "Hair00_Mat.N")
    T.astype(np.float32).tofile(out / "Hair00_Mat.T")
    tri.tofile(out / "Hair00_Mat.tri")
    (out / "index.txt").write_text("Hair00_Mat %d %d\n" % (len(P), len(tri)))
    # the strand picture: fine strands across, each its own shade of the ramp, more gaps toward the tips
    W, H = 256, 512
    ramp = [np.array([float(x) for x in c.split(",")]) for c in a.ramp.split(":")]
    col = np.zeros((H, W, 3))
    alpha = np.zeros((H, W))
    y = np.linspace(0, 1, H)[:, None]
    # (17.12.2026, DevJunior: "una mejor textura para el cabello"; from behind it looked like light wool) 1800 finer
    # strands that leave hardly a gap, darker at the root (the hair's own shadow) and lighter to the tip
    shade = (0.62 + 0.38 * np.linspace(0, 1, H) ** 0.8)[:, None, None]
    for _ in range(1800):
        x = rng.uniform(0, W)
        g = rng.beta(2.2, 2.2)
        c = ramp[0] + (ramp[1] - ramp[0]) * min(1, g * 2) if g < 0.5 else ramp[1] + (ramp[2] - ramp[1]) * (g * 2 - 1)
        end = rng.uniform(0.82, 1.0)  # where this strand stops
        xs = np.arange(W)[None, :]
        prof = np.clip(1.3 - np.abs(xs - x) / 0.8, 0, 1) * (y <= end)
        col = col * (1 - prof[:, :, None]) + c * prof[:, :, None]
        alpha = np.maximum(alpha, prof)
    col[alpha == 0] = ramp[0]
    col = col * shade
    Image.fromarray(np.clip(col, 0, 255).astype(np.uint8)).save(out / "albedo.png")
    Image.fromarray((np.clip(alpha, 0, 1) * 255).astype(np.uint8)).save(out / "alpha.png")
    print("%d strands in the file; %d ribbons, %d positions, %d triangles; picture %dx%d" %
          (len(strands), len(pick), len(P), len(tri), W, H))


if __name__ == "__main__":
    main()
