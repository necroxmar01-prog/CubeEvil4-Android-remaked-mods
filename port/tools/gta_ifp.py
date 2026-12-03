#!/usr/bin/env python3
"""Reader for GTA San Andreas animations (.ifp, ANP3) on the GTA ped skeleton (a .dff's frames), turned into a motion
the RE Engine retarget (re_motion_retarget.py, re9_finisher_pack.Fit) plays: for the Resident Evil 6 animations ported
to GTA San Andreas that DevJunior brought (02.12.2026: Leon's melee with his fists and feet instead of the knife or
the hatchet; the pack "Resident Evil 6 Animations Ported to GTA San Andreas", its ped.ifp FightA_* and the Custom /
Normal clips of pl0000).

    gta_ifp.py FILE.ifp [--dff PED.dff] [--anim NAME]    # the animations, their bones and lengths

What is read (after the formats as GTA SA stores them, nothing of other tools):
  - .ifp "ANP3": per animation per bone its name, HAnim id and keys (compressed: quaternion x, y, z, w / 4096, time /
    60 s, the root's translation / 1024 m); the quaternions are the bones' local rotations as they stand (no
    conjugation: on the .dff's skeleton they put the pelvis upright).
  - .dff (RenderWare): the clump's frame list (rotation as right / up / at columns, position, parent), the frames'
    names and HAnim ids: the bind pose and the bones' offsets, which the .ifp does not hold (only the root moves).
The GTA world is Z up with the ped's bind pose facing +X and his left at +Y; here it becomes the GameCube models'
frame (Y up, facing +Z, his right at -X). A synthetic root "World" carries his heading (from his thighs) and his
place on the floor, as the RE motions' root does, so the retarget takes them as root motion; "World" stands at the
hips' height over the floor (his toes' lowest point in the bind pose). Bones get the RE names of re_motion_retarget's
LEON map; GTA has one finger chain per hand ("Finger", "Finger01"): every Leon finger follows it.

Game files never go into the repository; this tool only reads the paths given.
"""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import re_motlist as R  # noqa: E402

# GTA -> Leon's frame: x <- GTA y (his left), y <- GTA z (up), z <- GTA x (ahead); a rotation (det +1)
M = np.array([[0.0, 1.0, 0.0], [0.0, 0.0, 1.0], [1.0, 0.0, 0.0]])

# HAnim id -> the RE bone name re_motion_retarget's LEON map knows
NAMES = {1: "Hip", 2: "Spine_0", 3: "Spine_2", 4: "Neck_0", 5: "Head",
         21: "R_Shoulder", 22: "R_UpperArm", 23: "R_Forearm", 24: "R_Hand", 25: "R_Finger", 26: "R_Finger01",
         31: "L_Shoulder", 32: "L_UpperArm", 33: "L_Forearm", 34: "L_Hand", 35: "L_Finger", 36: "L_Finger01",
         41: "L_Thigh", 42: "L_Shin", 43: "L_Foot", 44: "L_Toe",
         51: "R_Thigh", 52: "R_Shin", 53: "R_Foot", 54: "R_Toe"}
FPS = 60.0  # the retarget counts source frames at 60 a second (Fit's step 2: the game's 30)


# ---------------------------------------------------------------- .ifp
class Anim:
    def __init__(self, name, bones):
        self.name = name
        self.bones = bones  # [(name, hanim id, [(time s, quat, trans or None)])]

    @property
    def length(self):
        return max((k[-1][0] for _n, _i, k in self.bones if k), default=0.0)


def read_ifp(data):
    """The animations of an ANP3 .ifp: [Anim]"""
    if data[:4] != b"ANP3":
        raise ValueError("not an ANP3 .ifp (%r)" % data[:4])
    p = 8 + 24
    n, = struct.unpack_from("<I", data, p)
    p += 4
    out = []
    for _ in range(n):
        name = data[p:p + 24].split(b"\0")[0].decode("latin1")
        p += 24
        nobj, _size, _flags = struct.unpack_from("<III", data, p)
        p += 12
        bones = []
        for _ in range(nobj):
            bname = data[p:p + 24].split(b"\0")[0].decode("latin1").strip()
            p += 24
            ftype, nf, bid = struct.unpack_from("<IIi", data, p)
            p += 12
            keys = []
            for _ in range(nf):
                if ftype == 4:  # rotation, time, translation
                    q = struct.unpack_from("<8h", data, p)
                    p += 16
                    keys.append((q[4] / 60.0, (q[0] / 4096.0, q[1] / 4096.0, q[2] / 4096.0, q[3] / 4096.0),
                                 (q[5] / 1024.0, q[6] / 1024.0, q[7] / 1024.0)))
                elif ftype == 3:  # rotation, time
                    q = struct.unpack_from("<5h", data, p)
                    p += 10
                    keys.append((q[4] / 60.0, (q[0] / 4096.0, q[1] / 4096.0, q[2] / 4096.0, q[3] / 4096.0), None))
                else:
                    raise ValueError("%s/%s: frame type %d (only the compressed 3 / 4)" % (name, bname, ftype))
            bones.append((bname, bid, keys))
        out.append(Anim(name, bones))
    return out


