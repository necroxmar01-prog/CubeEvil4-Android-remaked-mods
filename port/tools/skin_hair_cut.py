#!/usr/bin/env python3
"""The hair of a finished skin (entry 5) cut out in the mesh instead of by a second picture.

  skin_hair_cut.py IN.drs OUT.drs [--colour OTHER.drs]

(DevJunior, 01.01.2027: the hair of the jacket and hat suits white and glaring in the game.) A part cut by a picture (part flag 4)
comes out burnt white on the device, see skin_head_dress.py cut_out; the suits were built on a version from before that. Each part
of the hair with the flag is cut along its picture's outline where it lies now, so what was fitted since (under a hat, above a
collar) stays; its weights come from its own corners, the cutting picture is emptied. `--colour`: the picture of the same hair in
another skin of the same layout. Mod files never go into the repository."""
import argparse
from pathlib import Path
import struct

import numpy as np

import skin_head_dress as D
import skin_mix as M

A, B, G, T, U = M.A, M.B, M.G, M.T, M.U


def picture(image):
    h, w, f = struct.unpack_from(">HHI", image[0])
    return np.asarray(U.decode_gx(h, w, f, image[1]).convert("L"))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--colour")
    a = ap.parse_args()
    arc, E = M.entries(a.src)
    tpl = list(G.tpl_images(E[3]))
    out, empty = [], set()
    for p, P, N, t, w in B.model_corners(E[5]):
        h = bytearray(E[5][p:p + 0x18])
        t = np.asarray(t, float).reshape(-1, 3, 2)
        if not h[0xB] & 4:
            out.append((bytes(h), P, N, t, w))
            continue
        Q, V, u = D.cut_out(np.asarray(P, float), np.asarray(N, float), t, picture(tpl[h[0xE]]), least=h[0x14])
        d, j = A.cKDTree(P.reshape(-1, 3)).query(Q.reshape(-1, 3), k=6)
        new = []
        for dd, jj in zip(d, j):
            g = 1 / (dd + .5) ** 2
            acc = {}
            for x, y in zip(g / g.sum(), jj):
                for b, v in w[y].items():
                    acc[b] = acc.get(b, 0) + x * v
            new.append(acc)
        empty.add(h[0xE])
        if a.colour:
            tpl[h[0xC]] = G.tpl_images(M.entries(a.colour)[1][3])[h[0xC]]
        print("hair: %d -> %d triangles" % (len(P), len(Q)))
        h[0xB] &= ~4
        h[0xE], h[0x14] = 0xFF, 0
        out.append((bytes(h), Q, V, u, new))
    used = {E[e][q[0] + k] for e in (2, 5) for q in B.model_corners(E[e]) for k in (0xC,)}
    for n in empty - used:
        tpl[n] = M.blank(tpl[n])
    E[3] = G.build_tpl(tpl)
    E[5] = T.build(E[5], [], None, extra=out)[0]
    data = U.build_archive(arc, U.build_body(E, arc.types))
    Path(a.dst).write_bytes(data)
    print("%s: %d bytes" % (a.dst, len(data)))


if __name__ == "__main__":
    main()
