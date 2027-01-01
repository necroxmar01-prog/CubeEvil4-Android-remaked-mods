#!/usr/bin/env python3
"""An outfit out of parts of several skins that share Leon's skeleton.

  skin_mix.py BASE.drs OUT.drs --head BODY.drs --neck 6:22 [--keep "0:8 6:9"]
      --part FILE@e:t[@to][@x0,x1,y0,y1][@sit|@chain] ...

BASE gives the costume's own files (pl00, pl09 differ there) and, with --keep, its clothes; HEAD gives the head and its
pictures (models 2..5). Each --part is the part with texture t of model e of FILE: into model `to` (0 or 6; its own
without), only whole pieces whose middle lies in the box (|x|, y), laid on the body's shirt (--shirt) if `sit`, or as
a necklace if `chain`. Pictures go over as they are; --recolour N=... takes the colour out of picture N of BASE.
"""
import argparse
import struct
from pathlib import Path

import numpy as np

import skin_athletic as A

U, B, T, G = A.U, A.B, A.T, A.G


def entries(path):
    arc = U.Archive(Path(path).read_bytes(), ">")
    return arc, [bytes(arc.entry(i)) for i in range(len(arc.types))]


def pair(s):
    return tuple(int(x) for x in s.split(":"))


def pieces(P):
    """A number for each triangle's piece (triangles joined at their corners)."""
    V, inv = np.unique(np.round(P.reshape(-1, 3), 1), axis=0, return_inverse=True)
    F, root = inv.reshape(-1, 3), list(range(len(V)))

    def find(i):
        while root[i] != i:
            root[i] = root[root[i]]
            i = root[i]
        return i
    for a, b, c in F:
        root[find(a)] = find(b)
        root[find(b)] = find(c)
    return np.array([find(f[0]) for f in F])


def slim(P):
    """A jacket or armour cut for a broader body: chest and sleeves nearer to ours, the collar and the hem's length as they are."""
    Q = np.asarray(P, float).copy().reshape(-1, 3)
    x, y, z = Q.T.copy()
    ax = np.abs(x)
    trunk = A.smooth((230 - ax) / 70) * A.smooth((y - 960) / 80) * A.smooth((1610 - y) / 50)
    Q[:, 0] = x * (1 - .05 * trunk)
    Q[:, 2] = z + (z + 18) * -.11 * trunk
    arm = A.smooth((ax - 165) / 60) * A.smooth((y - 1330) / 60)
    k = A.curve(ax, [(160, 1), (200, .94), (260, .86), (440, .84), (560, .88), (640, .95), (700, 1)]) - 1
    Q[:, 1] += (y - A.AXIS_Y) * k * arm
    Q[:, 2] += (Q[:, 2] - A.AXIS_Z) * k * arm
    Q[:, 1] -= 9 * A.smooth((y - 1520) / 50) * A.smooth((ax - 100) / 50) * A.smooth((300 - ax) / 80)
    return Q.reshape(np.shape(P))


def fitted(coats, shirt, keep=.38, gap=7.0):
    """A padded coat as thin leather (DevJunior, 01.01.2027: "le queda muy gruesa"): every layer nearer to the shirt by the same
    rule, so that their order stays. In place."""
    V, N = shirt.V, shirt.normals()
    tree = A.cKDTree(V)
    al = np.unique(np.round(np.concatenate([P.reshape(-1, 3) for P in coats]), 1), axis=0)
    d, j = tree.query(al, k=10)
    f = 1 / (d ** 2 + 60)
    f /= f.sum(1, keepdims=True)
    n = (N[j] * f[..., None]).sum(1)
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-9
    h = ((al - (V[j] * f[..., None]).sum(1)) * n).sum(1)
    neck = A.smooth((al[:, 1] - 1540) / 45) * A.smooth((150 - np.abs(al[:, 0])) / 40)
    ax = np.abs(al[:, 0])
    keep = keep + (.68 - keep) * np.maximum(A.bell(ax, 195, 45) * A.smooth((al[:, 1] - 1480) / 50), A.smooth((ax - 285) / 60))  # seam, cuff
    in_ = np.clip(h - gap, 0, 70) * (1 - keep) * (1 - neck)
    D = -n * in_[:, None]
    near = A.cKDTree(al).query_ball_point(al, 26)  # (even over a hand's breadth: no dents)
    for _ in range(2):
        D = np.array([D[q].mean(0) for q in near])
    hash_ = {tuple(q): i for i, q in enumerate(al)}
    for P in coats:
        Q = P.reshape(-1, 3)
        k = [hash_[tuple(q)] for q in np.round(Q, 1)]
        R = Q + D[k]
        if np.abs(Q[:, 0]).min() > 150:  # a sleeve: its head further under the coat's shoulder, the seam stays shut
            R[:, 0] -= np.sign(R[:, 0]) * 14 * A.smooth((225 - np.abs(R[:, 0])) / 35)
        P[:] = R.reshape(P.shape)
    print("coat: %.0f mm nearer in the middle, up to %.0f" % (np.median(np.linalg.norm(D, axis=1)), np.linalg.norm(D, axis=1).max()))


def low_collar(coats, base=1588.0, height=.5, thick=.45):
    """A coat's collar lower and thinner (DevJunior, 01.01.2027: "parece muy gruesa del cuello y está muy alto"). In place."""
    axis = np.array([0, -18.0])
    near = lambda Q: A.smooth((Q[:, 1] - base) / 14) * A.smooth((140 - np.hypot(Q[:, 0], Q[:, 2] - axis[1])) / 20)
    R = np.concatenate([P.reshape(-1, 3) for P in coats])
    R = R[near(R) > .5]
    ang, far = np.arctan2(R[:, 0], R[:, 2] - axis[1]), np.hypot(R[:, 0], R[:, 2] - axis[1])
    for P in coats:
        Q = P.reshape(-1, 3).copy()
        k = near(Q)
        i = np.nonzero(k > 0)[0]
        a, f = np.arctan2(Q[i, 0], Q[i, 2] - axis[1]), np.hypot(Q[i, 0], Q[i, 2] - axis[1])
        d = np.abs((a[:, None] - ang + np.pi) % (2 * np.pi) - np.pi)
        inner = np.array([far[x < .22].min() if (x < .22).any() else g for x, g in zip(d, f)])
        g = (inner + (f - inner) * thick) / f
        Q[i, 0] *= 1 + (g - 1) * k[i]
        Q[i, 2] = axis[1] + (Q[i, 2] - axis[1]) * (1 + (g - 1) * k[i])
        Q[i, 1] -= np.maximum(Q[i, 1] - base, 0) * (1 - height) * A.smooth((140 - f) / 20)
        P[:] = Q.reshape(P.shape)
    print("collar: %d corners lower, top now %.0f" % (len(R), max(P[..., 1][np.hypot(P[..., 0], P[..., 2] + 18) < 115].max(initial=0) for P in coats)))


