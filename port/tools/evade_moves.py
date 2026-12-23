#!/usr/bin/env python3
"""Leon slips a blow close by (DevJunior, 23.12.2026, video 130346: "puedes basarte por aquí en la mecánica de esquive y sus
animaciones"), added to a pack's melee/fists.dat for runtime/dodge.cpp:

    ev_l / ev_r     standing: down low to the side, one hand to the floor, the other leg stretched, and up again. The 2023
                    game's own duck (cha0_enemy 0030_escape_crouch) with a lunge of LUNGE mm laid under it: the leading foot
                    first, the body after it, the other foot drawn along; ev_r mirrored
    ev_fl / ev_fr   on the move: under the arm and past him, on his left / right: a stretch of the pack's jog, the hips let down,
                    the trunk bent forward and to that side, the feet where they were
    ..._ar          the same with a long gun: the arms as the pack's long gun stand holds it (move.dat 0x2C)

    evade_moves.py PACK/fists.dat PACK/move.dat OUT/fists.dat --leon pl00.drs[:entry] --enemy cha0_enemy.motlist.663

A row's hit frame is the last he is not hurt on, its cancel frame the one from which something else may follow.
Motions of other games are read, never put into the repository."""
import argparse
import math
import struct
from pathlib import Path

import numpy as np

import long_weapon_reloads as L
import paired_pose as B
import re9_finisher_pack as P
import re_motlist as R
import uhd_skin_convert as U
from paired_moves import bump, mirrored, ramp
from tools.motion import fcv, modelbin

UP = np.array([0.0, 1.0, 0.0])
LUNGE, AHEAD = 850.0, 180.0
RAISE, STRAIGHTEN = 110.0, 14.0
LOW_LAST, LOW_SAFE, LOW_CANCEL = 34, 15, 24
JOG, JOG_FROM, JOG_PACE = 0x06, 19, 0.8
PASS_LAST, PASS_SAFE, PASS_CANCEL = 24, 14, 18
DROP, BOW, LEAN, LOOK = 270.0, 34.0, 15.0, 20.0
STAND_LONG = 0x2C
ARMS = range(5, 17)
SOLE = 95.0


def slip(body, duck):
    """To his left."""
    out = []
    way = np.array([LUNGE, 0.0, AHEAD])
    for f in range(LOW_LAST + 1):
        q = body.sample(duck, f)
        _r, p = body.fk(q)
        feet = {s: p[B.LEG[s][2]].copy() for s in "lr"}
        low = min(B.smooth((f - 2) / 6.0), 1.0 - B.smooth((f - 18) / 10.0))  # (his arms are longer than the capture's: not so deep)
        q = {"hip": q["hip"] + way * B.smooth((f - 1) / 11.0) + UP * RAISE * low, "loc": q["loc"]}
        q = body.spin(q, 2, B.turn(np.cross(UP, body.fk(q)[0][2] @ [0, 1, 0]), -STRAIGHTEN * low))
        lead = B.smooth(f / 7.0)
        goal = {"l": feet["l"] + way * lead + UP * 60.0 * math.sin(math.pi * min(1.0, f / 7.0)),
                "r": feet["r"] + way * B.smooth((f - 2) / 17.0)}
        for s in "lr":
            rot = body.fk(q)[0]
            sole = rot[B.LEG[s][2]]
            q = body.reach(q, B.LEG[s], goal[s])
            rot = body.fk(q)[0]
            q["loc"][B.LEG[s][2]] = rot[B.LEG[s][1]].T @ sole
        out.append(q)
    return on_floor(body, out)


def under(body, jog):
    """Past him, leaning to his right."""
    out = []
    for f in range(PASS_LAST + 1):
        t = JOG_FROM + f * JOG_PACE
        a = body.sample(jog, int(t))
        q = body.blend(a, body.sample(jog, int(t) + 1), t - int(t))
        _r, p = body.fk(q)
        feet = {s: p[B.LEG[s][2]].copy() for s in "lr"}
        turns = {s: _r[B.LEG[s][2]] for s in "lr"}
        w = bump(f, 0, 7, PASS_LAST - 1)
        q = {"hip": q["hip"] - UP * DROP * w, "loc": q["loc"]}
        bow = B.turn([0, 0, 1], LEAN * w * 0.5) @ B.turn([1, 0, 0], BOW * w * 0.5)
        q = body.spin(body.spin(q, 1, bow), 2, bow)
        q = body.spin(q, 4, B.turn([1, 0, 0], -LOOK * w))
        for s in "lr":
            q = body.reach(q, B.LEG[s], feet[s])
            q["loc"][B.LEG[s][2]] = body.fk(q)[0][B.LEG[s][1]].T @ turns[s]
        out.append(q)
    return on_floor(body, out)


