#!/usr/bin/env python3
"""Leon's arms in a pack's converted motions as his skeleton means them (DevJunior, 21.12.2026: "y si puedes mejor el
esqueleto del clásico"). Measured on the disc's own motions: his elbows (parts 8 / 14) are hinges about their y, and a
third of the hand's turn about the forearm goes into the forearm's own part (9 / 15), the hand keeps the rest. The motions
converted from other games left 9 / 15 at rest, and those whose arms were bent onto a gun had the upper arm turned about
itself: the pistol's aim had 112 / 173 degrees in the wrists, the sleeve wrung there and the elbow pointing wrong.

Here every frame's shoulder, elbow and hand stay where they are, the hand turned as it was (the gun, the laser, the blows
as before); only the upper arm's turn about itself, the hinge and the forearm's share are set anew.

    tidy_arms.py IN OUT --leon pl00.drs        IN: a pack's move.dat, fists.dat or finish.dat (Leon's motions of it)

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
import re_motion_retarget as RT  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import evalhost, fcv, modelbin  # noqa: E402

ARMS = ((7, 8, 9, 10, -1.0), (13, 14, 15, 16, 1.0))  # upper arm, forearm, its turn, hand; the arm's way along x
SHARE = 1.0 / 3.0
MOST = math.radians(85.0)
STRAIGHT = (math.radians(6.0), math.radians(20.0))  # below / above: the old turn of the upper arm / the hinge's own


def rx(a):
    return P.rot_axis(np.array([1.0, 0.0, 0.0]), a)


def twist_x(m):
    """The turn about x in m (swing and twist), -pi..pi."""
    w = math.sqrt(max(0.0, 1.0 + m[0, 0] + m[1, 1] + m[2, 2])) / 2.0
    if w > 1e-3:
        return 2.0 * math.atan2((m[2, 1] - m[1, 2]) / (4.0 * w), w)
    return math.pi


def tidy_rows(model, rows):
    """rows of (local turns by part, hips): the same poses, the arms set anew."""
    par = [p.parent for p in model.parts]
    out, last, turns = [], {}, {}
    for local, hip in rows:
        loc = dict(local)
        rot, pos = P.fk(model, (loc, hip))
        for up, fore, turn, hand, way in ARMS:
            u, v = pos[fore] - pos[up], pos[hand] - pos[fore]
            u, v = u / np.linalg.norm(u), v / np.linalg.norm(v)
            bend = math.acos(max(-1.0, min(1.0, float(u @ v))))
            x = way * u
            old = rot[up][:, 2] - (rot[up][:, 2] @ x) * x
            old /= np.linalg.norm(old)
            z = v - (v @ u) * u
            z = z / np.linalg.norm(z) if np.linalg.norm(z) > 1e-6 else old
            w = min(1.0, max(0.0, (bend - STRAIGHT[0]) / (STRAIGHT[1] - STRAIGHT[0])))
            if w < 1.0 and up in last:
                old = last[up] - (last[up] @ x) * x
                old /= np.linalg.norm(old)
            if w < 1.0:
                ang = math.atan2(float(np.cross(old, z) @ x), float(old @ z))
                z = P.rot_axis(x, ang * w) @ old
            last[up] = z
            ru = np.column_stack([x, np.cross(z, x), z])
            loc[up] = rot[par[up]].T @ ru
            fx = way * v
            fz = ru[:, 2] - (ru[:, 2] @ fx) * fx  # the hinge about the upper arm's y
            fy = ru[:, 1] - (ru[:, 1] @ fx) * fx
            fy /= np.linalg.norm(fy)
            fz = np.cross(fx, fy)
            rf = np.column_stack([fx, fy, fz])
            loc[fore] = ru.T @ rf
            rel = rf.T @ rot[hand]
            t = twist_x(rel)
            if hand in last:
                t += 2.0 * math.pi * round((last[hand] - t) / (2.0 * math.pi))
            last[hand] = t
            turns.setdefault((turn, hand), []).append((t, rel))
            if up - 1 in loc:  # the shoulder's half part (the game sets it by its blend table)
                axis, ang = P.axis_angle(loc[up])
                loc[up - 1] = P.rot_axis(axis, ang * 0.5) if ang > 1e-6 else np.eye(3)
        out.append((loc, hip))
    for (turn, hand), ts in turns.items():
        lap = 2.0 * math.pi * round(float(np.median([t for t, _r in ts])) / (2.0 * math.pi))
        for (loc, _hip), (t, rel) in zip(out, ts):
            t -= lap
            # (a turn beyond the game's own poses' 110 degrees: up to half of it, or the wrist takes a hundred; an arm that
            # goes round once on its way, straight: never more than MOST)
            share = SHARE + (0.5 - SHARE) * min(1.0, max(0.0, (abs(t) - math.radians(90.0)) / math.radians(50.0)))
            loc[turn] = rx(max(-MOST, min(MOST, t * share)))
            loc[hand] = loc[turn].T @ rel
    return out


def frames_of(model, data):
    mot = fcv.parse(data)
    pl = evalhost.Player(model, mot, ik=False)
    rows = []
    for f in range(mot.max_frame + 1):
        fr = pl.frame(f)
        rot = []
        for i in range(model.n_parts):
            h = np.array(fr.mat[i]).reshape(3, 4)[:, :3]
            rot.append(h / np.linalg.norm(h, axis=0))
        rows.append(({i: (rot[i] if p.parent < 0 else rot[p.parent].T @ rot[i]) for i, p in enumerate(model.parts)},
                     np.array(fr.world[0], dtype=np.float64)))
    return mot, rows


def tidy_motion(model, data, tol=0.004, change=None):
    """(the motion with its arms set anew, or None: it does not key them itself; what changed); change(rows): the rows
    altered before (support_elbow.py), the hands' places meant to stay"""
    mot = fcv.parse(data)
    keyed = {j.parts_no for j in mot.joints if j.kind & 2 and j.kind != 0x40}
    arms = [q for a in ARMS for q in a[:4]]
    if not {7, 8, 10, 13, 14, 16} <= keyed or any(j.kind & 0x30 and j.parts_no in arms for j in mot.joints):
        return None, "its arms are the game's (or not in it)"
    mot, rows = frames_of(model, data)
    new = tidy_rows(model, change(rows) if change else rows)
    part = sorted(set(arms) | ({6, 12} & keyed))
    made = RT.build_motion([({q: r[0][q] for q in part}, r[1]) for r in new], part, tol)
    fresh = {j.parts_no: j for j in made.joints if j.kind == 2}
    joints = [j for j in mot.joints if not (j.kind == 2 and j.parts_no in fresh)]
    mot.joints = joints + [fresh[q] for q in part]
    mot.layout = list(range(len(mot.joints)))
    out = fcv.serialise(mot)
    if out[2] == 0 or len(mot.joints) > 255:
        raise SystemExit("too many joints")
    _m, back = frames_of(model, out)
    far = turn = before = after = 0.0
    for (a, ha), (b, hb) in zip(rows, back):
        (ra, pa), (rb, pb) = P.fk(model, (a, ha)), P.fk(model, (b, hb))
        for q in (10, 16):
            far = max(far, float(np.linalg.norm(pa[q] - pb[q])))
            turn = max(turn, P.axis_angle(ra[q].T @ rb[q])[1])
            before = max(before, abs(twist_x(a[q])))
            after = max(after, abs(twist_x(b[q])))
    if after > math.radians(130.0) and after > before:
        # an arm that goes through straight behind him or over his head: no hinge holds it all the way
        return None, "kept as it is (the wrists would turn %.0f deg, now %.0f)" % (math.degrees(after), math.degrees(before))
    return out, "wrists %3.0f -> %3.0f deg, the hands %.1f mm / %.1f deg off" % (
        math.degrees(before), math.degrees(after), far, math.degrees(turn))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    raw = Path(a.pack).read_bytes()
    cnt = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    tags = [raw[16 + 4 * cnt + 4 * i:20 + 4 * cnt + 4 * i] for i in range(cnt)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    tab, n = ents[0], struct.unpack_from(">I", ents[0], 4)[0]
    size, first, field = {b"MOV1": (12, 8, 2), b"FST1": (48, 8, 2), b"FIN2": (72, 8, 8)}[tab[:4]]
    names = {}
    for i in range(n):
        r = tab[first + size * i:first + size * (i + 1)]
        name = "0x%02x" % r[0] if size == 12 else (r[16:48] if size == 48 else r[44:60]).rstrip(b"\0").decode()
        names.setdefault(struct.unpack_from(">H", r, field)[0], name)
    for e, name in sorted(names.items()):
        new, what = tidy_motion(model, ents[e], a.tolerance)
        print("%-18s %6d -> %6d bytes: %s" % (name, len(ents[e]), len(new or ents[e]), what))
        ents[e] = new or ents[e]
    body = U.build_body(ents, tags)
    Path(a.out).write_bytes(body)
    print("%s: %d bytes (%d before)" % (a.out, len(body), len(raw)))


if __name__ == "__main__":
    main()