def lining(coats, gap=4.0, axis=(0, 0, -18)):
    """A coat's inner side under its outer one (DevJunior, 01.01.2027, pictures of the Studio: dark patches on the coat's flank):
    both are coarse, and between their corners the lining came out through the leather. coats: lists of triangles, changed."""
    axis = np.array(axis, float)
    flat = lambda q: (q - axis) * [1, 0, 1]
    inner, shell = [], []
    for P in coats:
        n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
        k = (n * flat(P.mean(1))).sum(1) < 0
        inner.append(k)
        shell.append(P[~k])
    shell = np.concatenate(shell)
    held = {tuple(q) for q in np.round(shell.reshape(-1, 3), 1)}  # the edges, where both meet
    f = [(a / 8, b / 8) for a in range(9) for b in range(9 - a)]
    B_ = np.array([(1 - u - v, u, v) for u, v in f])
    most = 0
    for P, k in zip(coats, inner):
        if not k.any():
            continue
        Q = P[k]
        V, inv = np.unique(np.round(Q.reshape(-1, 3), 1), axis=0, return_inverse=True)
        inv = inv.reshape(-1, 3)
        free = np.array([tuple(v) not in held for v in V]) & (V[:, 1] > 1100) & (V[:, 1] < 1560) & (np.abs(V[:, 0]) < np.where(V[:, 1] > 1390, 165, 230))
        for _ in range(6):
            S = np.einsum("sk,tkc->tsc", B_, V[inv])
            d = flat(S.reshape(-1, 3))
            far = np.linalg.norm(d, axis=1)
            d /= far[:, None] + 1e-9
            at = axis + S.reshape(-1, 3) * [0, 1, 0]
            z = 320 - rays(at + d * 320, -d, shell, 320.0)
            over = np.where(np.isfinite(z) & (z - far < gap) & (z - far > -40), gap - (z - far), 0).reshape(S.shape[:2])
            # a triangle's corners go in by what its points need, each by its share
            need = np.zeros(len(V))
            for c in range(3):
                np.maximum.at(need, inv[:, c], (over * (B_[:, c] > .2)).max(1))
            need *= free
            if need.max() < .3:
                break
            most = max(most, need.max())
            dv = flat(V)
            V = V - dv / (np.linalg.norm(dv, axis=1, keepdims=True) + 1e-9) * need[:, None]
        P[k] = V[inv]
    print("lining: up to %.0f mm further in" % most)


def boxed(c, box):
    P, N, t, w = c
    g, keep = pieces(P), np.zeros(len(P), bool)
    for q in np.unique(g):
        k = g == q
        R = P[k].reshape(-1, 3)
        x, y = np.abs(R[:, 0]).mean(), R[:, 1].mean()
        keep[k] = box[0] <= x <= box[1] and box[2] <= y <= box[3]
    k = np.nonzero(keep)[0]
    return P[k], N[k], t[k], [w[i * 3 + j] for i in k for j in range(3)]


def strap_out(P, w, by=14.0):
    """The small pieces across the back of a vest's waist: out of its cloth, and moving with it."""
    g = pieces(P)
    name, n = np.unique(g, return_counts=True)
    cloth = np.nonzero(g == name[np.argmax(n)])[0]
    C = P[cloth].reshape(-1, 3)
    at = [i * 3 + j for i in cloth for j in range(3)]
    tree = A.cKDTree(C)
    P, w = P.copy(), list(w)
    for q in name:
        k = np.nonzero(g == q)[0]
        R = P[k].reshape(-1, 3)
        if len(k) > 40 or R[:, 2].mean() > -60 or not 1150 < R[:, 1].mean() < 1260 or np.abs(R[:, 0]).max() > 110:
            continue
        for i in k:
            for j in range(3):
                w[i * 3 + j] = w[at[tree.query(P[i, j])[1]]]
        P[k] += (0, 0, -by)
    return P, w


def stretched(c, times=2):
    """Four triangles for one where `lowered` draws the straps long, so that they follow the back's curve."""
    P, N, t, w = c
    t = np.asarray(t, float).reshape(-1, 3, 2)
    for _ in range(times):
        g = pieces(P)
        long_ = np.zeros(len(P), bool)
        for q in np.unique(g):
            R = P[g == q].reshape(-1, 3)
            if R[:, 2].max() > 0 and R[:, 1].max() > 1595 and R[:, 2].min() < -60:
                long_ |= (g == q) & (P[..., 2].min(1) < -25) & (P[..., 2].max(1) > -100) & (P[..., 1].max(1) > 1535)
        Po, No, To, Wo = [], [], [], []
        for i in np.nonzero(long_)[0]:
            a = [(P[i, k], N[i, k], t[i, k], w[i * 3 + k]) for k in range(3)]
            m = [tuple((a[j][v] + a[k][v]) / 2 for v in range(3)) + ({b: (a[j][3].get(b, 0) + a[k][3].get(b, 0)) / 2 for b in set(a[j][3]) | set(a[k][3])},)
                 for j, k in ((0, 1), (1, 2), (2, 0))]
            for tri in ((a[0], m[0], m[2]), (m[0], a[1], m[1]), (m[2], m[1], a[2]), (m[0], m[1], m[2])):
                for v in tri:
                    Po.append(v[0]), No.append(v[1]), To.append(v[2]), Wo.append(v[3])
        k = np.nonzero(~long_)[0]
        w = [w[i * 3 + j] for i in k for j in range(3)] + Wo
        P, N, t = (np.concatenate([x[k], np.array(y).reshape(-1, 3, x.shape[-1])]) for x, y in ((P, Po), (N, No), (t, To)))
    return P, N, t, w


