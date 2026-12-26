#!/usr/bin/env python3
"""The actors' motions of a disc cutscene (.evd) made anew where they look false (DevJunior, 26.12.2026: "recrees la animación
de la iglesia de Ashley y Leon y cheques las animaciones poco realistas"). A library: a script says per cut what happens.

- Scene: the evd's packets and files; `write` puts changed .fcv files back, each at its place when it still fits, else behind
  the others; the bin table follows. Models, lights, sounds and packets stay as they are (the skins are found by the models'
  bytes: runtime/dvd.cpp re4_mod_event_bin).
- Actor: one actor's motion of a cut as every part's own turn per frame (evaluated by the game's code, tools/motion/evalhost)
  and the hips' place: time(), plant() (feet that slide stand still, two-bone reach), breathe(), look() (the head never quite
  still), reach() (a hand to a place). Hands and feet not meant to move are held where they were.
- fitted(): the turns as Hermite keys of the same format; parts that were not touched keep their bytes.
Disc and mod files never go into the repository."""
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent.parent))
from tools.motion import evalhost, fcv, modelbin  # noqa: E402

ARM = {"R": (5, 7, 8, 9, 10), "L": (11, 13, 14, 15, 16)}  # collar bone, shoulder, elbow, forearm's twist, hand
LEG = {"R": (18, 19, 20, 21), "L": (22, 23, 24, 25)}      # hip, knee, ankle, toes
I3 = np.eye(3)


def text(b):
    return b.split(b"\0")[0].decode("latin1")


class Scene:
    def __init__(self, path):
        self.d = bytearray(Path(path).read_bytes())
        self.pac, self.pac_size, self.n, self.tab = struct.unpack_from(">IIiI", self.d, 0x40)
        self.files = {}
        for k in range(self.n):
            q = self.tab + 0x40 * k
            self.files[text(self.d[q:q + 0x30])] = struct.unpack_from(">II", self.d, q + 0x30)
        self.mot, self.cam, self.new = {}, {}, {}
        o = self.pac
        while o < self.pac + self.pac_size:
            i, _fl, cut, _f, size = struct.unpack_from(">iIhhh", self.d, o)
            if size <= 0:
                break
            if i == 6:
                self.cam[cut] = text(self.d[o + 16:o + 64])
            if i == 11:
                self.mot[cut, text(self.d[o + 16:o + 28])] = text(self.d[o + 28:o + size])
            o += size

    def get(self, name):
        if name in self.new:
            return self.new[name]
        o, z = self.files[name]
        return bytes(self.d[o:o + z])

    def model(self, name):
        return modelbin.parse(self.get(name))

    def write(self, path):
        """The files packed one after the other again in their order, 32 bytes aligned as the disc has them."""
        order = sorted(self.files, key=lambda n: self.files[n][0])
        first = self.files[order[0]][0]
        out, at = bytearray(self.d[:first]), {}
        for n in order:
            b = self.get(n)
            at[n] = (len(out), len(b))
            out += b + b"\0" * (-len(b) % 32)
        for k in range(self.n):
            q = self.tab + 0x40 * k
            struct.pack_into(">II", out, q + 0x30, *at[text(self.d[q:q + 0x30])])
        Path(path).write_bytes(out)
        return len(out)


# ---- turns
def between(a, b):
    """The shortest turn from direction a to b."""
    a, b = a / np.linalg.norm(a), b / np.linalg.norm(b)
    v, c = np.cross(a, b), float(a @ b)
    if c < -0.99999:
        return axis(np.cross(a, [1.0, 0, 0] if abs(a[0]) < 0.9 else [0, 1.0, 0]), np.pi)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return I3 + k + k @ k / (1.0 + c)


def axis(v, w):
    v = np.asarray(v, float) / np.linalg.norm(v)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return I3 + np.sin(w) * k + (1.0 - np.cos(w)) * k @ k


