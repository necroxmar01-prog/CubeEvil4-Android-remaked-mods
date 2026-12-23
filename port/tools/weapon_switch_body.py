#!/usr/bin/env python3
"""The weapon switch's four motions (weapon_switch_pack.py) within what Leon's own mesh can do (DevJunior, 23.12.2026, videos
130347 and 130273: "el cambio de armas para que te bases y no deformes nuestros modelos").

    weapon_switch_body.py IN/fists.dat OUT/fists.dat --leon pl00.drs[:entry]

The 2023 game's Leon has a collarbone and a chest of three parts that share the reach behind him; the GameCube's skeleton gave all of
it to the upper arm, which went through his back to the other side, and turned the trunk up to 80 degrees against the legs: the
shoulder of the jacket folded. Here:
- the trunk's turn against the legs runs out at TURN degrees (small turns stay as they are), the head goes with it;
- a hand behind him stays beside the hip on its own side (as in the video: the weapon goes and comes under the arm), the upper
  arm never across the back; the elbow points out and back;
- where a hand had to move its own turn gives way to the forearm's, no wrist takes what is left;
- everything over time smoothed as much as it was moved.
Motions of other games and the pack are read and written where the arguments say, never into the repository."""
import argparse
import math
import struct
from pathlib import Path

import numpy as np

import paired_pose as B
import re9_finisher_pack as P
import re_motion_retarget as RT
import tidy_arms as A
import uhd_skin_convert as U
from tools.motion import fcv, modelbin

TURN = 26.0
NAMES = ("sw_hg_off", "sw_hg_on", "sw_lg_off", "sw_lg_on")
SIDE = 225.0      # mm from the spine a hand behind him keeps, on its own side ...
BACK = 175.0      # ... at most this far behind the chest ...
FRONT = 40.0      # ... behind meaning less than this before it
HIGH = -330.0     # and no higher than this against the chest's joint


def soft(deg, most):
    """deg, running out at `most`."""
    return most * math.tanh(deg / most)


def yaw_of(r):
    return math.atan2(r[0, 2], r[2, 2])


def frames(body, data):
    m = fcv.parse(data)
    return m, [body.sample(m, f) for f in range(m.max_frame + 1)]


def smooth_rows(ways, k=2):
    """A box of 2k+1 frames, twice, the ends held."""
    w = np.array(ways, float)
    for _ in range(2):
        pad = np.vstack([np.repeat(w[:1], k, 0), w, np.repeat(w[-1:], k, 0)])
        w = np.stack([pad[i:i + len(w)] for i in range(2 * k + 1)]).mean(0)
    return w


def fixed(body, poses):
    out, shift = [], {"r": [], "l": []}
    trunk = []
    for q in poses:
        rot, _pos = body.fk(q)
        # (against straight ahead: the switch plays from the waist up over the legs he stands or walks on, the pelvis of the clip
        # does not come along)
        over = math.degrees(math.remainder(yaw_of(rot[2]), 2 * math.pi))
        back = math.radians(soft(over, TURN) - over)
        # the waist takes half of what is taken back, the chest the rest
        new = body.spin(q, 1, RT.rot_y(back * 0.5))
        new = body.spin(new, 2, RT.rot_y(back * 0.5))
        trunk.append(new)
        rot, pos = body.fk(new)
        F = RT.rot_y(yaw_of(rot[2]))      # the chest's heading, upright
        for s, sign in (("r", -1.0), ("l", 1.0)):
            h = F.T @ (pos[B.ARM[s][2]] - pos[2])
            g = h.copy()
            behind = B.smooth((FRONT - h[2]) / 160.0)
            side = max(sign * h[0], SIDE) * sign
            g[0] += (side - h[0]) * behind
            g[2] = max(h[2], -BACK)
            g[1] += (min(h[1], HIGH) - h[1]) * behind
            shift[s].append(g - h)
    for s in shift:
        shift[s] = smooth_rows(shift[s])
    for f, q in enumerate(trunk):
        rot, pos = body.fk(q)
        F = RT.rot_y(yaw_of(rot[2]))
        for s, sign in (("r", -1.0), ("l", 1.0)):
            u, m, e = B.ARM[s]
            rot, pos = body.fk(q)
            d = shift[s][f]
            up = rot[2].T @ (pos[m] - pos[u])
            up /= np.linalg.norm(up)
            # how far the upper arm itself was where it cannot go: across the back
            across = B.smooth((-sign * up[0] + 0.05) / 0.35) * B.smooth((0.15 - up[2]) / 0.4)
            w = max(B.smooth(np.linalg.norm(d) / 120.0), across)
            if w <= 0.0:
                continue
            own = (pos[m] - pos[u]) / np.linalg.norm(pos[m] - pos[u])
            pole = own * (1 - w) + F @ np.array([sign * 0.75, -0.1, -0.65]) * w
            q = body.reach(q, B.ARM[s], pos[e] + F @ d, pole=pole)
            # the hand's turn: from its own to the forearm's
            rot, _pos = body.fk(q)
            loc = dict(q["loc"])
            loc[e] = B.mix(loc[e], np.eye(3), w * 0.85)
            q = {"hip": q["hip"], "loc": loc}
        out.append(q)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    ap.add_argument("--leon", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent or 0)))
    body = B.Body(model)
    raw = a.src.read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(n)]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(struct.unpack_from(">I", ents[0], 4)[0])]
    where = {r[16:].rstrip(b"\0").decode(): r for r in rows}
    for name in NAMES:
        e = struct.unpack_from(">H", where[name], 2)[0]
        old, poses = frames(body, ents[e])
        new = fixed(body, poses)
        rws = A.tidy_rows(model, [(q["loc"], q["hip"]) for q in new])
        keyed = sorted({j.parts_no for j in old.joints if j.kind == 2})
        order = [p for p in keyed if p < len(model.parts)]
        places = {p: model.parts[p].pos for p in (10, 16, 20, 24) if p in order}
        made = RT.build_motion([({p: r[0][p] for p in order}, r[1]) for r in rws], order, a.tolerance, fixed_pos=places)
        fresh = {j.parts_no for j in made.joints if j.kind == 2}
        made.joints = [j for j in made.joints if j.kind in (2, 4) and j.parts_no in fresh] + \
            [j for j in old.joints if not (j.kind == 2 and j.parts_no in fresh) and
             not (j.kind == 4 and j.parts_no in places)]
        made.layout = list(range(len(made.joints)))
        ents[e] = fcv.serialise(made)
        far = [max(np.linalg.norm(body.fk(x)[1][h] - body.fk(y)[1][h]) for x, y in zip(poses, new)) for h in (10, 16)]
        print("%s: %d frames, %d bytes, the hands moved by up to %.0f / %.0f mm" % (
            name, old.max_frame, len(ents[e]), far[0], far[1]))
    out = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    a.dst.parent.mkdir(parents=True, exist_ok=True)
    a.dst.write_bytes(out)
    print("%s: %d bytes" % (a.dst, len(out)))


if __name__ == "__main__":
    main()