def lowered(P, shirt, by):
    """An armour's back panel further down (DevJunior, 01.01.2027: "casi pegada a la nuca, debería ser por donde están los dorsales"):
    the panel goes as it is, the straps over the shoulders grow down to it, those to the flanks turn about their lower ends."""
    V, N = shirt.V, shirt.normals()
    k = N[:, 2] < -.15
    back, tree = A.cKDTree(V[k][:, :2]), A.cKDTree(V)

    def depth(q):
        d, j = back.query(q[:, :2], k=6)
        f = 1 / (d ** 2 + 16)
        return (V[k][j, 2] * f).sum(1) / f.sum(1)
    Q = np.asarray(P, float).copy()
    g = pieces(P)
    for q in np.unique(g):
        m = g == q
        R = Q[m].reshape(-1, 3)
        lo, hi = R.min(0), R.max(0)
        if hi[2] > 0 and hi[1] < 1595 or hi[1] < 1480 or lo[2] > -60:
            continue
        side = np.sign(R[:, 0].mean())
        z0 = depth(R)
        if hi[2] > 0:  # the panel with the straps over the shoulders
            s = A.smooth((-R[:, 2] - 38) / 50)
            T_ = R - np.outer(s, [0, by, 0])
            f = A.smooth(s * 2.5)
            T_[:, 2] = R[:, 2] * (1 - f) + (depth(T_) + np.clip(R[:, 2] - z0, -14, 8) - 5 * s * (1 - s) * 4) * f
        elif np.ptp(R[:, 1]) > 110:  # a strap to the flank
            a = np.array([side * 172, 1398.0])
            b = np.array([side * 76, 1542.0])
            c = b - [0, by]
            u, v = (b - a) / np.linalg.norm(b - a), (c - a) / np.linalg.norm(c - a)
            L, W = (R[:, :2] - a) @ u, (R[:, :2] - a) @ np.array([-u[1], u[0]])
            L = np.where(L > 0, L * np.linalg.norm(c - a) / np.linalg.norm(b - a), L)
            T_ = R.copy()
            turned = a + np.outer(L, v) + np.outer(W, [-v[1], v[0]])
            f = A.smooth((R[:, 1] - 1396) / 30)[:, None]  # its lower end stays in the buckle
            # its thickness stays: each corner as far off the cloth, along the cloth's own direction, as it was
            d, j = tree.query(R)
            n = N[j]
            off = ((R - V[j]) * n).sum(1)
            T_[:, :2] = turned
            T_[:, 2] = depth(T_)
            d, j = tree.query(T_, k=8)
            e = 1 / (d ** 2 + 20)
            e /= e.sum(1, keepdims=True)
            n = (N[j] * e[..., None]).sum(1)
            n /= np.linalg.norm(n, axis=1, keepdims=True)
            T_ = (V[j] * e[..., None]).sum(1) + n * off[:, None]
            T_ = R * (1 - f) + T_ * f
        else:  # buckles and loops go along as they are
            c = R.mean(0, keepdims=True)
            a, b = np.array([side * 172, 1398.0]), np.array([side * 76, 1542.0])
            t_ = np.clip((c[0, 1] - 1398) / 144, 0, 1)
            e = c - [[0, by * t_, 0]]
            T_ = R + e - c
            T_[:, 2] += (depth(e) - depth(c))[0]
        Q[m] = T_.reshape(-1, 3, 3)
    print("back panel: %.0f mm further down, %d corners" % (by, (np.abs(Q - P).max(-1) > .5).sum()))
    return Q


def reddened(image, tris, light=1.75, soft=1.2):
    """A picture with the triangles given (texture coordinates) in the harness's red leather."""
    from PIL import Image, ImageDraw
    hd, d = image
    h, w, f = struct.unpack_from(">HHI", hd)
    im = np.asarray(U.decode_gx(h, w, f, d).convert("RGBA"), float)
    mask = Image.new("L", (w, h))
    dr = ImageDraw.Draw(mask)
    if isinstance(tris, list) and len(tris) == 2 and np.ndim(tris[0]) == 1:  # a frame: outer and inner box
        for q, v in zip(tris, (255, 0)):
            dr.rectangle([q[0] * w, q[1] * h, q[2] * w, q[3] * h], fill=v)
        tris = []
    for t in tris:
        t = t - np.floor(t.mean(0))
        dr.polygon([(float(x) * w, (1 - float(y)) * h) for x, y in t], fill=255, outline=255)
    m = A.gaussian_filter(np.asarray(mask, float) / 255, soft)[..., None]
    lum = (im[..., :3] @ [.3, .59, .11])[..., None]
    red = (lum * light + 8) * np.array([1.0, .27, .24])
    out = np.dstack([im[..., :3] * (1 - m) + red * m, im[..., 3:]])
    return G.encode_image(Image.fromarray(out.clip(0, 255).astype(np.uint8)), bytes(hd))


def rays(O, D, over, far):
    """How far from each point O along D the first triangle of `over` is (inf: none before `far`)."""
    a, e1, e2 = over[:, 0], over[:, 1] - over[:, 0], over[:, 2] - over[:, 0]
    out = np.full(len(O), np.inf)
    for i in range(0, len(O), 200):
        d = np.repeat(D[i:i + 200, None], len(a), 1)
        h = np.cross(d, e2[None])
        det = (h * e1).sum(-1)
        f = np.where(np.abs(det) > 1e-6, 1 / np.where(np.abs(det) > 1e-6, det, 1), 0)
        s = O[i:i + 200, None] - a
        u = f * (s * h).sum(-1)
        q = np.cross(s, e1[None])
        v, z = f * (d * q).sum(-1), f * (e2 * q).sum(-1)
        z[~((f != 0) & (u >= 0) & (v >= 0) & (u + v <= 1) & (z > 0) & (z < far))] = np.inf
        out[i:i + 200] = z.min(1)
    return out


