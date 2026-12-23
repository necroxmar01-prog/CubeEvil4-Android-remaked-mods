#!/usr/bin/env python3
"""Two bodies posed together, frame by frame, out of motions that exist and what is laid over them: the workbench of
paired_moves.py. A pose is kept in the world of the pair (Leon at 0 facing +z at the start): `hip` the hips' place, `loc` each
part's turn against its parent, for the waist (1) and the pelvis (17) against the world (the hips themselves never turn:
re_motion_retarget.split_hips). Millimetres, frames of the game (30 a second)."""
import math

import numpy as np
from scipy.spatial.transform import Rotation, Slerp

import re9_finisher_pack as P
import re_motion_retarget as RT
from re6_moves_pack import at_frame
from tools.motion import evalhost, fcv

FREE = (1, 17)
ARM = {"r": (7, 8, 10), "l": (13, 14, 16)}
LEG = {"r": (18, 19, 20), "l": (22, 23, 24)}


def smooth(t):
    t = min(1.0, max(0.0, t))
    return t * t * (3 - 2 * t)


def turn(axis, deg):
    a = np.asarray(axis, float)
    return Rotation.from_rotvec(a / np.linalg.norm(a) * math.radians(deg)).as_matrix()


def mix(a, b, w):
    if w <= 0:
        return a
    if w >= 1:
        return b
    return Slerp([0, 1], Rotation.from_matrix(np.stack([a, b])))([w]).as_matrix()[0]


class Body:
    def __init__(self, model):
        self.model, self.par = model, [p.parent for p in model.parts]
        self.at = [np.array(p.pos, float) for p in model.parts]

    def fk(self, pose):
        rot, pos = [None] * len(self.par), [None] * len(self.par)
        for p, q in enumerate(self.par):
            lr = pose["loc"].get(p, np.eye(3))
            if q < 0:
                rot[p], pos[p] = np.eye(3), np.array(pose["hip"], float)
            elif p in FREE:
                rot[p], pos[p] = lr, pos[q] + lr @ self.at[p]
            else:
                rot[p], pos[p] = rot[q] @ lr, pos[q] + rot[q] @ self.at[p]
        return rot, pos

    def sample(self, data, f, origin=(0, 0, 0), heading=0.0):
        """The pose of a motion's frame, its start frame laid at `origin`, turned `heading` (radians)."""
        m = data if isinstance(data, fcv.Motion) else fcv.parse(data)
        f = min(max(f, 0), m.max_frame)
        fr = evalhost.Player(self.model, m, ik=False).frame(f)
        place, yaw = at_frame(m, f)
        n = len(self.par)
        R = np.array(fr.mat).reshape(-1, 3, 4)[:n, :, :3]
        R = R / np.linalg.norm(R, axis=1, keepdims=True)
        H, Y = RT.rot_y(heading), RT.rot_y(yaw)
        loc = {p: (H @ Y @ R[p]) if p in FREE else R[self.par[p]].T @ R[p] for p in range(1, n)}
        # (the rig puts the waist and the pelvis off the hips along the hips' own axes: here along their own turn)
        return {"hip": np.array(origin, float) + H @ (place + Y @ np.array(fr.world[0], float)), "loc": loc}

    def moved(self, pose, R=np.eye(3), about=(0, 0, 0), by=(0, 0, 0)):
        """The whole body turned by R about a point and moved."""
        a = np.array(about, float)
        loc = dict(pose["loc"])
        for p in FREE:
            loc[p] = R @ loc[p]
        return {"hip": a + R @ (pose["hip"] - a) + np.array(by, float), "loc": loc}

    def blend(self, a, b, w, parts=None):
        loc = {p: mix(a["loc"][p], b["loc"][p], w if parts is None or p in parts else 0.0) for p in a["loc"]}
        return {"hip": a["hip"] + (b["hip"] - a["hip"]) * (w if parts is None else 0.0), "loc": loc}

    def under(self, part):
        out = {part}
        for p, q in enumerate(self.par):
            if q in out:
                out.add(p)
        return out

    def spin(self, pose, part, R):
        """A part turned by a turn of the world."""
        rot, _ = self.fk(pose)
        w = np.eye(3) if part in FREE else rot[self.par[part]]
        loc = dict(pose["loc"])
        loc[part] = w.T @ R @ w @ loc[part]
        return {"hip": pose["hip"], "loc": loc}

    def reach(self, pose, limb, target, pole=None, w=1.0, keep=True):
        """The limb's end (hand, ankle) onto `target`; the elbow or knee on its side or toward `pole`; the hand keeps its turn."""
        if w <= 0:
            return pose
        u, m, e = limb
        rot, pos = self.fk(pose)
        end = rot[e]
        goal = pos[e] + (np.array(target, float) - pos[e]) * w
        a, b = np.linalg.norm(pos[m] - pos[u]), np.linalg.norm(pos[e] - pos[m])
        v = goal - pos[u]
        d = min(np.linalg.norm(v), (a + b) * 0.985)
        d = max(d, abs(a - b) + 5.0, 0.35 * (a + b))
        v = v / np.linalg.norm(v)
        side = (pos[m] - pos[u]) if pole is None else np.array(pole, float)
        side = side - side.dot(v) * v
        if np.linalg.norm(side) < 1e-6:
            return pose
        side = side / np.linalg.norm(side)
        c = min(1.0, max(-1.0, (a * a + d * d - b * b) / (2 * a * d)))
        knee = pos[u] + v * a * c + side * a * math.sqrt(1 - c * c)
        pose = self.spin(pose, u, P.rotation_between(pos[m] - pos[u], knee - pos[u]))
        rot, pos = self.fk(pose)
        pose = self.spin(pose, m, P.rotation_between(pos[e] - pos[m], pos[u] + v * d - pos[m]))
        if keep:
            pose["loc"][e] = self.fk(pose)[0][self.par[e]].T @ end
        return pose

    def low(self, pose):
        """The height of its lowest joint over where that joint may lie (the ankle 90 over the sole, the trunk's flesh)."""
        _r, p = self.fk(pose)
        flesh = {20: 95, 24: 95, 19: 60, 23: 60, 0: 125, 1: 120, 2: 130, 4: 90, 10: 45, 16: 45, 8: 50, 14: 50}
        return min(p[k][1] - v for k, v in flesh.items())