def share(m, w):
    """The part `w` (0..1) of the turn m."""
    c = np.clip((np.trace(m) - 1.0) / 2.0, -1.0, 1.0)
    a = np.arccos(c)
    if a < 1e-6 or w <= 0.0:
        return I3
    if w >= 1.0:
        return m
    v = np.array([m[2, 1] - m[1, 2], m[0, 2] - m[2, 0], m[1, 0] - m[0, 1]])
    if np.linalg.norm(v) < 1e-9:
        return I3
    return axis(v, a * w)


def mix(a, b, w):
    return a @ share(a.T @ b, w)


def euler(m):
    """x, y, z of the game's RotMatrix (Rz Ry Rx)."""
    y = np.arcsin(np.clip(-m[2, 0], -1.0, 1.0))
    if abs(m[2, 0]) > 0.999999:
        return np.array([0.0, y, np.arctan2(-m[0, 1], m[1, 1])])
    return np.array([np.arctan2(m[2, 1], m[2, 2]), y, np.arctan2(m[1, 0], m[0, 0])])


def eulers(ms, first):
    out, was = [], np.array(first, float)
    for m in ms:
        a = euler(m)
        best = None
        for c in (a, np.array([a[0] + np.pi, np.pi - a[1], a[2] + np.pi])):
            c = c + 2 * np.pi * np.round((was - c) / (2 * np.pi))
            if best is None or np.abs(c - was).sum() < np.abs(best - was).sum():
                best = c
        out.append(best)
        was = best
    return np.array(out)


def ease(x):
    x = np.clip(x, 0.0, 1.0)
    return x * x * (3.0 - 2.0 * x)


def window(n, a, b, c, d):
    """0 to frame a, 1 from b to c, 0 from d on."""
    f = np.arange(n, dtype=float)
    return ease((f - a) / max(b - a, 1e-6)) * (1.0 - ease((f - c) / max(d - c, 1e-6)))


def smooth(x, r):
    if r <= 0:
        return x
    w = int(np.ceil(3 * r))
    k = np.exp(-0.5 * (np.arange(-w, w + 1) / r) ** 2)
    k /= k.sum()
    p = np.concatenate([np.repeat(x[:1], w, 0), x, np.repeat(x[-1:], w, 0)])
    return np.apply_along_axis(lambda v: np.convolve(v, k, "valid"), 0, p)


# ---- keys
def _track(v, tol):
    """Hermite keys (frame, value, in, out; the tangents over the piece's length, as the game's) that keep to v."""
    n = len(v)
    d = np.gradient(v) if n > 2 else np.full(n, v[-1] - v[0])
    keys = [0, n - 1]
    f = np.arange(n, dtype=float)
    while True:
        worst, at = tol, None
        for a, b in zip(keys, keys[1:]):
            h = b - a
            if h < 2:
                continue
            u = (f[a:b + 1] - a) / h
            y = ((2 * u ** 3 - 3 * u * u + 1) * v[a] + (u ** 3 - 2 * u * u + u) * d[a] * h
                 + (-2 * u ** 3 + 3 * u * u) * v[b] + (u ** 3 - u * u) * d[b] * h)
            e = np.abs(y - v[a:b + 1])
            k = int(e.argmax())
            if e[k] > worst:
                worst, at = e[k], a + k
        if at is None:
            break
        keys = sorted(keys + [at])
    out = []
    for i, k in enumerate(keys):
        hi = k - keys[i - 1] if i else 0
        ho = keys[i + 1] - k if i + 1 < len(keys) else 0
        out.append((k, v[k], d[k] * hi, d[k] * ho))
    return out


def fitted(joint, values, tol):
    """`joint` with new keys for the frames' values (n x 3)."""
    tracks = [_track(values[:, k], tol) for k in range(3)]
    big = max(abs(x) for t in tracks for key in t for x in key[1:])
    ty = 0 if joint.target() == "pos" else (5 if big < 3.27 else 0)
    axes = []
    for t in tracks:
        keys = [k[1:] if ty == 0 else tuple(int(round(x * 10000.0)) for x in k[1:]) for k in t]
        axes.append(fcv.Axis([k[0] for k in t], [tuple(k) for k in keys]))
    return fcv.Joint(joint.kind, joint.channel, ty, joint.parts_no, axes)


