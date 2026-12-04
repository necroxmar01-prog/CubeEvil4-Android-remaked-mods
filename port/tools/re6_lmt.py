#!/usr/bin/env python3
"""Resident Evil 6 (PC, MT Framework 2) animations for CubeEvil4 (wish of DevJunior, 03.12.2026: the RE6 game files
from his own copy, "ya tú me dices cómo sacar el esqueleto de Leon", for Leon's melee and moves): the .arc archives,
Leon's skeleton from his models (uPl00LeonUsa.arc body, uPl00Hand*LeonUsa.arc hands) and his motions (PlayerBase.arc
soft/chara/pl/pl0000/motsoft/pl0000*.lmt), as re_motlist.Motion for re_motion_retarget / re9_finisher_pack.Fit.

    re6_lmt.py PlayerBase.arc --list [--lmt pl0000AcA]           # the motions, their frames and parts
    re6_lmt.py PlayerBase.arc --skeleton uPl00LeonUsa.arc ...     # the skeleton read

What is read (after the formats as the files hold them, nothing of other tools):
  - .arc "ARC\0" version 7: u16 count, then 80 bytes an entry (name 64, type hash, compressed size, size | flags,
    offset), each zlib.
  - .mod (type 0x58A15856, version 0xD3): its bones (24 bytes: id, parent index, mirror, length, offset in cm) and
    rest matrices (row vectors, no rotation); a hand's or the head's model holds its own bones under the body's.
  - .lmt (0x76820D81, version 67): per motion (64 bytes) its tracks (36 bytes: buffer type, usage 0 local rotation,
    1 local translation, 2 scale, 3 / 4 the root's absolute rotation / translation, bone id (0xFF the root), weight,
    size, offset, reference value, extremes offset), keys packed per buffer type (extremes: range then minimum;
    each key's last bits how many frames it lasts). Checked: every rotation key decodes to a unit quaternion
    (pl0000AcA / CoA / DmA, mean 0.998..1.000), the keys' frames add up to the motion's.
  - Leon's actions come in pairs: an even motion moves the root, hips and legs, the odd one after it the waist, arms
    and head; motion_of() joins them.

Units: cm, 30 frames a second; Leon faces +z, his right at -x, y up (as the GameCube models).
Game files never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import math
import struct
import sys
import zlib
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import re_motlist as R  # noqa: E402

TYPE_MOD, TYPE_LMT = 0x58A15856, 0x76820D81
FPS = 30.0
CONJUGATE = False

# RE6 bone id -> the RE Engine name re_motion_retarget's LEON map knows (Leon pl0000: body, hands pl0001 / pl0002)
NAMES = {0: "Hip", 1: "Spine_0", 2: "Spine_2", 3: "Neck_0", 4: "Head",
         5: "R_Shoulder", 6: "R_UpperArm", 7: "R_Forearm", 8: "R_Hand",
         10: "L_Shoulder", 11: "L_UpperArm", 12: "L_Forearm", 13: "L_Hand",
         16: "R_Thigh", 17: "R_Shin", 18: "R_Foot", 19: "R_Toe",
         20: "L_Thigh", 21: "L_Shin", 22: "L_Foot", 23: "L_Toe"}
for _side, _ids in (("R_", {"Thumb": 24, "IndexF": 27, "MiddleF": 30, "RingF": 34, "PinkyF": 37}),
                    ("L_", {"Thumb": 40, "IndexF": 43, "MiddleF": 46, "RingF": 50, "PinkyF": 53})):
    for _f, _first in _ids.items():
        for _k in range(3):
            NAMES[_first + _k] = "%s%s%d" % (_side, _f, _k + 1)


# ---------------------------------------------------------------- .arc
def read_arc(data):
    """{name: [(type hash, bytes)]} of an ARC v7"""
    if data[:4] != b"ARC\0":
        raise ValueError("not an MT Framework .arc (%r)" % data[:4])
    ver, n = struct.unpack_from("<HH", data, 4)
    if ver != 7:
        raise ValueError("ARC version %d (only 7, RE6 PC)" % ver)
    out = {}
    for i in range(n):
        e = data[8 + 80 * i: 8 + 80 * (i + 1)]
        name = e[:64].split(b"\0")[0].decode("latin-1").replace("\\", "/")
        th, cs, ds, at = struct.unpack("<IIII", e[64:80])
        raw = data[at:at + cs]
        try:
            raw = zlib.decompress(raw)
        except zlib.error:
            pass
        out.setdefault(name, []).append((th, raw))
    return out


def arc_file(arc, name, type_hash):
    for th, raw in arc.get(name, []):
        if th == type_hash:
            return raw
    raise KeyError("%s (type %08x) not in the archive" % (name, type_hash))


# ---------------------------------------------------------------- .mod skeleton
def mod_bones(b):
    """[(id, parent index or -1, offset (cm))] of a .mod"""
    if b[:4] != b"MOD\0":
        raise ValueError("not a .mod")
    n = struct.unpack_from("<H", b, 6)[0]
    off = struct.unpack_from("<I", b, 0x24)[0]
    out = []
    for i in range(n):
        bid, par, _mir, _pad, _f, _l, x, y, z = struct.unpack_from("<BBBBfffff", b, off + 24 * i)
        out.append((bid, -1 if par == 255 else par, (x, y, z)))
    return out


class Skeleton:
    """Leon's bones by id: parent id, offset (cm) from the parent; the body's model first, the hands' after it"""

    def __init__(self, *mods):
        self.parent, self.offset = {}, {}
        for m in mods:
            bones = mod_bones(m)
            for bid, par, ofs in bones:
                if bid in self.parent:
                    continue  # a hand's own copy of the hand
                if par < 0 and self.parent:
                    raise ValueError("bone %d has no parent in a later model" % bid)
                self.parent[bid] = bones[par][0] if par >= 0 else -1
                self.offset[bid] = np.array(ofs, float)
        # parents before children
        self.order = []
        left = set(self.parent)
        while left:
            for bid in sorted(left):
                if self.parent[bid] < 0 or self.parent[bid] in self.order:
                    self.order.append(bid)
                    left.discard(bid)


