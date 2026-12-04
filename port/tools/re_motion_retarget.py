#!/usr/bin/env python3
"""Retargets a motion of the 2023 Resident Evil 4 (RE Engine, read by re_motlist.py) onto a GameCube skeleton and
writes it as the game's MotionData ("FCV", tools/motion/fcv.py), for the RE9 melee finishers DevJunior brought
(13.11.2026: "these animations for executions and melee attacks, turn this into the remake, its controls too").

    re_motion_retarget.py MOTLIST OUT.fcv [--motion N] --model SKIN.drs[:ENTRY] --map leon|ganado
                          [--start F] [--end F] [--step 2] [--tolerance 0.004] [--no-fingers] [--check]

How: the source skeleton's bones are played forward (the tracks' local translations and rotations); for every
GameCube part the map names a bone, the part's world rotation is that bone's world rotation relative to its bind
pose, times the rotation that turns the part's rest direction (the GameCube models rest in a T pose, rotations
zero) into the bone's bind direction: G(t) = W(t) * W(bind)^-1 * A. Parts between mapped ones follow their parent
(local rotation zero); the model's blend table still sets the double joints (shoulders, elbows) as the game does.
Local rotations become the game's Euler angles (RotMatrix: Rz * Ry * Rx), unwrapped; part 0 gets the hips'
position (scaled from metres by the hips' heights). Frames: the source runs at 60 per second, the game at 30
(--step 2). Keys: one per frame, then thinned while the game's Hermite curve stays within --tolerance radians
(millimetres / 4 for the position); f32 values with s16 slopes (Fcc type 1).

--check plays the result with the game's own code (tools/motion/evalhost) and reports how far the wrists, ankles
and head end up from the source's (scaled) positions.

No IK: the motion keys rotations only (the game's own motions aim arms and legs with IK effector keys; these
do not need them). Game files never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import math
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re_motlist as R  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# GameCube part -> RE Engine bone. Leon (pl00..pl10 bodies, 119 parts): 0 hips, 1 waist, 2 chest, 3 neck, 4 head,
# 5/11 clavicles, 7/13 upper arms, 8/14 forearms, 9/15 forearm twist, 10/16 hands, 34..48 / 49..63 the right /
# left fingers (thumb, index, middle, ring, little, three each), 17 pelvis, 18..21 / 22..25 right / left thigh,
# shin, foot, toe. The character's right side is -x on both skeletons, both face +z, y up.
FINGERS = ["Thumb", "IndexF", "MiddleF", "RingF", "PinkyF"]
LEON = {0: "Hip", 1: "Spine_0", 2: "Spine_2", 3: "Neck_0", 4: "Head",
        5: "R_Shoulder", 7: "R_UpperArm", 8: "R_Forearm", 10: "R_Hand",
        11: "L_Shoulder", 13: "L_UpperArm", 14: "L_Forearm", 16: "L_Hand",
        18: "R_Thigh", 19: "R_Shin", 20: "R_Foot", 21: "R_Toe",
        22: "L_Thigh", 23: "L_Shin", 24: "L_Foot", 25: "L_Toe"}
LEON_FINGERS = {}
for side, base in (("R_", 34), ("L_", 49)):
    for f, name in enumerate(FINGERS):
        for k in range(3):
            LEON_FINGERS[base + 3 * f + k] = "%s%s%d" % (side, name, k + 1)
# direction of each mapped part at rest: towards this part (its first child on the chain)
LEON_NEXT = {0: 1, 1: 2, 2: 3, 3: 4, 5: 7, 7: 8, 8: 10, 10: 40, 11: 13, 13: 14, 14: 16, 16: 55,
             18: 19, 19: 20, 20: 21, 22: 23, 23: 24, 24: 25}
# The hands' roll: their direction alone (to the middle finger) leaves the turn round it open, and the minimal turn
# put Leon's hands 36 (right) / 72 (left) degrees off the source's (device report 13.11.2026: the free hand palm up
# while striking); the thumb's root gives the second direction. Parts the model lacks (the Ganados') are skipped.
SECOND = {10: (34, "R_Thumb1"), 16: (49, "L_Thumb1"),
          # (DevJunior, 03.12.2026: "a veces los pies se enchuecan de manera incorrecta") the feet's roll the same way:
          # their direction to the toe left the turn round it open, the minimal turn rolled them onto their edge; the
          # knee (the shin's root) gives the second direction (the plane of the leg)
          20: (19, "R_Shin"), 24: (23, "L_Shin")}


def frame_of(primary, secondary):
    a = primary / np.linalg.norm(primary)
    b = secondary - np.dot(secondary, a) * a
    b = b / np.linalg.norm(b)
    return np.column_stack([a, b, np.cross(a, b)])


# The Ganados (em10.drs bodies: 34..61 parts) share Leon's parts 0..25 and their rest pose; no finger parts.
GANADO_NEXT = {k: v for k, v in LEON_NEXT.items() if k not in (10, 16)}
MAPS = {"leon": (LEON, LEON_FINGERS, LEON_NEXT), "ganado": (LEON, {}, GANADO_NEXT)}

# Resident Evil 6 (re6_lmt.py: Leon's own skeleton with the RE names): the fingers stay Leon's own (DevJunior,
# 03.12.2026: "las manos te están quedando un poco chuecas y sin forma"; RE6's action motions do not key the fingers,
# its hands' rest pose is flat and splayed, while the game never moves Leon's fingers from his model's rest, the
# hand that holds); the hands' turn still from RE6's (to the middle finger, the roll by the thumb)
# (DevJunior, 03.12.2026: "la cadera no se mueve cuando hace patadas y algunas piernas se buguean ... la cadera siempre
# está tiesa") RE6's pelvis is a bone of its own under the hips, the thighs' parent (its id 15, re6_lmt.py names it
# re6_15): its kicks turn it up to 96 degrees against the hips; left out, Leon's pelvis (17) stayed with the hips and
# the legs, aimed right, twisted out of it. It maps to part 17 by its turn from the bind pose (no next part).
MAPS["re6"] = ({**LEON, 17: "re6_15"}, {}, LEON_NEXT)
INHERIT = {}  # parts that take another part's rest alignment, per map (none now)


# ---------------------------------------------------------------- quaternions (x, y, z, w) and matrices
def qmul(a, b):
    ax, ay, az, aw = a
    bx, by, bz, bw = b
    return (aw * bx + ax * bw + ay * bz - az * by,
            aw * by - ax * bz + ay * bw + az * bx,
            aw * bz + ax * by - ay * bx + az * bw,
            aw * bw - ax * bx - ay * by - az * bz)


def qmat(q):
    x, y, z, w = q
    n = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    x, y, z, w = x / n, y / n, z / n, w / n
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def align(a, b):
    """The smallest rotation (matrix) turning direction a into direction b."""
    a = a / (np.linalg.norm(a) or 1.0)
    b = b / (np.linalg.norm(b) or 1.0)
    v, c = np.cross(a, b), float(np.dot(a, b))
    if c < -0.999999:
        axis = np.cross(a, [1.0, 0.0, 0.0])
        if np.linalg.norm(axis) < 1e-6:
            axis = np.cross(a, [0.0, 1.0, 0.0])
        axis /= np.linalg.norm(axis)
        return 2 * np.outer(axis, axis) - np.eye(3)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1.0 + c)


def euler(m):
    """The game's angles (RotMatrix: m = Rz(z) * Ry(y) * Rx(x)) of a rotation matrix."""
    y = -math.asin(max(-1.0, min(1.0, m[2, 0])))
    if abs(m[2, 0]) < 0.99999:
        x = math.atan2(m[2, 1], m[2, 2])
        z = math.atan2(m[1, 0], m[0, 0])
    else:  # gimbal: z carries it
        x = 0.0
        z = math.atan2(-m[0, 1], m[1, 1])
    return x, y, z


