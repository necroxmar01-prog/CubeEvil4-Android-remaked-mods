#!/usr/bin/env python3
"""r101 (the village), second part: shapes. Works on the room room_village.py made; data only, no program change.

    python3 port/tools/room_village_build.py r101.das --pictures DIR --out OUT.das

Everything is laid on the room's own houses, found by their textures (after room_village.py):
- roofs: a round tile over every channel from eaves to ridge, ridge and hip caps, field stones that hold them down;
- walls: corner stones, rubble standing out of the foot of the wall, boards leaned on it (not at doors, windows, ladders);
- the watch tower without its roof: a broken crown, charred timbers, the old wheel;
- the fountain with a stepped cap and paving, charred logs and stones round the bonfire, slates on the chimneys;
- pines behind the fences and a line of hills behind them.
Collision stays as it is: what stands on the ground keeps within the reach of the walls beside it, or is flat.

DIR (the player's own pictures, not part of the repository): rock.jpg, timber.jpg, stone2.jpg."""
import argparse
import collections
import math
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..")]
import room_forest as F  # noqa: E402
import room_look as L  # noqa: E402
import room_prop as R  # noqa: E402
import room_village as V  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_head_fbx as HF  # noqa: E402
import skin_slim as SL  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
import yz2_pack as Y  # noqa: E402

UP = np.array([0.0, 1.0, 0.0])
ROOFS = {35: (30, 11, 0.835), 72: (40, 7, 1.0), 39: (28, 5, 1.0)}  # texture: tiles across, rows, how much of it is roof
WALL, CHIMNEY = 38, 67
# free numbers of the object list. What shines (mist, flames) is added to the picture; what moves has MOVES in its flags and
# its kind above (port/whole/runtime/scene_motion.cpp)
GLOW, MIST_A, MIST_B, FIRE_A, FIRE_B, LEAVES = 64, 65, 66, 67, 68, 69
MOVES, DRIFT, FLAME, FALL = 0x44560000, 0x100, 0x200, 0x300
LEAF_PERIOD = 4000.0  # mm, kFallPeriod there
DOOR = (20700.0, 3440.0)  # the church's, and which way it looks
DOOR_OUT = (-0.94, 0.0, 0.35)
TREES, TOWER, TOWER_AT = 17, 44, (18465.0, -6321.0)
BIG_TREE = 13  # the thick bare one by the fences
RIB, RIB_R = 290.0, 88.0
OPEN = (47, 53, 49, 85, 52)  # the ground people walk on


def unit(v):
    return v / max(np.linalg.norm(v), 1e-9)


class Mesh:
    def __init__(self):
        self.parts = collections.defaultdict(lambda: ([], [], []))

    def tri(self, tex, p, uv, n=None):
        p = np.asarray(p, float)
        f = np.cross(p[1] - p[0], p[2] - p[0])
        if np.linalg.norm(f) < 1.0:
            return
        f = unit(f)
        n = np.tile(f, (3, 1)) if n is None else np.asarray(n, float)
        uv = np.asarray(uv, float)
        if (n.sum(0) @ f) < 0:  # the room's triangles all wind with their normal
            p, n, uv = p[[0, 2, 1]], n[[0, 2, 1]], uv[[0, 2, 1]]
        a = self.parts[tex]
        a[0].append(p), a[1].append(n), a[2].append(uv)

    def quad(self, tex, p, uv, n=None):
        for k in ((0, 1, 2), (0, 2, 3)):
            self.tri(tex, [p[i] for i in k], [uv[i] for i in k], None if n is None else [n[i] for i in k])

    def count(self):
        return sum(len(a[0]) for a in self.parts.values())

    def half(self, side, x=3000.0):
        out = Mesh()
        for tex, a in self.parts.items():
            keep = [i for i, p in enumerate(a[0]) if (p[:, 0].mean() >= x) == (side > 0)]
            if keep:
                out.parts[tex] = tuple([b[i] for i in keep] for b in a)
        return out

    def cells(self, size, least=60):
        """The mesh in squares of the ground plan, each a model of its own: what is out of the picture or beyond the far plane is
        left out square by square, as the room's own houses are. Squares with little in them join the nearest one."""
        where = collections.Counter()
        for a in self.parts.values():
            where.update(tuple(np.floor(p.mean(0)[[0, 2]] / size).astype(int)) for p in a[0])
        big = [c for c, n in where.items() if n >= least] or [where.most_common(1)[0][0]]
        to = {c: min(big, key=lambda b: (b[0] - c[0]) ** 2 + (b[1] - c[1]) ** 2) for c in where}
        out = {c: Mesh() for c in sorted(big)}
        for tex, a in self.parts.items():
            for p, n, t in zip(*a):
                m = out[to[tuple(np.floor(p.mean(0)[[0, 2]] / size).astype(int))]].parts[tex]
                m[0].append(p), m[1].append(n), m[2].append(t)
        return [m for m in out.values() if m.count()]

    def box(self, tex, c, ax, size, rng=None, rough=0.0, tile=900.0, faces="xXyYzZ"):
        """A block: middle, three axes (rows), size; its corners moved by `rough` of the size."""
        ax, size = np.asarray(ax, float), np.asarray(size, float)
        k = np.array([[x, y, z] for x in (-.5, .5) for y in (-.5, .5) for z in (-.5, .5)])
        if rough:
            k = k + rng.uniform(-rough, rough, k.shape) * np.minimum(1, size.min() / size)
        q = np.asarray(c, float) + (k * size) @ ax
        o = rng.random(2) if rng is not None else np.zeros(2)
        side = {"x": ((0, 1, 3, 2), -ax[0], (2, 1)), "X": ((4, 5, 7, 6), ax[0], (2, 1)),
                "y": ((0, 1, 5, 4), -ax[1], (2, 0)), "Y": ((2, 3, 7, 6), ax[1], (2, 0)),
                "z": ((0, 2, 6, 4), -ax[2], (1, 0)), "Z": ((1, 3, 7, 5), ax[2], (1, 0))}
        for f in faces:
            idx, out, (a, b) = side[f]
            uv = [(o[0] + (k[i][a] + .5) * size[a] / tile, o[1] + (k[i][b] + .5) * size[b] / tile) for i in idx]
            if f in "zZ":
                uv = [(v, u) for u, v in uv]
            p = [q[i] for i in idx]
            nn = unit(np.cross(p[1] - p[0], p[2] - p[0]))
            nn = nn if nn @ out > 0 else -nn
            self.quad(tex, p, uv, [nn] * 4)

    def lump(self, tex, c, size, rng, flat=0.7, tile=700.0):
        """A field stone: an octahedron cut once more, its points pushed about."""
        v = [np.array(x, float) for x in ((1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0), (0, 0, 1), (0, 0, -1))]
        t = [(0, 2, 4), (4, 2, 1), (1, 2, 5), (5, 2, 0), (0, 4, 3), (4, 1, 3), (1, 5, 3), (5, 0, 3)]
        mid, out = {}, []

        def m(a, b):
            key = (min(a, b), max(a, b))
            if key not in mid:
                mid[key] = len(v)
                v.append(unit(v[a] + v[b]))
            return mid[key]
        for a, b, d in t[:4]:
            x, y, z = m(a, b), m(b, d), m(a, d)
            out += [(a, x, z), (x, b, y), (z, y, d), (x, y, z)]
        for a, b, d in t[4:]:  # the lower half stays plain: mostly unseen
            x = m(a, b)
            out += [(a, x, d), (x, b, d)]
        yaw = rng.uniform(0, 6.28)
        r = np.array([[math.cos(yaw), 0, math.sin(yaw)], [0, 1, 0], [-math.sin(yaw), 0, math.cos(yaw)]])
        s = np.array([size, size * flat, size * rng.uniform(0.6, 0.9)]) / 2
        w = np.array([x * rng.uniform(0.78, 1.12) for x in v]) * s @ r
        n = np.array([unit(x / (s @ np.abs(r) + 1)) for x in w])
        o = rng.random(2)
        # one picture laid through it and one normal a corner: neighbours share their corners (room_strips.py)
        uv = np.stack([w[:, 0] + 0.6 * w[:, 2], w[:, 1] - 0.5 * w[:, 2]], -1) / tile + o
        for f in out:
            self.tri(tex, w[list(f)] + c, uv[list(f)], n[list(f)])

    def pole(self, tex, a, b, ra, rb, rng, sides=5, tile=600.0):
        a, b = np.asarray(a, float), np.asarray(b, float)
        d = unit(b - a)
        x = unit(np.cross(d, UP if abs(d[1]) < 0.9 else np.array([1.0, 0, 0])))
        y = np.cross(d, x)
        ang = np.arange(sides + 1) * 2 * math.pi / sides + rng.uniform(0, 1)
        rim = np.cos(ang)[:, None] * x + np.sin(ang)[:, None] * y
        o, ln = rng.random(), np.linalg.norm(b - a) / tile
        for i in range(sides):
            p = [a + rim[i] * ra, a + rim[i + 1] * ra, b + rim[i + 1] * rb, b + rim[i] * rb]
            u0, u1 = o + i * 0.2, o + (i + 1) * 0.2
            self.quad(tex, p, [(u0, 0), (u1, 0), (u1, ln), (u0, ln)], [rim[i], rim[i + 1], rim[i + 1], rim[i]])
        for c, r, n in ((a, ra, -d), (b, rb, d)):
            for i in range(1, sides - 1):
                self.tri(tex, [c + rim[j] * r for j in (0, i, i + 1)], [(rim[j] @ x * .1, rim[j] @ y * .1) for j in (0, i, i + 1)], [n] * 3)

    def blob(self, template, heads, origin, scale):
        """One rigid scenery BIN (as room_prop.bin_model), a part for each texture."""
        P, N, T, groups, k = [], [], [], [], 0
        for tex, (p, n, t) in sorted(self.parts.items()):
            m = 3 * len(p)
            P.append((np.concatenate(p) - origin) / scale), N.append(np.concatenate(n))
            t = np.array(t)
            t = t - np.floor(t.min(1, keepdims=True)) if tex not in heads else t  # (a repeat more or less is the same)
            T.append(t.reshape(-1, 2))
            i = np.arange(k, k + m).reshape(-1, 3)
            groups.append((heads.get(tex, plain(tex)), np.stack([i, i, i], -1)))
            k += m
        P, N, T = np.concatenate(P), np.concatenate(N), np.concatenate(T)
        T[:, 1] = 1.0 - T[:, 1]
        t = bytearray(template)
        # (the form with 1/256 steps and a sign: these textures repeat)
        struct.pack_into(">I", t, 0x20, struct.unpack_from(">I", t, 0x20)[0] | 0x80000000)
        t[0x28] = max(0, min(8, int(math.floor(math.log2(32000.0 / np.abs(P).max())))))
        return bytes(HF.build_model(bytes(t), P, N, T, groups))


