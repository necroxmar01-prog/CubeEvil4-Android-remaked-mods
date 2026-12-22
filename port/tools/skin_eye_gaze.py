#!/usr/bin/env python3
"""A skin's two eyes made to look the same way (DevJunior, 22.12.2026: "a veces el modelo parece bizco, o que sus ojos ven a
2 direcciones al mismo tiempo"): the game turns both eye parts (0x20, 0x21) by the same angle, so a head whose irises do
not start side by side never looks at one point.

    skin_eye_gaze.py SKIN.drs OUT.drs [--entry 2] [--palette 3] [--eye-mat 0] [--meet 1700] [--check]

Per eye: the eyeball (the corners of the --eye-mat triangles wholly on the eye's part) as a sphere, the pupil (the middle
of the texture's darkest spot) on it; the eyeball is turned about its own middle until the pupil points at one point
--meet mm ahead of the face, level. Texture, size, lids and shapes stay. --check only tells where they look.
Game and mod files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np
from scipy.ndimage import uniform_filter

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re9_finisher_pack as R  # noqa: E402
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

EYES = (0x20, 0x21)


def corners(blob, mat):
    """The (position, normal, texture) indices of the triangles of the parts drawing with `mat`, n x 3 x 3."""
    u = lambda o: struct.unpack_from(">I", blob, o)[0]  # noqa: E731
    per = 4 if u(0x20) & 0x80000000 else 3
    out = []
    for p in G.parts(blob):
        if blob[p + 0xC] != mat:
            continue
        s, e = p + 0x20, p + 0x20 + u(p + 0x18)
        while s < e and blob[s] != 0:
            op, n = blob[s], struct.unpack_from(">H", blob, s + 1)[0]
            v = [struct.unpack_from(">%dH" % per, blob, s + 3 + i * per * 2) for i in range(n)]
            v = [(q[0], q[1], q[-1]) for q in v]
            s += 3 + n * per * 2
            if op == 0x90:
                out += [v[i:i + 3] for i in range(0, n, 3)]
            elif op == 0x98:
                out += [v[i:i + 3] for i in range(n - 2)]
            else:
                raise SystemExit("the eyeballs are drawn with primitive %#x" % op)
    return np.array(out)


def pupil(tpl, mat):
    hdr, data = G.tpl_images(tpl)[mat]
    h, w, f = struct.unpack_from(">HHI", hdr)
    g = np.asarray(U.decode_gx(h, w, f, data)).astype(float)[..., :3].mean(-1)
    m = uniform_filter(g, max(3, w // 10))
    m[:h // 5], m[-h // 5:], m[:, :w // 5], m[:, -w // 5:] = 1e9, 1e9, 1e9, 1e9
    y, x = np.unravel_index(m.argmin(), m.shape)
    return np.array([(x + 0.5) / w, (y + 0.5) / h])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--entry", type=int, default=2)
    ap.add_argument("--palette", type=int, default=3)
    ap.add_argument("--eye-mat", type=int, default=0)
    ap.add_argument("--meet", type=float, default=1700.0)
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    blob = bytearray(arc.entry(a.entry))
    u = lambda o: struct.unpack_from(">I", blob, o)[0]  # noqa: E731
    P, W = G.positions(blob), G.model_weights(blob)
    kind = np.frombuffer(blob, ">i2", len(P) * 4, u(0x30)).reshape(-1, 4)[:, 3]
    s8 = bool(u(0x20) & 0x20000000)
    div = 256.0 if u(0x20) & 0x80000000 else 32768.0
    tri = corners(blob, a.eye_mat)
    at = pupil(arc.entry(a.palette), a.eye_mat)
    eyes = []
    for part in EYES:
        own = np.array([W[k] == ((part, 100),) for k in kind])
        t = tri[own[tri[:, :, 0]].all(1)]
        pi, ni = np.unique(t[:, :, 0]), np.unique(t[:, :, 1])
        q = P[pi]
        s = np.linalg.lstsq(np.c_[2 * q, np.ones(len(q))], (q ** 2).sum(1), rcond=None)[0]
        c = s[:3]
        hit = []
        for v in t:
            uv = np.array([struct.unpack_from(">hh" if div == 256 else ">HH", blob, u(0x10) + 4 * int(i)) for i in v[:, 2]]) / div
            m = np.array([uv[1] - uv[0], uv[2] - uv[0]]).T
            if abs(np.linalg.det(m)) < 1e-9:
                continue
            x, y = np.linalg.solve(m, at - uv[0])
            if min(x, y) >= -1e-3 and x + y <= 1.001:
                p = P[v[:, 0]]
                hit.append(p[0] + x * (p[1] - p[0]) + y * (p[2] - p[0]))
        if not hit:
            raise SystemExit("part %#x: no pupil on the eyeball" % part)
        d = max(hit, key=lambda p: p[2]) - c
        eyes.append((part, pi, ni, c, d / np.linalg.norm(d)))
    mid = (eyes[0][3] + eyes[1][3]) / 2 + [0, 0, a.meet]
    sc = float(1 << blob[0x28])
    for part, pi, ni, c, d in eyes:
        want = mid - c
        want[1] = 0.0
        want /= np.linalg.norm(want)
        deg = lambda v: (math.degrees(math.atan2(v[0], v[2])), math.degrees(math.asin(v[1])))  # noqa: E731
        print("eye %#x: looked %.1f deg to his left, %.1f up; now %.1f, %.1f" % ((part,) + deg(d) + deg(want)))
        if a.check:
            continue
        r = R.rotation_between(d, want)
        for i in pi:
            G.set_position(blob, int(i), c + r @ (P[i] - c))
        for i in ni:
            o = u(0x34) + int(i) * (4 if s8 else 8)
            n = r @ np.array(struct.unpack_from(">3b" if s8 else ">3h", blob, o), float)
            top = 127 if s8 else 32767
            struct.pack_into(">3b" if s8 else ">3h", blob, o, *[int(max(-top, min(top, round(x)))) for x in n])
    if not a.check:
        body = U.build_body([bytes(blob) if i == a.entry else arc.entry(i) for i in range(len(arc.offsets))], arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print(a.out, Path(a.out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