# ---------------------------------------------------------------- the source skeleton played forward
class Source:
    def __init__(self, motion):
        self.m = motion
        self.bones = motion.bones
        self.by_name = {b.name: i for i, b in enumerate(self.bones)}
        self.track = {}
        for (bi, h), per in motion.tracks.items():
            idx = next((i for i, b in enumerate(self.bones) if b.hash == h), bi)
            self.track[idx] = per

    def pose(self, frame=None):
        """World rotation matrices and positions of every bone (frame None: the bind pose)."""
        n = len(self.bones)
        rot, pos = [None] * n, [None] * n
        for i, b in enumerate(self.bones):
            t, q = b.trans, b.quat
            if frame is not None and i in self.track:
                per = self.track[i]
                if R.TRANSLATION in per:
                    t = per[R.TRANSLATION].sample(frame)
                if R.ROTATION in per:
                    q = per[R.ROTATION].sample(frame)
            lr, lt = qmat(q), np.array(t[:3], dtype=np.float64)
            if b.parent < 0:
                rot[i], pos[i] = lr, lt
            else:
                rot[i] = rot[b.parent] @ lr
                pos[i] = pos[b.parent] + rot[b.parent] @ lt
        return rot, pos


class MirroredSource(Source):
    """`motion` mirrored left to right (the source's x): each bone takes its other side's pose (R_ and L_ by name),
    reflected (DevJunior, 04.12.2026, of the fists' combo: "no hay movimiento coherente": RE6's empty-handed blows are
    all left jabs; mirrored, a right). The delta from the bind pose mirrors whatever the bones' own axes, as long as
    the bind skeleton is symmetric."""

    S = np.diag([-1.0, 1.0, 1.0])

    def __init__(self, motion):
        super().__init__(motion)
        self.other = []
        for b in self.bones:
            n = b.name
            o = "L_" + n[2:] if n.startswith("R_") else "R_" + n[2:] if n.startswith("L_") else n
            self.other.append(self.by_name.get(o, self.by_name[n]))

    def pose(self, frame=None):
        rot, pos = Source.pose(self, frame)
        S = self.S
        return ([S @ rot[j] @ S for j in self.other], [S @ pos[j] for j in self.other])


