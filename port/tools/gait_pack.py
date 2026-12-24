#!/usr/bin/env python3
"""How the Ganados stand, walk and run in the 2023 game (DevJunior, 23.12.2026: "que le des las animaciones de movimiento ... del remake
a los ganados y iluminados zombies ... animaciones variadas para zombies mujeres y zombies hombres"), for runtime/react.cpp
re4_ganado_gait (patch 1022):

    gait_pack.py IN/react.dat OUT/react.dat --ganado em10.drs:440 --motlist FOLDER (.../ch/chc0/motlist)

Library rows (flag 1) of react.dat, gait_<who>_<what><n>: who m the men, w the women, z the Iluminados, t anyone with a tool in one hand;
what idle, walk, run. A walk is cut to two strides out of the long takes, where its end fits its start best, and begun so that the feet
come down where the game's own walk has its steps (its sequence keeps the sounds). The women have the men's takes of the remake (its
files have none of their own) made over: the feet closer to one line, the arms nearer to the body, more upright.
Mod and game files never go into the repository."""
import argparse
import math
import struct
from pathlib import Path

import numpy as np

import paired_pose as B
import re9_finisher_pack as P
import re_motion_retarget as RT
import re_motlist as R
import uhd_skin_convert as U
from tools.motion import fcv, modelbin

NAME = 32
# (row, motlist, clip, times its pace, made over for a woman)
C0, C1 = "0th/chc0_general_0th_com", "1st/chc0_general_1st_com"
ROWS = [("m_walk0", C0, "_1001_walk_F_loop", 1.0, 0), ("m_walk1", C0, "_1201_walk_F_loop", 1.0, 0),
        ("m_walk2", C0, "_1401_walk_F_loop", 1.0, 0), ("m_walk3", C0, "_7101_walk_F_loop", 0.8, 0),
        ("w_walk0", C0, "_1001_walk_F_loop", 1.0, 1), ("w_walk1", C0, "_1201_walk_F_loop", 1.0, 1),
        ("w_walk2", C0, "_6101_walk_F_loop", 1.0, 1),
        ("z_walk0", C0, "_6101_walk_F_loop", 1.0, 0), ("z_walk1", C0, "_7101_walk_F_loop", 0.75, 0), ("z_walk2", C0, "_1401_walk_F_loop", 0.95, 0),
        ("t_walk0", C1, "_1001_walk_F_loop", 1.0, 0), ("t_walk1", C1, "_1401_walk_F_loop", 1.0, 0), ("t_walk2", C1, "_1201_walk_F_loop", 1.0, 0),
        ("m_run0", C0, "_2001_run_F_loop", 0.8, 0), ("m_run1", C0, "_7201_run_F_loop", 0.7, 0), ("w_run0", C0, "_9001_run_F_loop", 1.15, 1),
        ("t_run0", C1, "_2001_run_F_loop", 0.78, 0),
        ("m_idle0", C0, "_0047_idle_loop", 1.0, 0), ("m_idle1", C0, "_0048_idle_loop", 1.0, 0), ("w_idle0", C0, "_0030_idle_loop", 1.0, 1),
        ("z_idle0", C0, "_0044_idle_loop", 1.0, 0), ("t_idle0", C1, "_0047_idle_loop", 1.0, 0), ("t_idle1", C1, "_0048_idle_loop", 1.0, 0)]
FEET = (20, 24)          # the ankles: right, left
STEPS = {"walk": 0.143, "run": 0.2}  # the share of the loop at which the game's first step falls (em10.drs 8, 0xAE)
FIRST = {"walk": 0, "run": 0}        # and its foot (main measures it)


def strikes(model, rows):
    """Per foot the frames in which it is furthest ahead of the hips: a heel comes down."""
    pos = [P.fk(model, r)[1] for r in rows]
    out = []
    for p in FEET:
        z = np.array([q[p][2] - q[0][2] for q in pos])
        z = np.convolve(np.pad(z, 2, "edge"), np.ones(5) / 5, "valid")
        out.append([i for i in range(3, len(z) - 3) if z[i] == z[i - 3:i + 4].max() and z[i] > np.percentile(z, 70)])
    return out


def gap(a, b):
    return sum(math.degrees(np.arccos(np.clip((np.trace(a[0][p].T @ b[0][p]) - 1) / 2, -1, 1))) for p in a[0] if p < 26)


def straight(fit):
    """The way of the root without its drift: ahead, no turn."""
    p = np.array([q for q, _ in fit.root])
    d = p[-1] - p[0]
    n = len(p) - 1
    a = math.atan2(d[0], d[2])
    c = RT.rot_y(-a)
    q = np.array([c @ (x - p[0]) for x in p])
    # (the sway to the sides stays, its ends meet)
    q[:, 0] -= np.linspace(0, q[-1, 0], n + 1)
    fit.root = [(x, 0.0) for x in q]
    return fit