class Take:
    """What P.Fit gives of a motion, of poses made here: rows and root for the motion's file."""

    def __init__(self, body, poses, yaw, tol=0.004, slow=9):
        """`yaw`: the heading (radians) of the root per frame; its way is the hips' own, made even over `slow` frames."""
        self.body, self.poses, self.tol = body, poses, tol
        yaw = np.asarray(yaw, float)
        hips = np.array([q["hip"] for q in poses])
        way = hips * [1, 0, 1]
        k = np.hanning(slow + 2)[1:-1]
        k /= k.sum()
        pad = np.vstack([np.repeat(way[:1], slow // 2, 0), way, np.repeat(way[-1:], slow // 2, 0)])
        soft = np.stack([np.convolve(pad[:, a], k, "valid") for a in range(3)], 1)
        edge = np.minimum(np.arange(len(way)), len(way) - 1 - np.arange(len(way))) / float(slow // 2)
        way = way + (soft - way) * np.clip(edge, 0, 1)[:, None]
        self.start, self.yaw0, rows, root = way[0], yaw[0], [], []
        back = RT.rot_y(yaw[0]).T
        for q, w, y in zip(poses, way, yaw):
            U = RT.rot_y(y).T
            loc = {p: (U @ r if p in FREE else r) for p, r in q["loc"].items()}
            # the rig's offsets of the waist and the pelvis hang on the unturned hips: the waist's place wins
            hip = U @ (q["hip"] - w + q["loc"][1] @ body.at[1]) - body.at[1]
            rows.append((loc, hip))
            d = back @ (w - way[0])
            root.append((d[0], 0.0, d[2], y - yaw[0]))
        self.rows, self.root = rows, root

    def data(self):
        order = [1, 17] + [p for p in range(2, len(self.body.par)) if p != 17]
        fixed = {p: self.body.model.parts[p].pos for p in (10, 16, 20, 24)}
        return fcv.serialise(RT.build_motion(self.rows, order, self.tol, root=self.root, fixed_pos=fixed))