def covered(c, over, inside=30.0, outside=60.0, sleeve=0.0, under=7.0, a_rows=6):
    """Cloth under `over` (a vest, a jacket): pressed below it, and left out where it cannot be seen."""
    P, N, t, w = c
    V, inv = np.unique(np.round(P.reshape(-1, 3), 1), axis=0, return_inverse=True)
    F = inv.reshape(-1, 3)
    n = np.zeros_like(V)
    np.add.at(n, F.ravel(), N.reshape(-1, 3))
    n /= np.linalg.norm(n, axis=1, keepdims=True) + 1e-9
    z = rays(V - n * inside, n, over, inside + outside)
    hit = np.isfinite(z)
    press = np.where(hit, np.clip(under - (z - inside), 0, 35), 0)
    near = A.cKDTree(V).query_ball_point(V, 22)
    for _ in range(2):
        press = np.maximum(press * .9, [press[q].mean() for q in near])
    moved = V - n * press[:, None]
    for _ in range(a_rows):  # these rows stay under the edge
        k = hit[F].all(1)
        bad = np.unique(F[~k])
        hit[bad] = False
    gone = hit[F].all(1)
    if sleeve:
        gone |= np.abs(V[F][..., 0]).min(1) > sleeve
    k = np.nonzero(~gone)[0]
    print("under the clothes: %d of %d triangles left out, the rest pressed by up to %.0f mm" % (gone.sum(), len(F), press.max()))
    return moved[F[k]], N[k], t[k], [w[i * 3 + j] for i in k for j in range(3)]


def collar(P, over, top=1700.0, gap=16.0):
    """Hair inside a high collar instead of through it."""
    R = P.reshape(-1, 3).copy()
    k = np.nonzero((R[:, 1] < top) & (R[:, 2] < 20))[0]
    axis = np.stack([0 * k, R[k, 1], 0 * k - 15.0], -1)
    d = R[k] - axis
    far = np.linalg.norm(d, axis=1)
    d /= far[:, None] + 1e-9
    z = rays(axis, d, over, 200.0) - gap
    m = z < far
    R[k[m]] = axis[m] + d[m] * z[m][:, None]
    print("collar: %d corners of hair drawn in by up to %.0f mm" % (m.sum(), (far - z)[m].max() if m.any() else 0))
    return R.reshape(P.shape)


def worn_over(Pc, w, shirt, coat, coat_w, gap=2.6, reach=110.0):
    """A harness made for the shirt, worn over a coat: each point goes out as far as the coat's outermost cloth lies there, a
    strap across the coat's opening stays taut, cartridges, buckles and holsters go as a whole."""
    V, N = shirt.V, shirt.normals()
    P, inv = np.unique(np.round(Pc.reshape(-1, 3), 2), axis=0, return_inverse=True)
    inv = inv.reshape(-1)
    g = np.zeros(len(P), int)
    g[inv] = np.repeat(pieces(Pc), 3)
    d, j = A.cKDTree(V).query(P, k=12)
    f = (1 / (d ** 2 + 60))[..., None]
    n = (N[j] * f).sum(1)
    n /= np.linalg.norm(n, axis=1, keepdims=True)
    base = (V[j] * f).sum(1) / f.sum(1)
    h = ((P - base) * n).sum(1)
    C = coat.mean(1)
    cloth = ~((C[:, 1] > 1598) & (np.abs(C[:, 0]) < 112)) & (np.abs(C[:, 0]) < 235)  # without the collar and the sleeves
    T_ = coat[cloth]
    # the outermost cloth: looking in from outside
    z = reach - rays(base + n * reach, -n, T_, reach + 25)
    found = np.isfinite(z)
    near = A.cKDTree(P)
    low = np.array([h[q].min() for q in near.query_ball_point(P, 20)])
    need = np.where(found, z + gap - low, -np.inf)
    ring = near.query_ball_point(P, 24)
    push = np.array([need[q].max() for q in ring])
    for _ in range(40):  # across the opening: from both sides
        gaps = ~np.isfinite(push)
        if not gaps.any():
            break
        push[gaps] = [np.mean(v) if len(v := push[ring[i]][np.isfinite(push[ring[i]])]) else -np.inf for i in np.nonzero(gaps)[0]]
    push = np.where(np.isfinite(push), push, 0)
    for _ in range(4):
        push = np.array([push[q].mean() for q in ring])
        n = np.array([n[q].mean(0) for q in near.query_ball_point(P, 14)])
        n /= np.linalg.norm(n, axis=1, keepdims=True)
    push = np.maximum(push, np.where(found, z + gap - low, -1e9))
    D = n * push[:, None]
    flat, cw = coat.reshape(-1, 3), coat_w
    dw, jw = A.cKDTree(flat).query(P + D, k=6)
    W = np.zeros((len(P), 256))
    for a in range(6):
        for i in range(len(P)):
            for b, v in cw[jw[i, a]].items():
                W[i, b] += v / (dw[i, a] ** 2 + 30)
    W /= W.sum(1, keepdims=True)
    for _ in range(2):
        W = np.array([W[q].mean(0) for q in near.query_ball_point(P, 22)])
    names, count = np.unique(pieces(Pc), return_counts=True)
    for q in names:  # whole pieces
        k = np.nonzero(g == q)[0]
        if np.ptp(P[k], axis=0).max() < 215:
            m = n[k].mean(0)
            m /= np.linalg.norm(m)
            if abs(m[2]) > .7:
                m = np.array([0, 0, np.sign(m[2])])
            if count[names == q][0] > 90 and found[k].any():  # a holster: all of it outside the cloth
                side = np.array([np.sign(P[k][:, 0].mean()), 0, 0]) * .9 + m * .3
                side /= np.linalg.norm(side)
                deep = np.clip(z[k][found[k]] + gap - h[k][found[k]], 0, 60)
                D[k] = side * np.percentile(deep, 96)
            elif len(names) > 1 and count.max() > 300:  # a buckle goes with the strap's end
                strap = np.nonzero(g == names[np.argmax(count)])[0]
                at = strap[np.argsort(((P[strap] - P[k].mean(0)) ** 2).sum(1))[:10]]
                D[k] = D[at].mean(0)
            else:
                D[k] = m * np.percentile(push[k], 85)
            W[k] = W[k].mean(0)
    print("worn over: %d points, out by %.0f to %.0f mm" % (len(P), np.linalg.norm(D, axis=1).min(), np.linalg.norm(D, axis=1).max()))
    out = [{int(b): float(W[i][b]) for b in np.argsort(-W[i])[:3] if W[i][b] > .01} for i in range(len(P))]
    return (P + D)[inv].reshape(Pc.shape), [out[i] for i in inv]


