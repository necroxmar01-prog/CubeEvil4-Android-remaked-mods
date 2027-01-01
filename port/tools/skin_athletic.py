#!/usr/bin/env python3
"""A skin's body repaired and made athletic (DevJunior, 01.01.2027: "podrías arreglar a este modelo ... para que quede bien y se vea más
atlético").

    skin_athletic.py IN.drs OUT.drs --shirt 19 --arms 0 --legs 11 [--gear 6:16] [--neck 6:22]

Works on the model 0 of a player archive in its T-pose (the numbers are texture numbers, as part headers hold them):
- shirt and arms get four triangles for one on a curved surface (PN triangles), their seams closed;
- one field over space reshapes everything in it, so what is worn goes along: the waist narrower, chest and back broader and deeper,
  the deltoid, biceps, triceps and forearm, thighs, knees and calves;
- the chest, the stomach and the back are modelled under the shirt, which gets a texture of its own (front and back), and the arms too;
- the shoulders' weights blend over a hand's breadth: no corner when the arms hang;
- the neck opening is even, with a ribbed band;
- the gear named lies on the shirt again and moves with it.
Mod files never go into the repository."""
import argparse
import struct
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter
from scipy.spatial import cKDTree

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent.parent)]
import skin_body_fbx as B  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_tailor as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

AXIS_Y, AXIS_Z = 1508.0, -34.0  # the arm's axis in the T-pose
HANG = {113, 114, 117, 118}     # bones of what swings (holsters)
LOW, SMALL = 1275.0, 130.0
HANGS = .72  # a pendant's size       # gear under LOW hangs; a piece smaller than SMALL goes as a whole


def smooth(t):
    t = np.clip(t, 0.0, 1.0)
    return t * t * (3 - 2 * t)


def bell(v, c, w):
    return np.exp(-((v - c) / w) ** 2)


def curve(v, pts):
    """A smooth curve through (place, value) points, held outside."""
    from scipy.interpolate import PchipInterpolator
    x, y = zip(*pts)
    return PchipInterpolator(x, y)(np.clip(v, x[0], x[-1]))


WIDE = [(1000, .985), (1060, .96), (1110, .93), (1170, .90), (1230, .92), (1300, .98), (1370, 1.0), (1440, 1.0), (1510, .99), (1570, 1.0)]
FRONT = [(1000, 1.0), (1110, .95), (1190, .91), (1270, .94), (1340, .99), (1410, 1.01), (1470, 1.0), (1540, 1.0)]
BACK = [(1000, 1.0), (1110, .97), (1180, .91), (1250, .92), (1340, .96), (1430, .97), (1500, .97), (1570, 1.0)]
ARM = [(150, 1.0), (190, .95), (235, .89), (285, .84), (330, .84), (370, .85), (415, .83), (440, .82), (485, .89), (530, .91), (600, .90), (650, .97), (668, 1.0)]
LEG = [(100, 1.0), (170, .95), (270, .95), (390, 1.02), (470, .97), (575, .91), (660, .98), (780, 1.05), (880, 1.05), (960, 1.0), (1020, 1.0)]


def field(P):
    """Where a point of the T-pose goes."""
    P = np.asarray(P, float)
    Q = P.copy()
    x, y, z = P.T
    ax = np.abs(x)
    trunk = smooth((235 - ax) / 70) * smooth((y - 1000) / 60) * smooth((1600 - y) / 40)
    Q[:, 0] += x * (curve(y, WIDE) - 1) * trunk
    zc = -18.0
    k = np.where(z > zc, curve(y, FRONT), curve(y, BACK))
    Q[:, 2] += (z - zc) * (k - 1) * trunk
    arm = smooth((ax - 165) / 45) * smooth((y - 1330) / 60)
    k = curve(ax, ARM) - 1
    front = np.clip((z - AXIS_Z) / 60, -1, 1)
    # biceps in front, a little nearer the elbow than the triceps behind
    k = k + .05 * bell(ax, 365, 35) * np.maximum(front, 0) + .05 * bell(ax, 325, 40) * np.maximum(-front, 0)
    Q[:, 1] += (y - AXIS_Y) * k * arm
    Q[:, 2] += (z - AXIS_Z) * k * arm
    # the shoulder's top falls off from the neck to the joint instead of a level edge
    top = smooth((y - 1510) / 50) * smooth((ax - 105) / 60) * smooth((265 - ax) / 60) * smooth((z + 110) / 40)
    Q[:, 1] -= 17.0 * top
    leg = smooth((1000 - y) / 70) * smooth((y - 110) / 40) * (ax < 330)
    cx = np.sign(x) * 92.0
    k = curve(y, LEG) - 1
    inner = np.clip(1 - ax / 60, 0, 1)  # (the legs' inner sides do not cross the middle)
    Q[:, 0] += (x - cx) * k * leg * (1 - inner)
    Q[:, 2] += z * (k + .05 * bell(y, 400, 90) * (z < 0) + .04 * bell(y, 800, 110) * (z > 0)) * leg
    return Q


