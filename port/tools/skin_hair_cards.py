#!/usr/bin/env python3
"""An artist's hair cards (a RE4 Remake hair mesh) as a skin's hair: their own shape, the game's hair chains, lit as one
head of hair (DevJunior, 22.12.2026, chose "A little longer" for the "Leon Clásico Musculoso").

    skin_hair_cards.py DUMP SKIN.drs... --chains SKIN_WITH_HAIR_BONES.drs [--physics 0.7]

DUMP: the folder with Hair00_Mat / Hair01_Mat .P .N (f32 x 3) .T (f32 x 2) .tri (i32 x 3); each SKIN is changed in place
(its hair's texture and mask from skin_head_swap.py --hair-colour / --hair-alpha). Skins and mod files never go into the
repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

SKULL = np.array([0.0, 1745.0, -12.0])


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def cards(dump):
    V, N, T, F, n = [], [], [], [], 0
    for m in ("Hair00_Mat", "Hair01_Mat"):
        def get(ext, kind, w):
            return np.fromfile(dump / (m + ext), kind).reshape(-1, w)
        P = get(".P", "f4", 3) * 998.0 + np.array([0.03, 52.52, -32.64])
        M, t, f = unit(get(".N", "f4", 3)), get(".T", "f4", 2).astype(float), get(".tri", "i4", 3)
        out = unit((P - SKULL) / np.array([80, 105, 100.0]) ** 2)
        side = np.sign((M * out).sum(1, keepdims=True))
        V.append(P)
        N.append(unit(out * 0.72 + M * side * 0.28))
        T.append(np.column_stack([t[:, 0], 1 - t[:, 1]]))
        F.append(f + n)
        n += len(P)
    return tuple(map(np.concatenate, (V, N, T, F)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dump")
    ap.add_argument("skins", nargs="+")
    ap.add_argument("--chains", required=True)
    ap.add_argument("--physics", type=float, default=0.7)
    a = ap.parse_args()
    V, N, T, F = cards(Path(a.dump))
    ref = U.Archive(Path(a.chains).read_bytes(), ">").entry(5)
    for p in a.skins:
        arc = U.Archive(Path(p).read_bytes(), ">")
        e = [arc.entry(i) for i in range(len(arc.offsets))]
        old = bytearray(e[5])
        struct.pack_into(">I", old, 0x20, struct.unpack_from(">I", old, 0x20)[0] | 0x20000000)
        new = H.build_hair(bytes(old), V, N, T, np.stack([F, F, F], -1))
        k = H.skin_weights(new, ref, physics=a.physics)
        e[5] = bytes(new)
        b = U.build_body(e, arc.types)
        Path(p).write_bytes(U.build_archive(arc, b))
        print(p, len(F), "tris", len(G.positions(e[5])), "points, weights", k[0], "data", len(b))


if __name__ == "__main__":
    main()