def clip(c, keep):
    """The triangles of a part cut by a plane: what keep(points) > 0 says stays, new corners between the old ones."""
    P, N, t, w = c
    t = t.reshape(-1, 3, 2)
    Po, No, To, Wo = [], [], [], []
    for i in range(len(P)):
        d = keep(P[i])
        ring = []
        for a in range(3):
            b = (a + 1) % 3
            if d[a] > 0:
                ring.append((P[i, a], N[i, a], t[i, a], w[i * 3 + a]))
            if (d[a] > 0) != (d[b] > 0):
                f = d[a] / (d[a] - d[b])
                wa, wb = w[i * 3 + a], w[i * 3 + b]
                ring.append((P[i, a] * (1 - f) + P[i, b] * f, N[i, a] * (1 - f) + N[i, b] * f, t[i, a] * (1 - f) + t[i, b] * f,
                             {q: wa.get(q, 0) * (1 - f) + wb.get(q, 0) * f for q in set(wa) | set(wb)}))
        for k in range(1, len(ring) - 1):
            for q in (ring[0], ring[k], ring[k + 1]):
                Po.append(q[0]), No.append(q[1]), To.append(q[2]), Wo.append(q[3])
    return np.array(Po).reshape(-1, 3, 3), np.array(No).reshape(-1, 3, 3), np.array(To).reshape(-1, 3, 2), Wo


def shortened(c, at, arm=None, hem=24.0, thick=3.5, turns=40):
    """A coat's sleeve cut at |x| = at, with a hem of its own turned in (DevJunior, 01.01.2027: "recórtale las mangas")."""
    side = np.sign(c[0][..., 0].mean())
    P, N, t, w = clip(c, lambda q: at - np.abs(q[:, 0]))
    if arm is not None:  # its end moves as the arm in it does, or the bent elbow comes through
        d, j = A.cKDTree(arm.V).query(P.reshape(-1, 3))
        k = A.smooth((np.abs(P.reshape(-1, 3)[:, 0]) - (at - 110)) / 70)
        w = [{b: v.get(b, 0) * (1 - f) + arm.W[q, b] * f for b in set(v) | set(np.nonzero(arm.W[q] > .01)[0].tolist())} for v, f, q in zip(w, k, j)]
    c = (P, N, t, w)
    axis = np.array([A.AXIS_Y, A.AXIS_Z])

    def ring(x):
        """The sleeve's section at |x| = x, even by angle: points, texture, weights."""
        q = []
        for i in range(len(P)):
            d = np.abs(P[i, :, 0]) - x
            for a in range(3):
                b = (a + 1) % 3
                if d[a] * d[b] <= 0 and abs(d[a] - d[b]) > 1e-6:
                    f = d[a] / (d[a] - d[b])
                    wa, wb = w[i * 3 + a], w[i * 3 + b]
                    q.append((P[i, a] * (1 - f) + P[i, b] * f, t[i, a] * (1 - f) + t[i, b] * f, {k: wa.get(k, 0) * (1 - f) + wb.get(k, 0) * f for k in set(wa) | set(wb)}))
        R = np.array([g[0][1:] for g in q]) - axis
        far, ang = np.linalg.norm(R, axis=1), np.arctan2(R[:, 1], R[:, 0])
        out = []
        for a in np.arange(turns) * 2 * np.pi / turns:
            d = np.abs((ang - a + np.pi) % (2 * np.pi) - np.pi)
            lo = ((ang - a + np.pi) % (2 * np.pi) - np.pi) <= 0
            i, j = (np.argmin(np.where(m, d, 9)) for m in (lo, ~lo))
            f = d[i] / (d[i] + d[j] + 1e-9)
            k = i if f < .5 else j
            out.append((far[i] * (1 - f) + far[j] * f, a, q[k][1], q[k][2]))
        return out
    top, end = ring(at - hem), ring(at - .5)
    rows = [(top, at - hem, .0), (top, at - hem + 1.5, thick), (end, at - 1, thick), (end, at + 1, thick - 2), (end, at - 1, -thick), (top, at - hem * 2, -thick)]
    grid = np.array([[[side * x, axis[0] + np.cos(g[1]) * (g[0] + o), axis[1] + np.sin(g[1]) * (g[0] + o)] for g in rg] for rg, x, o in rows])
    Po, No, To, Wo = [], [], [], []
    for a in range(len(rows) - 1):
        for i in range(turns):
            j = (i + 1) % turns
            for tri in (((a, i), (a, j), (a + 1, j)), ((a, i), (a + 1, j), (a + 1, i))):
                q = np.array([grid[k] for k in tri])
                n = np.cross(q[1] - q[0], q[2] - q[0])
                out_ = np.array([0, *(q.mean(0)[1:] - axis)])
                want = -out_ if a == 4 else np.array([side, 0, 0]) if a == 3 else out_
                if n @ want < 0:
                    tri, q, n = tri[::-1], q[::-1], -n
                Po.append(q)
                uv = np.array([rows[k[0]][0][k[1]][2] for k in tri])
                To.append(np.where(np.ptp(uv, axis=0) > .25, uv[0], uv))
                Wo.extend(rows[k[0]][0][k[1]][3] for k in tri)
                for k in tri:
                    u = np.array([0, np.cos(rows[0][0][k[1]][1]), np.sin(rows[0][0][k[1]][1])])
                    u = (-u if a == 4 else u + np.array([side, 0, 0]) * (1.2 if a == 3 else 0))
                    No.append(u / np.linalg.norm(u))
    print("sleeve cut at %.0f mm, %d triangles in its hem" % (at, len(Po)))
    return joined(c, (np.array(Po), np.array(No).reshape(-1, 3, 3), np.array(To), Wo))


def joined(*cs):
    return tuple(np.concatenate([c[k].reshape((-1, 3) + c[k].shape[-1:]) for c in cs]) for k in range(3)) + (sum((list(c[3]) for c in cs), []),)