class Mesh:
    """A part's corners welded: V, F, a weight row a vertex, texture coordinates a corner."""
    def __init__(self, Pc, UV, w, bones, tol=1.2):
        self.V, self.F = T.weld(np.asarray(Pc, float), tol)
        keep = (self.F[:, 0] != self.F[:, 1]) & (self.F[:, 1] != self.F[:, 2]) & (self.F[:, 0] != self.F[:, 2])
        W = np.zeros((len(self.V), bones))
        n = np.zeros(len(self.V))
        for i, d in zip(self.F.reshape(-1), w):
            for b, s in d.items():
                W[i, b] += s
            n[i] += 1
        self.W = W / np.maximum(n, 1)[:, None]
        self.UV = np.asarray(UV, float)[keep]
        self.F = self.F[keep]

    def normals(self):
        return T.vertex_normals(self.V, self.F)

    def neighbours(self):
        nb = defaultdict(set)
        for a, b, c in self.F:
            nb[a] |= {b, c}
            nb[b] |= {a, c}
            nb[c] |= {a, b}
        return nb

    def split(self):
        """Four triangles for one; the new points on the PN triangle's curved edge."""
        N = self.normals()
        V, F, UV, W = list(self.V), [], [], list(self.W)
        mid = {}

        def middle(a, b):
            k = (min(a, b), max(a, b))
            if k not in mid:
                p, q = self.V[a], self.V[b]
                # the cubic edge of a PN triangle at its middle
                u = (2 * p + q - np.dot(q - p, N[a]) * N[a]) / 3
                v = (2 * q + p - np.dot(p - q, N[b]) * N[b]) / 3
                mid[k] = len(V)
                V.append((p + 3 * u + 3 * v + q) / 8)
                W.append((self.W[a] + self.W[b]) / 2)
            return mid[k]
        for (a, b, c), t in zip(self.F, self.UV):
            ab, bc, ca = middle(a, b), middle(b, c), middle(c, a)
            tab, tbc, tca = (t[0] + t[1]) / 2, (t[1] + t[2]) / 2, (t[2] + t[0]) / 2
            F += [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]
            UV += [(t[0], tab, tca), (tab, t[1], tbc), (tca, tbc, t[2]), (tab, tbc, tca)]
        self.V, self.F, self.UV, self.W = np.array(V), np.array(F), np.array(UV), np.array(W)

    def relax(self, X, share, times, lam=.5):
        """X (a row a vertex) towards its neighbours' mean, `share` of it a vertex."""
        nb = self.neighbours()
        idx = [np.array(sorted(nb[i])) if nb[i] else np.array([i]) for i in range(len(self.V))]
        for _ in range(times):
            M = np.array([X[j].mean(0) for j in idx])
            X = X + (M - X) * (lam * share)[:, None]
        return X

    def corners(self, hdr, N=None):
        N = self.normals() if N is None else N
        w = [{int(b): float(r[b]) for b in np.nonzero(r > .004)[0]} for r in self.W]
        return bytes(hdr), self.V[self.F], N[self.F], self.UV, [w[i] for i in self.F.reshape(-1)]


def relief(P, N):
    """mm the cloth stands out over the muscles at P (after the field)."""
    x, y, z = P.T
    ax = np.abs(x)
    front, back = smooth((N[:, 2] - .05) / .5), smooth((-N[:, 2] - .05) / .5)
    trunk = smooth((205 - ax) / 40)
    g = lambda a, b, ra, rb, p=2.0: np.exp(-(((ax - a) / ra) ** 2 + ((y - b) / rb) ** 2) ** (p / 2))
    pec = 9.0 * g(78, 1412, 74, 50, 3.4)
    fold = -4.0 * np.exp(-((y - (1352 + .10 * ax)) / 13) ** 2) * smooth((ax - 12) / 30) * smooth((160 - ax) / 40)
    line = -5.0 * np.exp(-(x / 11) ** 2) * smooth((y - 1150) / 40) * smooth((1470 - y) / 40)
    abs_ = sum(a * g(38, b, 27, 21, 3.0) for a, b in ((4.0, 1312), (4.0, 1262), (3.6, 1212), (2.4, 1164)))
    side = -3.0 * np.exp(-((ax - (82 + .10 * (y - 1200))) / 11) ** 2) * smooth((y - 1140) / 40) * smooth((1335 - y) / 40)
    f = (pec + fold + line + abs_ + side) * front
    spine = -8.0 * np.exp(-(x / 17) ** 2) * smooth((y - 1120) / 50) * smooth((1530 - y) / 60)
    blade = 7.0 * g(88, 1432, 52, 62, 2.6) + 6.0 * g(128, 1330, 46, 78, 2.4) + 4.0 * g(36, 1190, 24, 80, 2.4)
    under = -3.0 * np.exp(-((y - (1362 + .35 * (ax - 80))) / 16) ** 2) * smooth((ax - 30) / 30) * smooth((150 - ax) / 40)
    return (f + (spine + blade + under) * back) * trunk


def noise(x, y, scale, seed):
    r = np.random.default_rng(seed)
    g = r.random((64, 64))
    u, v = (x / scale) % 64, (y / scale) % 64
    i, j = u.astype(int), v.astype(int)
    a, b = smooth(u - i), smooth(v - j)
    return ((g[j % 64, i % 64] * (1 - a) + g[j % 64, (i + 1) % 64] * a) * (1 - b) + (g[(j + 1) % 64, i % 64] * (1 - a) + g[(j + 1) % 64, (i + 1) % 64] * a) * b) * 2 - 1