# ---------------------------------------------------------------- .lmt
SIZE = {1: 12, 2: 12, 3: 16, 4: 8, 5: 4, 6: 8, 7: 4, 11: 4, 12: 4, 13: 4, 14: 6, 15: 5}

class Track:
    pass

def bits(v, hi, n):
    return (v >> hi) & ((1 << n) - 1)

def keys(t, b):
    """[(duration, value tuple)] of a track"""
    bt, sz = t.type, SIZE.get(t.type)
    if t.size == 0:
        return [(0, tuple(t.ref))]
    data = b[t.offset:t.offset + t.size]
    mn = rg = None
    if t.extremes:
        e = struct.unpack("<8f", b[t.extremes:t.extremes + 32])
        rg, mn = e[:4], e[4:]
    out = []
    for k in range(0, len(data) - sz + 1, sz):
        c = data[k:k + sz]
        if bt == 1:
            out.append((1, struct.unpack("<3f", c) + (1.0,)))
        elif bt == 2:
            x, y, z = struct.unpack("<3f", c)
            out.append((1, (x, y, z, math.sqrt(max(0.0, 1 - x*x - y*y - z*z)))))
        elif bt == 3:
            x, y, z, f = struct.unpack("<3fI", c)
            out.append((f, (x, y, z, 1.0)))
        elif bt == 4:
            x, y, z, f = struct.unpack("<4H", c)
            out.append((f, tuple(mn[i] + rg[i] * q / 65535.0 for i, q in enumerate((x, y, z))) + (1.0,)))
        elif bt == 5:
            x, y, z, f = c
            out.append((f, tuple(mn[i] + rg[i] * q / 255.0 for i, q in enumerate((x, y, z))) + (1.0,)))
        elif bt == 6:
            v = struct.unpack("<Q", c)[0]
            comp = [bits(v, 42, 14), bits(v, 28, 14), bits(v, 14, 14), bits(v, 0, 14)]
            comp = [(q - 0x4000 if q & 0x2000 else q) / 4096.0 for q in comp]
            out.append((bits(v, 56, 8), tuple(comp)))
        elif bt == 7:
            v = struct.unpack("<I", c)[0]
            q = [bits(v, 0, 7), bits(v, 7, 7), bits(v, 14, 7), bits(v, 21, 7)]
            out.append((bits(v, 28, 4), tuple(mn[i] + rg[i] * q[i] / 127.0 for i in range(4))))
        elif bt in (11, 12, 13):
            v = struct.unpack("<I", c)[0]
            ci = bt - 11
            a = mn[ci] + rg[ci] * bits(v, 0, 14) / 16383.0
            w = mn[3] + rg[3] * bits(v, 14, 14) / 16383.0
            comp = [0.0, 0.0, 0.0, w]
            comp[ci] = a
            out.append((bits(v, 28, 4), tuple(comp)))
        elif bt == 14:
            v = int.from_bytes(c, "little")
            w0, w1, w2 = v & 0xFFFF, (v >> 16) & 0xFFFF, v >> 32
            q = [w0 & 2047, ((w0 >> 11) << 6) | (w1 & 63), ((w1 >> 6) << 1) | (w2 & 1), (w2 >> 1) & 2047]
            out.append((bits(v, 44, 4), tuple(mn[i] + rg[i] * q[i] / 2047.0 for i in range(4))))
        elif bt == 15:
            v = int.from_bytes(c, "little")
            q = [(bits(v, 8 * i, 8) << 1) | bits(v, 32 + i, 1) for i in range(4)]
            out.append((bits(v, 36, 4), tuple(mn[i] + rg[i] * q[i] / 511.0 for i in range(4))))
        else:
            raise ValueError("buffer type %d" % bt)
    return out

