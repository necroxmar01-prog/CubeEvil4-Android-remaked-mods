#!/usr/bin/env python3
"""Ganado walks of the 2023 game whose arms are crossed before the chest (_1201_walk_F, _1401_walk_F of the armed: beside the
others they look like someone hugging himself; DevJunior, 25.12.2026: "algunos zombies van con una pose de abrazo algo rara")
get the arms of the plain walk of the same people; legs, hips and trunk stay their own.

    gait_arms.py IN/react.dat OUT/react.dat --ganado em10.drs:440

Both takes begin at the same place of the step (gait_pack.py STEPS): the arms swing with the legs."""
import argparse
import struct
from pathlib import Path

import numpy as np

import paired_pose as B
import re9_finisher_pack as P
import re_motion_retarget as RT  # noqa: F401  (paired_pose's rotations)
import uhd_skin_convert as U
from gait_pack import NAME
from tools.motion import fcv, modelbin

SWAP = {"gait_m_walk1": "gait_m_walk0", "gait_w_walk1": "gait_w_walk0", "gait_t_walk1": "gait_t_walk0", "gait_t_walk2": "gait_t_walk0"}
ARMS = range(5, 17)  # collarbones to hands
OUT = 0.35           # of the collarbone's own way kept: the shoulders still move with this trunk


def between(a, b, w):
    """The rotation w of the way from a to b."""
    u, _, v = np.linalg.svd(a * (1 - w) + b * w)
    r = u @ v
    return r if np.linalg.det(r) > 0 else u @ np.diag([1, 1, -1]) @ v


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
    count = struct.unpack_from(">I", ents[0], 4)[0]
    k = 8 + 8 * count + 4
    names = [ents[0][k + NAME * i:k + NAME * (i + 1)].split(b"\0")[0].decode() for i in range(count)]
    place = {nm: struct.unpack_from(">H", ents[0], 8 + 8 * i + 2)[0] for i, nm in enumerate(names)}
    new = {}
    for row, giver in SWAP.items():
        legs, arms = fcv.parse(ents[place[row]]), fcv.parse(ents[place[giver]])
        take = []
        for f in range(legs.max_frame + 1):
            q = body.sample(legs, f)
            t = f / legs.max_frame * arms.max_frame
            i = min(int(t), arms.max_frame - 1)
            g, h = body.sample(arms, i), body.sample(arms, i + 1)
            for p in ARMS:
                if p in q["loc"] and p in g["loc"]:
                    r = between(g["loc"][p], h["loc"][p], t - i)
                    q["loc"][p] = between(r, q["loc"][p], OUT) if p in (5, 11) else r
            take.append(q)
        take[-1]["loc"] = dict(take[0]["loc"])  # the loop's end is its beginning
        data = B.Take(body, take, [0.0] * len(take)).data()
        new[place[row]] = data + bytes(-len(data) % 32)
        if fcv.parse(data).max_frame != legs.max_frame:
            raise SystemExit("%s: another length" % row)
        print("%s: the arms of %s, %d frames, %d -> %d bytes" % (row, giver, legs.max_frame, len(ents[place[row]]), len(data)))
    out = U.build_body([new.get(i, e) for i, e in enumerate(ents)], tags)
    if len(out) > 0x300000:
        raise SystemExit("react.dat: %d bytes, the game takes 3 MB" % len(out))
    a.dst.write_bytes(out)
    print("%s: %d bytes" % (a.dst, len(out)))


if __name__ == "__main__":
    main()
