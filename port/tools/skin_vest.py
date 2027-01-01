#!/usr/bin/env python3
"""A skin's vest and its straps go with the shirt under them at the shoulders (DevJunior, 31.12.2026: "no se mueve bien con su
chaleco").

    skin_vest.py IN.drs OUT.drs SHIRT VEST PARTS

The mod's vest hung on the chest alone: with the arms down the shirt's shoulders sink and the vest's straps stood off them. From
LOW to HIGH (mm above the floor in the model's rest) each point of the entry VEST (its PARTS, comma separated: the vest, its straps ...) takes
over the weights of the shirt round it (entry SHIRT, a bell of BELL mm), an upper arm's share no more than ARM. The straps, the
other PARTS after the first, then take the weights of the vest's own face under them: from the shirt they sank into it here and
there. Mod files never go into the repository."""
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent.parent)]
import skin_fill_back as B  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_inside as I  # noqa: E402
import skin_waist as W  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

LOW, HIGH, BELL, ARM, NEAR, STEP, OFF, MOST = 1330.0, 1470.0, 22.0, 45.0, 70.0, 2.0, 4.0, 9.0
UPPER = {8: 7, 14: 13}  # an upper arm's share above ARM goes to its shoulder
TRUNK = {0, 1, 2, 3, 5, 7, 11, 13, 17}


def three(mix):
    """The three largest shares, in steps of STEP per cent"""
    best = np.argsort(-mix)[:3]
    s = mix[best].sum()
    return [(int(b), float(round(mix[b] * 100.0 / s / STEP) * STEP)) for b in best if mix[b] > 0]