def threaded(c, under, strip, chest=70.0, edge=50.0, out=106.0):
    """A harness that goes through the coat (DevJunior, 01.01.2027: "como si atravesaran la chaqueta en algunas secciones"):
    over the shoulders it lies outside, runs in by a bound slot, comes out by another further down; the chest strap with its
    cartridges lies on the shirt (`under`: the harness as it is worn there) and is lost below the coat's fronts.
    strip: u0, u1, v0, v1 of the picture, a bound edge. Returns the harness and the slots."""
    P, N, t, w = c
    g = pieces(P)
    names, n = np.unique(g, return_counts=True)
    strap = g == names[np.argmax(n)]
    pick = lambda c, k: (c[0][k], c[1][k], c[2].reshape(-1, 3, 2)[k], [c[3][i * 3 + j] for i in np.nonzero(k)[0] for j in range(3)])
    rest, belt = pick(c, ~strap), pick(c, strap)
    f = [(a / 10, b / 10) for a in range(11) for b in range(11 - a)]
    dense = lambda P: np.concatenate([P[:, 0] * (1 - u - v) + P[:, 1] * u + P[:, 2] * v for u, v in f])
    S = dense(belt[0])
    fn = np.cross(belt[0][:, 1] - belt[0][:, 0], belt[0][:, 2] - belt[0][:, 0])
    F = np.repeat(fn[None], len(f), 0).reshape(-1, 3)
    fl = belt[0].reshape(-1, 3)

    def middle(side, front, y):
        b = S[(np.abs(S[:, 1] - y) < 2.5) & (S[:, 0] * side > 20) & (S[:, 2] * front > 0)]
        return (b.min(0) + b.max(0)) / 2
    # the chest strap is not on the coat; on the shirt it is
    left = [clip(belt, lambda q: np.abs(q[:, 0]) - out), ]
    inner = clip(belt, lambda q: out - np.abs(q[:, 0]))
    left += [clip(inner, lambda q: q[:, 1] - 1436), clip(clip(inner, lambda q: 1436 - q[:, 1]), lambda q: -q[:, 2])]
    belt = joined(*left)
    below = pick(under, strap)
    for plane in (lambda q: chest - np.abs(q[:, 0]), lambda q: 1440 - q[:, 1], lambda q: q[:, 2]):
        below = clip(below, plane)
    # from the coat's edge on it goes back, under the fronts
    mid_, ends = clip(below, lambda q: edge - np.abs(q[:, 0])), clip(below, lambda q: np.abs(q[:, 0]) - edge)
    ends[0][..., 2] -= 24 * A.smooth((np.abs(ends[0][..., 0]) - edge) / (chest - edge))
    below = joined(mid_, ends)
    slots, done = [], []
    for side in (-1, 1):
        spot = lambda x: (lambda b: (b.min(0) + b.max(0)) / 2)(S[(np.abs(S[:, 0] - x) < 2.5) & (S[:, 2] > 0) & (np.abs(S[:, 1] - 1408) < 28)])
        way = spot(side * (out + 8)) - spot(side * (out - 8))
        slots.append((spot(side * out), way / np.linalg.norm(way), -1))
    mid = belt[0].mean(1)
    for side in (-1, 1):
        for front, ya, yb in ((1, 1505, 1452), (-1, 1463, 1388)):
            part = pick(belt, (mid[:, 0] * side >= 0) & (mid[:, 2] * front >= 0))
            cut = []
            for y in (ya, yb):
                at = middle(side, front, y)
                way = middle(side, front, y + 12) - middle(side, front, y - 12)
                cut.append((at, way / np.linalg.norm(way)))
            (c1, a1), (c2, a2) = cut
            done += [clip(part, lambda q: (q - c1) @ a1), clip(part, lambda q: (c2 - q) @ a2)]
            slots += [(c1, a1, -1), (c2, a2, 1)]
    Pn, Nn, Tn, Wn = [], [], [], []
    for at, along, inwards in slots:
        near = np.linalg.norm(S - at, axis=1) < 30
        m = F[near]
        m = (m * np.sign(m @ (at - [0, 1440, -18]))[:, None]).sum(0)
        m -= (m @ along) * along
        m /= np.linalg.norm(m)
        across = np.cross(m, along)
        R = S[near & (np.abs((S - at) @ along) < 5)] - at
        lo, hi, top = (R @ across).min() - 5, (R @ across).max() + 5, np.percentile(R @ m, 96)
        W = {}
        for i in np.argsort(np.linalg.norm(fl - at, axis=1))[:6]:
            for b, v in w_of(belt, i).items():
                W[b] = W.get(b, 0) + v / 6
        # a bound edge: flat on the cloth where the strap is inside, a lip over it where it comes out
        prof = [(-3.5, 2.6), (-3.0, 3.4), (1.5, 3.2), (9.0, 1.2), (10.5, -5.0)]
        cols = [(lo - 1.5, -6.0), (lo, 0.0), (lo * .5 + hi * .5, .8), (hi, 0.0), (hi + 1.5, -6.0)]
        G_ = [[at + along * inwards * a + across * q + m * (top + z + dz) for q, dz in cols] for a, z in prof]
        uv = [[(strip[0] + (strip[1] - strip[0]) * (q - cols[0][0]) / (cols[-1][0] - cols[0][0]), strip[2] + (strip[3] - strip[2]) * (a + 3.5) / 14) for q, _ in cols] for a, _ in prof]
        for i in range(len(prof) - 1):
            for j in range(len(cols) - 1):
                q = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]
                for tri in ((q[0], q[1], q[2]), (q[0], q[2], q[3])):
                    T3 = [G_[a][b] for a, b in tri]
                    nn = np.cross(T3[1] - T3[0], T3[2] - T3[0])
                    if nn @ (m + .3 * (np.mean(T3, 0) - at) / 20) < 0:
                        tri = (tri[0], tri[2], tri[1])
                        T3, nn = [G_[a][b] for a, b in tri], -nn
                    nn /= np.linalg.norm(nn) + 1e-9
                    Pn.append(T3), Nn.append([nn] * 3), Tn.append([uv[a][b] for a, b in tri])
                    Wn.extend(dict(W) for _ in range(3))
    print("threaded: %d slots; straps %d triangles, on the shirt %d" % (len(slots), sum(len(x[0]) for x in done), len(below[0])))
    return joined(rest, below, *done), (np.array(Pn), np.array(Nn), np.array(Tn), Wn)


def w_of(c, i):
    return c[3][i]


def grey(img, darker):
    """Blue-green and red cloth to a neutral dark one; leather, brass and thread stay."""
    hd, d = img
    h, w = struct.unpack_from(">HH", hd)
    a = np.asarray(U.decode_gx(h, w, struct.unpack_from(">I", hd, 4)[0], d).convert("RGBA"), float).copy()
    hi, lo = a[..., :3].max(-1), a[..., :3].min(-1)
    r, g, b = a[..., 0], a[..., 1], a[..., 2]
    lum0 = (a[..., :3] @ [.3, .59, .11])[..., None]
    sat = (hi - lo) / np.maximum(hi, 1)
    cool = (np.maximum(g, b) > r * 1.12) & (sat > .14)
    red = (r > g * 1.7) & (r > b * 1.7) & (hi > 40)
    a[..., :3] += (lum0 - a[..., :3]) * .75  # a drab olive leather to black
    m = A.gaussian_filter((cool | red).astype(float), 1.2)[..., None]
    lum = (a[..., :3] @ [.3, .59, .11])[..., None] * darker
    a[..., :3] = a[..., :3] * (1 - m) + lum * np.array([1, 1, 1.05]) * m
    from PIL import Image
    return G.encode_image(Image.fromarray(a.clip(0, 255).astype(np.uint8)), bytes(hd))