def read_lmt(b):
    """The motions of an LMT (v67): {index: dict(frames, loop, tracks, end)}"""
    assert b[:4] == b"LMT\0"
    n = struct.unpack("<H", b[6:8])[0]
    offs = struct.unpack("<%dI" % n, b[8:8 + 4 * n])
    motions = {}
    for i, o in enumerate(offs):
        if not o:
            continue
        to, tc, fc, lf = struct.unpack("<IIIi", b[o:o + 16])
        tracks = []
        for k in range(tc):
            r = b[to + 36 * k: to + 36 * k + 36]
            t = Track()
            t.type, t.usage, t.joint, t.bone = r[0], r[1], r[2], r[3]
            t.weight, t.size, t.offset = struct.unpack("<fII", r[4:16])
            t.ref = struct.unpack("<4f", r[16:32])
            t.extremes = struct.unpack("<I", r[32:36])[0]
            t.keys = keys(t, b)
            tracks.append(t)
        motions[i] = dict(frames=fc, loop=lf, tracks=tracks, end=struct.unpack("<8f", b[o + 16:o + 48]))
    return motions



def _qmat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _times(keys):
    t, out = 0, []
    for d, _v in keys:
        out.append(t)
        t += d
    return out


def motion_of(motions, skeleton, lower, upper=None, name=None, ik=True):
    """Motions `lower` (root, hips, legs) and `upper` (waist, arms, head; None: lower alone) of one LMT on the
    skeleton as a re_motlist.Motion: a root "World" carrying the root's travel and turn, the bones under it with
    their RE names (unnamed ones as re6_<id>), 30 frames a second"""
    parts = [motions[lower]] + ([motions[upper]] if upper is not None else [])
    frames = max(p["frames"] for p in parts)
    keyed = {}
    for p in parts:
        for t in p["tracks"]:
            if t.usage in (0, 1, 3, 4):
                keyed[(t.bone, t.usage)] = t
    bones = [R.Bone("World", 0, -1, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), 0)]
    index = {}
    for bid in skeleton.order:
        index[bid] = len(bones)
        par = skeleton.parent[bid]
        bones.append(R.Bone(NAMES.get(bid, "re6_%d" % bid), len(bones), index[par] if par >= 0 else 0,
                            tuple(skeleton.offset[bid]), (0.0, 0.0, 0.0, 1.0), len(bones)))
    tracks = {}

    def conv(v, rot):
        return (-v[0], -v[1], -v[2], v[3]) if rot and CONJUGATE else tuple(v[:4] if rot else v[:3])

    def track(kind, t, rot):
        if t.size == 0 or len(t.keys) == 1:
            v = tuple(t.keys[0][1]) if t.keys else tuple(t.ref)
            return R.Track(kind, 0, [0, frames - 1], [conv(v, rot)] * 2)
        times = _times(t.keys)
        return R.Track(kind, 0, times, [conv(v, rot) for _d, v in t.keys])

    root_r, root_t = keyed.get((255, 3)), keyed.get((255, 4))
    tracks[(0, 0)] = {}
    if root_r is not None:
        tracks[(0, 0)][R.ROTATION] = track(R.ROTATION, root_r, True)
    if root_t is not None:
        tracks[(0, 0)][R.TRANSLATION] = track(R.TRANSLATION, root_t, False)
    for bid, i in index.items():
        entry = {}
        if (bid, 0) in keyed:
            entry[R.ROTATION] = track(R.ROTATION, keyed[(bid, 0)], True)
        # local translations: the hips' only (the hands' and toes' are IK goals in another space; the bones keep
        # their rest offsets)
        if bid == 0 and (bid, 1) in keyed:
            entry[R.TRANSLATION] = track(R.TRANSLATION, keyed[(bid, 1)], False)
        if entry:
            tracks[(i, i)] = entry
    motion = R.Motion(name or "lmt_%d" % lower, frames - 1, FPS, bones, tracks)
    goals = {bid: keyed[(bid, 1)] for bid in (19, 23) if (bid, 1) in keyed}
    if ik and goals:
        _leg_ik(motion, skeleton, index, goals, frames)
    return motion