def plain(tex):
    h = bytearray(0x18)
    h[0x0C:0x10] = bytes([tex, 255, 255, 255])
    return bytes(h)


def cut_out(tex, mask, least=0x58):
    h = bytearray(0x18)
    h[0x0B] = 4
    h[0x0C:0x10] = bytes([tex, 255, mask, 255])
    h[0x13], h[0x14] = 255, least
    return bytes(h)


# ---- the room's own surfaces ----

def surfaces(smd):
    """[(model, texture, triangles in the room)] of every placed object."""
    out = []
    for w in smd.works:
        f = struct.unpack_from(">9f", w)
        if w[0x24] >= len(smd.bins):
            continue
        m = F.turn(f[3:6]) * np.array(f[6:9])
        for tex, t in F.model_tris(smd.bins[w[0x24]]):
            out.append((w[0x24], tex, t @ m.T + np.array(f[:3])))
    return out


def planes(tris, angle=0.985, off=35.0):
    """Touching triangles in one plane: [(normal, triangles)]."""
    n = np.cross(tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0])
    a = np.linalg.norm(n, axis=1)
    keep = a > 2000
    tris, n = tris[keep], n[keep] / a[keep][:, None]
    key = lambda p: tuple((p / 25).round().astype(int))  # noqa: E731
    at = collections.defaultdict(list)
    for i, t in enumerate(tris):
        for p in t:
            at[key(p)].append(i)
    seen, out = np.zeros(len(tris), bool), []
    for i in range(len(tris)):
        if seen[i]:
            continue
        seen[i], todo, got = True, [i], []
        while todo:
            j = todo.pop()
            got.append(j)
            for p in tris[j]:
                for k in at[key(p)]:
                    if not seen[k] and n[k] @ n[i] > angle and np.abs((tris[k] - tris[i][0]) @ n[i]).max() < off:
                        seen[k] = True
                        todo.append(k)
        out.append((unit(n[got].sum(0)), tris[got]))
    return out


def spans(tris, at, along, across, t):
    """Where the line `across` = t runs through the triangles, as (from, to) in `along`, joined."""
    q = np.stack([(tris - at) @ across, (tris - at) @ along], -1)
    got = []
    for a in q:
        s = []
        for i in range(3):
            (x0, y0), (x1, y1) = a[i], a[(i + 1) % 3]
            if (x0 - t) * (x1 - t) < 0:
                s.append(y0 + (y1 - y0) * (t - x0) / (x1 - x0))
        if len(s) == 2:
            got.append((min(s), max(s)))
    out = []
    for a, b in sorted(got):
        if out and a <= out[-1][1] + 60:
            out[-1][1] = max(out[-1][1], b)
        else:
            out.append([a, b])
    return out


def edges(tris):
    """The outline: edges of one triangle only."""
    c = collections.Counter()
    where = {}
    for t in tris:
        for i in range(3):
            k = [tuple((p / 25).round().astype(int)) for p in (t[i], t[(i + 1) % 3])]
            if k[0] != k[1]:
                key = tuple(sorted(k))
                c[key] += 1
                where[key] = (t[i], t[(i + 1) % 3], t.mean(0))
    return {k: where[k] for k, n in c.items() if n == 1}


# ---- the pieces ----

def roofs(mesh, room, rock, rng):
    patches = []
    for model in sorted({m for m, *_ in room}):
        for tex in ROOFS:
            t = [t for m, x, t in room if m == model and x == tex]
            if t and not (model == TOWER and tex == 72):
                got = [(tex, n, p) for n, p in planes(np.concatenate(t)) if n[1] > 0.30]
                if len(got) > 60:  # the disc modelled this roof's waves itself
                    print("  model %d has its own waves (%d faces)" % (model, len(got)))
                    continue
                patches += got
    hips = collections.defaultdict(list)
    for tex, n, p in patches:
        cols, rows, part = ROOFS[tex]
        down = unit(-UP + n * n[1])
        side = np.cross(down, n)
        at = p[0, 0]
        w = (p - at) @ side
        for t in np.arange(w.min() + RIB * 0.5, w.max(), RIB):
            for a, b in spans(p, at, down, side, t + rng.uniform(-9, 9)):
                if b - a < 260:
                    continue
                b += rng.uniform(25, 75)
                a -= 20
                k = rng.integers(cols)
                drop = rng.uniform(-4, 4)
                rim = [(-1.0, -0.12), (-0.55, 0.80), (0.55, 0.80), (1.0, -0.12)]
                v0 = rng.random() * part if part == 1.0 else part * 0.98
                rowlen = 355.0
                n_rows = (b - a) / rowlen
                if part != 1.0:  # that picture does not repeat downwards: cut into runs of its roof part
                    cuts = np.linspace(a, b, max(1, math.ceil(n_rows / (rows * part - 0.2))) + 1)
                else:
                    cuts = np.array([a, b])
                for c0, c1 in zip(cuts, cuts[1:]):
                    v1 = v0 if part != 1.0 else v0 + (c1 - a) / rowlen / rows
                    v2 = v1 - (c1 - c0) / rowlen / rows
                    for (x0, y0), (x1, y1) in zip(rim, rim[1:]):
                        u0, u1 = (k + 0.5 + 0.30 * x0) / cols, (k + 0.5 + 0.30 * x1) / cols
                        q = [at + side * (t + x * RIB_R) + n * (y * RIB_R + drop) + down * d for x, y, d in
                             ((x0, y0, c0), (x1, y1, c0), (x1, y1, c1), (x0, y0, c1))]
                        nn = [unit(side * x + n * max(y, 0.15)) for x, y in ((x0, y0), (x1, y1), (x1, y1), (x0, y0))]
                        mesh.quad(tex, q, [(u0, v2), (u1, v2), (u1, v1), (u0, v1)], nn)
                q = [at + side * (t + x * RIB_R) + n * (y * RIB_R + drop) + down * b for x, y in rim]
                mesh.quad(tex, q, [((k + 0.5) / cols, 0.03)] * 4, [down] * 4)  # the dark mouth at the eaves
        # stones along the eaves and here and there
        for t in np.arange(w.min() + 500, w.max() - 300, 1350):
            for a, b in spans(p, at, down, side, t + rng.uniform(-300, 300)):
                if b - a < 900 or rng.random() > 0.62:
                    continue
                d = b - rng.uniform(250, 480) if rng.random() < 0.7 else rng.uniform(a + 300, b - 300)
                s = rng.uniform(190, 330)
                mesh.lump(rock, at + side * t + down * d + n * (RIB_R * 0.75 + s * 0.22), s, rng, 0.62)
        for key, (a, b, c) in edges(p).items():
            mid = (a + b) / 2
            o = mid - c
            o = unit(o - n * (o @ n))
            o = unit(np.cross(n, unit(b - a))) * (1 if np.cross(n, unit(b - a)) @ o > 0 else -1)
            if o @ down < 0.55:
                hips[key].append((tex, a, b, n, o))
    done = 0
    for key, e in hips.items():
        a, b = e[0][1], e[0][2]
        ln = np.linalg.norm(b - a)
        if ln < 350:
            continue
        if len(e) == 2:
            up = unit(e[0][3] + e[1][3])
        elif e[0][4] @ UP > 0.25 and abs(unit(b - a)[1]) < 0.15:
            up = unit(e[0][3] + UP)  # a ridge whose other side is another model or plane
            over = (a + b) / 2 + unit(e[0][4] * [1, 0, 1]) * 260
            if any(covered(p, UP, over) and (over - p[0, 0]) @ q / q[1] < 700 and p[:, :, 1].max() > max(a[1], b[1]) + 200
                   for _, q, p in patches):
                continue  # only a bend: the roof goes on above it
        else:
            continue
        if len(e) == 2 and unit(e[0][3] * [1, 0, 1]) @ unit(e[1][3] * [1, 0, 1]) > 0.75:  # a bend within one slope
            continue
        tex = e[0][0]
        cols, rows, part = ROOFS[tex]
        d = unit(b - a)
        s = unit(np.cross(d, up))
        n = max(1, round(ln / 420))
        for i in range(n):  # caps laid one over the next
            p0, p1 = a + d * (ln * i / n - 20), a + d * (ln * (i + 1) / n + 30)
            r0, r1 = 118.0, 104.0
            k, v0 = rng.integers(cols), rng.integers(1, max(2, int(rows * part) - 1)) / rows
            ang = [math.pi * j / 4 for j in range(5)]
            for x, y in zip(ang, ang[1:]):
                dirs = [s * math.cos(z) + up * (math.sin(z) - 0.15) for z in (x, y)]
                u = [(k + 0.5 - 0.30 * math.cos(z)) / cols for z in (x, y)]
                mesh.quad(tex, [p0 + dirs[0] * r0, p0 + dirs[1] * r0, p1 + dirs[1] * r1, p1 + dirs[0] * r1],
                          [(u[0], v0 + 0.9 / rows), (u[1], v0 + 0.9 / rows), (u[1], v0), (u[0], v0)],
                          [unit(dirs[0]), unit(dirs[1]), unit(dirs[1]), unit(dirs[0])])
            done += 1
    print("  roofs: %d faces, %d caps" % (len(patches), done))
    return patches