def atlas(mesh, box, size):
    """Front and back of the T-pose side by side as texture coordinates (v up); the model point and normal of each texel."""
    x0, x1, y0, y1 = box
    w, h = size
    N = mesh.normals()
    fn = np.cross(mesh.V[mesh.F[:, 1]] - mesh.V[mesh.F[:, 0]], mesh.V[mesh.F[:, 2]] - mesh.V[mesh.F[:, 0]])
    fn *= np.sign((fn * N[mesh.F].sum(1)).sum(1))[:, None]
    back = fn[:, 2] < 0
    P = mesh.V[mesh.F]
    u = (P[..., 0] - x0) / (x1 - x0)
    v = (P[..., 1] - y0) / (y1 - y0)
    m = 3.0 / w  # a margin between the halves
    # two rows: the front above, the back below
    v = np.maximum(v, .03)  # (the hem's lowest edge would take the other half's first row)
    mesh.UV = np.stack([m + u * (1 - 2 * m), np.where(back[:, None], 0.0, .5) + (m + v * (1 - 2 * m)) * .5], -1)
    yy, xx = np.mgrid[0:h, 0:w]
    half = yy < h // 2
    X = x0 + ((xx + .5) / w - m) / (1 - 2 * m) * (x1 - x0)
    vv = np.where(half, 1 - (yy + .5) / (h / 2), 1 - (yy - h / 2 + .5) / (h / 2))
    Y = y0 + (vv - m) / (1 - 2 * m) * (y1 - y0)
    return X, Y, half


def texels(mesh, X, Y, front):
    """z and normal of the mesh's front or back surface at model (x, y), by its nearest vertices on that side."""
    N = mesh.normals()
    Z, M = np.zeros(X.shape), np.zeros(X.shape + (3,))
    for side in (True, False):
        s = (N[:, 2] >= -.1) if side else (N[:, 2] <= .1)
        d, j = cKDTree(mesh.V[s][:, :2]).query(np.stack([X, Y], -1)[front == side], k=5)
        w = 1 / (d ** 2 + 4)
        w /= w.sum(1, keepdims=True)
        Z[front == side] = (mesh.V[s][:, 2][j] * w).sum(1)
        M[front == side] = (N[s][j] * w[..., None]).sum(1)
    return Z, M / (np.linalg.norm(M, axis=-1, keepdims=True) + 1e-9)


def light(h, step):
    """Shade of a height map (mm, a texel `step` mm): lit from above, hollows darker."""
    gy, gx = np.gradient(h, step)
    lum = 1 + 1.1 * np.clip(gy, -.6, .6) - .15 * np.abs(gx)
    im = gaussian_filter(h, 14)
    return np.clip(lum + np.clip((h - im) * .035, -.3, .12), .35, 1.5)


def shirt_picture(mesh, size=(1024, 1024), colour=(41, 41, 45)):
    X, Y, front = atlas(mesh, (-360, 360, 1120, 1620), size)
    Z, N = texels(mesh, X, Y, front)
    step = 720.0 / size[0]
    P = np.stack([X, Y, Z], -1).reshape(-1, 3)
    h = relief(P, N.reshape(-1, 3)).reshape(X.shape) * 1.0
    ax = np.abs(X)
    # folds: from the armpit inwards, across the waist, round the sleeve
    wave = lambda a, p, s: np.sin(a / p + 2.2 * noise(X, Y, 70, s) + noise(X, Y, 26, s + 1))
    pit = smooth((1 - np.hypot((ax - 175) / 105, (Y - 1395) / 95)) * 1.6)
    h += 1.9 * pit * wave(.45 * (ax - 175) + .9 * (Y - 1395), 8.0, 3)
    hem = smooth((1235 - Y) / 70) * smooth((215 - ax) / 40)
    h += 1.7 * hem * wave(Y + .28 * ax * np.where(front, 1, -1), 9.0, 5)
    slv = smooth((ax - 215) / 40)
    h += 1.1 * slv * wave(ax + .45 * (Y - 1508), 9.0, 7)
    k = size[1] // 2
    nz = np.abs(N[..., 2])
    nz = np.concatenate([gaussian_filter(nz[:k], 5), gaussian_filter(nz[k:], 5)])
    plain = smooth((nz - .22) / .4)  # front and back meet plain
    h *= plain
    lum = np.empty_like(h)
    lum[:k], lum[k:] = light(h[:k], step), light(h[k:], step)
    lum = 1 + (lum - 1) * plain
    # seams: where the sleeve is sewn on, its hem and the shirt's, two rows of stitches
    for d, dark in ((np.abs(ax - (182 + .10 * np.abs(Y - 1490))), .62),):
        lum *= 1 - (1 - dark) * np.exp(-(d / 1.3) ** 2)
        lum *= 1 + .18 * np.exp(-((d - 3.2) / 1.2) ** 2)
    edge = float(np.abs(mesh.V[:, 0]).max())
    for d in (np.abs(ax - (edge - 20)),):
        lum *= 1 - .30 * np.exp(-(d / .9) ** 2) * (noise(X * 9, Y * 9, 11, 9) > -.5)
    r = np.random.default_rng(4)
    lum *= 1 + .05 * noise(X, Y, 90, 11) + .035 * noise(X, Y, 9, 12) + r.normal(0, .035, X.shape)
    im = np.clip(np.array(colour) * lum[..., None], 0, 255)
    return Image.fromarray(im.astype(np.uint8)).convert("RGBA")


