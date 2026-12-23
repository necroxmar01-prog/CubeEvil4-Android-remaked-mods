#!/usr/bin/env python3
"""The Ganados' strikes with a tool that Leon can read (DevJunior, 23.12.2026: "retocar los ataques de los ganados ... poco
predecibles para hacer parry o esquive ya que el arma la ponen atacando como si tuvieran cuchillo todos"), for
runtime/react.cpp weaponStrike.

    ganado_strikes.py IN/react.dat OUT/react.dat --ganado em10.drs:440

Out of the attack clips the library has already (the 2023 game's, re9_finisher_pack.py --react-attacks): of each only from where the
tool goes up to some frames after the blow, with REACH mm more way up to the blow, as far as the game's own axe swing carries. The
feet do not slide for it: each takes its share of the way while it is off the floor or stepping anyway. New rows (library only):

    tool_over    both arms over the head, down before him        tool_chop    one hand far over the head, down to the floor
    tool_side    from the shoulder, level                        tool_across  from his other side, level

Prints what react.cpp's table needs: the frames of the top and of the blow. Game files never go into the repository."""
import argparse
import struct
from pathlib import Path

import numpy as np

import paired_pose as B
import uhd_skin_convert as U
from tools.motion import fcv, modelbin

# name, the library's clip, up from, at the top, the blow
STRIKES = [("tool_over", "5804_5005_strike_medium_chc4", 78, 103, 107), ("tool_chop", "5804_7001_strike_near_che0", 2, 23, 27),
           ("tool_side", "5804_1105_strike_one_fat", 16, 43, 47), ("tool_across", "5804_5000_strike_near_chc4", 90, 109, 114)]
AFTER, REACH, NAME, ZONE = 28, 330.0, 32, 14


def longer(body, data, start, hit):
    m = fcv.parse(data)
    end = min(m.max_frame, hit + AFTER)
    poses = [body.sample(m, f) for f in range(start, end + 1)]
    n = hit - start
    feet = {s: np.array([body.fk(q)[1][B.LEG[s][2]] for q in poses]) for s in "lr"}
    gone = {}
    for s in "lr":
        v = np.linalg.norm(np.diff(feet[s][:n + 1], axis=0), axis=1)
        v = np.maximum(v - 12.0, 0.0)            # what a planted foot trembles is no step
        c = np.concatenate([[0.0], np.cumsum(v)])
        c = c / c[-1] if c[-1] > 60.0 else np.array([B.smooth(f / n) for f in range(n + 1)])
        gone[s] = np.concatenate([c, np.ones(len(poses) - n - 1)])
    out = []
    way = np.array([0.0, 0.0, REACH])
    for f, q in enumerate(poses):
        rot = body.fk(q)[0]
        soles = {s: rot[B.LEG[s][2]] for s in "lr"}
        q = {"hip": q["hip"] + way * B.smooth(f / n), "loc": q["loc"]}
        for s in "lr":
            q = body.reach(q, B.LEG[s], feet[s][f] + way * gone[s][f])
            q["loc"][B.LEG[s][2]] = body.fk(q)[0][B.LEG[s][1]].T @ soles[s]
        out.append(q)
    org = out[0]["hip"] * [1, 0, 1]
    return [{"hip": q["hip"] - org, "loc": q["loc"]} for q in out]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    ap.add_argument("--ganado", required=True)
    a = ap.parse_args()
    path, _, ent = a.ganado.partition(":")
    body = B.Body(modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent or 0))))
    raw = a.src.read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(n)]
    tags = [raw[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i] for i in range(n)]
    head = ents[0]
    count = struct.unpack_from(">I", head, 4)[0]
    rows = [head[8 + 8 * i:16 + 8 * i] for i in range(count)]
    k = 8 + 8 * count
    assert head[:4] == b"RCT1" and head[k:k + 4] == b"RCN1"
    names = [head[k + 4 + NAME * i:k + 4 + NAME * (i + 1)] for i in range(count)]
    where = {q.split(b"\0")[0].decode(): i for i, q in enumerate(names)}
    for name, clip, start, top, hit in STRIKES:
        src = struct.unpack(">BBHHH", rows[where[clip]])[2]
        poses = longer(body, ents[src], start, hit)
        take = B.Take(body, poses, [0.0] * len(poses))
        data = take.data()
        data += bytes(-len(data) % 32)
        last = len(poses) - 1
        if name in where:
            e = struct.unpack(">BBHHH", rows[where[name]])[2]
            ents[e] = data
            rows[where[name]] = struct.pack(">BBHHH", ZONE, 1, e, last, hit - start)
        else:
            rows.append(struct.pack(">BBHHH", ZONE, 1, len(ents), last, hit - start))
            names.append(name.encode().ljust(NAME, b"\0"))
            ents.append(data)
            tags.append(b"FCV\0")
        w = take.root[hit - start]
        print('%-12s %d frames, %d bytes; {"%s", 0, %d, %d}; his way to the blow %.0f mm' % (
            name, last, len(data), name, top - start, hit - start, w[2]))
    ents[0] = b"RCT1" + struct.pack(">I", len(rows)) + b"".join(rows) + b"RCN1" + b"".join(names)
    out = U.build_body(ents, tags)
    a.dst.write_bytes(out)
    print("%s: %d bytes, %d rows" % (a.dst, len(out), len(rows)))


if __name__ == "__main__":
    main()