def covered(tris, n, p):
    """Whether the point lies on one of the triangles (seen along n)."""
    e = [np.cross(tris[:, (i + 1) % 3] - tris[:, i], p - tris[:, i]) @ n for i in range(3)]
    return bool(((np.minimum(np.minimum(*e[:2]), e[2]) >= 0) | (np.maximum(np.maximum(*e[:2]), e[2]) <= 0)).any())


def walls(mesh, room, ground, keep_off, rock, timber, corner, rng):
    faces = []
    for model in sorted({m for m, x, _ in room if x == WALL}):
        t = np.concatenate([t for m, x, t in room if m == model and x == WALL])
        faces += [(model, n, p) for n, p in planes(t) if abs(n[1]) < 0.2]
    upright = collections.defaultdict(list)
    for model, n, p in faces:
        for key, (a, b, c) in edges(p).items():
            if a[1] > b[1]:
                a, b = b, a
            if b[1] - a[1] > 500 and np.hypot(*(b - a)[[0, 2]]) < 0.2 * (b[1] - a[1]):
                upright[(model, round(a[0] / 90), round(a[2] / 90))].append((a, b, n, c))
    corners = stones = boards = 0
    done = []
    for e in upright.values():
        for i in range(len(e)):
            for j in range(i + 1, len(e)):
                (a, b, n0, c0), (a1, b1, n1, _) = e[i], e[j]
                if abs(n0 @ n1) > 0.45 or np.linalg.norm(a1 - a) > 90:
                    continue
                flat = lambda v: unit(v * [1, 0, 1])  # noqa: E731
                in0 = flat(c0 - a)          # along the first wall, into it
                if in0 @ n1 > 0:            # an inner corner
                    continue
                m0, m1 = flat(n0), flat(n1)
                lo, hi = min(a[1], a1[1]), min(b[1], b1[1])
                if any(np.hypot(*(q - a)[[0, 2]]) < 200 and lo < z1 and hi > z0 for q, z0, z1 in done):
                    continue
                done.append((a, lo, hi))
                y, k = lo - 40, int(rng.integers(2))
                while y < hi - 120:
                    h = min(rng.uniform(230, 340), hi - y)
                    long, short = rng.uniform(400, 560), rng.uniform(230, 300)
                    l0, l1 = (long, short) if k else (short, long)
                    foot = a + (b - a) * np.clip((y - a[1]) / (b[1] - a[1]), 0, 1)
                    out = rng.uniform(28, 48)
                    # one block round the corner: l0 along the first wall, l1 along the second
                    c = foot * [1, 0, 1] + UP * (y + h / 2) - m1 * (l0 / 2 - out) - m0 * (l1 / 2 - out)
                    mesh.box(corner, c, [m1, UP, np.cross(m1, UP)], [l0, h - 14, l1], rng, 0.045, 1500.0)
                    y, k = y + h, 1 - k
                    corners += 1
    for model, n, p in faces:
        n = unit(n * [1, 0, 1])
        side = np.cross(UP, n)
        at = p[0, 0]
        w = (p - at) @ side
        x = w.min() + 350
        while x < w.max() - 350:
            q = at + side * x
            q = q - n * ((q - p.reshape(-1, 3)[np.abs((p.reshape(-1, 3) - at) @ side - x).argmin()]) @ n)
            y = ground(q[0] + n[0] * 250, q[2] + n[2] * 250, p[:, :, 1].min())
            step = rng.uniform(420, 800)
            if y is None:
                x += step
                continue
            on = lambda dx, dy: covered(p, n, q + side * dx + UP * (y + dy - q[1]))  # noqa: E731
            if on(0, 350) and on(-250, 350) and on(250, 350) and y > p[:, :, 1].min() - 900:
                s = rng.uniform(300, 560)
                foot = q * [1, 0, 1] + UP * y
                mesh.lump(rock, foot + n * rng.uniform(-60, 40) + UP * s * 0.16, s, rng, 0.75, 1100.0)
                stones += 1
                free = all(on(dx, dy) for dx in (-900, -450, 0, 450, 900) for dy in (300, 1000, 1700, 2150))
                clear = np.hypot(*(keep_off[:, [0, 2]] - (foot + n * 300)[[0, 2]]).T).min() > 1900
                if free and clear and rng.random() < 0.6:
                    count, dx = int(rng.integers(3, 7)), rng.uniform(-650, -350)
                    for _ in range(count):
                        ln, wide = rng.uniform(1700, 2700), rng.uniform(110, 190)
                        base, tilt = rng.uniform(170, 330), rng.uniform(-0.16, 0.16)
                        low = foot + side * dx + n * base + UP * 10
                        top_y = math.sqrt(ln ** 2 - (base - 40) ** 2) * math.cos(tilt)
                        top = foot + side * (dx + math.sin(tilt) * ln) + n * 45 + UP * top_y
                        d = unit(top - low)
                        a0 = unit(side - d * (side @ d))
                        mesh.box(timber, (low + top) / 2, [a0, d, np.cross(a0, d)], [wide, ln, 32], rng, 0.10, 1100.0)
                        dx += wide + rng.uniform(20, 160)
                        boards += 1
                    step = rng.uniform(3200, 5200)
            x += step
    print("  walls: %d faces, %d corner stones, %d rubble stones, %d boards" % (len(faces), corners, stones, boards))


def tower(mesh, stone, timber, rng):
    """The broken crown on the tower's walls (their top at 11.6 m) in place of the roof."""
    c = np.array([TOWER_AT[0], 0, TOWER_AT[1]])
    x = unit(np.array([21720.0 - 17090, 0, -7740.0 + 10040]))
    z = np.array([-x[2], 0, x[0]])
    half, thick, top = 2090.0, 430.0, 11590.0
    # heights along the four walls, highest at two neighbouring corners
    rise = {(-1, 1): 2900.0, (1, 1): 3700.0, (1, -1): 1500.0, (-1, -1): 700.0}
    for a, b in (((-1, 1), (1, 1)), ((1, 1), (1, -1)), ((1, -1), (-1, -1)), ((-1, -1), (-1, 1))):
        p, q = (c + (x * k[0] + z * k[1]) * half for k in (a, b))
        d, ln = unit(q - p), np.linalg.norm(q - p)
        out = np.cross(d, UP)
        out = out if out @ (p + q - 2 * c) > 0 else -out
        row = 0
        while row < 14:
            y = top + row * 285.0
            s = -thick / 2 - (row % 2) * 170.0
            while s < ln - 60:
                w = rng.uniform(380, 620)
                m = np.clip((s + w / 2) / ln, 0, 1)
                # low in the middle: the wall has fallen between its corners
                h = rise[a] * max(0, 1 - m * 1.9) ** 0.8 + rise[b] * max(0, 1 - (1 - m) * 1.9) ** 0.8
                if y - top + 140 < h + 260 + rng.uniform(-420, 320):
                    mesh.box(stone, p + d * (s + w / 2) + UP * (y + 140), [d, UP, np.cross(d, UP)], [w - 12, 275, thick], rng, 0.05, 1500.0)
                s += w
            row += 1
    # what is left of the belfry's timber
    at = lambda i, j, y: c + x * i + z * j + UP * y  # noqa: E731
    beams = [((-1500, 1800, top + 200), (1700, 1900, top + 2700), 120), ((1850, 1700, top), (1500, 1500, top + 4500), 125),
             ((-1700, 1700, top), (-1500, 1400, top + 3500), 115), ((-1700, 1450, top + 2600), (1800, 1550, top + 3000), 105),
             ((1800, -1600, top), (1450, 1500, top + 3300), 110), ((1700, -1700, top - 100), (1500, -1450, top + 2150), 115),
             ((-1500, 1350, top + 3300), (900, 1500, top + 4100), 90), ((-300, 1700, top + 100), (-650, 1500, top + 3000), 90)]
    for a, b, r in beams:
        a, b = at(*a), at(*b)
        d = unit(b - a)
        s = unit(np.cross(d, UP + x * 0.1))
        mesh.box(timber, (a + b) / 2, [s, d, np.cross(s, d)], [r * 1.7, np.linalg.norm(b - a), r * 1.7], rng, 0.08, 1100.0)
    hub, r = at(350, 1480, top + 1900), 950.0
    rim = [hub + (x * math.cos(t) + UP * math.sin(t)) * r for t in np.arange(10) * 2 * math.pi / 10]
    for i in range(10):
        if i not in (2, 7):  # broken
            mesh.pole(timber, rim[i], rim[(i + 1) % 10], 62, 62, rng, 4)
        if i % 2 == 0:
            mesh.pole(timber, hub, rim[i], 48, 40, rng, 4)
    mesh.pole(timber, hub - z * 260, hub + z * 260, 120, 120, rng, 6)