def arm_picture(mesh, tone, size=(1024, 512)):
    X, Y, front = atlas(mesh, (-700, 700, 1400, 1620), size)
    ax = np.abs(X)
    Z, N = texels(mesh, X, Y, front)
    v = (Y - AXIS_Y) / 60
    g = lambda a, b, ra, rb, p=2.0: np.exp(-(((ax - a) / ra) ** 2 + ((v - b) / rb) ** 2) ** (p / 2))
    h = np.where(front,
                 7 * g(238, .1, 55, .9, 2.6) + 8 * g(352, .1, 62, .55, 2.6) + 6 * g(492, .35, 62, .45, 2.4) + 5 * g(505, -.45, 75, .38, 2.4) - 3.5 * g(437, 0, 12, .8),
                 7 * g(238, .1, 55, .9, 2.6) + 7 * g(318, .35, 62, .42, 2.6) + 6 * g(330, -.45, 66, .42, 2.6) + 5 * g(500, .1, 75, .7, 2.4) + 3 * g(437, .1, 16, .35) - 3 * g(418, .1, 12, .5))
    # a vein or two, hardly seen
    for s, a, b, c in ((1, 470, .25, 90), (2, 560, -.1, 70)):
        h += .55 * front * np.exp(-((v - (b + .16 * np.sin(ax / 23 + s))) / .035) ** 2) * smooth((c - np.abs(ax - a)) / 30)
    k = size[1] // 2
    lum = np.empty_like(h)
    st = 1400 / size[0]
    lum[:k], lum[k:] = light(h[:k], st), light(h[k:], st)
    lum = 1 + (lum - 1) * .62
    lum *= 1 - .10 * smooth((-N[..., 1] - .2) / .7)  # the under side
    im = np.array(tone) * lum[..., None]
    red = (.5 * bell(ax, 437, 24) + .25 * (noise(X, Y, 24, 21) * .5 + .5))[..., None]
    im = im * (1 - red * np.array([0.0, .07, .09])) * (1 + .018 * noise(X, Y, 5, 22))[..., None]
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8)).convert("RGBA")


def even_neck(mesh):
    """The neck opening's rim smoothed; its loop of vertices."""
    edges = T.boundary_edges(mesh.F)
    V = mesh.V
    lp = [l for l in T.loops([tuple(e) for e in edges]) if V[l][:, 1].mean() > 1440 and np.abs(V[l][:, 0]).max() < 190]
    if not lp:
        return None
    lp = max(lp, key=len)
    X = V[lp].copy()
    for _ in range(10):
        X += .5 * ((np.roll(X, 1, 0) + np.roll(X, -1, 0)) / 2 - X)
    D = np.zeros_like(V)
    D[lp] = X - V[lp]
    # the rows behind go along
    far, j = cKDTree(V[lp]).query(V)
    mesh.V = V + D[np.array(lp)[j]] * smooth(1 - far / 45)[:, None]
    return lp


def band(mesh, lp, hdr, width=15.0, out=3.2):
    """A ribbed band along the opening: a strip over the rim, its edge turned in."""
    V, N = mesh.V, mesh.normals()
    P, n = V[lp], N[lp]
    t = np.roll(P, -1, 0) - np.roll(P, 1, 0)
    t /= np.linalg.norm(t, axis=1, keepdims=True)
    mean = P.mean(0)
    away = np.cross(n, t)
    away *= np.sign(((P - mean) * away).sum(1))[:, None]
    for _ in range(6):
        away = (np.roll(away, 1, 0) + away + np.roll(away, -1, 0)) / 3
        n = (np.roll(n, 1, 0) + n + np.roll(n, -1, 0)) / 3
    away /= np.linalg.norm(away, axis=1, keepdims=True)
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    rows = [P - n * 5 - away * 1.0, P - away * 3 + n * (out * .3), P + away * 2 + n * out, P + away * (width - 3) + n * out, P + away * width + n * .2]
    m = len(lp)
    Q = np.concatenate(rows)
    F, UV = [], []
    along = np.concatenate([[0], np.cumsum(np.linalg.norm(np.roll(P, -1, 0) - P, axis=1))])
    for r in range(len(rows) - 1):
        for i in range(m):
            a, b, c, d = r * m + i, r * m + (i + 1) % m, (r + 1) * m + (i + 1) % m, (r + 1) * m + i
            F += [(a, b, c), (a, c, d)]
            UV += [[(0, 0)] * 3] * 2
    F = np.array(F)
    b = Mesh.__new__(Mesh)
    b.V, b.F, b.UV, b.W = Q, F, np.array(UV, float), np.concatenate([mesh.W[lp]] * len(rows))
    fn = np.cross(Q[F[:, 1]] - Q[F[:, 0]], Q[F[:, 2]] - Q[F[:, 0]])
    want = np.concatenate([n] * 5)[F[:, 0]] + 0
    if ((fn * want).sum(1) < 0).mean() > .5:
        b.F = F[:, ::-1]
    return b


