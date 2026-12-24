#!/usr/bin/env python3
"""A Ganado on the floor drags himself to Leon with his hands and leaps at his legs (DevJunior, 23.12.2026: "que algunos zombies que
estén tumbados ... se puedan arrastrar con sus manos hacia ti y hacerte el agarre en el suelo"), for runtime/crawl.cpp:

    crawl_pack.py IN/react.dat OUT/react.dat --ganado em10.drs:440 --dead chc0_dead_0th_com.motlist.663
        --general cha0_general.motlist.663 --enemy .../re6_combat/enemies/ch1c0z0

Library rows (flag 1: never drawn as a flinch) in react.dat:
    crawl_roll   from his back onto his belly: made here, between the game's own two lying poses' kinds (em10.drs 0x6D, crawl_go)
    crawl_go     chc0_dead_0th_com 2120_crawl_walk_F_start      crawl_loop   2121_crawl_walk_F_loop (both CRAWL times as quick)
    crawl_lunge  RE6's zombie: up on his hands, a leap, down with both arms ahead (counter_crawl)
Every one starts with the hips over the root and the head ahead (+z). Mod and game files never go into the repository."""
import argparse
import struct
from pathlib import Path

import numpy as np

import paired_pose as B
import re6_movement_pack as M
import re9_finisher_pack as P
import re_motion_retarget as RT
import re_motlist as R
import uhd_skin_convert as U
from tools.motion import fcv, modelbin

NAME = 32
CRAWL = 2.5   # times the dying one's pace: about 0.75 m a second
ROLL = 22     # game frames
SUPINE = 0x6D - 4


def roll(body, supine, prone):
    """The body turned round its own length, the shoulders first, the limbs going over from one pose to the other."""
    a = body.moved(supine, R=B.turn((0, 1, 0), 180.0), about=supine["hip"])
    a["hip"] = np.array([0.0, supine["hip"][1], 0.0])
    arms = body.under(7) | body.under(13)
    out = []
    for f in range(ROLL + 1):
        t = f / ROLL
        q = body.blend(a, prone, B.smooth(t))
        for p in arms:  # the arms are over his head before the body goes over them
            q["loc"][p] = B.mix(a["loc"][p], prone["loc"][p], B.smooth(t / 0.55))
        for p, late in ((1, 0.15), (17, 0.3)):
            s = B.smooth((t - late) / 0.7)
            # (turning back what the blend would do by itself: the way over the side is given here, not left to the slerp)
            flat = B.turn((0, 0, 1), -180.0) @ prone["loc"][p]
            q["loc"][p] = B.turn((0, 0, 1), 180.0 * s) @ B.mix(a["loc"][p], flat, s)
        lie = a["hip"][1] * (1 - t) + prone["hip"][1] * t
        q["hip"] = np.array([-300.0 * B.smooth(t), lie + 65.0 * np.sin(np.pi * t), 0.0])  # his side is wider than his back
        w = B.smooth(t / 0.45) * B.smooth((1.0 - t) / 0.3)
        for limb in (B.ARM["r"], B.ARM["l"]):  # stretched over his head while he goes over them, none through the floor
            at = body.fk(q)[1][limb[0]]
            q = body.reach(q, limb, [at[0] * 0.6 + q["hip"][0] * 0.4, max(at[1], 90.0), at[2] + 420.0], pole=(0, 1, 0), w=w)
        out.append(q)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    for x in ("--ganado", "--dead", "--general", "--enemy"):
        ap.add_argument(x, required=True)
    a = ap.parse_args()
    path, _, ent = a.ganado.partition(":")
    arc = U.Archive(Path(path).read_bytes(), ">")
    model = modelbin.parse(arc.entry(int(ent or 0)))
    wrists = P.game_stand(model, arc.entry(P.REACT_WRISTS))
    body = B.Body(model)

    def fit(m, step, loop=False):
        n = max(4, int(round(m.frames / step)))
        f = P.Fit(m, model, "ganado", step, 0.004, m.frames, game_like=True, loop=loop, frames=list(np.linspace(0.0, m.frames, n + 1)))
        f.natural_hands(wrists)
        return fcv.serialise(f.motion(f.scale)), f

    _v, mots = R.read_motlist(Path(a.dead))
    pick = lambda s: next(m for m in mots if s in m.name)  # noqa: E731
    go, _ = fit(pick("_2120_crawl"), 2.0 * CRAWL)
    loop, _ = fit(pick("_2121_crawl"), 2.0 * CRAWL, True)
    lib = M.Library(a.enemy, R.read_motlist(Path(a.general))[1][0])
    lunge, _ = fit(lib.motion("counter_crawl"), 2.0)
    over = B.Take(body, roll(body, body.sample(arc.entry(SUPINE), 0), body.sample(go, 0)), [0.0] * (ROLL + 1)).data()
    clips = [("crawl_roll", over), ("crawl_go", go), ("crawl_loop", loop), ("crawl_lunge", lunge)]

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
        print("%-12s %3d frames, %d bytes" % (name, last, len(data)))
    if len(rows) > 96:
        raise SystemExit("%d rows: runtime/react.cpp takes 96" % len(rows))
    ents[0] = b"RCT1" + struct.pack(">I", len(rows)) + b"".join(rows) + b"RCN1" + b"".join(names)
    out = U.build_body(ents, tags)
    if len(out) > 0x300000:
        raise SystemExit("react.dat: %d bytes, the game takes 3 MB" % len(out))
    a.dst.write_bytes(out)
    print("%s: %d bytes, %d rows" % (a.dst, len(out), len(rows)))


if __name__ == "__main__":
    main()