def square(mesh, ground, stone, rock, timber, coal, rng):
    """Fountain and bonfire."""
    fx = unit(np.array([-9863.0 + 10048, 0, 627.0 - 39]))
    fz = np.array([-fx[2], 0, fx[0]])
    for k, (size, h) in enumerate(((760, 110), (560, 130), (360, 150), (200, 170))):
        y = 1690 + sum((110, 130, 150, 170)[:k])
        mesh.box(stone, np.array([-9661.0, y + h / 2, 240.0]), [fx, UP, fz], [size, h, size], rng, 0.03, 1300.0)
    mid, count = np.array([-8080.0, 0, -350.0]), 0
    for i in range(-8, 9):
        for j in range(-6, 7):
            p = mid + fz * (i * 430 + (j % 2) * 190) + fx * j * 400 + np.array([rng.uniform(-30, 30), 0, rng.uniform(-30, 30)])
            r = p - mid
            u, w = abs(r @ fz), abs(r @ fx)
            if (u < 1950 and w < 900) or math.hypot(u / 3500, w / 2350) > rng.uniform(0.82, 1.0):
                continue
            y = ground(p[0], p[2], 0)
            if y is None or y > 250:
                continue
            t = rng.uniform(-0.12, 0.12)
            a = fz * math.cos(t) + fx * math.sin(t)
            mesh.box(stone, p + UP * (y - 12), [a, UP, np.cross(a, UP)], [rng.uniform(330, 410), 74, rng.uniform(300, 370)], rng, 0.07, 1500.0, "xXYzZ")
            count += 1
    fire = np.array([-2500.0, 0, 3000.0])
    for i in range(24):
        t = i / 24 * 2 * math.pi + rng.uniform(-0.1, 0.1)
        d = np.array([math.cos(t), 0, math.sin(t)])
        r = rng.uniform(1950, 2350)
        s = rng.uniform(230, 460)
        p = fire + d * r
        mesh.lump(rock, p + UP * ((ground(p[0], p[2], 0) or 0) + s * 0.12), s, rng, 0.6, 900.0)
    for i in range(20):
        t = rng.uniform(0, 2 * math.pi)
        d = np.array([math.cos(t), 0, math.sin(t)])
        e = np.array([-d[2], 0, d[0]])
        far, near = rng.uniform(1500, 2100), rng.uniform(150, 700)
        a = fire + d * far + e * rng.uniform(-250, 250) + UP * rng.uniform(150, 300)
        b = fire + d * near + e * rng.uniform(-450, 450) + UP * rng.uniform(1050, 1500)
        mesh.pole(coal if rng.random() < 0.7 else timber, a, b, rng.uniform(55, 95), rng.uniform(35, 65), rng, 5)
    print("  square: %d paving stones" % count)


def chimneys(mesh, room, slate, stone, rng):
    q = np.concatenate([t.reshape(-1, 3) for m, x, t in room if x == CHIMNEY])
    q = q[q[:, 1] > 5700]
    while len(q):
        near = np.hypot(*(q - q[0])[:, [0, 2]].T) < 1500
        t, q = q[near], q[~near]
        top = t[:, 1].max()
        t = t[t[:, 1] > top - 200]
        c = (t.min(0) + t.max(0)) / 2
        flat = (t - c)[:, [0, 2]]
        ax = np.linalg.svd(flat, full_matrices=False)[2]
        a = np.array([ax[0][0], 0, ax[0][1]])
        b = np.cross(a, UP)
        sa, sb = np.abs((t - c) @ a).max() * 0.80, np.abs((t - c) @ b).max() * 0.80
        c[1] = top
        for i in (-1, 1):
            for j in (-1, 1):
                mesh.box(stone, c + a * i * sa * 0.72 + b * j * sb * 0.72 + UP * 95, [a, UP, np.cross(a, UP)], [150, 210, 150], rng, 0.10, 1500.0)
        mesh.box(slate, c + UP * 215, [a, UP, np.cross(a, UP)], [2 * sa + 260, 60, 2 * sb + 260], rng, 0.06, 1500.0)
        mesh.lump(stone, c + UP * 300 + a * rng.uniform(-80, 80), 250, rng, 0.6)


def pines(mesh, room, ground, tex, rng, count=125):
    walk = np.concatenate([t.mean(1) for m, x, t in room if x in OPEN or x in ROOFS])[:, [0, 2]]
    fine = np.concatenate([t.reshape(-1, 3) for m, x, t in room if x in OPEN])[:, [0, 2]]
    walk = np.concatenate([walk, fine])
    got, tries = [], 0
    while len(got) < count and tries < 30000:
        tries += 1
        r, t = rng.uniform(26000, 66000), rng.uniform(0, 2 * math.pi)
        p = np.array([-3000 + r * math.cos(t) * 1.18, r * math.sin(t) * 0.86])
        if np.hypot(*(walk - p).T).min() < 8500 or any(np.hypot(*(p - g[:2])) < 3300 for g in got):
            continue
        y = ground(p[0], p[1])
        if y is None:
            continue
        got.append((p[0], p[1], y))
        h = rng.uniform(8500, 19000)
        w = h * rng.uniform(0.52, 0.66)
        yaw, u = rng.uniform(0, 3.14), int(rng.integers(2)) * 0.5
        lean = np.array([rng.uniform(-0.03, 0.03), 1, rng.uniform(-0.03, 0.03)])
        foot = np.array([p[0], y - 250, p[1]])
        for k in range(3):
            s = np.array([math.cos(yaw + k * math.pi / 3), 0, math.sin(yaw + k * math.pi / 3)])
            q = [foot - s * w / 2, foot + s * w / 2, foot + s * w / 2 + lean * h, foot - s * w / 2 + lean * h]
            uv = [(u, 1), (u + 0.5, 1), (u + 0.5, 0), (u, 0)]
            f = np.cross(s, UP)
            for side in (1, -1):
                n = [unit(f * side * 0.55 + s * e * 0.5 + UP * g) for e, g in ((-1, .15), (1, .15), (1, .7), (-1, .7))]
                for i in ((0, 1, 2), (0, 2, 3)):
                    mesh.tri(tex, [q[j] for j in i], [uv[j] for j in i], [n[j] for j in i])
    print("  %d pines" % len(got))


def hides(p, w, keep_off, what):
    """A plant `w` wide at `p` that would stand before a crate, an item, a door or a ladder (DevJunior, 24.12.2026: "le puedes
    quitar al mapa este arbusto en específico? Tapa la caja"): left out, after its random numbers, so that no other one moves."""
    d = np.hypot(*(keep_off[:, [0, 2]] - p).T)
    if d.min() > max(w / 2 + 900, 6000):  # (room to see it and to walk up to it)
        return False
    q = keep_off[d.argmin()]
    print("    left out: a %s %.1f m wide at (%.0f, %.0f), %.1f m from (%.0f, %.0f)" % (what, w / 1000, *p, d.min() / 1000, q[0], q[2]))
    return True


def bushes(mesh, room, ground, tex, keep_off, rng, houses, count=300):
    """Autumn undergrowth behind the fences: two crossed cards each."""
    way = np.concatenate([t.reshape(-1, 3) for _, x, t in room if x in OPEN or x in ROOFS])[:, [0, 2]]
    got = tries = small = out = 0
    while got < count and tries < 30000:
        tries += 1
        p = way[rng.integers(len(way))] + rng.uniform(-12000, 12000, 2)
        if not 3000 < np.hypot(*(way - p).T).min() < 9500:
            continue
        y = ground(p[0], p[1])
        if y is None:
            continue
        got += 1
        h = rng.uniform(1900, 4600)
        w, yaw, u = h * rng.uniform(1.0, 1.5), rng.uniform(0, 3.14), int(rng.integers(2)) * 0.5
        if hides(p, w, keep_off, "bush"):
            continue
        # its leaves stay out of the houses: as wide as there is room to the next wall, or none
        room_for = 2 * (houses.near(p) - 200)
        if houses.indoors(p, y) or room_for < 1300:
            out += 1
            continue
        if w > room_for:
            small += 1
            w, h = room_for, h * max(room_for / w, 0.6)
        if houses.reaches_in(p, y, w):
            out += 1
            continue
        foot = np.array([p[0], y - 120, p[1]])
        for k in range(2):
            s = np.array([math.cos(yaw + k * 1.57), 0, math.sin(yaw + k * 1.57)])
            q = [foot - s * w / 2, foot + s * w / 2, foot + s * w / 2 + UP * h, foot - s * w / 2 + UP * h]
            uv = [(u, 1), (u + 0.5, 1), (u + 0.5, 0), (u, 0)]
            f = np.cross(s, UP)
            for side in (1, -1):
                n = [unit(f * side * 0.5 + UP * g) for g in (0.2, 0.2, 0.9, 0.9)]
                for i in ((0, 1, 2), (0, 2, 3)):
                    mesh.tri(tex, [q[j] for j in i], [uv[j] for j in i], [n[j] for j in i])
    print("  %d bushes, %d left out and %d made smaller at the houses" % (got - out, out, small))


def hills(mesh, tex, rng):
    """A ridge just inside the sky, higher than the trees before it."""
    n = 72
    t = np.arange(n + 1) * 2 * math.pi / n
    h = sum(a * np.sin(t * k + rng.uniform(0, 6.28)) for k, a in ((2, 4200), (3, 3600), (5, 2600), (9, 1500), (17, 900), (29, 500)))
    h = np.clip(19500 + h, 11000, 31000)
    at = lambda i, k, y: np.array([-6600 + 91200 * k * math.cos(t[i]), y, -1100 + 68700 * k * math.sin(t[i])])  # noqa: E731
    for i in range(n):
        for (k0, f0), (k1, f1) in (((0.90, -0.1), (0.925, 0.62)), ((0.925, 0.62), (0.955, 1.0))):
            q = [at(i, k0, h[i] * f0), at(i + 1, k0, h[(i + 1) % n] * f0), at(i + 1, k1, h[(i + 1) % n] * f1), at(i, k1, h[i] * f1)]
            uv = [(i * 0.45, 1.6 * (1 - f0)), (i * 0.45 + 0.45, 1.6 * (1 - f0)), (i * 0.45 + 0.45, 1.6 * (1 - f1)), (i * 0.45, 1.6 * (1 - f1))]
            c = np.array([-6600.0, 14000.0, -1100.0])
            mesh.quad(tex, q, uv, [unit(c - p) for p in q])