def sit(Pc, w, shirt, bones, gap=3.0, chain=False, even=18.0):
    """Gear on the shirt again: each corner follows the shirt's points round it, and lies as near as it did at best."""
    V, N = shirt.V, shirt.normals()
    tree = cKDTree(V)
    P, inv = np.unique(np.round(Pc.reshape(-1, 3), 2), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    first = {}
    for i, k in enumerate(inv):
        first.setdefault(k, i)
    d, j = tree.query(P, k=6)
    f = 1 / (d ** 2 + 9)
    f /= f.sum(1, keepdims=True)
    near = (V[j] * f[..., None]).sum(1)
    n = (N[j] * f[..., None]).sum(1)
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    h = ((P - near) * n).sum(1)
    own = [w[first[k]] for k in range(len(P))]
    swings = np.array([any(b in HANG for b in o) for o in own])
    worn = ~swings & (h < 60)
    # how far the strap's own under side is off round each point
    t2 = cKDTree(P[worn])
    low = np.array([h[worn][q].min() if q else gap for q in t2.query_ball_point(P, 24)]) if worn.any() else np.full(len(P), gap)
    push = np.where(worn, gap - low, 0.0)
    for _ in range(3):
        push = np.where(worn, np.array([push[q].mean() if even <= 18 else .4 * push[q].mean() + .6 * push[q].max() for q in cKDTree(P).query_ball_point(P, even)]), push)
    share = worn * smooth((70 - h) / 30) * smooth((P[:, 1] - LOW) / 60)  # (what hangs under the arms stays as it was)
    D = n * (push * share)[:, None]
    # small things (a cartridge, a pendant, a buckle) go as a whole
    F = inv.reshape(-1, 3)
    root = list(range(len(P)))

    def find(i):
        while root[i] != i:
            root[i] = root[root[i]]
            i = root[i]
        return i
    for t in cKDTree(P).query_pairs(.6):
        root[find(t[0])] = find(t[1])
    for a_, b_, c_ in F:
        root[find(a_)] = find(c_)
        root[find(b_)] = find(c_)
    group = np.array([find(i) for i in range(len(P))])
    small = {}
    for g_ in () if chain or even > 18 else np.unique(group):
        k = np.nonzero(group == g_)[0]
        if np.ptp(P[k], axis=0).max() < SMALL and worn[k].all() and P[k][:, 1].min() > LOW:
            m = n[k].mean(0)
            m /= np.linalg.norm(m)
            if abs(m[2]) > .7:
                m = np.array([0.0, 0.0, np.sign(m[2])])  # (a row of them stays a row)
            D[k] = m * np.clip(gap + 3 - np.percentile(h[k], 4), -45, 40)
            c = np.argmin(((V - P[k].mean(0)) ** 2).sum(1))
            small.update((q, c) for q in k)
    W = (shirt.W[j] * f[..., None]).sum(1)
    if chain:  # its links stay together: one even move along it, and what hangs on it as a whole
        ring = cKDTree(P).query_ball_point(P, 40)
        up = np.clip(gap - h, 0, 40) * worn
        for _ in range(2):
            up = np.array([up[q].max() * .5 + up[q].mean() * .5 for q in ring])
        m = np.array([0, .15, 1.0]) * np.sign(P[:, 2:3] + 20)
        D = m * up[:, None]
        for _ in range(4):
            D = np.array([D[q].mean(0) for q in ring])
            W = np.array([W[q].mean(0) for q in ring])
        g_, c_ = np.unique(group, return_counts=True)
        ext = [np.ptp(P[group == q][:, 0]) * np.ptp(P[group == q][:, 1]) * (np.ptp(P[group == q], axis=0).max() < 120) for q in g_]
        k = P[:, 1] <= P[group == g_[int(np.argmax(ext))]][:, 1].max()
        D[k], W[k] = D[k].mean(0), W[k].mean(0)
        at = np.array([P[k][:, 0].mean(), P[k][:, 1].max(), P[k][:, 2].min()])
        D[k] += (P[k] - at) * (HANGS - 1)
    Q = P + D
    out = []
    low_ = smooth((P[:, 1] - LOW) / 60)
    for k in range(len(P)):
        if k in small:
            r_ = shirt.W[small[k]]
        else:
            r_ = W[k] * low_[k]
            for b, v in own[k].items():
                r_[b] += v * (1 - low_[k])
        out.append({int(b): float(r_[b]) for b in np.argsort(-r_)[:3] if r_[b] > .01} if worn[k] else own[k])
    print("gear: %d points, %d on the shirt, moved by up to %.0f mm" % (len(P), worn.sum(), np.linalg.norm(D, axis=1).max()))
    return Q[inv].reshape(Pc.shape), [out[k] for k in inv]


def tuck(Pc, w, shirt, depth=5.0):
    """The neck's skin where the shirt covers it: under the cloth and moving with it, its ragged edge out of sight."""
    V, N = shirt.V, shirt.normals()
    edge = V[np.unique(T.boundary_edges(shirt.F))]
    edge = edge[(edge[:, 1] > 1440) & (np.abs(edge[:, 0]) < 200)]
    P, inv = np.unique(np.round(Pc.reshape(-1, 3), 2), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    first = {}
    for i, k in enumerate(inv):
        first.setdefault(k, i)
    d, j = cKDTree(V).query(P, k=6)
    f = 1 / (d ** 2 + 4)
    f /= f.sum(1, keepdims=True)
    near, n = (V[j] * f[..., None]).sum(1), (N[j] * f[..., None]).sum(1)
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    h = ((P - near) * n).sum(1)
    beside = np.linalg.norm(P - near - n * h[:, None], axis=1)  # off the cloth sideways: in the opening
    far = cKDTree(edge).query(P)[0]
    share = smooth((14 - beside) / 12) * smooth((45 - np.abs(h)) / 15)
    Q = P - n * (np.maximum(h + depth, 0) * share)[:, None]
    W = (shirt.W[j] * f[..., None]).sum(1)
    out = []
    mix = np.maximum(share, smooth((70 - far) / 45) * .85)
    for k in range(len(P)):
        r_ = W[k] * mix[k]
        for b, v in w[first[k]].items():
            r_[b] += v * (1 - mix[k])
        out.append({int(b): float(r_[b]) for b in np.argsort(-r_)[:3] if r_[b] > .01})
    print("neck: %d points, %d under the shirt" % (len(P), (share > .5).sum()))
    return Q[inv].reshape(Pc.shape), [out[k] for k in inv]


def breast(P, N, t, w, shirt, rows=9, cols=13):
    """Skin down to the point of a V-neck, where the neck's ended above it and one saw through the body."""
    V = shirt.V
    front = V[(V[:, 2] > 0) & (np.abs(V[:, 0]) < 80) & (V[:, 1] > 1380)]
    y, x = np.meshgrid(np.linspace(1516, 1456, rows), np.linspace(-36, 36, cols), indexing="ij")
    Q = np.stack([x.ravel(), y.ravel()], -1)
    rim = shirt.V[np.unique(T.boundary_edges(shirt.F))]
    rim = rim[(rim[:, 2] > 0) & (rim[:, 1] > 1420) & (np.abs(rim[:, 0]) < 70)]
    low = rim[np.argmin(rim[:, 1])]
    neck = P.reshape(-1, 3)
    neck = neck[(np.abs(neck[:, 0]) < 12) & (neck[:, 1] > 1508) & (neck[:, 1] < 1530) & (neck[:, 2] > 0)]
    top = neck[np.argmax(neck[:, 2])]  # from the neck's front straight to under the rim's lowest point
    u = (Q[:, 1] - low[1]) / (top[1] - low[1])
    z = (low[2] - 6) * (1 - u) + (top[2] - 2) * u - Q[:, 0] ** 2 / 160
    d, j = cKDTree(front[:, :2]).query(Q)
    z = np.where(d < 9, np.minimum(z, front[j, 2] - 9), z)
    R = np.column_stack([Q, z])
    flat = P.reshape(-1, 3)
    skin = np.nonzero((flat[:, 2] > 0) & (flat[:, 1] > 1498) & (flat[:, 1] < 1540) & (np.abs(flat[:, 0]) < 60))[0]
    near = skin[cKDTree(flat[skin] * [1, .15, 0]).query(R * [1, .15, 0])[1]]
    uv = t.reshape(-1, 2)[near]
    dw, jw = cKDTree(V).query(R, k=4)
    fw = 1 / (dw ** 2 + 4)
    W = (shirt.W[jw] * (fw / fw.sum(1, keepdims=True))[..., None]).sum(1)
    F = [q for a in range(rows - 1) for b in range(cols - 1) for c in (a * cols + b,) for q in ((c, c + cols, c + cols + 1), (c, c + cols + 1, c + 1))]
    F = np.array(F)
    n = np.column_stack([R[:, 0] / 110, 0 * R[:, 0] + .25, 0 * R[:, 0] + 1])
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    add = [{int(b): float(W[i][b]) for b in np.argsort(-W[i])[:3] if W[i][b] > .01} for i in F.ravel()]
    print("skin in the V-neck: %d triangles" % len(F))
    return np.concatenate([P, R[F]]), np.concatenate([N, n[F]]), np.concatenate([t.reshape(-1, 3, 2), uv[F]]), list(w) + add


def finer(image, scale=4, paint=None):
    """A small picture larger: its blocks smoothed, edges crisp, a cloth's or leather's grain between them, mipmaps."""
    hd, d = image
    h, w = struct.unpack_from(">HH", hd)
    im = U.decode_gx(h, w, struct.unpack_from(">I", hd, 4)[0], d).convert("RGBA")
    a = np.asarray(im, float)
    rgb = gaussian_filter(a[..., :3], (.55, .55, 0))
    size = (w * scale, h * scale)
    big = np.stack([np.asarray(Image.fromarray(rgb[..., c].astype(np.float32)).resize(size, Image.BICUBIC)) for c in range(3)], -1)
    big += .7 * (big - gaussian_filter(big, (scale * .8, scale * .8, 0)))
    r_ = np.random.default_rng(6)
    grain = gaussian_filter(r_.normal(0, 1, size[::-1]), 1.0) * 3.2 + gaussian_filter(r_.normal(0, 1, size[::-1]), 2.6) * 5
    big *= 1 + .045 * grain[..., None]
    if paint is not None:
        big = paint(big)
    al = np.asarray(Image.fromarray(a[..., 3].astype(np.uint8)).resize(size, Image.BICUBIC)) > 127
    hdr = bytearray(hd)
    struct.pack_into(">II", hdr, 0x14, 5, 1)
    hdr[0x21], hdr[0x22] = 0, int(np.log2(max(size)))
    out = np.dstack([big.clip(0, 255), al * 255.0]).astype(np.uint8)
    return G.encode_image(Image.fromarray(out), bytes(hdr))


def calm(big):
    """Trousers without the hard spots a small picture gets when it is made larger; metal and boots as they are."""
    h, w = big.shape[:2]
    low = np.stack([gaussian_filter(big[..., c], h / 45) for c in range(3)], -1)
    out = low * .55 + big[: int(h * .7)].mean((0, 1)) * .30 + (big - low).clip(-60, 32) * .42
    y, x = np.mgrid[:h, :w]
    m = smooth((.645 - x / w) / .01) * smooth((.70 - y / h) / .01)
    return big * (1 - m[..., None]) + out * m[..., None]


def dim(big):
    """A jewel that does not shine by itself."""
    lum = big @ [.3, .59, .11]
    return (lum[..., None] + (big - lum[..., None]) * 1.25) * .5


def outward(P, N, t, w):
    """Closed pieces that were modelled inside out, turned: the game draws only outer sides, these were seen through."""
    V, inv = np.unique(np.round(P.reshape(-1, 3), 1), axis=0, return_inverse=True)
    F = inv.reshape(-1, 3)
    root = list(range(len(V)))

    def find(i):
        while root[i] != i:
            root[i] = root[root[i]]
            i = root[i]
        return i
    for a_, b_, c_ in F:
        root[find(a_)] = find(b_)
        root[find(b_)] = find(c_)
    group = np.array([find(f[0]) for f in F])
    turn = np.zeros(len(F), bool)
    for g_ in np.unique(group):
        k = group == g_
        Q = P[k] - P[k].reshape(-1, 3).mean(0)
        turn[k] = np.einsum("ij,ij->i", Q[:, 0], np.cross(Q[:, 1], Q[:, 2])).sum() < 0
    P, N, t, w = P.copy(), N.copy(), t.copy(), list(w)
    for k in np.nonzero(turn)[0]:
        P[k], N[k], t[k] = P[k][[0, 2, 1]], -N[k][[0, 2, 1]], t[k][[0, 2, 1]]
        w[k * 3 + 1], w[k * 3 + 2] = w[k * 3 + 2], w[k * 3 + 1]
    print("inside out: %d of %d triangles turned" % (turn.sum(), len(F)))
    return P, N, t, w


def waistband(Q, shirt, top=1095.0, gap=5.0):
    """The trousers' upper edge close to the shirt, where it stood off at the back."""
    V, N = shirt.V, shirt.normals()
    P = Q.reshape(-1, 3)
    d, j = cKDTree(V).query(P, k=4)
    h = ((P[:, None] - V[j]) * N[j]).sum(-1).mean(1)
    n = N[j].mean(1) * np.array([1.0, 0.0, 1.0])
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-9
    share = smooth((P[:, 1] - top) / 40) * (d[:, 0] < 70)
    print("waistband: up to %.0f mm nearer, %d points" % ((np.maximum(h - gap, 0) * share).max(), (share > 0).sum()))
    return (P - n * (np.clip(h - gap, 0, 45) * share)[:, None]).reshape(Q.shape)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src", type=Path)
    ap.add_argument("dst", type=Path)
    for n in ("--shirt", "--arms", "--legs"):
        ap.add_argument(n, type=int, required=True)
    ap.add_argument("--gear", default="")
    ap.add_argument("--neck", default="")
    ap.add_argument("--finer", default="", help="pictures of the body made larger: number=scale, ...")
    ap.add_argument("--chain", default="", help="of the gear, a necklace")
    a = ap.parse_args()
    arc = U.Archive(a.src.read_bytes(), ">")
    E = [bytes(arc.entry(i)) for i in range(len(arc.types))]
    bones = 256
    parts = B.model_corners(E[0])
    tex = lambda blob, p: blob[p + 0xC]
    hdr = lambda blob, p: bytearray(blob[p:p + 0x18])
    get = {tex(E[0], p): (p, P, N, t, w) for p, P, N, t, w in parts}

    def source(mat, split):
        p, P, N, t, w = get[mat]
        m = Mesh(P, t, w, bones)
        fn = np.cross(m.V[m.F[:, 1]] - m.V[m.F[:, 0]], m.V[m.F[:, 2]] - m.V[m.F[:, 0]])
        m.flip = (fn * N[:len(fn)].mean(1)).sum() < 0 if len(N) == len(fn) else None
        if m.flip:
            m.F = m.F[:, ::-1]
            m.UV = m.UV[:, ::-1]
        if split:
            m.split()
        return m
    shirt, arms = source(a.shirt, True), source(a.arms, True)
    print("shirt %d, arms %d triangles" % (len(shirt.F), len(arms.F)), shirt.flip, arms.flip)
    for m in (shirt, arms):
        m.V = field(m.V)
    lp = even_neck(shirt)
    print("the neck opening: %s points" % (lp and len(lp)))
    rim = np.zeros(len(shirt.V), bool)
    rim[np.unique(T.boundary_edges(shirt.F))] = True
    shirt.V = shirt.relax(shirt.V, np.where(rim, 0.0, .45), 3)
    shirt.V = shirt.V + shirt.normals() * (relief(shirt.V, shirt.normals()) * ~rim)[:, None]
    ax = np.abs(shirt.V[:, 0])
    share = smooth((ax - 85) / 40) * smooth((330 - ax) / 60) * smooth((shirt.V[:, 1] - 1340) / 50)
    shirt.W = shirt.relax(shirt.W, share, 34)
    # the texture of each, its number
    shirt_no = T.add_texture(E, shirt_picture(shirt))
    tone = np.array((214, 160, 128.0))
    if a.neck:
        e, t = map(int, a.neck.split(":"))
        h, d = G.tpl_images(E[1])[t]
        hh, ww = struct.unpack_from(">HH", h)
        im = np.asarray(U.decode_gx(hh, ww, struct.unpack_from(">I", h, 4)[0], d).convert("RGB"), float)
        for p, P, N, uv, w in B.model_corners(E[e]):
            if tex(E[e], p) == t:
                q = uv.reshape(-1, 2)
                c = im[np.clip(((1 - q[:, 1]) * hh).astype(int), 0, hh - 1), np.clip((q[:, 0] * ww).astype(int), 0, ww - 1)]
                tone = np.median(c[c.sum(1) > 200], axis=0)
    print("the skin's tone", tone.round())
    arms_no = T.add_texture(E, arm_picture(arms, tone))
    if a.finer:
        images = list(G.tpl_images(E[1]))
        for n_, k_ in (map(int, x.split("=")) for x in a.finer.split(",")):
            images[n_] = finer(images[n_], k_, calm if n_ == a.legs else dim if "6:%d" % n_ == a.chain else None)
        E[1] = G.build_tpl(images)
    new = []
    for p, P, N, t, w in parts:
        m, h = tex(E[0], p), hdr(E[0], p)
        if m in (a.shirt, a.arms):
            mesh = shirt if m == a.shirt else arms
            h[0xC], h[0xD], h[0xE] = (shirt_no if m == a.shirt else arms_no), 0xFF, 0xFF
            new.append(mesh.corners(h))
            if m == a.shirt and lp:
                b = band(shirt, lp, h)
                b.UV[:] = (.5, .97)
                new.append(b.corners(h))
        elif m == a.legs:
            new.append((bytes(h), waistband(field(P.reshape(-1, 3)).reshape(P.shape), shirt), N, t, w))
        else:
            Q = P if P[..., 1].min() > 1590 else field(P.reshape(-1, 3)).reshape(P.shape)
            new.append((bytes(h), Q, N, t, w))
    flip = lambda c, f: (c[0], c[1][:, ::-1], c[2][:, ::-1], c[3][:, ::-1], [c[4][i * 3 + k] for i in range(len(c[1])) for k in (2, 1, 0)]) if f else c
    new = [flip(c, c[0][0xC] in (shirt_no, arms_no) and {shirt_no: shirt, arms_no: arms}[c[0][0xC]].flip) for c in new]
    E[0], n, k = T.build(E[0], [], None, extra=new)
    gear = {tuple(map(int, g.split(":"))) for g in a.gear.split(",") if g}
    for e in (6, 9, 12):
        cs, touched = [], False
        for p, P, N, t, w in B.model_corners(E[e]):
            if "%d:%d" % (e, tex(E[e], p)) == a.chain:
                P, N, t, w = outward(P, N, t, w)
                touched = True
            Q = field(P.reshape(-1, 3)).reshape(P.shape) if P[..., 1].max() < 1900 and np.abs(P[..., 0]).max() < 400 else P
            if (e, tex(E[e], p)) in gear:
                Q, w = sit(Q, w, shirt, bones, chain="%d:%d" % (e, tex(E[e], p)) == a.chain)
            elif a.neck == "%d:%d" % (e, tex(E[e], p)):
                Q, w = tuck(Q, w, shirt)
                Q, N, t, w = breast(Q, N, t, w, shirt)
            touched |= len(Q) != len(P) or np.abs(Q - P).max() > .01
            cs.append((bytes(hdr(E[e], p)), Q, N, t, w))
        if touched:
            E[e], n, k = T.build(E[e], [], None, extra=cs)
    data = U.build_archive(arc, U.build_body(E, arc.types))
    a.dst.parent.mkdir(parents=True, exist_ok=True)
    a.dst.write_bytes(data)
    print("%s: %d bytes" % (a.dst, len(data)))


if __name__ == "__main__":
    main()