def yaw_of(m):
    """The heading of a rotation (y up): the angle of where it turns +z, as the game's RotMatrix measures ang.y."""
    f = m @ np.array([0.0, 0.0, 1.0])
    return math.atan2(f[0], f[2])


def rot_y(a):
    c, s = math.cos(a), math.sin(a)
    return np.array([[c, 0.0, s], [0.0, 1.0, 0.0], [-s, 0.0, c]])


def retarget(src, model, mapping, nexts, frames, scale, root_relative=False, yaw_offset=0.0, inherit=None):
    """Per frame: {part: local rotation matrix}, the hips' position (model space, mm), the mapped bones' positions
    (for --check) and the source root's (position in metres, heading). root_relative: the model space follows the
    source's root bone (its heading and its place on the floor), which the game moves as its own root motion (joint
    kinds 1 / 0x40, MotionGetSpeed); otherwise the source's world is the model space. yaw_offset: added to the root's
    heading (a motion whose root does not face where its body does)."""
    parts = model.parts
    rest_world = {}
    for p in parts:
        rest_world[p.no] = np.array(p.pos) + (rest_world[p.parent] if p.parent >= 0 else 0.0)
    bind_rot, bind_pos = src.pose(None)
    idx = {part: src.by_name[name] for part, name in mapping.items() if name in src.by_name}
    # A: the part's rest direction turned into the bone's bind direction (world)
    # first the whole character: the source's bind pose stands as its root bone turns it (the 2023 game's: turned
    # round, facing -z), then each bone's swing from the part's rest direction to its bind direction
    root = next(i for i, b in enumerate(src.bones) if b.parent < 0)
    Q = bind_rot[root]
    A = {}
    # the next part's source bone: a mapped one, else (a map that leaves the fingers Leon's own, "re6") the finger's
    # source bone by its name, which still gives the hand its direction
    ref = dict(idx)
    for part, name in LEON_FINGERS.items():
        if part not in ref and name in src.by_name:
            ref[part] = src.by_name[name]
    for part, bi in idx.items():
        nxt = nexts.get(part)
        A[part] = Q
        if nxt is None or nxt not in ref:
            continue
        d_gc = Q @ (rest_world[nxt] - rest_world[part])
        d_re = bind_pos[ref[nxt]] - bind_pos[bi]
        if np.linalg.norm(d_gc) > 1e-6 and np.linalg.norm(d_re) > 1e-9:
            A[part] = align(d_gc, d_re) @ Q
            sec = SECOND.get(part)
            if sec and sec[0] in rest_world and sec[1] in src.by_name:
                s_gc = Q @ (rest_world[sec[0]] - rest_world[part])
                s_re = bind_pos[src.by_name[sec[1]]] - bind_pos[bi]
                A[part] = frame_of(d_re, s_re) @ frame_of(d_gc, s_gc).T @ Q
    for part, src_part in (inherit or {}).items():
        if part in A and src_part in A:
            A[part] = A[src_part]
    inv_bind = {part: bind_rot[bi].T for part, bi in idx.items()}
    out = []
    for f in frames:
        rot, pos = src.pose(f)
        G = {}
        local = {}
        for p in parts:  # parents come first (modelbin.check_tree)
            par = G.get(p.parent, np.eye(3)) if p.parent >= 0 else np.eye(3)
            if p.no in idx:
                g = rot[idx[p.no]] @ inv_bind[p.no] @ A[p.no]
                local[p.no] = par.T @ g
            else:
                g = par
            G[p.no] = g
        rp, ry = pos[root], yaw_of(rot[root]) + yaw_offset
        if root_relative:
            turn = rot_y(ry).T
            floor = np.array([rp[0], 0.0, rp[2]])
            if 0 in local:
                local[0] = turn @ local[0]
            hip = turn @ (pos[idx[0]] - floor) * scale if 0 in idx else np.zeros(3)
            out.append((local, hip, {part: turn @ (pos[bi] - floor) * scale for part, bi in idx.items()}, (rp, ry)))
        else:
            hip = pos[idx[0]] * scale if 0 in idx else np.zeros(3)
            out.append((local, hip, {part: pos[bi] * scale for part, bi in idx.items()}, (rp, ry)))
    return out