def cards(mesh, tex, foot, w, h, u, wide, count, rng, up=0.4):
    """`count` upright cards crossed at `foot`, seen from both sides; `u`, `wide`: their part of the picture."""
    yaw = rng.uniform(0, 3.14)
    for k in range(count):
        t = yaw + k * math.pi / count
        s = np.array([math.cos(t), 0, math.sin(t)])
        q = [foot - s * w / 2, foot + s * w / 2, foot + s * w / 2 + UP * h, foot - s * w / 2 + UP * h]
        uv = [(u, 1), (u + wide, 1), (u + wide, 0), (u, 0)]
        f = np.cross(s, UP)
        for side in (1, -1):
            n = [unit(f * side * 0.5 + UP * g) for g in (up, up, up + 0.5, up + 0.5)]
            for i in ((0, 1, 2), (0, 2, 3)):
                mesh.tri(tex, [q[j] for j in i], [uv[j] for j in i], [n[j] for j in i])


COVERS = (72, 35, 39, 27, 26, 28, 29, 34, 61, 64, 66, 71)  # what lies over the houses, barns and sheds


class Houses:
    """Where a roof is overhead, and how far the next house is (DevJunior, 25.12.2026, pictures 131154 and 131152: "hay que quitar
    hojas de una casa clave del juego", "en las casas techadas hay un tema de hojas": a tree's crown stood in two sheds and
    their roofs, falling leaves went through the ceilings into the rooms)."""
    def __init__(self, room):
        self.roof, points = [], []
        for m, x, t in room:
            if m == TREES or x not in COVERS + (WALL,):
                continue
            n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
            a = np.linalg.norm(n, axis=1)
            for q, k, big in zip(t, n, a):
                if big < 1:
                    continue
                if x in COVERS and abs(k[1]) / big > 0.3 and q[:, 1].mean() > 1700:
                    self.roof.append(q[:, [0, 2]])
                c = max(1, int(np.linalg.norm(q - np.roll(q, 1, 0), axis=1).max() / 500))
                g = np.array([(i, j, c - i - j) for i in range(c + 1) for j in range(c + 1 - i)], float) / c
                points.append((g @ q)[:, [0, 2]])
        self.roof, self.points = np.array(self.roof), np.concatenate(points)
        self.low, self.high = self.roof.min(1), self.roof.max(1)
        # (DevJunior, 26.12.2026, picture 1798269886690: "algunas casa aún tienen vegetación dentro") whatever is over one's head,
        # whichever picture it wears: porches and sheds are roofed with others too
        lid = np.concatenate([t for m, x, t in room if m not in (TREES, BIG_TREE) and x not in F.GROUND and len(t)])
        n = np.cross(lid[:, 1] - lid[:, 0], lid[:, 2] - lid[:, 0])
        a = np.linalg.norm(n, axis=1)
        wide = np.ptp(lid[:, :, [0, 2]], axis=1).max(1)
        self.lid = lid[(a > 1) & (np.abs(n[:, 1]) > 0.3 * a) & (wide < 25000)]
        self.lid_low, self.lid_high = self.lid[:, :, [0, 2]].min(1), self.lid[:, :, [0, 2]].max(1)
        self.side = lid[(a > 1) & (np.abs(n[:, 1]) <= 0.3 * a)]

    def indoors(self, p, y):
        """A roof or a ceiling between 1.7 m and 12 m over the ground `y` at `p`."""
        for t in self.lid[((self.lid_low <= p) & (self.lid_high >= p)).all(1)]:
            q = t[:, [0, 2]]
            d = [(q[(i + 1) % 3] - q[i])[0] * (p - q[i])[1] - (q[(i + 1) % 3] - q[i])[1] * (p - q[i])[0] for i in range(3)]
            if (min(d) >= 0 or max(d) <= 0) and y + 1700 < t[:, 1].mean() < y + 12000:
                return True
        return False

    def eaves(self, p, y):
        """Under a roof's edge outside: open sky within 1.3 m and no wall before it."""
        at = np.array([p[0], y + 900, p[1]])
        near = self.side[(self.side.min(1) <= at + 1400).all(1) & (self.side.max(1) >= at - 1400).all(1)]
        a, e1, e2 = near[:, 0], near[:, 1] - near[:, 0], near[:, 2] - near[:, 0]
        for t in np.arange(16) * math.pi / 8:
            d = np.array([math.cos(t), 0, math.sin(t)]) * 1300
            if self.indoors(np.array([p[0] + d[0], p[1] + d[2]]), y):
                continue
            h = np.cross(d, e2)
            det = (e1 * h).sum(1)
            ok = np.abs(det) > 1
            det = np.where(ok, det, 1)
            u = ((at - a) * h).sum(1) / det
            q = np.cross(at - a, e1)
            v, k = (q @ d) / det, (e2 * q).sum(1) / det
            if not (ok & (u >= 0) & (v >= 0) & (u + v <= 1) & (k >= 0) & (k <= 1)).any():
                return True
        return False

    def reaches_in(self, p, y, w):
        """Whether a plant `w` wide at `p` has any of its leaves under a roof."""
        ring = [(0.0, 0.0)] + [(k * w / 2 * math.cos(t), k * w / 2 * math.sin(t)) for k in (0.35, 0.7, 1.0) for t in np.arange(12) * math.pi / 6]
        return any(self.indoors(np.array([p[0] + i, p[1] + j]), y) for i, j in ring)

    def over(self, p):
        for t in self.roof[((self.low <= p) & (self.high >= p)).all(1)]:
            e = [(t[(i + 1) % 3] - t[i], p - t[i]) for i in range(3)]
            d = [u[0] * v[1] - u[1] * v[0] for u, v in e]
            if min(d) >= 0 or max(d) <= 0:
                return True
        return False

    def near(self, p):
        return np.hypot(*(self.points - p).T).min()


def leafy_trees(mesh, room, ground, tex, keep_off, rng, houses, count=46):
    """Broad trees in autumn between the bushes and the pines."""
    way = np.concatenate([t.reshape(-1, 3) for _, x, t in room if x in OPEN or x in ROOFS])[:, [0, 2]]
    got, tries = [], 0
    while len(got) < count and tries < 30000:
        tries += 1
        p = way[rng.integers(len(way))] + rng.uniform(-14000, 14000, 2)
        if not 4200 < np.hypot(*(way - p).T).min() < 12000 or any(np.hypot(*(p - g)) < 4200 for g in got):
            continue
        y = ground(p[0], p[1])
        if y is None:
            continue
        got.append(p)
        h = rng.uniform(5200, 9800)
        w, side = h * rng.uniform(0.85, 1.1), int(rng.integers(2)) * 0.5
        room_for = 2 * (houses.near(p) - 300)  # (its random numbers are drawn all the same: no other one moves)
        inside = room_for < 4200
        if w > room_for:
            print("    %s: a tree %.1f m wide at (%.0f, %.0f), its crown in a house" % (
                "left out" if inside else "now %.1f m" % (room_for / 1000), w / 1000, *p))
            w, h = (w, h) if inside else (room_for, h * max(room_for / w, 0.7))
        inside = inside or houses.reaches_in(p, y, w)
        cards(Mesh() if inside or hides(p, w, keep_off, "tree") else mesh, tex, np.array([p[0], y - 200, p[1]]), w, h, side, 0.5, 3, rng)
    print("  %d leafy trees" % len(got))


def grass(mesh, room, ground, tex, keep_off, rng, houses, count=850):
    """Dry tufts at the feet of walls and fences and along the ways' edges."""
    spots = []
    for _, x, t in room:
        if x in (WALL, 26, 27, 28, 29, 47, 49, 52):
            spots.append(t.reshape(-1, 3))
    spots = np.concatenate(spots)
    got = tries = out = 0
    while got < count and tries < 40000:
        tries += 1
        p = spots[rng.integers(len(spots))] + np.r_[rng.uniform(-650, 650), 0, rng.uniform(-650, 650)]
        if np.hypot(p[0], p[2]) > 46000:
            continue
        y = ground(p[0], p[2], p[1])
        if y is None or abs(y - p[1]) > 500 or np.hypot(*(keep_off[:, [0, 2]] - p[[0, 2]]).T).min() < 1100:
            continue
        got += 1
        h = rng.uniform(280, 760)
        w, side = h * rng.uniform(1.1, 1.9), int(rng.integers(2)) * 0.5
        round_it = [p[[0, 2]]] + [p[[0, 2]] + np.array([math.cos(t), math.sin(t)]) * k * w / 2 for k in (0.5, 1.0) for t in np.arange(12) * math.pi / 6]
        inside = any(houses.indoors(q, y) and not houses.eaves(q, y) for q in round_it)  # (its random numbers are drawn all the same)
        out += inside
        cards(Mesh() if inside else mesh, tex, np.array([p[0], y - 25, p[2]]), w, h, side, 0.5, 1, rng, 0.9)
    print("  %d tufts of grass, %d more left out under roofs" % (got - out, out))