def on_floor(body, poses):
    """The lower ankle on its height over the floor, evened over time."""
    low = [min(body.fk(q)[1][20][1], body.fk(q)[1][24][1]) - SOLE for q in poses]
    k = np.pad(np.array(low), 2, mode="edge")
    even = np.convolve(k, np.ones(5) / 5.0, "valid")
    return [{"hip": q["hip"] - UP * e, "loc": q["loc"]} for q, e in zip(poses, even)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for x in ("src", "move", "dst"):
        ap.add_argument(x, type=Path)
    ap.add_argument("--leon", required=True)
    ap.add_argument("--enemy", required=True, type=Path)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent or 0)))
    body = B.Body(model)
    _v, mots = R.read_motlist(a.enemy)
    m = next(x for x in mots if x.name.endswith("0030_escape_crouch"))
    fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
    duck = fit.motion(fit.scale)
    duck = duck if isinstance(duck, fcv.Motion) else fcv.parse(duck)
    rows, ents, _steps = L.read_move(a.move)
    entry = {r[0]: struct.unpack_from(">H", r, 2)[0] for r in rows}
    jog = fcv.parse(ents[entry[JOG]])
    hold = body.sample(fcv.parse(ents[entry[STAND_LONG]]), 0)["loc"]
    left, right = slip(body, duck), under(body, jog)
    made = {"ev_l": left, "ev_r": [mirrored(q) for q in left], "ev_fr": right, "ev_fl": [mirrored(q) for q in right]}
    for name in list(made):
        made[name + "_ar"] = [{"hip": q["hip"], "loc": {p: (hold[p] if p in ARMS else r) for p, r in q["loc"].items()}}
                              for q in made[name]]
    raw = a.src.read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    out = [raw[at[i]:at[i + 1]] for i in range(n)]
    table = [out[0][8 + 48 * i:56 + 48 * i] for i in range(struct.unpack_from(">I", out[0], 4)[0])]
    where = {r[16:].rstrip(b"\0").decode(): i for i, r in enumerate(table)}
    for name, poses in made.items():
        org = poses[0]["hip"] * [1, 0, 1]
        poses = [{"hip": q["hip"] - org, "loc": q["loc"]} for q in poses]
        take = B.Take(body, poses, [0.0] * len(poses), a.tolerance)
        data = take.data()
        last = len(poses) - 1
        safe, cancel = (PASS_SAFE, PASS_CANCEL) if name.startswith("ev_f") else (LOW_SAFE, LOW_CANCEL)
        if name in where:
            i = where[name]
            e = struct.unpack_from(">H", table[i], 2)[0]
            out[e] = data
        else:
            i, e = len(table), len(out)
            out.append(data)
            table.append(b"")
        table[i] = struct.pack(">BBHHHHH", 0xFF, 10, e, last, safe, cancel, 0) + bytes([4]) + b"\0" * 3 + \
            name.encode().ljust(32, b"\0")
        w = take.root[-1]
        head = min(body.fk(q)[1][4][1] for q in poses)
        print("%-9s %d frames, %d bytes, the way (%.0f, %.0f), the head down to %.0f, under the floor %.0f" % (
            name, last, len(data), w[0], w[2], head, min(body.low(q) for q in poses)))
    if len(table) > 96:
        raise SystemExit("%d rows: runtime/fists.cpp takes 96" % len(table))
    out[0] = b"FST1" + struct.pack(">I", len(table)) + b"".join(table)
    res = U.build_body(out, [b"FST\x00"] + [b"FCV\x00"] * (len(out) - 1))
    a.dst.write_bytes(res)
    print("%s: %d bytes, %d rows" % (a.dst, len(res), len(table)))


if __name__ == "__main__":
    main()