def black_leather(big):
    """A jacket's picture in black leather: brown to neutral, reddish seams to steel, pale fur to charcoal."""
    lum = (big @ [.3, .59, .11])[..., None]
    r, g, b = (A.gaussian_filter(big[..., c], 2.0) for c in range(3))
    seam = A.smooth((r / np.maximum(g, 4) - 1.28) / .25)[..., None]
    fur = A.smooth((r - 88) / 40)[..., None] * (1 - seam)
    out = lum * np.array([.86, .88, .95])
    out = out * (1 - seam) + np.minimum(lum * 1.9 + 14, 32 + lum * .08) * np.array([.92, .97, 1.06]) * seam
    soft = A.gaussian_filter(lum[..., 0], 5)[..., None]  # (the fleece at the edges: a plain leather binding)
    return out * (1 - fur) + (soft * .27 + (lum - soft) * .10) * np.array([.92, .96, 1.03]) * fur


def graphite(big):
    """A harness in the coat's tone, a little lighter, its seams and rivets in steel."""
    lum = (big @ [.3, .59, .11])[..., None]
    fine = lum - A.gaussian_filter(lum[..., 0], 6)[..., None]
    return (lum * .78 + 12 + fine.clip(-20, 40) * .9) * np.array([.93, .97, 1.06])