def falling(mesh, tex, ground, rng, houses, count=260):
    """Leaves in the air over the village, the same every LEAF_PERIOD upwards: moved down by up to one period they fall for ever."""
    indoors = 0
    for _ in range(count):
        r, t = 27000 * math.sqrt(rng.random()), rng.uniform(0, 6.28)
        x, y0, z, s = r * math.cos(t), rng.uniform(0, LEAF_PERIOD), r * math.sin(t), rng.uniform(45, 85)
        a = unit(rng.normal(size=3))
        b = unit(np.cross(a, rng.normal(size=3)))
        y = ground(x, z)
        if any(houses.over(np.array([x + i, z + j])) or y is not None and houses.indoors(np.array([x + i, z + j]), y) for i in (-900, 0, 900) for j in (-900, 0, 900)):
            indoors += 1
            continue
        for k in range(3):
            c = np.array([x, y0 + k * LEAF_PERIOD, z])
            q = [c - a * s - b * s * .6, c + a * s - b * s * .6, c + a * s + b * s * .6, c - a * s + b * s * .6]
            mesh.quad(tex, q, [(0, 1), (1, 1), (1, 0), (0, 0)], [UP] * 4)
    print("  %d falling leaves, %d more left out over roofs" % (count - indoors, indoors))


def mist(meshes, room, ground, tex, rng, count=34):
    """Low mist over the ways, in two groups that drift apart: loose sheets between knee and hip, and upright wisps that give it
    depth from the height of the eyes. All of it thins out to its edges."""
    way = np.concatenate([t.mean(1) for _, x, t in room if x in (47, 53, 49, 85)])
    built = np.concatenate([t.reshape(-1, 3) for _, x, t in room if x in (WALL, 28, 64)])[:, [0, 2]]
    got, tries, wisps = [], 0, 0
    while len(got) < count and tries < 20000:
        tries += 1
        p = way[rng.integers(len(way))][[0, 2]] + rng.uniform(-2500, 2500, 2)
        if np.hypot(*(built - p).T).min() < 2300 or any(np.hypot(*(p - g)) < 4300 for g in got) or np.hypot(*p) > 42000:
            continue
        a, b, yaw = rng.uniform(3800, 6400), rng.uniform(2800, 4400), rng.uniform(0, 3.14)
        c, d = np.array([math.cos(yaw), math.sin(yaw)]), np.array([-math.sin(yaw), math.cos(yaw)])
        y = [ground(*(p + c * a * u + d * b * v)) for u in (-0.8, 0, 0.8) for v in (-0.8, 0, 0.8)]
        if any(k is None for k in y) or np.ptp(y) > 900:
            continue
        mesh = meshes[len(got) % 2]
        got.append(p)
        base, f = max(y), int(rng.integers(2)) * 0.5
        lift = rng.uniform(330, 800)
        q = [p - c * a - d * b, p + c * a - d * b, p + c * a + d * b, p - c * a + d * b]
        mesh.quad(tex, [np.array([k[0], base + lift, k[1]]) for k in q], [(f, 0), (f + 0.5, 0), (f + 0.5, 1), (f, 1)], [UP] * 4)
        for _ in range(3):
            m = p + c * rng.uniform(-0.5, 0.5) * a + d * rng.uniform(-0.6, 0.6) * b
            t = yaw + rng.uniform(-1.3, 1.3)
            s, w, h = np.array([math.cos(t), 0, math.sin(t)]), rng.uniform(2600, 4600), rng.uniform(900, 1900)
            o, f = np.array([m[0], base - 0.25 * h, m[1]]), int(rng.integers(2)) * 0.5
            mesh.quad(tex, [o - s * w, o + s * w, o + s * w + UP * 1.9 * h, o - s * w + UP * 1.9 * h],
                      [(f, 1), (f + 0.5, 1), (f + 0.5, 0), (f, 0)], [UP] * 4)
            wisps += 1
    print("  %d sheets of mist, %d wisps" % (len(got), wisps))


def torches(solid, glow, fires, room, ground, timber, flame, halo, rng):
    """Two torches beside the church's door, each flame (`fires`: a mesh and its place) for itself, so that it can flicker; the
    light on the wall is drawn."""
    n = unit(np.array(DOOR_OUT))
    side = np.cross(UP, n)
    t = np.concatenate([t for _, x, t in room if x not in OPEN and x not in ROOFS])
    e1, e2 = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
    done, lit = 0, set()
    for s, reach in [(s, w) for s in (-1, 1) for w in (1650, 1950, 2250, 1400)]:
        if s in lit:
            continue
        base = np.array([DOOR[0], 0, DOOR[1]]) + side * s * reach + n * 4500
        y = ground(*(np.array([DOOR[0], DOOR[1]]) + (side * s * reach + n * 1800)[[0, 2]]))
        if y is None:
            continue
        o = base + UP * (y + 2350)
        h = np.cross(-n, e2)
        d = (e1 * h).sum(1)
        d = np.where(np.abs(d) < 1e-6, 1e-6, d)
        q = o - t[:, 0]
        u = (q * h).sum(1) / d
        k = np.cross(q, e1)
        v, w = (k @ -n) / d, (e2 * k).sum(1) / d
        hit = w[(u >= 0) & (v >= 0) & (u + v <= 1) & (w > 0) & (w < 6500)]
        if not len(hit):
            continue
        at = o - n * hit.min()
        lit.add(s)
        print("  torch at %s, %d mm from the wall ray" % (at.round(), hit.min()))
        head = at + n * 330 + UP * 330
        solid.pole(timber, at - UP * 330 + n * 20, head, 34, 52, rng, 6)
        solid.pole(timber, at - UP * 60, at - UP * 60 + n * 190, 26, 26, rng, 4)
        for a in (0.0, 1.05, 2.1):
            c = side * math.cos(a) + n * math.sin(a)
            for tex, wide, low, high in ((flame, 210, -60, 640), (halo, 900, -760, 1040)):
                fires[done][0].quad(tex, [head - c * wide + UP * low, head + c * wide + UP * low, head + c * wide + UP * high, head - c * wide + UP * high],
                          [(0, 1), (1, 1), (1, 0), (0, 0)], [UP] * 4)
        c = at + n * 40
        glow.quad(halo, [c - side * 1700 - UP * 1500, c + side * 1700 - UP * 1500, c + side * 1700 + UP * 1700, c - side * 1700 + UP * 1700],
                  [(0, 1), (1, 1), (1, 0), (0, 0)], [n] * 4)
        fires[done][1][:] = head
        done += 1
    print("  %d torches" % done)


# ---- pictures ----