# ---------------------------------------------------------------- .dff frames
def _chunks(b, pos, end):
    while pos + 12 <= end:
        t, s, _v = struct.unpack_from("<III", b, pos)
        yield t, pos + 12, min(end, pos + 12 + s)
        pos += 12 + s


def read_dff_frames(data):
    """The clump's frames: [{rot, pos, parent, name, hanim}]"""
    for t, s, e in _chunks(data, 0, len(data)):
        if t != 0x10:
            continue
        for t2, s2, e2 in _chunks(data, s, e):
            if t2 != 0x0E:
                continue
            it = _chunks(data, s2, e2)
            _t, ss, _se = next(it)
            n, = struct.unpack_from("<I", data, ss)
            frames, p = [], ss + 4
            for _ in range(n):
                v = struct.unpack_from("<12fiI", data, p)
                p += 56
                frames.append({"rot": np.column_stack([v[0:3], v[3:6], v[6:9]]), "pos": np.array(v[9:12]),
                               "parent": v[12], "name": "", "hanim": None})
            i = 0
            for t3, s3, e3 in it:
                if t3 != 0x03 or i >= n:
                    continue
                for t4, s4, e4 in _chunks(data, s3, e3):
                    if t4 == 0x253F2FE:
                        frames[i]["name"] = data[s4:e4].split(b"\0")[0].decode("latin1").strip()
                    elif t4 == 0x11E:
                        frames[i]["hanim"] = struct.unpack_from("<I", data, s4 + 4)[0]
                i += 1
            return frames
    raise ValueError("no clump with a frame list")


def rot_quat(m):
    """A rotation matrix as a quaternion (x, y, z, w)"""
    t = m[0, 0] + m[1, 1] + m[2, 2]
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        return ((m[2, 1] - m[1, 2]) / s, (m[0, 2] - m[2, 0]) / s, (m[1, 0] - m[0, 1]) / s, 0.25 * s)
    if m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        s = math.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        return (0.25 * s, (m[0, 1] + m[1, 0]) / s, (m[0, 2] + m[2, 0]) / s, (m[2, 1] - m[1, 2]) / s)
    if m[1, 1] > m[2, 2]:
        s = math.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        return ((m[0, 1] + m[1, 0]) / s, 0.25 * s, (m[1, 2] + m[2, 1]) / s, (m[0, 2] - m[2, 0]) / s)
    s = math.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
    return ((m[0, 2] + m[2, 0]) / s, (m[1, 2] + m[2, 1]) / s, 0.25 * s, (m[1, 0] - m[0, 1]) / s)


def qmat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _sample(keys, t):
    """A bone's keys at time t: (quat, trans or None), linear / normalised lerp"""
    if t <= keys[0][0]:
        return keys[0][1], keys[0][2]
    if t >= keys[-1][0]:
        return keys[-1][1], keys[-1][2]
    lo, hi = 0, len(keys) - 1
    while hi - lo > 1:
        mid = (lo + hi) // 2
        if keys[mid][0] <= t:
            lo = mid
        else:
            hi = mid
    a, b = keys[lo], keys[hi]
    u = (t - a[0]) / max(1e-9, b[0] - a[0])
    qa, qb = a[1], b[1]
    if sum(p * r for p, r in zip(qa, qb)) < 0:
        qb = tuple(-c for c in qb)
    q = tuple(p + (r - p) * u for p, r in zip(qa, qb))
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    q = tuple(c / n for c in q)
    tr = None
    if a[2] is not None and b[2] is not None:
        tr = tuple(p + (r - p) * u for p, r in zip(a[2], b[2]))
    return q, tr


def yaw_of_forward(f):
    return math.atan2(f[0], f[2])


class Skeleton:
    """The .dff's ped skeleton in Leon's frame, played by an animation"""

    def __init__(self, frames):
        self.frames = [f for f in frames]
        self.by_h = {f["hanim"]: i for i, f in enumerate(frames) if f["hanim"] is not None}
        if 0 not in self.by_h or 1 not in self.by_h:
            raise ValueError("the .dff has no ped skeleton (HAnim root 0, pelvis 1)")
        self.root = self.by_h[0]
        w, p = self.world(None)
        toes = [p[self.by_h[h]][1] for h in (44, 54) if h in self.by_h]
        self.floor = min(toes) if toes else min(v[1] for v in p)
        self.hip_height = p[self.by_h[1]][1] - self.floor

    def world(self, pose):
        """World rotations and positions (Leon's frame) of every frame; pose: {frame index: (quat, trans)} or None"""
        n = len(self.frames)
        rot, pos = [None] * n, [None] * n
        for i, f in enumerate(self.frames):
            lr, lt = f["rot"], f["pos"]
            if pose and i in pose:
                q, t = pose[i]
                lr = qmat(q)
                if t is not None:
                    lt = np.array(t)
            par = f["parent"]
            if i == self.root or par < 0 or par == self.root and False:
                pass
            if par < 0:
                rot[i], pos[i] = M @ lr, M @ lt
            else:
                rot[i], pos[i] = rot[par] @ lr, pos[par] + rot[par] @ lt
        return rot, pos


