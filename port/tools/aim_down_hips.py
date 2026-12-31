#!/usr/bin/env python3
"""Leon bends from the hips when he aims at the ground (DevJunior, 31.12.2026: "sigue pasando", his trunk broke at the waist).

    aim_down_hips.py IN/move.dat OUT/move.dat --leon pl00.drs

The aims' legs lean the pelvis 10 degrees back while the spine goes 17 to 23 forward: all of the bend lay in one joint, at the
belt. Here the pelvis follows the spine (SHARE of its lean); thighs and shins are bent anew so that the feet stay where they
stand. The trunk, the arms and the gun hang on the other branch of the skeleton and do not move by a millimetre. The rows: the
low aims of the shotgun, the handgun, the magnum and the TMP, and their shots.
Mod and game files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent.parent)]
import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import tmp_remake_moves as TM  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

LOW = (0x96, 0x9E, 0x4A, 0x4B, 0xBA, 0xBE, 0xC2, 0xC6, 0xDE, 0xFF)
SHARE = 0.75
PELVIS, LEGS = 17, ((18, 19, 20), (22, 23, 24))


def pitch(r):
    return math.degrees(math.atan2(r[2, 1], r[1, 1]))


def leg(model, loc, hip, chain, want, foot):
    """One leg bent so that the ankle lies at `want` with the turn `foot`, its knee on the side it is."""
    a, b, c = chain
    par = [p.parent for p in model.parts]
    rot, pos = P.fk(model, (loc, hip))
    s, k, f = pos[a], pos[b], pos[c]
    l1, l2 = np.linalg.norm(k - s), np.linalg.norm(f - k)
    t = want - s
    d = min(np.linalg.norm(t), l1 + l2 - 0.5)
    t = t / np.linalg.norm(t)
    side = rot[a] @ np.array([0.0, 0.0, 1.0])  # the knee's front
    side = side - side @ t * t
    side /= np.linalg.norm(side)
    ca = max(-1.0, min(1.0, (l1 * l1 + d * d - l2 * l2) / (2.0 * l1 * d)))
    knee = s + t * l1 * ca + side * l1 * math.sqrt(1.0 - ca * ca)
    w = rot[par[a]]
    loc[a] = w.T @ P.rotation_between(k - s, knee - s) @ rot[a]
    rot, pos = P.fk(model, (loc, hip))
    w = rot[par[b]]
    loc[b] = w.T @ P.rotation_between(pos[c] - pos[b], want - pos[b]) @ rot[b]
    rot, pos = P.fk(model, (loc, hip))
    loc[c] = rot[par[c]].T @ foot
    return np.linalg.norm(pos[c] - want)


def bent(model, data):
    m = fcv.parse(data)
    rows, off = [], 0.0
    for f in range(m.max_frame + 1):
        loc, hip = T.locals_of(model, data, f, False)
        rot, pos = P.fk(model, (loc, hip))
        by = math.radians(SHARE * max(0.0, pitch(rot[1])) - pitch(rot[PELVIS]))
        feet = [(pos[c[2]].copy(), rot[c[2]].copy()) for c in LEGS]
        loc = dict(loc)
        loc[PELVIS] = P.rot_axis(np.array([1.0, 0.0, 0.0]), by) @ rot[PELVIS] if model.parts[PELVIS].parent == 0 else loc[PELVIS]
        loc[PELVIS] = rot[0].T @ loc[PELVIS]
        for c, (want, foot) in zip(LEGS, feet):
            off = max(off, leg(model, loc, hip, c, want, foot))
        rows.append((loc, hip))
    return rows, off


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    rows, ents, steps = L.read_move(Path(a.pack))
    done = {}
    for r in rows:
        e = struct.unpack_from(">H", r, 2)[0]
        if r[0] not in LOW or e in done:
            continue
        old = ents[e]
        new, off = bent(model, old)
        order = sorted({j.parts_no for j in fcv.parse(old).joints if j.parts_no not in L.HELD})
        data = TM.build(model, a.tolerance, P.unwind(A.tidy_rows(model, new), model), order, fcv.parse(old))
        gap = 0.0
        for f in range(0, fcv.parse(old).max_frame + 1, 3):
            u, v = (P.fk(model, T.locals_of(model, d, f, False))[1] for d in (old, data))
            gap = max(gap, *(np.linalg.norm(u[q] - v[q]) for q in (4, 10, 16, 20, 24)))
        x, y = (P.fk(model, T.locals_of(model, d, 0, False))[0] for d in (old, data))
        print("0x%02x: the pelvis %.0f -> %.0f (the spine %.0f), the feet %.1f mm short, head, hands and feet at most %.1f mm "
              "off, %d -> %d bytes" % (r[0], pitch(x[PELVIS]), pitch(y[PELVIS]), pitch(y[1]), off, gap, len(old), len(data)))
        ents[e] = done[e] = data
    L.write_move(Path(a.out), rows, ents, steps)
    print("%s: %d bytes" % (a.out, Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