def woman(body, data, step_width=0.42):
    m = fcv.parse(data)
    out = []
    for f in range(m.max_frame + 1):
        q = body.sample(m, f)
        rot, pos = body.fk(q)
        soles = {s: rot[B.LEG[s][2]] for s in "rl"}
        q = body.spin(q, 1, B.turn((1, 0, 0), -5.0))
        for s in "rl":
            at = pos[B.LEG[s][2]]
            x = q["hip"][0] + (at[0] - q["hip"][0]) * step_width
            q = body.reach(q, B.LEG[s], [x, at[1], at[2]])
            q["loc"][B.LEG[s][2]] = body.fk(q)[0][B.LEG[s][1]].T @ soles[s]
            hand = body.fk(q)[1][B.ARM[s][2]]
            q = body.reach(q, B.ARM[s], [q["hip"][0] + (hand[0] - q["hip"][0]) * 0.78, hand[1], hand[2]])
        out.append(q)
    out[-1] = {"hip": out[0]["hip"] + (out[-1]["hip"] - out[0]["hip"]) * [0, 0, 1], "loc": dict(out[0]["loc"])}
    return B.Take(body, out, [0.0] * len(out)).data()


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    ap.add_argument("--ganado", required=True)
    ap.add_argument("--motlist", required=True, type=Path)
    a = ap.parse_args()
    path, _, ent = a.ganado.partition(":")
    arc = U.Archive(Path(path).read_bytes(), ">")
    model = modelbin.parse(arc.entry(int(ent or 0)))
    wrists = P.game_stand(model, arc.entry(P.REACT_WRISTS))
    body = B.Body(model)
    for what, e, f in (("walk", 8, 14), ("run", 0xAE, 9)):
        pos = body.fk(body.sample(arc.entry(e - 4), f))[1]
        FIRST[what] = int(pos[24][2] > pos[20][2])
        print("the game's %s: its first step is the %s foot's" % (what, ("right", "left")[FIRST[what]]))
    lists = {k: R.read_motlist(a.motlist / (k + ".motlist.663"))[1] for k in (C0, C1)}
    clips = []
    for row, where, clip, pace, lady in ROWS:
        m = next(x for x in lists[where] if clip in x.name)
        what = row.split("_")[1].rstrip("0123456789")
        fit = lambda fr, loop=True: P.Fit(m, model, "ganado", 2.0, 0.005, m.frames, game_like=True, loop=loop, frames=fr)  # noqa: E731
        if what == "idle":
            n = int(round(min(m.frames, 440) / 2.0 / pace))
            f = fit(list(np.linspace(0, min(m.frames, 440), n + 1)))
            err = 0.0
        else:
            full = fit(list(np.arange(0.0, m.frames + 0.01, 2.0)), False)
            hit = strikes(model, full.rows)[FIRST[what]]
            best = None
            for i in range(len(hit) - 2):
                L = hit[i + 2] - hit[i]
                s = hit[i] - STEPS[what] * L
                if s < 0 or s + L >= len(full.rows) - 1:
                    continue
                g = gap(full.rows[int(round(s))], full.rows[int(round(s + L))]) + 4.0 * abs(L - np.median(np.diff(hit)) * 2)
                if best is None or g < best[0]:
                    best = (g, s, L)
            if best is None:
                raise SystemExit("%s: no two strides in %s (%s)" % (row, m.name, hit))
            err, s, L = best
            n = int(round(L / pace))
            f = fit(list(np.linspace(2 * s, 2 * (s + L), n + 1)))
        f.natural_hands(wrists)
        straight(f)
        if what == "idle":
            f.root = [(np.zeros(3), 0.0)] * len(f.root)
        data = fcv.serialise(f.motion(f.scale))
        if lady:
            data = woman(body, data, 0.75 if what == "idle" else 0.42)
        way = f.track(f.scale)[-1][2]
        print("gait_%-8s %-24s %3d frames, %5.0f mm (%.0f a frame), ends %3.0f deg apart, %d bytes" % (row, clip[1:], n, way, way / n, err, len(data)))
        clips.append(("gait_" + row, data))

    raw = a.src.read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(n)]
    tags = [raw[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i] for i in range(n)]
    count = struct.unpack_from(">I", ents[0], 4)[0]
    rows = [ents[0][8 + 8 * i:16 + 8 * i] for i in range(count)]
    k = 8 + 8 * count
    if ents[0][:4] != b"RCT1" or ents[0][k:k + 4] != b"RCN1":
        raise SystemExit("%s: no library with names" % a.src)
    names = [ents[0][k + 4 + NAME * i:k + 4 + NAME * (i + 1)] for i in range(count)]
    for name, data in clips:
        data += bytes(-len(data) % 32)
        last, key = fcv.parse(data).max_frame, name.encode().ljust(NAME, b"\0")
        if key in names:
            i = names.index(key)
            e = struct.unpack_from(">H", rows[i], 2)[0]
            ents[e] = data
            rows[i] = struct.pack(">BBHHH", 0, 1, e, last, 0)
        else:
            rows.append(struct.pack(">BBHHH", 0, 1, len(ents), last, 0))
            names.append(key)
            ents.append(data)
            tags.append(b"FCV\0")
    if len(rows) > 96 or len(ents) > 128:
        raise SystemExit("%d rows, %d entries: runtime/react.cpp takes 96 and 128" % (len(rows), len(ents)))
    ents[0] = b"RCT1" + struct.pack(">I", len(rows)) + b"".join(rows) + b"RCN1" + b"".join(names)
    out = U.build_body(ents, tags)
    if len(out) > 0x300000:
        raise SystemExit("react.dat: %d bytes, the game takes 3 MB" % len(out))
    a.dst.write_bytes(out)
    print("%s: %d bytes, %d rows" % (a.dst, len(out), len(rows)))


if __name__ == "__main__":
    main()