def blank(image):
    """An 8x8 picture with the header of `image`, for one that nobody uses."""
    from PIL import Image
    hd = bytearray(image[0])
    struct.pack_into(">HHI", hd, 0, 8, 8, 14)
    struct.pack_into(">II", hd, 0x14, 1, 1)
    hd[0x21] = hd[0x22] = 0
    return G.encode_image(Image.new("RGBA", (8, 8), (40, 40, 40, 255)), bytes(hd))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("base")
    ap.add_argument("dst", type=Path)
    ap.add_argument("--head", required=True)
    ap.add_argument("--keep", default="", help="the clothes of BASE that stay: model:picture[@box] ...")
    ap.add_argument("--over", default="", help="those of them that cover --under")
    ap.add_argument("--part", action="append", default=[])
    ap.add_argument("--shirt", default="", help="FILE@e:t, what `sit` lies on")
    ap.add_argument("--under", default="", help="FILE@e:t, cloth left out where the parts that `sit` cover it")
    ap.add_argument("--sleeve", type=float, default=0, help="no --under further out than this |x|")
    ap.add_argument("--arms", default="", help="FILE@e:t, what `sitarms` lies on")
    ap.add_argument("--collar", action="store_true", help="the coat's collar lower and thinner")
    ap.add_argument("--fitted", action="store_true", help="the coat as thin leather, near the shirt")
    ap.add_argument("--red", default="", help="FILE@e:t@triangles,x0,x1,y0,y1[,z,x] ...: these pieces in red leather")
    ap.add_argument("--short", default="", help="BASE e:t=|x|, sleeves cut there")
    ap.add_argument("--slots", default="", help="a harness worn `over` runs through the coat (threaded): picture of BASE,u0,u1,v0,v1")
    ap.add_argument("--dark", default="", help="parts FILE@e:t whose picture goes to the coat's black leather")
    ap.add_argument("--leather", default="", help="picture of BASE=scale, ...: to black leather")
    ap.add_argument("--grey", default="", help="picture of BASE=darkness, ...")
    a = ap.parse_args()
    arc, E = entries(a.base)
    _, H = entries(a.head)
    E[2:6] = H[2:6]
    images = list(G.tpl_images(E[1]))
    for s in filter(None, a.grey.split(",")):
        n, f = s.split("=")
        images[int(n)] = grey(images[int(n)], float(f))
    for s in filter(None, a.leather.split(",")):
        n, f = map(int, s.split("="))
        images[n] = A.finer(images[n], f, black_leather)
    keep = {}
    for s in a.keep.split():
        m, _, box = s.partition("@")
        keep[pair(m)] = [float(x) for x in box.split(",")] if box else None
    over = {pair(s) for s in a.over.split(",") if s}
    out, vest, vest_w, coats = {0: [], 6: []}, [], [], []
    for e in out:
        for p, P, N, t, w in B.model_corners(E[e]):
            k = (e, E[e][p + 0xC])
            if k in over:
                P = np.array(slim(P))
                coats.append(P)
                vest.append(P)
                vest_w.extend(w)
            if k in keep:
                c = (P, N, t, w) if keep[k] is None else boxed((P, N, t, w), keep[k])
                if len(c[0]):
                    out[e].append((bytes(E[e][p:p + 0x18]),) + tuple(c))
    files, number = {}, {}

    def model(f):
        if f not in files:
            files[f] = entries(f)[1]
        return files[f]

    def surface(name):
        f, s = name.split("@")
        e, m = pair(s)
        cs = [c for c in B.model_corners(model(f)[e]) if model(f)[e][c[0] + 0xC] == m]
        big = max(cs, key=lambda c: len(c[1]))
        return A.Mesh(big[1], big[3], big[4], 256)
    if coats and a.fitted:
        fitted(coats, surface(a.shirt))
    if coats and a.collar:
        low_collar(coats)
    if coats:
        lining(coats)  # (in place: the parts that stay hold the same triangles)
    shirt = surface(a.shirt) if a.shirt else None
    arms = None
    if a.arms:
        f, s = a.arms.split("@")
        e, m = pair(s)
        q = next(c for c in B.model_corners(model(f)[e]) if model(f)[e][c[0] + 0xC] == m)
        arms = A.Mesh(q[1], q[3], q[4], 256)
    for s in a.part:
        f, src, *opt = s.split("@")
        e, m = pair(src)
        blob, to = model(f)[e], e
        for p, P, N, t, w in B.model_corners(blob):
            if blob[p + 0xC] != m:
                continue
            c, how = (P, N, t, w), ""
            for o in opt:
                if o in ("sit", "chain", "sitarms", "collar", "slim", "over"):
                    how = o
                elif o.startswith("down"):
                    c = stretched(c)
                    c = (lowered(c[0], shirt, float(o[4:])),) + tuple(c[1:])
                elif "," in o:
                    c = boxed(c, [float(x) for x in o.split(",")])
                else:
                    to = int(o)
            P, N, t, w = c
            if not len(P):
                continue
            if how == "over":
                first = (P, N, t, w)
                P, w = worn_over(P, w, shirt, np.concatenate(vest), vest_w)
                if a.slots and len(P) > 600:
                    q = a.slots.split(",")
                    h = bytearray(blob[p:p + 0x18])
                    h[0xB], h[0xC], h[0xD], h[0xE] = 0, int(q[0]), 0xFF, 0xFF
                    (P, N, t, w), c = threaded((P, N, t, w), first, [float(x) for x in q[1:]])
                    out[to].append((bytes(h),) + c)
            elif how == "slim":
                P = slim(P)
            elif how == "collar":
                P = collar(P, np.concatenate(vest))
            elif how == "sitarms":
                P, w = A.sit(P, w, arms, 256, even=40.0)
            elif how:
                P, w = A.sit(P, w, shirt, 256, chain=how == "chain", even=40.0 if how == "sit" else 18.0)
                if how == "sit":
                    P, w = strap_out(P, w)
                    vest.append(P)
            if (f, m) not in number:  # (its picture once)
                number[f, m] = len(images)
                images.append(G.tpl_images(model(f)[1])[m])
                if "%s@%d:%d" % (f, e, m) in a.dark.split():
                    images[-1] = A.finer(images[-1], 2, graphite)
            h = bytearray(blob[p:p + 0x18])
            h[0xC] = number[f, m]
            if h[0xD] != 0xFF or h[0xE] != 0xFF:  # shine and bumps use pictures of the other file
                h[0xB], h[0xD], h[0xE] = 0, 0xFF, 0xFF
            out[to].append((bytes(h), P, N, t, w))
            print("%s %d:%d -> %d, picture %d, %d triangles" % (Path(f).name, e, m, to, h[0xC], len(P)))
    if a.under and vest:
        e, m = pair(a.under.split("@")[1])
        k = number[a.under.split("@")[0], m]
        out[e] = [c[:1] + covered(c[1:], np.concatenate(vest), sleeve=a.sleeve) if c[0][0xC] == k and len(c[1]) > 2000 else c for c in out[e]]
    if a.short:
        m, at = a.short.split("=")
        e, m = pair(m)
        out[e] = [c[:1] + shortened(c[1:], float(at), arms) if c[0][0xC] == m else c for c in out[e]]
        if arms:  # the arm a little thinner where the sleeve hides it
            k = number[a.arms.split("@")[0], pair(a.arms.split("@")[1])[1]]
            out[0] = [c[:1] + clip(c[1:], lambda q: np.abs(q[:, 0]) - (float(at) - 20)) if c[0][0xC] == k else c for c in out[0]]
            for c in out[0]:
                if c[0][0xC] == k:
                    q = c[1]
                    f = 1 - .16 * A.smooth((float(at) - 2 - np.abs(q[..., 0])) / 14)
                    q[..., 1] = A.AXIS_Y + (q[..., 1] - A.AXIS_Y) * f
                    q[..., 2] = A.AXIS_Z + (q[..., 2] - A.AXIS_Z) * f
    for s in a.red.split():  # FILE@e:t@min triangles,x0,x1,y0,y1 of a piece (|x| and y of its middle): its texture red
        f, src, box = s.split("@")
        m = number[f, pair(src)[1]]
        if box.startswith("frame"):
            q = [float(x) for x in box[5:].split(",")]
            images[m] = reddened(images[m], [q[:4], q[4:]], 2.2)
            continue
        size, *box = [float(x) for x in box.split(",")]
        tris = []
        for c in (c for c in out[pair(src)[0]] if c[0][0xC] == m):
            g = pieces(c[1])
            uv = np.asarray(c[3], float).reshape(-1, 3, 2)
            for q in np.unique(g):
                k = g == q
                mid = (c[1][k].reshape(-1, 3).min(0) + c[1][k].reshape(-1, 3).max(0)) / 2
                if k.sum() >= size and box[0] <= abs(mid[0]) <= box[1] and box[2] <= mid[1] <= box[3]:
                    if box[4:]:  # of it, what lies behind this z
                        k = k & (c[1][..., 2].max(1) < box[4]) & (np.abs(c[1][..., 0]).max(1) < box[5]) & (c[1][..., 1].max(1) < box[6])
                    tris += list(uv[k])
        print("red: %d triangles of picture %d" % (len(tris), m))
        images[m] = reddened(images[m], tris)
    used = {c[0][0xC] for e in out for c in out[e]}
    for e in (7, 9, 12):
        try:
            used |= {E[e][p + 0xC] for p, *_ in B.model_corners(E[e])} if len(E[e]) > 200 and e != 7 else set()
        except Exception:
            pass
    for e in out:
        for h, *_ in out[e]:
            used |= {x for x in h[0xC:0xF] if x != 0xFF}
    small = next(i for i in images if struct.unpack_from(">I", i[0], 4)[0] == 14)
    from PIL import Image
    blank = None
    for i, im in enumerate(images):  # pictures nobody uses any more: 8x8
        if i not in used and len(im[1]) > 4096:
            if blank is None:
                hd = bytearray(small[0])
                struct.pack_into(">HH", hd, 0, 8, 8)
                struct.pack_into(">IIII", hd, 0xC, 0, 0, 1, 1)
                hd[0x21] = hd[0x22] = 0
                blank = G.encode_image(Image.new("RGBA", (8, 8), (40, 40, 40, 255)), bytes(hd))
            images[i] = blank
    E[1] = G.build_tpl(images)
    for e in out:
        if out[e]:
            E[e], n, k = T.build(E[e], [], None, extra=out[e])
    data = U.build_archive(arc, U.build_body(E, arc.types))
    a.dst.parent.mkdir(parents=True, exist_ok=True)
    a.dst.write_bytes(data)
    print("%s: %d bytes, %d triangles" % (a.dst, len(data), sum(len(c[1]) for e in out for c in out[e])))
    if len(data) > 8388608:
        raise SystemExit("too big: 8388608 bytes at most")


if __name__ == "__main__":
    main()