# ---------------------------------------------------------------- curves: Hermite thinning
def hermite(p0, p1, m0, m1, t):
    t2, t3 = t * t, t * t * t
    return (2 * t3 - 3 * t2 + 1) * p0 + (t3 - 2 * t2 + t) * m0 + (-2 * t3 + 3 * t2) * p1 + (t3 - t2) * m1


def thin(values, tol):
    """Key frame indices of a dense curve (one value per frame) the game's Hermite curves follow within tol
    (slopes: central differences per frame, as stored; MotionMove scales them by the segment's length)."""
    n = len(values)
    if n <= 2:
        return list(range(n))
    v = np.asarray(values)
    slope = np.gradient(v)
    keys = [0]
    i = 0
    while i < n - 1:
        j = min(n - 1, i + 1)
        best = j
        while j < n:
            span = j - i
            ok = True
            for k in range(i + 1, j):
                t = (k - i) / span
                if abs(hermite(v[i], v[j], slope[i] * span, slope[j] * span, t) - v[k]) > tol:
                    ok = False
                    break
            if not ok:
                break
            best = j
            j += 1
        keys.append(best)
        i = best
    return keys


def tangents(v, ks):
    """Per key (in, out) tangents as the game reads them: math_sub.cpp hermite() takes them as they are, over the
    segment's 0..1, so each is the slope per frame times the length of its segment (the in-tangent the one before the
    key, the out-tangent the one after). Until 13.11.2026 they were stored per frame: every curve slowed to nearly
    nothing at each key (device report: Leon jerked back and forth while walking and running)."""
    slope = np.gradient(v) if len(v) > 1 else np.zeros(len(v))
    out = []
    for i, k in enumerate(ks):
        span_in = k - ks[i - 1] if i > 0 else (ks[1] - k if len(ks) > 1 else 1)
        span_out = ks[i + 1] - k if i + 1 < len(ks) else span_in
        out.append((float(slope[k] * span_in), float(slope[k] * span_out)))
    return out


def axis_keys(values, tol):
    """Rotation keys (Fcc layout 0: f32 tangents; the s16 ones of layout 1 cap a segment's turn at 3.27 rad)."""
    v = np.asarray(values, dtype=np.float64)
    ks = thin(v, tol)
    return fcv.Axis(frames=ks, keys=[(float(v[k]), t_in, t_out) for k, (t_in, t_out) in zip(ks, tangents(v, ks))])


def axis_keys_pos(values, tol):
    v = np.asarray(values, dtype=np.float64)
    ks = thin(v, tol)
    return fcv.Axis(frames=ks, keys=[(float(v[k]), t_in, t_out) for k, (t_in, t_out) in zip(ks, tangents(v, ks))])