def edit_curve(data, joint_no, change, tol):
    """A camera file with `change` (frames x 3) added to its joint."""
    m = fcv.parse(data)
    n = m.max_frame + 1
    j = m.joints[joint_no]
    v = np.array([[curve(a, j.fcc_type, f) for a in j.axes] for f in range(n)])
    m.joints[joint_no] = fitted(j, v + change, tol)
    return fcv.serialise(m)


def curve(a, ty, f):
    fr = a.frames
    val = [fcv.to_float(fcv.FCC_FMT[ty][0], k[0]) for k in a.keys]
    if f <= fr[0]:
        return val[0]
    if f >= fr[-1]:
        return val[-1]
    i = int(np.searchsorted(fr, f, "right")) - 1
    u = (f - fr[i]) / (fr[i + 1] - fr[i])
    t = fcv.FCC_FMT[ty][1]
    if t is None:
        return val[i] + (val[i + 1] - val[i]) * u
    o, n = fcv.to_float(t, a.keys[i][2]), fcv.to_float(t, a.keys[i + 1][1])
    return ((2 * u ** 3 - 3 * u * u + 1) * val[i] + (u ** 3 - 2 * u * u + u) * o
            + (-2 * u ** 3 + 3 * u * u) * val[i + 1] + (u ** 3 - u * u) * n)