def _value_at(t, f):
    """A raw LMT track's value at frame f (linear between keys)"""
    if t.size == 0 or len(t.keys) == 1:
        return np.array((t.keys[0][1] if t.keys else t.ref)[:3], float)
    times = _times(t.keys)
    for k in range(len(times) - 1):
        if times[k] <= f <= times[k + 1]:
            a, b = np.array(t.keys[k][1][:3]), np.array(t.keys[k + 1][1][:3])
            span = times[k + 1] - times[k]
            return a + (b - a) * ((f - times[k]) / span if span else 0.0)
    return np.array(t.keys[-1][1][:3] if f > times[-1] else t.keys[0][1][:3], float)


def _rot_between(a, b):
    """The smallest rotation taking direction a to b"""
    a = a / np.linalg.norm(a)
    b = b / np.linalg.norm(b)
    v = np.cross(a, b)
    c = float(np.dot(a, b))
    if c < -0.999999:
        axis = np.cross(a, [1.0, 0.0, 0.0])
        if np.linalg.norm(axis) < 1e-6:
            axis = np.cross(a, [0.0, 1.0, 0.0])
        axis /= np.linalg.norm(axis)
        return 2.0 * np.outer(axis, axis) - np.eye(3)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1.0 + c)


def _mat_quat(m):
    t = m[0, 0] + m[1, 1] + m[2, 2]
    if t > 0:
        q = math.sqrt(t + 1.0) * 2
        return ((m[2, 1] - m[1, 2]) / q, (m[0, 2] - m[2, 0]) / q, (m[1, 0] - m[0, 1]) / q, 0.25 * q)
    if m[0, 0] > m[1, 1] and m[0, 0] > m[2, 2]:
        q = math.sqrt(1.0 + m[0, 0] - m[1, 1] - m[2, 2]) * 2
        return (0.25 * q, (m[0, 1] + m[1, 0]) / q, (m[0, 2] + m[2, 0]) / q, (m[2, 1] - m[1, 2]) / q)
    if m[1, 1] > m[2, 2]:
        q = math.sqrt(1.0 + m[1, 1] - m[0, 0] - m[2, 2]) * 2
        return ((m[0, 1] + m[1, 0]) / q, 0.25 * q, (m[1, 2] + m[2, 1]) / q, (m[0, 2] - m[2, 0]) / q)
    q = math.sqrt(1.0 + m[2, 2] - m[0, 0] - m[1, 1]) * 2
    return ((m[0, 2] + m[2, 0]) / q, (m[1, 2] + m[2, 1]) / q, 0.25 * q, (m[1, 0] - m[0, 1]) / q)