def nearest(p, T):
    """The distance of `p` to each triangle and its nearest point there as shares of the corners"""
    a, ab, ac = T[:, 0], T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]
    d00, d01, d11 = (ab * ab).sum(1), (ab * ac).sum(1), (ac * ac).sum(1)
    d20, d21 = ((p - a) * ab).sum(1), ((p - a) * ac).sum(1)
    den = np.maximum(d00 * d11 - d01 * d01, 1e-9)
    v, w = (d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den
    best = np.stack([1.0 - v - w, v, w], 1)
    far = np.where((best >= 0.0).all(1), np.linalg.norm((T * best[:, :, None]).sum(1) - p, axis=1), np.inf)
    for i, j in ((0, 1), (1, 2), (2, 0)):
        e = T[:, j] - T[:, i]
        t = np.clip(((p - T[:, i]) * e).sum(1) / np.maximum((e * e).sum(1), 1e-9), 0.0, 1.0)
        d = np.linalg.norm(T[:, i] + e * t[:, None] - p, axis=1)
        m = d < far
        far = np.where(m, d, far)
        b = np.zeros((len(T), 3))
        b[:, i], b[:, j] = 1.0 - t, t
        best = np.where(m[:, None], b, best)
    return far, best


def pieces(P, tris):
    """The largest connected piece's triangles and points, and the pieces lying on its outside above LOW"""
    up = {}

    def root(a):
        while up.setdefault(a, a) != a:
            a = up[a]
        return a

    key = [tuple(np.round(p).astype(int)) for p in P]
    for t in tris:
        for a, b in ((0, 1), (1, 2)):
            up[root(key[t[a]])] = root(key[t[b]])
    of = {}
    for t in tris:
        of.setdefault(root(key[t[0]]), []).append(t)
    order = sorted((np.array(t) for t in of.values()), key=lambda t: -len(np.unique(t)))
    face, straps = order[0], []
    for t in order[1:]:
        i = np.unique(t)
        i = i[P[i, 1] > LOW]
        if len(i) > 20 and np.median([side(P[k], P, face)[0] for k in i]) > -2.0:
            straps.append(t)
    return face, {int(i) for i in face.ravel()}, straps


def side(p, P, face):
    """How far `p` stands off the face (negative: behind it) and the face's normal there"""
    far, _b = nearest(p, P[face])
    k = int(far.argmin())
    a, b, c = P[face[k]]
    n = np.cross(b - a, c - a)
    n /= max(np.linalg.norm(n), 1e-9)
    return float(np.sign((p - a) @ n) * far[k]), n


def raised(P, face, straps):
    """The harness's upper side lay level with the vest on the shoulders and sank into it with each pose: its points go out until
    every triangle stands OFF mm clear"""
    lift = np.zeros_like(P)
    grid = [np.array((a, b, 6 - a - b)) / 6.0 for a in range(7) for b in range(7 - a)]
    for t in straps:
        pts = [int(i) for i in np.unique(t) if P[i, 1] > LOW]
        off = {i: side(P[i], P, face) for i in pts}
        tops = [i for i in pts if off[i][0] > -2.5]
        # one direction and, at the end, one height for points next to each other: no teeth along the strap
        near = np.exp(-(np.linalg.norm(P[tops][:, None] - P[tops][None], axis=2) ** 2) / (2.0 * 25.0 ** 2))
        out = near @ np.array([off[i][1] for i in tops])
        out = dict(zip(tops, out / np.linalg.norm(out, axis=1, keepdims=True)))
        same = {}
        for i in tops:
            same.setdefault(tuple(np.round(P[i] / 2.0).astype(int)), []).append(i)
        for _turn in range(12):
            need = {}
            for c in t:
                if not all(int(i) in off and off[int(i)][0] > -2.5 for i in c):
                    continue
                T = P[c] + lift[c]
                short = max(OFF - side(g @ T, P, face)[0] for g in grid)
                if short > 0.2:
                    for i in c:
                        need[int(i)] = max(need.get(int(i), 0.0), short)
            if not need:
                break
            for twins in same.values():
                v = max(need.get(i, 0.0) for i in twins)
                for i in twins:
                    lift[i] += out[i] * min(v, 2.0)
                    size = np.linalg.norm(lift[i])
                    lift[i] *= min(1.0, MOST / max(size, 1e-9))
        high = near @ np.linalg.norm(lift[tops], axis=1) / near.sum(1)
        for i, h in zip(tops, high):
            lift[i] = out[i] * h
    return lift


def main():
    src, dst, shirt, vest = sys.argv[1:5]
    arc = U.Archive(Path(src).read_bytes(), ">")
    under = arc.entry(int(shirt))
    Q, qw = np.asarray(G.positions(under), float), W.weights(under)
    full = np.zeros((len(Q), 256))
    for i, w in enumerate(qw):
        for b, v in w:
            full[i, b] += v
    use = (Q[:, 1] > LOW - 60.0) & (full[:, [9, 10, 15, 16]].sum(1) < 1.0)
    Q, full = Q[use], full[use]
    blob = bytearray(arc.entry(int(vest)))
    P, per = np.asarray(G.positions(blob), float), W.weights(blob)
    tex = I.textures(blob)
    parts = [np.array([[q[0] for q in t] for t in B.corners(blob, tex[int(k)])]) for k in sys.argv[5].split(",")]
    chosen = {int(i) for t in parts for i in t.ravel()}
    n = 0
    for i in sorted(chosen):
        t = min(1.0, max(0.0, (P[i, 1] - LOW) / (HIGH - LOW)))
        if t <= 0.0 or any(b not in TRUNK for b, _v in per[i]):
            continue
        d = np.linalg.norm(Q - P[i], axis=1)
        near = d.min()
        if near > NEAR:
            continue
        g = np.exp(-((d - near) ** 2) / (2.0 * BELL * BELL))
        got = (full * g[:, None]).sum(0) / g.sum()
        for arm, shoulder in UPPER.items():
            over = max(0.0, got[arm] - ARM)
            got[arm] -= over
            got[shoulder] += over
        t = t * t * (3.0 - 2.0 * t)
        mix = got * t
        for b, v in per[i]:
            mix[b] += v * (1.0 - t)
        per[i] = three(mix)
        n += 1
    # the vest's outer face is the largest piece of the first part; its harness lies on it as pieces of its own
    face, on, straps = pieces(P, parts[0])
    lift = raised(P, face, straps)
    dense = np.zeros((len(P), 256))
    for i in on:
        for b, v in per[i]:
            dense[i, b] += v
    top = sorted({int(i) for t in straps for i in t.ravel()})
    for i in sorted(chosen - on):
        if P[i, 1] <= LOW or any(b not in TRUNK | set(UPPER) for b, _v in per[i]):
            continue
        far, bary = nearest(P[i], P[face])
        k = int(far.argmin())
        if far[k] < NEAR:
            per[i] = three((dense[face[k]] * bary[k][:, None]).sum(0))
    # the other parts (buckles) go up with the strap next to them
    for i in {int(i) for t in parts[1:] for i in t.ravel()}:
        d = np.linalg.norm(P[top] - P[i], axis=1)
        if P[i, 1] > LOW and d.min() < 25.0:
            lift[i] = lift[top[int(d.argmin())]]
    for i in np.flatnonzero(np.abs(lift).sum(1) > 0.0):
        G.set_position(blob, int(i), P[i] + lift[i])
    print("%d points of the harness raised, the most %.1f mm" % ((np.abs(lift).sum(1) > 0).sum(), np.linalg.norm(lift, axis=1).max()))
    table = W.put(blob, per)
    print("entry %s: %d points with the shirt, %d weights in its table" % (vest, n, table))
    body = U.build_body([bytes(blob) if i == int(vest) else arc.entry(i) for i in range(len(arc.offsets))], arc.types)
    Path(dst).write_bytes(U.build_archive(arc, body))
    print("%s: the data part %d bytes (the player's places hold %d)" % (dst, len(body), 0x800000))


if __name__ == "__main__":
    main()