class Actor:
    def __init__(self, scene, cut, name, body):
        self.scene, self.key, self.model = scene, scene.mot[cut, name], body
        self.m = fcv.parse(scene.get(self.key))
        self.n = self.m.max_frame + 1
        self.par = [p.parent for p in body.parts]
        self.off = np.array([p.pos for p in body.parts], float)
        pl = evalhost.Player(body, self.m)
        self.L = np.zeros((self.n, body.n_parts, 3, 3))
        self.hip = np.zeros((self.n, 3))
        self.ang = None
        for f in range(self.n):
            fr = pl.frame(f)
            m = np.array(fr.l_mat).reshape(-1, 3, 4)
            self.L[f] = m[:, :, :3]
            self.hip[f] = m[0, :, 3]
            self.ang = np.array(fr.ang) if f == 0 else self.ang
            if f == 0:
                self.l_pos = m[:, :, 3].copy()
        self.L0, self.hip0 = self.L.copy(), self.hip.copy()
        self.solve()

    def solve(self, frames=None):
        if frames is None:
            self.R, self.X = np.zeros_like(self.L), np.zeros((self.n, len(self.par), 3))
        for f in range(self.n) if frames is None else frames:
            for p, q in enumerate(self.par):
                if q < 0:
                    self.R[f, p], self.X[f, p] = self.L[f, p], self.hip[f]
                else:
                    self.R[f, p] = self.R[f, q] @ self.L[f, p]
                    self.X[f, p] = self.X[f, q] + self.R[f, q] @ self.l_pos[p]

    # the part's turn in the world; everything on it goes along
    def turn(self, f, p, q):
        w = self.R[f, self.par[p]]
        self.L[f, p] = w.T @ q @ w @ self.L[f, p]

    def chain(self, f, root):
        """The parts from `root` on anew."""
        dirty = np.zeros(len(self.par), bool)
        dirty[root] = True
        for p, q in enumerate(self.par):
            if q >= 0 and (dirty[p] or dirty[q]):
                dirty[p] = True
                self.R[f, p] = self.R[f, q] @ self.L[f, p]
                self.X[f, p] = self.X[f, q] + self.R[f, q] @ self.l_pos[p]

    def limb(self, f, a, b, mid, c, at, rot):
        """Shoulder a, elbow b, hand c (or hip, knee, ankle) so that c is at `at`, turned as `rot`; the bend's side stays."""
        s, e, w = self.X[f, a].copy(), self.X[f, b].copy(), self.X[f, c].copy()
        la, lb = np.linalg.norm(e - s), np.linalg.norm(w - e)
        d = at - s
        r = min(np.linalg.norm(d), (la + lb) * 0.997)
        r = max(r, abs(la - lb) * 1.05)
        u = d / np.linalg.norm(d)
        side = (e - s) - u * ((e - s) @ u)
        if np.linalg.norm(side) < 1e-3 * la:
            side = np.cross(u, self.R[f, a][:, 1])
        side /= np.linalg.norm(side)
        x = (la * la - lb * lb + r * r) / (2 * r)
        e2 = s + u * x + side * np.sqrt(max(la * la - x * x, 0.0))
        self.turn(f, a, between(e - s, e2 - s))
        self.chain(f, a)
        self.turn(f, b, between(self.X[f, c] - self.X[f, b], s + u * r - self.X[f, b]))
        self.chain(f, b)
        self.L[f, c] = self.R[f, self.par[c]].T @ rot
        self.chain(f, c)

    def hand(self, f, side, at, rot):
        _cl, a, b, m, c = ARM[side]
        self.limb(f, a, b, m, c, at, rot)

    def foot(self, f, side, at, rot):
        a, b, c, _t = LEG[side]
        self.limb(f, a, b, None, c, at, rot)

    # ---- what a script asks for
    def time(self, frames):
        """The motion's frame shown at each frame (a warp that never goes back)."""
        lo = np.clip(np.floor(frames).astype(int), 0, self.n - 1)
        hi = np.minimum(lo + 1, self.n - 1)
        w = frames - lo
        a, h = self.L.copy(), self.hip.copy()
        for f in range(self.n):
            self.hip[f] = h[lo[f]] * (1 - w[f]) + h[hi[f]] * w[f]
            for p in range(len(self.par)):
                self.L[f, p] = mix(a[lo[f], p], a[hi[f], p], w[f]) if w[f] > 1e-4 else a[lo[f], p]
        self.solve()

    def plant(self, speed=14.0, height=45.0, least=6, soft=5, cap=70.0, floor=None):
        """A foot that is down and creeps stands still: the toes at their mean place while it does."""
        moved = 0.0
        for side, (_a, _b, an, toe) in LEG.items():
            t = self.X[:, toe].copy()
            fl = self.X[:, [21, 25], 1].min() if floor is None else floor
            v = np.r_[0.0, np.linalg.norm(np.diff(t[:, [0, 2]], axis=0), axis=1)]
            down = (t[:, 1] < fl + height) & (v < speed)
            shift = np.zeros((self.n, 3))
            f = 0
            while f < self.n:
                if not down[f]:
                    f += 1
                    continue
                g = f
                while g + 1 < self.n and down[g + 1] and np.linalg.norm(t[g + 1] - t[f]) < 2 * cap:
                    g += 1
                if g - f + 1 >= least:
                    c = np.median(t[f:g + 1, [0, 2]], axis=0)
                    k = window(self.n, f - soft, f, g, g + soft)
                    if f == 0:
                        k[:g + 1] = 1.0
                    if g == self.n - 1:
                        k[f:] = 1.0
                    for i in range(max(0, f - soft), min(self.n, g + soft + 1)):
                        j = min(max(i, f), g)
                        s = np.zeros(3)
                        s[[0, 2]] = c - t[j, [0, 2]]
                        z = np.linalg.norm(s)
                        s *= min(1.0, cap / max(z, 1e-6)) * k[i]
                        if np.linalg.norm(s) > np.linalg.norm(shift[i]):
                            shift[i] = s
                f = g + 1
            shift = smooth(shift, 1)
            for f in range(self.n):
                if np.linalg.norm(shift[f]) > 0.3:
                    self.foot(f, side, self.X[f, an] + shift[f], self.R[f, an].copy())
            moved = max(moved, float(np.linalg.norm(shift, axis=1).max()))
        return moved

    def calm(self, fast=22.0):
        """1 while the chest is nearly still, 0 when he moves quickly."""
        v = np.r_[0.0, np.linalg.norm(np.diff(self.X[:, 2], axis=0), axis=1)]
        return 1.0 - 0.75 * np.clip(smooth(v[:, None], 3)[:, 0] / fast, 0, 1)

    def breathe(self, period, depth, seed=0, weight=None, hold=("R", "L"), sway=0.0, head=0.0):
        """The chest rises, the shoulders with it, the head stays level; `sway` mm of the hips over still feet; `head` degrees
        of a slow, never repeating drift of the head. The hands in `hold` stay where they are, the feet always."""
        rng = np.random.default_rng(seed)
        t = np.arange(self.n) / 30.0
        rate = 1.0 + 0.12 * np.sin(2 * np.pi * t / 7.3 + rng.uniform(0, 6))
        ph = 2 * np.pi * np.cumsum(rate) / 30.0 / period + rng.uniform(0, 6)
        b = np.sin(ph) + 0.22 * np.sin(2 * ph + 0.7)  # in quicker than out
        w = self.calm() if weight is None else np.asarray(weight, float)
        slow = [sum(np.sin(2 * np.pi * t / p + rng.uniform(0, 6)) * a for p, a in ((5.9, 0.5), (3.7, 0.3), (2.1, 0.2)))
                for _ in range(5)]
        keep = {k: (self.X[:, v[4]].copy(), self.R[:, v[4]].copy()) for k, v in ARM.items()}
        feet = {k: (self.X[:, v[2]].copy(), self.R[:, v[2]].copy()) for k, v in LEG.items()}
        rad = np.pi / 180.0
        for f in range(self.n):
            a = depth * b[f] * w[f] * rad
            right, up = self.R[f, 2][:, 0].copy(), self.R[f, 2][:, 1].copy()
            fwd = np.cross(right, up)
            if sway:
                self.hip[f] += w[f] * (right * sway * slow[0][f] + np.cross(right, [0, 1.0, 0]) * 0.5 * sway * slow[1][f])
                self.X[f, 0] = self.hip[f]
                self.chain(f, 1)
                self.chain(f, 17)
            self.turn(f, 1, axis(right, 0.35 * a))
            self.chain(f, 1)
            self.turn(f, 2, axis(right, -a))
            self.chain(f, 2)
            self.turn(f, 5, axis(fwd, -1.5 * a))
            self.turn(f, 11, axis(fwd, 1.5 * a))
            h = head * rad * w[f]
            self.turn(f, 3, axis(right, 0.65 * a + 0.4 * h * slow[2][f]))
            self.chain(f, 2)
            q = axis(up, 0.8 * h * slow[3][f]) @ axis(right, 0.6 * h * slow[2][f]) @ axis(fwd, 0.4 * h * slow[4][f])
            self.turn(f, 4, q)
            self.chain(f, 4)
            if sway:
                for k, (x, r) in feet.items():
                    self.foot(f, k, x[f], r[f])
            for k in hold:
                self.hand(f, k, keep[k][0][f], keep[k][1][f])

    def reach(self, side, at, rot, weight, collar=0.25):
        """The hand to at[f] (turned rot[f]) as far as weight[f]; the collar bone helps a little."""
        cl, a, _b, _m, c = ARM[side]
        for f in range(self.n):
            w = weight[f]
            if w <= 0.0:
                continue
            to = self.X[f, c] * (1 - w) + at[f] * w
            r = mix(self.R[f, c], rot[f], w) if rot is not None else self.R[f, c].copy()
            self.turn(f, cl, share(between(self.X[f, c] - self.X[f, cl], to - self.X[f, cl]), collar * w))
            self.chain(f, cl)
            self.hand(f, side, to, r)

    def save(self, tol=0.0018, tol_hip=0.3):
        """The changed parts' keys into the scene; what was not touched keeps its own."""
        n = 0
        for i, j in enumerate(self.m.joints):
            p = j.parts_no
            if j.target() == "pos":
                if p == 0 and np.abs(self.hip - self.hip0).max() > 0.2:
                    self.m.joints[i] = fitted(j, self.hip, tol_hip)
                    n += 1
            elif j.target() == "rot" and np.abs(self.L[:, p] - self.L0[:, p]).max() > 4e-4:
                self.m.joints[i] = fitted(j, eulers(self.L[:, p], self.ang[p]), 0.0007 if 17 <= p <= 25 else tol)
                n += 1
        self.scene.new[self.key] = fcv.serialise(self.m)
        return n