def split_hips(rows, order, rest_parts=None):
    """Leon's motions never turn part 0 (the hips; 1 of the game's 66 does): the game's own turn its children, the
    waist (1) and the pelvis (17), and the player's routines pose the body on that (device report 13.11.2026: with the
    hips turned, the body bent in half while standing and walking). The hips' turn goes to both; part 0 keeps none."""
    out = []
    for row in rows:
        local = dict(row[0])
        r0 = local.pop(0, None)
        if r0 is not None:
            local[1] = r0 @ local[1] if 1 in local else r0
            local[17] = r0 @ local[17] if 17 in local else r0
        out.append((local,) + tuple(row[1:]))
    # the forearms' twist bones (9, 15) and part 32: the game's motions turn them (its arm IK the twists); left out, they
    # keep the turn of the motion before (device report 13.11.2026: an arm twisted round during the strikes)
    rest = [p for p in (REST_PARTS if rest_parts is None else rest_parts) if p not in order]
    for row in out:
        for p in rest:
            row[0][p] = np.eye(3)
    order = [p for p in order if p not in (0, 1, 17)]
    return out, [1, 17] + order + rest


REST_PARTS = (9, 15, 32)


def close_loop(rows, window=None):
    """A cycle whose last frame is its first: over the last `window` frames (a third of it by default) every part's
    turn and the hips' place ease into the first frame's, so the loop has no jump (device report 13.11.2026: the stand
    cut back to its start, the walk hitched once a cycle)."""
    from scipy.spatial.transform import Rotation
    n = len(rows)
    window = window or max(2, n // 3)
    first, last = rows[0], rows[-1]
    diff = {p: Rotation.from_matrix(first[0][p] @ last[0][p].T).as_rotvec() for p in first[0] if p in last[0]}
    dhip = np.array(first[1]) - np.array(last[1])
    out = []
    for i, row in enumerate(rows):
        t = (i - (n - 1 - window)) / float(window)
        if t <= 0.0:
            out.append(row)
            continue
        w = t * t * (3.0 - 2.0 * t)
        local = dict(row[0])
        for p, rv in diff.items():
            local[p] = Rotation.from_rotvec(rv * w).as_matrix() @ local[p]
        out.append((local, np.array(row[1]) + dhip * w) + tuple(row[2:]))
    return out


def build_motion(rows, parts_order, tol, root=None, fixed_pos=None):
    """FCV from per-frame local rotations and hips positions; root: per frame the root motion (x, y, z in mm in the
    motion's start frame, heading in radians from the start), as the game's joints of kind 1 and 0x40 (MotionGetSpeed
    turns their steps into the model's own; MotionSetCore's flags bit 0 plays them)."""
    n = len(rows)
    joints = []
    # part 0: position (kind 4), f32 keys and slopes
    hip = np.array([r[1] for r in rows])
    j = fcv.Joint(kind=4, channel=0, fcc_type=0, parts_no=0)
    j.axes = [axis_keys_pos(hip[:, a], tol * 250.0) for a in range(3)]
    joints.append(j)
    for part in parts_order:
        ang = np.array([euler(r[0][part]) for r in rows])
        ang = np.unwrap(ang, axis=0)
        j = fcv.Joint(kind=2, channel=0, fcc_type=0, parts_no=part)
        j.axes = [axis_keys(ang[:, a], tol) for a in range(3)]
        joints.append(j)
    # fixed_pos {part: its offset in the model}: the game's own motions key the hands' and feet's positions as IK targets
    # in model space and leave them in the parts; a motion without IK puts the bones' own offsets back
    for part, pos in sorted((fixed_pos or {}).items()):
        j = fcv.Joint(kind=4, channel=0, fcc_type=0, parts_no=part)
        j.axes = [axis_keys_pos(np.full(n, float(pos[a])), 1.0) for a in range(3)]
        joints.append(j)
    if root is not None:
        r = np.array(root, dtype=np.float64)
        j = fcv.Joint(kind=1, channel=0, fcc_type=0, parts_no=0)
        j.axes = [axis_keys_pos(r[:, a], tol * 250.0) for a in range(3)]
        joints.append(j)
        yaw = np.unwrap(r[:, 3])
        if np.max(np.abs(yaw)) > 1e-4:
            j = fcv.Joint(kind=0x40, channel=0, fcc_type=0, parts_no=0)
            zero = np.zeros(n)
            j.axes = [axis_keys_pos(zero, 1.0), axis_keys_pos(yaw, tol), axis_keys_pos(zero, 1.0)]
            joints.append(j)
    return fcv.Motion(max_frame=n - 1, joints=joints, layout=list(range(len(joints))))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("motlist")
    ap.add_argument("out")
    ap.add_argument("--motion", type=int, default=0)
    ap.add_argument("--model", required=True, help="the target skin or character archive (.drs[:entry], body 0)")
    ap.add_argument("--map", default="leon", choices=sorted(MAPS))
    ap.add_argument("--start", type=float, default=0.0)
    ap.add_argument("--end", type=float, default=None)
    ap.add_argument("--step", type=float, default=2.0, help="source frames per game frame (60 -> 30 per second)")
    ap.add_argument("--tolerance", type=float, default=0.004)
    ap.add_argument("--no-fingers", action="store_true")
    ap.add_argument("--check", action="store_true")
    a = ap.parse_args()
    _ver, mots = R.read_motlist(a.motlist)
    m = mots[a.motion]
    path, _, ent = a.model.partition(":")
    arc = U.Archive(Path(path).read_bytes(), ">")
    model = modelbin.parse(arc.entry(int(ent) if ent else 0))
    model.check_tree()
    body, fingers, nexts = MAPS[a.map]
    mapping = dict(body)
    if not a.no_fingers:
        mapping.update(fingers)
    mapping = {p: n for p, n in mapping.items() if p < model.n_parts}
    src = Source(m)
    missing = sorted(set(mapping.values()) - set(src.by_name))
    if missing:
        print("not in the source: %s" % ", ".join(missing))
    _r, bpos = src.pose(None)
    hip_src = bpos[src.by_name["Hip"]][1]
    hip_gc = model.parts[0].pos[1]
    scale = hip_gc / hip_src
    end = m.frames if a.end is None else a.end
    frames = list(np.arange(a.start, end + 1e-6, a.step))
    rows = retarget(src, model, mapping, nexts, frames, scale)
    order = sorted(p for p in mapping if p in src.by_name.values() or True)
    order = [p for p in sorted(mapping) if mapping[p] in src.by_name and p != 0] + ([0] if "Hip" in src.by_name else [])
    fixed = None
    if a.map == "leon":
        rows, order = split_hips(rows, order)
        fixed = {p: model.parts[p].pos for p in (10, 16, 20, 24) if p in order}
    mot = build_motion(rows, order, a.tolerance, fixed_pos=fixed)
    data = fcv.serialise(mot)
    Path(a.out).write_bytes(data)
    keys = sum(len(ax.frames) for j in mot.joints for ax in j.axes)
    print("%s: %s, frames %g..%g every %g -> %d game frames, %d joints, %d keys, %d bytes (scale %.0f mm/m)" % (
        a.out, m.name, a.start, end, a.step, len(frames), len(mot.joints), keys, len(data), scale))
    if a.check:
        # the game's own playback: per chain bone (a part and the next on its chain) the angle between its direction
        # and the source bone's (the skeletons' proportions differ, the directions must agree)
        from tools.motion import evalhost
        pl = evalhost.Player(model, fcv.parse(data), ik=False)
        names = {p: mapping[p] for p in nexts if p in mapping and nexts[p] in mapping}
        worst, errs = {}, []
        for fi in range(0, len(frames), max(1, len(frames) // 40)):
            pose = pl.frame(fi)
            target = rows[fi][2]
            for part, nm in names.items():
                nx = nexts[part]
                if part not in target or nx not in target:
                    continue
                g = np.array(pose.world[nx]) - np.array(pose.world[part])
                r = target[nx] - target[part]
                if np.linalg.norm(g) < 1e-6 or np.linalg.norm(r) < 1.0:  # a bone on its parent (the stock Spine_0)
                    continue
                ang = math.degrees(math.acos(max(-1.0, min(1.0, float(np.dot(g, r) / np.linalg.norm(g) /
                                                                       np.linalg.norm(r))))))
                worst[nm] = max(worst.get(nm, 0.0), ang)
                errs.append(ang)
        print("check (the game's own playback; bone directions against the source's): mean %.1f deg, worst %s" % (
            float(np.mean(errs)) if errs else 0.0,
            ", ".join("%s %.1f" % kv for kv in sorted(worst.items(), key=lambda kv: -kv[1])[:6])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
