#!/usr/bin/env python3
"""The left arm that holds a long gun's fore end, its elbow turned in under the gun (DevJunior, 22.12.2026, twelve
pictures: "arregla el brazo del arma larga que esta por el cañon, ya que se curva o tuerce feo"). The converted poses had
the elbow out to the side: the forearm was wrung by up to 160 degrees and the wrist broken by up to 65, which the sleeve
shows as a bent tube. Shoulder and hand stay where they are, the hand turned as it was (so it keeps the gun); the elbow
goes round the line between them, one angle a group of motions so that they still blend, then tidy_arms.py's hinge
and forearm share.

    support_elbow.py IN_MOVE.dat OUT_MOVE.dat --leon pl00.drs
    support_elbow.py IN_WEP07.drs OUT_WEP07.drs --leon pl00.drs --aim-of IN_MOVE.dat   (a modded shotgun's own poses)

Game and mod files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re9_finisher_pack as P  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import modelbin  # noqa: E402

UP, FORE, TURN, HAND = 13, 14, 15, 16
AIM = (0x94, 0x95, 0x96, 0x9C, 0x9D, 0x9E)
AROUND = (0x97, 0x9F, 0x90, 0x91, 0x92)  # draw, lowering, reloads: the aim's angle while the hand is at the gun's place
CARRY = [(0x98, 0x99, 0x9A, 0x9B), (0xE0, 0xE1, 0xE2, 0xE3), (0xE4, 0xE5, 0xE6, 0xE7), (0xE8, 0xE9, 0xEA, 0xEB)]
WEP_AIM, WEP_AROUND = (0x16, 0x1C, 0x1E, 0x1A, 0x1D, 0x1F), (0x14, 0x1B, 0x26, 0x28, 0x2A)
MOST = {"aim": 30, "carry": 50}
NEAR, FAR = 40.0, 220.0  # mm of the hand from its place in the aim: all of the angle / none


def turned(model, loc, hip, ang):
    rot, pos = P.fk(model, (loc, hip))
    ax = pos[HAND] - pos[UP]
    q = P.rot_axis(ax / np.linalg.norm(ax), ang)
    out = dict(loc)
    out[UP] = rot[model.parts[UP].parent].T @ q @ rot[UP]
    out[TURN] = np.eye(3)
    fore = q @ rot[FORE]
    out[HAND] = fore.T @ rot[HAND]
    return out, fore.T @ rot[HAND]


def cost(rel, ang):
    swing = math.acos(max(-1.0, min(1.0, rel[0, 0])))
    turn = abs(A.twist_x(rel))
    return (turn / 1.6) ** 2 + (swing / 0.6) ** 2 + (ang / 1.05) ** 2


def best(model, clips, most):
    """The one angle (radians, inwards negative) for a group of motions, and its forearm turn / wrist before and after."""
    rows = [r for d in clips for r in A.frames_of(model, d)[1][::6]]

    def mean(deg):
        return float(np.mean([cost(turned(model, l, h, math.radians(deg))[1], math.radians(deg)) for l, h in rows]))
    deg = min(range(-most, 1, 5), key=mean)

    def said(g):
        rel = [turned(model, l, h, math.radians(g))[1] for l, h in rows]
        return "turn %3.0f wrist %2.0f" % (np.mean([abs(math.degrees(A.twist_x(m))) for m in rel]),
                                          np.mean([math.degrees(math.acos(max(-1.0, min(1.0, m[0, 0])))) for m in rel]))
    return deg, "%s -> %s deg" % (said(0), said(deg))


def with_elbow(model, data, deg, place=None):
    def change(rows):
        w = np.ones(len(rows))
        if place is not None:
            far = []
            for loc, hip in rows:
                rot, pos = P.fk(model, (loc, hip))
                far.append(float(np.linalg.norm(rot[2].T @ (pos[HAND] - pos[UP]) - place)))
            x = np.clip((FAR - np.array(far)) / (FAR - NEAR), 0.0, 1.0)
            k = np.exp(-(np.arange(-6, 7) / 2.5) ** 2)
            w = np.convolve(np.pad(x * x * (3 - 2 * x), 6, mode="edge"), k / k.sum(), mode="valid")
        return [(turned(model, l, h, math.radians(deg) * a)[0], h) for (l, h), a in zip(rows, w)]
    return A.tidy_motion(model, data, 0.004, change)


def place_of(model, data):
    rot, pos = P.fk(model, A.frames_of(model, data)[1][0])
    return rot[2].T @ (pos[HAND] - pos[UP])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("source")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--aim-of", help="the move.dat whose shotgun aim gives the angle (for a weapon's archive)")
    ap.add_argument("--aim-only", action="store_true", help="the carrying's elbows are in already")
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()

    def unpack(raw):
        cnt = struct.unpack_from(">I", raw)[0]
        at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
        tags = [raw[16 + 4 * cnt + 4 * i:20 + 4 * cnt + 4 * i] for i in range(cnt)]
        ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
        n = struct.unpack_from(">I", ents[0], 4)[0]
        have = {ents[0][8 + 12 * i]: struct.unpack_from(">H", ents[0], 10 + 12 * i)[0] for i in range(n)}
        return ents, tags, have

    raw = Path(a.source).read_bytes()
    if a.aim_of:
        pack, _t, have = unpack(Path(a.aim_of).read_bytes())
        deg, what = best(model, [pack[have[c]] for c in AIM if c in have], MOST["aim"])
        arc = U.Archive(raw, ">")
        ents = [arc.entry(i) for i in range(len(arc.offsets))]
        jobs = [(e, "entry 0x%02x" % e, deg, None if e in WEP_AIM else place_of(model, ents[WEP_AIM[0]]))
                for e in WEP_AIM + WEP_AROUND]
        print("the shotgun's aim: %d deg, %s" % (deg, what))
    else:
        ents, tags, have = unpack(raw)
        jobs = []
        for name, codes in [("aim", AIM)] + [("carry", c) for c in CARRY if not a.aim_only]:
            codes = [c for c in codes if c in have]
            if not codes:
                continue
            deg, what = best(model, [ents[have[c]] for c in codes], MOST[name])
            print("%s 0x%02x..: %d deg, %s" % (name, codes[0], deg, what))
            jobs += [(have[c], "0x%02x" % c, deg, None) for c in codes]
            if name == "aim":
                place = place_of(model, ents[have[codes[0]]])
                jobs += [(have[c], "0x%02x" % c, deg, place) for c in AROUND if c in have]
    done = {}
    for e, name, deg, place in jobs:
        if deg == 0 or e in done:
            continue
        new, what = with_elbow(model, ents[e], deg, place)
        done[e] = 1
        print("%-10s %6d -> %6d bytes: %s" % (name, len(ents[e]), len(new or ents[e]), what))
        ents[e] = new or ents[e]
    if a.aim_of:
        Path(a.out).write_bytes(U.build_archive(arc, U.build_body(ents, arc.types)))
    else:
        Path(a.out).write_bytes(U.build_body(ents, tags))


if __name__ == "__main__":
    main()