def _leg_ik(motion, skeleton, index, goals, frames):
    """RE6 bends Leon's knees itself: the shins have no keys, the toes' translation keys are where the toes go (in
    the root's space). Per frame the knee is bent (its hinge the thigh's own x axis) and the thigh turned so the
    toe lands there; thigh and shin get keys on every frame.

    The foot keeps the turn in the world its keys give it on the unbent leg (DevJunior, 03.12.2026: "a veces los pies
    se enchuecan de manera incorrecta": kept as keys under the bent shin, every knee bend tipped the foot by as much,
    a bent standing knee put him on his toes); it gets keys on every frame too."""
    bones = motion.bones
    parent = {b.index: b.parent for b in bones}
    rest = {b.index: np.array(b.trans, float) for b in bones}

    def local(i, f):
        tr = motion.tracks.get((i, i), {})
        r = tr.get(R.ROTATION)
        q = r.sample(f) if r is not None else (0.0, 0.0, 0.0, 1.0)
        t = tr.get(R.TRANSLATION)
        p = np.array(t.sample(f), float) if t is not None else rest[i]
        return _qmat(q), p

    legs = [(index[16], index[17], index[18], index[19], 19), (index[20], index[21], index[22], index[23], 23)]
    out = {}
    for f in range(frames):
        wr, wp, loc = {}, {}, {}
        rt = motion.tracks.get((0, 0), {})
        wr[0] = _qmat(rt[R.ROTATION].sample(f)) if R.ROTATION in rt else np.eye(3)
        wp[0] = np.array(rt[R.TRANSLATION].sample(f), float) if R.TRANSLATION in rt else np.zeros(3)
        for b in bones[1:]:
            loc[b.index] = local(b.index, f)

        def world(i):
            if i in wr:
                return wr[i], wp[i]
            pr, pp = world(parent[i])
            lr, lp = loc[i]
            wr[i], wp[i] = pr @ lr, pp + pr @ lp
            return wr[i], wp[i]

        for thigh, shin, foot, toe, gid in legs:
            goal = wp[0] + wr[0] @ _value_at(goals[gid], f)
            foot_world = world(foot)[0]  # on the unbent leg (the shin has no keys)
            for _it in range(3):
                for k in (thigh, shin, foot, toe):
                    wr.pop(k, None)
                    wp.pop(k, None)
                tr_, tp = world(thigh)
                sr, sp = world(shin)
                fr, fp = world(foot)
                _r, toep = world(toe)
                ankle_goal = goal - (toep - fp)
                l1, l2 = np.linalg.norm(sp - tp), np.linalg.norm(fp - sp)
                d = np.clip(np.linalg.norm(ankle_goal - tp), abs(l1 - l2) + 1e-3, l1 + l2 - 1e-3)
                inner = math.acos(np.clip((l1 * l1 + l2 * l2 - d * d) / (2 * l1 * l2), -1.0, 1.0))
                bend = math.pi - inner
                c, s_ = math.cos(bend), math.sin(bend)
                knee = np.array([[1, 0, 0], [0, c, -s_], [0, s_, c]])  # about the shin's own x: the knee forward
                loc[shin] = (knee, loc[shin][1])
                for k in (shin, foot, toe):
                    wr.pop(k, None)
                    wp.pop(k, None)
                loc[foot] = (world(shin)[0].T @ foot_world, loc[foot][1])
                for k in (foot, toe):
                    wr.pop(k, None)
                    wp.pop(k, None)
                _a, fp2 = world(foot)
                turn = _rot_between(fp2 - tp, ankle_goal - tp)
                pr = world(parent[thigh])[0]
                new_thigh_world = turn @ tr_
                loc[thigh] = (pr.T @ new_thigh_world, loc[thigh][1])
                for k in (thigh, shin, foot, toe):
                    wr.pop(k, None)
                    wp.pop(k, None)
                loc[foot] = (world(shin)[0].T @ foot_world, loc[foot][1])
            out.setdefault(thigh, []).append(_mat_quat(loc[thigh][0]))
            out.setdefault(shin, []).append(_mat_quat(loc[shin][0]))
            out.setdefault(foot, []).append(_mat_quat(loc[foot][0]))
    for i, qs in out.items():
        motion.tracks.setdefault((i, i), {})[R.ROTATION] = R.Track(R.ROTATION, 0, list(range(len(qs))), qs)


def pairs(motions):
    """[(lower, upper or None)] of an LMT's actions (an even motion and the odd one after it with the same length)"""
    out = []
    for i in sorted(motions):
        if i % 2:
            continue
        up = i + 1 if i + 1 in motions and motions[i + 1]["frames"] == motions[i]["frames"] else None
        out.append((i, up))
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("arc", help="PlayerBase.arc")
    ap.add_argument("--lmt", default="pl0000AcA")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--skeleton", nargs="*", help="uPl00LeonUsa.arc uPl00HandRightLeonUsa.arc uPl00HandLeftLeonUsa.arc")
    a = ap.parse_args(argv)
    arc = read_arc(Path(a.arc).read_bytes())
    data = arc_file(arc, "soft/chara/pl/pl0000/motsoft/" + a.lmt, TYPE_LMT)
    motions = read_lmt(data)
    if a.list:
        for lo, up in pairs(motions):
            m = motions[lo]
            print("%3d%s %4d frames%s" % (lo, "+%d" % up if up is not None else "   ", m["frames"],
                                          " loop %d" % m["loop"] if m["loop"] >= 0 else ""))
    if a.skeleton:
        mods = []
        for p in a.skeleton:
            sk = read_arc(Path(p).read_bytes())
            mods += [raw for name, items in sorted(sk.items()) for th, raw in items if th == TYPE_MOD]
        s = Skeleton(*mods)
        print("%d bones: %s" % (len(s.order), " ".join(NAMES.get(b, str(b)) for b in s.order[:40])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