class _Track:
    """A track of fixed samples one source frame apart (re_motlist.Track's sample)"""

    def __init__(self, values):
        self.frames = list(range(len(values)))
        self.values = values

    def sample(self, frame):
        return R.Track.sample(self, frame)


def to_motion(anim, frames, start=0.0, end=None, facing=math.pi / 2):
    """`anim` on the .dff's skeleton `frames` as a re_motlist.Motion (Leon's frame, RE bone names, 60 frames a
    second) for re_motion_retarget.Source; `start` / `end` in seconds. The root motion: GTA moves a ped by its root
    bone's travel only and turns him itself, the way he faces staying the game's (+Y of the animations' space,
    `facing` in Leon's frame); the body's turn against it (a fighter's stance, half sideways) stays in the hips. The
    floor: the lowest toe of the first frame (the .dff's skeleton is a mod's, its legs not the animator's)"""
    sk = Skeleton(frames)
    tracked = {sk.by_h[bid]: keys for _n, bid, keys in anim.bones if keys and bid in sk.by_h}
    end = anim.length if end is None else min(end, anim.length)
    count = max(2, int(round((end - start) * FPS)) + 1)
    root_i = sk.by_h[0]
    top = next(i for i, f in enumerate(sk.frames) if f["parent"] < 0)
    toes = [sk.by_h[h] for h in (44, 54) if h in sk.by_h]
    raw = []
    for k in range(count):
        pose = {i: _sample(keys, start + k / FPS) for i, keys in tracked.items()}
        rot, pos = sk.world(pose)
        raw.append((pos[root_i], pose, min(pos[i][1] for i in toes) if toes else None))
    lift = raw[0][2] - sk.floor if raw[0][2] is not None else 0.0
    heading = [facing] * count
    # the bones: World (the root motion), then the .dff's frames (their parents one further on)
    bones = [R.Bone("World", 0, -1, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), 0)]
    top_rot = M @ sk.frames[top]["rot"]
    top_pos = M @ sk.frames[top]["pos"] - np.array([0.0, sk.floor, 0.0])  # the floor at World's height
    for i, f in enumerate(sk.frames):
        nm = NAMES.get(f["hanim"], "gta_%d_%s" % (i, f["name"].replace(" ", "_")))
        if i == top:
            bones.append(R.Bone(nm, i + 1, 0, tuple(top_pos), rot_quat(top_rot), i + 1))
        else:
            bones.append(R.Bone(nm, i + 1, f["parent"] + 1, tuple(f["pos"]), rot_quat(f["rot"]), i + 1))
    top_anim = top_pos - np.array([0.0, lift, 0.0])
    w_t, w_r, t_t, t_r = [], [], [], []
    per = {i: ([], []) for i in tracked}
    for k in range(count):
        hp, pose, _toe = raw[k]
        c, s = math.cos(heading[k]), math.sin(heading[k])
        wr = np.array([[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]])
        wp = np.array([hp[0], 0.0, hp[2]])
        w_t.append(tuple(wp))
        w_r.append(rot_quat(wr))
        t_r.append(rot_quat(wr.T @ top_rot))
        t_t.append(tuple(wr.T @ (top_anim - wp)))
        for i, (qs, ts) in per.items():
            q, t = pose[i]
            qs.append(tuple(q))
            ts.append(tuple(t) if t is not None else tuple(sk.frames[i]["pos"]))
    tracks = {(0, 0): {R.TRANSLATION: _Track(w_t), R.ROTATION: _Track(w_r)},
              (top + 1, top + 1): {R.TRANSLATION: _Track(t_t), R.ROTATION: _Track(t_r)}}
    for i, (qs, ts) in per.items():
        tracks[(i + 1, i + 1)] = {R.ROTATION: _Track(qs), R.TRANSLATION: _Track(ts)}
    return R.Motion(anim.name, count - 1, FPS, bones, tracks)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("ifp")
    ap.add_argument("--dff")
    ap.add_argument("--anim")
    a = ap.parse_args(argv)
    for an in read_ifp(Path(a.ifp).read_bytes()):
        if a.anim and an.name != a.anim:
            continue
        print("%-24s %3d bones %5.2f s" % (an.name, len(an.bones), an.length))
        if a.anim:
            for bname, bid, keys in an.bones:
                print("    %-20s %4d %4d keys%s" % (bname, bid, len(keys), " +translation" if keys and keys[0][2] else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