def pine_picture(rng, w=256, h=512):
    """Two firs side by side and their cut-out mask, drawn four times as large."""
    k = 3
    col, mask = Image.new("RGB", (2 * w * k, h * k), (20, 22, 17)), Image.new("L", (2 * w * k, h * k), 0)
    dc, dm = ImageDraw.Draw(col), ImageDraw.Draw(mask)
    for tree in range(2):
        cx = (tree + 0.5) * w * k
        dm.polygon([(cx - 5 * k, h * k), (cx + 5 * k, h * k), (cx + k, h * k * 0.03), (cx - k, h * k * 0.03)], fill=255)
        dc.rectangle((cx - 5 * k, 0, cx + 5 * k, h * k), fill=(27, 23, 19))
        y = h * k * 0.025
        while y < h * k * 0.90:
            f = y / (h * k)
            reach = (0.03 + 0.46 * min(1, f * 1.10) ** 1.0) * w * k * (rng.uniform(0.80, 1.0) if rng.random() < 0.62 else rng.uniform(0.25, 0.55))
            for side in (-1, 1):
                r = reach * rng.uniform(0.70, 1.0)
                droop = r * rng.uniform(0.20, 0.42)
                steps = max(5, int(r / (3.2 * k)))
                for i in range(steps):
                    s = i / steps
                    x0, y0 = cx + side * r * s, y + droop * s ** 1.4
                    ln = (4 + 12 * (1 - s) ** 0.6) * k * rng.uniform(0.6, 1.1)
                    c = int(rng.uniform(-9, 14)) - int(12 * (1 - s))
                    for q in (-0.5, 0.2, 0.9):
                        e = (x0 + side * ln * math.cos(q) * 0.7, y0 + ln * math.sin(q + 0.25))
                        dm.line((x0, y0, *e), fill=255, width=int(1.7 * k))
                        dc.line((x0, y0, *e), fill=(24 + c // 2, 27 + c // 2, 20 + c // 2), width=int(2.2 * k))
            y += rng.uniform(9, 17) * k * (0.6 + 0.9 * f)
    return col.resize((2 * w, h), Image.LANCZOS), mask.resize((2 * w, h), Image.LANCZOS)


def bush_picture(rng, w=128, h=128):
    """Two shrubs with withered leaves and their mask."""
    k = 4
    col, mask = Image.new("RGB", (2 * w * k, h * k), (36, 28, 17)), Image.new("L", (2 * w * k, h * k), 0)
    dc, dm = ImageDraw.Draw(col), ImageDraw.Draw(mask)
    for one in range(2):
        cx = (one + 0.5) * w * k
        for _ in range(26):
            a, ln = rng.uniform(-1.15, 1.15), rng.uniform(0.45, 0.98) * h * k
            x, y = cx + rng.uniform(-6, 6) * k, float(h * k)
            for i in range(14):
                a += rng.uniform(-0.16, 0.16)
                x1, y1 = x + math.sin(a) * ln / 14 * 0.62, y - math.cos(a) * ln / 14
                x1 = min(max(x1, (one + 0.04) * w * k), (one + 0.96) * w * k)
                dm.line((x, y, x1, y1), fill=255, width=max(2, int((1.6 - 0.08 * i) * k)))
                dc.line((x, y, x1, y1), fill=(30, 25, 20), width=2 * k)
                for _ in range(1 + i // 3):
                    r, px, py = rng.uniform(1.2, 2.9) * k, x1 + rng.normal(0, 4.2 * k), y1 + rng.normal(0, 4.2 * k)
                    if one * w * k + r < px < (one + 1) * w * k - r:
                        t = rng.random()
                        c = (56, 38, 20) if t < 0.4 else (42, 32, 19) if t < 0.75 else (33, 33, 21)
                        g = rng.uniform(0.65, 1.15)
                        dm.ellipse((px - r, py - r * 0.6, px + r, py + r * 0.6), fill=255)
                        dc.ellipse((px - r * 1.3, py - r, px + r * 1.3, py + r), fill=tuple(int(v * g) for v in c))
                x, y = x1, y1
    return col.resize((2 * w, h), Image.LANCZOS), mask.resize((2 * w, h), Image.LANCZOS)


def tree_picture(rng, w=256, h=256):
    """Two broad trees, one ochre, one a tired green, and their mask."""
    k = 3
    col, mask = Image.new("RGB", (2 * w * k, h * k), (34, 27, 17)), Image.new("L", (2 * w * k, h * k), 0)
    dc, dm = ImageDraw.Draw(col), ImageDraw.Draw(mask)

    def branch(x, y, a, ln, wide, one, depth):
        x1, y1 = x + math.sin(a) * ln, y - math.cos(a) * ln
        dm.line((x, y, x1, y1), fill=255, width=max(2, int(wide)))
        dc.line((x, y, x1, y1), fill=(30, 25, 20), width=max(3, int(wide) + 2))
        if depth == 0 or ln < 9 * k:
            for _ in range(15):
                r = rng.uniform(1.6, 3.8) * k
                px, py = x1 + rng.normal(0, 9 * k), y1 + rng.normal(0, 7 * k)
                if one * w * k + r < px < (one + 1) * w * k - r and py > r:
                    t, g = rng.random(), rng.uniform(0.6, 1.25)
                    c = ((45, 33, 21) if t < 0.5 else (35, 29, 20)) if one == 0 else ((27, 30, 20) if t < 0.6 else (37, 33, 20))
                    dm.ellipse((px - r, py - r * 0.7, px + r, py + r * 0.7), fill=255)
                    dc.ellipse((px - r * 1.3, py - r, px + r * 1.3, py + r), fill=tuple(int(v * g) for v in c))
            return
        for _ in range(int(rng.integers(2, 4))):
            branch(x1, y1, a + rng.normal(0, 0.55), ln * rng.uniform(0.62, 0.88), wide * 0.62, one, depth - 1)
    for one in range(2):
        for _ in range(2):
            branch((one + 0.5 + rng.uniform(-0.03, 0.03)) * w * k, h * k, rng.normal(0, 0.10), 0.25 * h * k, 9 * k, one, 5)
    return col.resize((2 * w, h), Image.LANCZOS), mask.resize((2 * w, h), Image.LANCZOS)


def grass_picture(rng, w=64, h=64):
    k = 6
    col, mask = Image.new("RGB", (2 * w * k, h * k), (28, 25, 17)), Image.new("L", (2 * w * k, h * k), 0)
    dc, dm = ImageDraw.Draw(col), ImageDraw.Draw(mask)
    for one in range(2):
        for _ in range(64):
            x, a = (one + 0.5 + rng.normal(0, 0.15)) * w * k, rng.normal(0, 0.42)
            ln, g = rng.uniform(0.35, 0.95) * h * k, rng.uniform(0.55, 1.2)
            x1, y1 = x + math.sin(a) * ln * 0.45, h * k - ln * 0.6
            x2, y2 = x + math.sin(a) * ln * 1.05, h * k - ln * math.cos(a * 1.2)
            pts = [(min(max(v, (one + 0.02) * w * k), (one + 0.98) * w * k), y) for v, y in ((x, h * k), (x1, y1), (x2, y2))]
            c = (40, 35, 24) if rng.random() < 0.7 else (29, 31, 20)
            dm.line(pts, fill=255, width=int(1.5 * k))
            dc.line(pts, fill=tuple(int(v * g) for v in c), width=int(2.2 * k))
    return col.resize((2 * w, h), Image.LANCZOS), mask.resize((2 * w, h), Image.LANCZOS)


def images(folder, like, rng):
    def tiled(name, mean, sat, tint=(1, 1, 1), contrast=1.1, size=512):
        x = np.asarray(Image.open(os.path.join(folder, name + ".jpg")).convert("RGB").resize((size, size), Image.LANCZOS), float)
        x = V.level(x, mean, sat, tint, contrast)
        return Image.fromarray(np.clip(x, 1, 255).round().astype(np.uint8)).convert("RGBA")
    y, x = np.mgrid[0:128, 0:256] / np.array([63.5, 63.5])[:, None, None]
    x, y = x % 2 - 1, y - 1
    rr = np.hypot(x, y)
    # soft clouds without streaks: seen from above, streaks on the ground look like paths (DevJunior, 24.12.2026)
    cloud = L.step(L.noise((128, 256), 3, rng, 3), 0.15, 0.95)
    veil = np.clip(1 - rr * rr, 0, 1) ** 2 * (0.45 + 0.55 * cloud) * 0.17
    veil[rr > 0.99] = 0
    y, x = np.mgrid[0:128, 0:64] / np.array([127, 31.5])[:, None, None]
    x = x - 1 + 0.16 * np.sin(y * 7) * (1 - y)
    body = np.clip(1 - np.abs(x) / (0.10 + 0.62 * np.clip(y, 0, 0.82) ** 1.1 * np.clip((1.02 - y) * 5, 0, 1) + 1e-3), 0, 1)
    fire = np.clip(body * 1.6, 0, 1) * L.step(y, 0.02, 0.25)
    heat = np.clip(body * (0.35 + y), 0, 1)[..., None]
    hot = np.array([120.0, 46, 8]) * (1 - heat) + np.array([255.0, 205, 110]) * heat
    y, x = np.mgrid[0:64, 0:64] / 31.5 - 1
    ring = np.clip(1 - np.hypot(x, y), 0, 1) ** 2.2 * 0.55
    flat = lambda c: Image.fromarray(np.tile(np.array(c, np.uint8), (32, 32, 1))).convert("RGBA")  # noqa: E731
    i8 = lambda a: F.chain(F.grey(a), H.enc_i8, 1, like)  # noqa: E731
    c, m = pine_picture(rng)
    b, bm = bush_picture(rng)
    tr, trm = tree_picture(rng)
    gr, grm = grass_picture(rng)
    leaf = np.clip(1.3 - np.hypot(*(np.mgrid[0:16, 0:16] / 7.5 - 1)), 0, 1)
    rgb = lambda i: F.chain(i, H.enc_cmpr, 14, like)  # noqa: E731
    return {"rock": rgb(tiled("rock", 31, 0.18, (1.10, 0.99, 0.88))), "timber": rgb(tiled("timber", 44, 0.40, (1.05, 1, 0.90), 1.25)),
            "corner": rgb(tiled("stone2", 33, 0.18, (1.12, 0.99, 0.87), 1.40)), "coal": rgb(tiled("timber", 21, 0.2, (1.05, 1, 0.95), 1.2, 256)),
            "hill": rgb(tiled("rock", 30, 0.15, (1.0, 0.99, 0.95), 0.9, 256)),
            "pine": rgb(c.convert("RGBA")), "mask": F.chain(m, H.enc_i4, 0, like),
            "bush": rgb(b.convert("RGBA")), "bushmask": F.chain(bm, H.enc_i4, 0, like),
            "tree": rgb(tr.convert("RGBA")), "treemask": F.chain(trm, H.enc_i4, 0, like),
            "grass": rgb(gr.convert("RGBA")), "grassmask": F.chain(grm, H.enc_i4, 0, like),
            "leaf": rgb(flat((52, 37, 21))), "leafmask": F.chain(F.grey(leaf), H.enc_i4, 0, like),
            "mist": rgb(flat((70, 67, 61))), "veil": i8(veil),
            "flame": rgb(Image.fromarray(hot.round().astype(np.uint8)).convert("RGBA")), "fire": i8(fire),
            "halo": rgb(flat((122, 62, 20))), "ring": i8(ring),
            # the broad tree's picture upside down: a twig that hangs from its thick end
            "twig": rgb(tr.convert("RGBA").transpose(Image.FLIP_TOP_BOTTOM).resize((256, 128), Image.LANCZOS)),
            "twigmask": F.chain(trm.transpose(Image.FLIP_TOP_BOTTOM).resize((256, 128), Image.LANCZOS), H.enc_i4, 0, like)}


def fewer_trees(smd, room):
    """The disc's bare trees (one model of 1284 triangles, placed many times) that stand off every way: the pines take their
    place. Their entries stay, so that no number changes, as the smallest model far under the ground."""
    way = np.concatenate([t.reshape(-1, 3) for _, x, t in room if x in OPEN or x in ROOFS])[:, [0, 2]]
    small = min(range(len(smd.bins)), key=lambda i: len(smd.bins[i]))
    gone = there = 0
    for w in smd.works:
        if w[0x24] != TREES:
            continue
        there += 1
        x, y, z = struct.unpack_from(">3f", w)
        if np.hypot(*(way - (x, z)).T).min() > 3500:
            struct.pack_into(">f", w, 4, -40000.0)
            w[0x24] = small
            gone += 1
    print("  bare trees: %d of %d stay" % (there - gone, there))


def without(blob, drop):
    """The model without its parts of the textures `drop`."""
    parts = SL.part_lists(blob)
    return SL.rebuild(blob, [[] if blob[p + 0xC] in drop else t for p, t in parts])


def tex_of(image):
    h, d = image
    hh, ww = struct.unpack_from(">HH", h)
    return U.decode_gx(hh, ww, struct.unpack_from(">I", h, 4)[0], d)


def sharp_plants(smd, pal, least=0x80):
    """The disc's own plants, fences and leaves: every texel that is not wholly clear is drawn and leaves its depth, also the soft
    edge of a leaf (alpha compare 0). What was behind it when it was drawn, often only the grey of the mist, shines through that
    edge, and the ground drawn later cannot cover it: a grey line round every leaf (DevJunior, 24.12.2026: "siguen las líneas del
    pasto y vegetación"). Cut at half instead, as this tool's own plants are, where the mask is a cut-out (hardly anything
    between clear and solid); glass, water and the painted shadows
    (one colour, only a mask) keep theirs."""
    ok, done = {}, 0
    for i, blob in enumerate(smd.bins):
        b = bytearray(blob)
        for p, tris in SL.part_lists(blob):
            if not tris or not b[p + 0x0B] & 4 or b[p + 0x14] >= 0x58:
                continue
            t = b[p + 0x0E]
            if t not in ok:
                m = np.asarray(tex_of(pal[t]), float)[..., 0]
                c = np.asarray(tex_of(pal[b[p + 0x0C]]), float)[..., :3]
                ok[t] = c.reshape(-1, 3).std(0).max() > 4 and (m < 60).mean() > 0.08 and (m > 180).mean() > 0.08 and ((m >= 60) & (m <= 180)).mean() < 0.35
            if ok[t]:
                b[p + 0x14] = least
                done += 1
        smd.bins[i] = bytes(b)
    print("  masks cut:", sorted(t for t in ok if ok[t]), "left soft:", sorted(t for t in ok if not ok[t]))
    return done


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("das")
    a.add_argument("--pictures", required=True)
    a.add_argument("--out", required=True)
    a.add_argument("--light", action="store_true", help="fewer plants, leaves and mist, no loose stones and tiles that stand out: "
                   "for modest phones (DevJunior, 28.12.2026)")
    o = a.parse_args()
    much = (lambda n: n * 2 // 5) if o.light else (lambda n: n)
    rng = np.random.default_rng(101)
    das = open(o.das, "rb").read()
    body = Y.yz2.decode(das, 0x400)[0]
    entries, tags = Y.archive(body)
    at = tags.index(b"SMD\0")
    smd = F.Smd(entries[at])
    assert len(smd.bins) == 81, "only the disc's r101 (after room_village.py) has a recipe"
    room = surfaces(smd)
    F.GROUND = tuple(range(46, 55)) + (56, 85)
    ground = F.Ground([(x, t) for _, x, t in room])

    # people use doors, windows, ladders and look at things there: area quads up to 6 m, and the room's movable things
    aev, ets = entries[tags.index(b"AEV\0")], entries[tags.index(b"ETS\0")]
    keep = []
    for i in range(struct.unpack_from(">H", aev, 6)[0]):
        q = np.array(struct.unpack_from(">8f", aev, 0x10 + 0x9C * i + 0x10)).reshape(4, 2)
        if np.ptp(q, 0).max() < 6000:
            keep += [(x, 0, z) for x, z in q] + [(q[:, 0].mean(), 0, q[:, 1].mean())]
    for i in range(struct.unpack_from(">H", ets)[0]):
        keep.append(struct.unpack_from(">3f", ets, 0x10 + 0x28 * i + 0x1C))
    keep = np.array(keep)
    print("  %d points kept clear" % len(keep))

    first = struct.unpack_from(">I", smd.rest)[0]
    pal = G.tpl_images(smd.rest[first:])
    like = pal[38][0]
    tex, new = {}, images(o.pictures, like, rng)
    for name, im in new.items():
        tex[name] = len(pal)
        pal.append(im)
    heads = {tex["pine"]: cut_out(tex["pine"], tex["mask"]), tex["bush"]: cut_out(tex["bush"], tex["bushmask"], 0x80),
             tex["tree"]: cut_out(tex["tree"], tex["treemask"], 0x80), tex["grass"]: cut_out(tex["grass"], tex["grassmask"], 0x80),
             tex["leaf"]: cut_out(tex["leaf"], tex["leafmask"])}
    for a, b in (("mist", "veil"), ("flame", "fire"), ("halo", "ring")):
        heads[tex[a]] = cut_out(tex[a], tex[b])[:0x14] + b"\0" + bytes(3)  # (nothing cut: it is added to the picture)

    top, foot, far, wide, shine, green, air = (Mesh() for _ in range(7))
    fog = (Mesh(), Mesh())
    fires = [(Mesh(), np.zeros(3)), (Mesh(), np.zeros(3))]
    if not o.light:
        roofs(top, room, tex["rock"], rng)
    chimneys(top, room, tex["rock"], tex["corner"], rng)
    tower(foot, tex["corner"], tex["timber"], rng)
    walls(foot, room, ground, keep, tex["rock"], tex["timber"], tex["corner"], rng)
    square(foot, ground, tex["corner"], tex["rock"], tex["timber"], tex["coal"], rng)
    torches(foot, shine, fires, room, ground, tex["timber"], tex["flame"], tex["halo"], rng)
    mist(fog, room, ground, tex["mist"], rng, much(34))
    pines(far, room, ground, tex["pine"], rng, much(125))
    houses = Houses(room)
    bushes(far, room, ground, tex["bush"], keep, rng, houses, much(300))
    leafy_trees(far, room, ground, tex["tree"], keep, rng, houses, much(46))
    grass(green, room, ground, tex["grass"], keep, rng, houses, much(850))
    falling(air, tex["leaf"], ground, rng, houses, much(260))
    hills(wide, tex["hill"], rng)

    print("  %d parts of the disc's plants cut sharply" % sharp_plants(smd, pal))
    smd.bins[TOWER] = without(smd.bins[TOWER], (72, 73, 28))
    fewer_trees(smd, room)
    # the bare trees that stay get withered leaves on their outer branches (DevJunior, 25.12.2026: "poner hojas en otro árbol")
    for m, count, size, seed in ((TREES, 110, 1500.0, 7), (BIG_TREE, 110, 1500.0, 8)):
        before = len(smd.bins[m])
        smd.bins[m] = F.with_leaves(smd.bins[m], count, size, tex["twig"], tex["twigmask"], np.random.default_rng(seed))
        print("  bare tree %d: twigs with leaves, %d -> %d bytes" % (m, before, len(smd.bins[m])))
    template = smd.bins[WALL]
    # in squares (two halves each until the evening of 24.12.2026: nearly always both in the picture, and never too far away)
    for name, ms, scale in (("roofs", top.cells(16000), 2.0), ("walls", foot.cells(16000), 2.0), ("woods", far.cells(34000), 4.0),
                            ("grass", green.cells(20000), 2.0), ("hills", [wide], 4.0)):
        for m in ms:
            smd.bins.append(m.blob(template, heads, np.array([0.0, 0, 0]), scale))
            smd.place(len(smd.bins) - 1, (0, 0, 0), scale=(scale,) * 3)
        print("  %-17s %6d triangles in %d models" % (name, sum(m.count() for m in ms), len(ms)))
    assert len(smd.bins) < 250
    # what shines: full vertex colour, no lights, added to the picture after the figures, without depth (patch 1025)
    bright = bytearray(template)
    o1, n1 = SL.sections(template)["clr"]
    bright[o1:o1 + n1] = b"\xff" * n1
    ix = tags.index(b"SMX\0")
    smx = entries[ix]
    rows = [smx[0x10 + 0x90 * i:0x10 + 0x90 * (i + 1)] for i in range(smx[1])]

    def add(n, flags):
        """After the figures, both sides, no lights; 0x40: no depth (patch 1025); last byte 1: added."""
        return bytes([n, 0, 1, 2]) + bytes.fromhex("ffffff00") + struct.pack(">I", 0x40 | flags) + b"\xff\xff\xff\1" + bytes(0x80)

    zero = np.zeros(3)
    leaves = bytes([LEAVES, 0, 3, 2]) + b"\xff" * 4 + struct.pack(">I", MOVES | FALL) + b"\xff" * 4 + bytes(0x80)
    for name, m, number, origin, row in (
            ("light of torches", shine, GLOW, zero, add(GLOW, 0)),
            ("mist", fog[0], MIST_A, zero, add(MIST_A, MOVES | DRIFT)), ("mist", fog[1], MIST_B, zero, add(MIST_B, MOVES | DRIFT)),
            ("flame", *fires[0], FIRE_A, None), ("flame", *fires[1], FIRE_B, None), ("leaves in the air", air, LEAVES, zero, leaves)):
        if name == "flame":
            origin, number = number, origin
            row = add(number, MOVES | FLAME)
        assert all(r[0] != number for r in rows)
        rows.append(row)
        smd.bins.append(m.blob(template if number == LEAVES else bytes(bright), heads, origin, 2.0))
        smd.place(len(smd.bins) - 1, tuple(origin), scale=(2.0,) * 3, number=number)
        print("  %-17s %6d triangles" % (name, m.count()))
    entries[ix] = smx[:1] + bytes([len(rows)]) + smx[2:0x10] + b"".join(rows)
    smd.rest = smd.rest[:first] + G.build_tpl(pal)
    entries[at] = smd.build()
    new = Y.build_archive(body, entries)
    old, back = Y.archive(body)[0], Y.archive(new)[0]
    assert all(i in (at, ix) or back[i] == old[i] for i in range(len(old)))
    data = Y.rebuild(das, new)
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(data)
    print("room archive %d -> %d bytes, file %d bytes" % (len(body), len(new), len(data)))


if __name__ == "__main__":
    main()
