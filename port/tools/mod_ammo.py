#!/usr/bin/env python3
"""Ammunition boxes of a mod pack from an RE4 (2023) mod's meshes (DevJunior, 31.12.2026): items/ammo.dat, read by
runtime/mod_items.cpp, and SS/cmn/itmXX for the pickup's zoom.

    mod_ammo.py FOLDER PICTURES TEMPLATE.drs HAIR.drs OUTDIR

FOLDER holds the mod's sm70_50N_00.mesh.*, PICTURES its albedo textures as sm70_50N.png; TEMPLATE and HAIR as in
mod_items.py. A box lies with its label up in the room and the examine view (which tilts it), and faces the player in the case and the shop, as
wide as the disc's box there. Mod files never go into the repository."""
import glob
import os
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1])]
import mod_items as M  # noqa: E402

G, B, U = M.G, M.B, M.U
# item: the mod's box, the label's right/up/front in the mesh, the disc's width in a room
TOP = ((0, 0, -1), (-1, 0, 0), (0, 1, 0))
SIDE = ((0, 0, -1), (0, 1, 0), (1, 0, 0))
ITEMS = {0x04: ("sm70_500", TOP, 167.0), 0x00: ("sm70_501", TOP, 200.0), 0x18: ("sm70_502", SIDE, 200.0),
         0x07: ("sm70_503", SIDE, 255.0), 0x20: ("sm70_504", TOP, 225.0)}
CASE = (192.0, 94.0)  # two cells of the case, a little air round it
STRETCH = 1.2  # how far a box may be drawn out to fill them


def read_mesh(path):
    """[P n x 3 x 3 (metres), T n x 3 x 2 (v down)] of an RE Engine mesh (version 221108797), its first level."""
    b = Path(path).read_bytes()
    u64 = lambda o: struct.unpack_from("<Q", b, o)[0]
    u32 = lambda o: struct.unpack_from("<I", b, o)[0]
    u16 = lambda o: struct.unpack_from("<H", b, o)[0]
    lods, buf = u64(0x20), u64(0x48)
    elements, verts, size = u64(buf), u64(buf + 8), u32(buf + 28)
    at = {}
    for i in range(u16(buf + 34)):
        at.setdefault(u16(elements + i * 8), u32(elements + i * 8 + 4))
    n = (at[1] - at[0]) // 12
    P = np.frombuffer(b, "<f4", n * 3, verts + at[0]).reshape(-1, 3).astype(float)
    T = np.frombuffer(b, "<f2", n * 2, verts + at[2]).reshape(-1, 2).astype(float)
    level = u64(lods + 0x40)
    wide = 4 if b[lods + 6] else 2
    faces = []
    for g in range(b[level]):
        group = u64(level + 16 + g * 8)
        for s in range(b[group + 1]):
            e = group + 16 + s * 24
            faces.append(np.frombuffer(b, "<u%d" % wide, u32(e + 4), verts + size + u32(e + 8) * wide).astype(int) + u32(e + 12))
    F = np.concatenate(faces).reshape(-1, 3)
    return P[F], T[F]


def flat(P):
    """One normal a face, turned away from the middle (a box; the flaps' insides keep the winding's side)."""
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    size = np.linalg.norm(n, axis=1)
    ok = size > 1e-9
    n = n[ok] / size[ok, None]
    return ok, np.repeat(n[:, None], 3, 1)


def main():
    folder, pictures, weapon, hair, out = sys.argv[1:]
    sk = U.Archive(Path(hair).read_bytes(), ">")
    ih = G.tpl_images(sk.entry(1))[12][0]
    P, N = (np.concatenate(x) for x in zip(*[(c[1], c[2]) for c in B.model_corners(sk.entry(0))]))
    M.WIND = 1 if np.einsum("ij,ij->i", np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), N.mean(1)).sum() > 0 else -1
    plain = bytes(12) + b"\x00\xff\xff\xff" + bytes(4) + b"\x00\x00\x00\xff"
    p = Path(out)
    (p / "items").mkdir(parents=True, exist_ok=True)
    (p / "SS/cmn").mkdir(parents=True, exist_ok=True)
    rows, entries = [], []
    for item, (name, axes, room) in ITEMS.items():
        X, T = read_mesh(glob.glob(os.path.join(folder, "**", name + "_00.mesh.*"), recursive=True)[0])
        X = X @ np.array(axes, float).T  # right, up, front
        ok, N = flat(X)
        X, T = X[ok], np.stack([T[ok][..., 0], 1.0 - T[ok][..., 1]], 2)
        lo, hi = X.reshape(-1, 3).min(0), X.reshape(-1, 3).max(0)
        X, size = X - (lo + hi) / 2, hi - lo
        s = np.array([CASE[0] / size[0], CASE[1] / size[1]])
        s = np.minimum(s, s.min() * STRETCH)
        case = np.array([s[0], s[1], s.min()])
        k = room / size[0]
        lying = np.stack([X[..., 0], X[..., 2] + size[2] / 2, -X[..., 1]], 2) * k
        Nl = np.stack([N[..., 0], N[..., 2], -N[..., 1]], 2)
        im = Image.open(os.path.join(pictures, name + ".png")).convert("RGBA")
        tpl = len(entries)
        entries.append((b"TPL\x00", G.build_tpl([M.colour_image(im, (512, 512) if min(im.size) > 256 else (256, 256), ih, False)])))
        small = G.build_tpl([M.colour_image(im, (128, 128), ih, False)])
        # the examine view tilts these items 60 degrees about x (the disc's examine.cpp exam_info): the disc's boxes lie there, label
        # up. Standing ones showed their underside (DevJunior, 31.12.2026: "las balas se ven así")
        mid = lying - np.array([0.0, size[2] * k / 2, 0.0])
        for kind, Q, Nq, c in ((0, lying, Nl, (0.0, size[2] * k / 2, 0.0)), (1, X * case, N, (0.0, 0.0, 0.0)), (2, mid, Nl, (0.0, 0.0, 0.0))):
            model = M.build(M.rigid_template(weapon, c), [(bytearray(plain), *M.outward(Q, Nq, T))], 1)
            rows.append((item, kind, 0, len(entries), tpl))
            entries.append((b"BIN\x00", model))
            if kind == 0:
                (p / ("SS/cmn/itm%02x.bin" % item)).write_bytes(model)
                (p / ("SS/cmn/itm%02x.tpl" % item)).write_bytes(small)
            print("item 0x%02x kind %d: %d triangles, %d bytes, %s" % (item, kind, len(Q), len(model), np.ptp(Q.reshape(-1, 3), axis=0).round(1)))
    data = M.pack(rows, entries)
    (p / "items/ammo.dat").write_bytes(data)
    print("ammo.dat: %d bytes" % len(data))


if __name__ == "__main__":
    main()
