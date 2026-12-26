#!/usr/bin/env python3
"""The mouth shapes of a skin whose lips do not part (DevJunior, 26.12.2026: "Ashley presenta el mismo tema de la boca que Leon
Remake, de labios pegados").

    skin_lips_split.py SKIN.drs OUT.drs --entry 6 --parting 1555 --taken 1549.2 --taken-map 1519,1547,1583

skin_shapes.py had carried the event head's shapes over with the mouth 6 mm under where this face has it: the top of the lower
lip stayed with the upper lip, the rest hung down like a tongue. This works on the shapes the head has already:
- which lip a point belongs to follows the mesh (the shorter way over the surface to the upper or to the lower lip's skin), not
  a height;
- each lip takes the movement of the points that were taken for it (`--taken`: the height they were parted at), moved to the
  real parting; the heights' scale of `--taken-map` (chin, mouth, nose) taken out;
- the lower teeth go with the jaw as one piece, turning about its joint, the upper ones stay;
- the chin and the jaw's underside move as a smooth field.
The mouth's shapes only (slots 1..6); a skin file never goes into the repository."""
import argparse
import struct
import sys
from collections import Counter
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.spatial import cKDTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_shapes as SS  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


def split(head, parting, taken, scale_at, log=print):
    S, shapes = SS.gc_head(head)
    S = np.asarray(S, float)
    T = SS.model_tris(head)
    y, ax, n = S[:, 1], np.abs(S[:, 0]), len(S)
    W, inv = np.unique(np.round(S, 2), axis=0, return_inverse=True)
    inv = inv.ravel()
    t = inv[T]
    t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]

    def graph(tri):
        r, c = np.r_[tri[:, 0], tri[:, 1], tri[:, 2]], np.r_[tri[:, 1], tri[:, 2], tri[:, 0]]
        return coo_matrix((np.linalg.norm(W[r] - W[c], axis=1) + 1e-6, (r, c)), shape=(len(W),) * 2).tocsr()

    # the head's pieces: the face, and what lies in the mouth (teeth, gums, tongue)
    _, root = connected_components(graph(t), directed=False)
    near = (np.abs(W[:, 0]) < 30) & (np.abs(W[:, 1] - parting + 5) < 25) & (W[:, 2] > 0)
    count = Counter(root[near])
    face = max(count, key=lambda k: W[(root == k) & near][:, 2].max())
    mouth_in = [k for k in count if k != face and np.ptp(W[root == k][:, 1]) < 45]
    isface, isbag = (root == face)[inv], np.isin(root, mouth_in)[inv]
    log("face %d points, inside the mouth %d" % ((root == face).sum(), np.isin(root, mouth_in).sum()))

    # the lips by the way over the surface
    box = (np.abs(W[:, 0]) < 45) & (W[:, 1] > parting - 55) & (W[:, 1] < parting + 30) & (W[:, 2] > 25)
    g = graph(t[box[t].all(1)])

    def front(i):
        m = box & (np.abs(W[:, :2] - W[i, :2]) < 1.6).all(1)
        return W[i, 2] > W[m, 2].max() - 1

    mid = box & (np.abs(W[:, 0]) < 10)
    pick = lambda a, b: [i for i in np.where(mid & (W[:, 1] > a) & (W[:, 1] < b))[0] if front(i)]  # noqa: E731
    du = dijkstra(g, directed=False, indices=pick(parting + 11, parting + 17), min_only=True)
    dl = dijkstra(g, directed=False, indices=pick(parting - 19, parting - 14), min_only=True)
    side = np.where(du < dl, 1, 2)
    side[~np.isfinite(np.minimum(du, dl))] = 0
    side = side[inv]

    chin, mouth, nose = scale_at
    old = np.where(y < mouth, 0.824, np.where(y < nose, 1.44, 1.0))
    new_ = np.where(y < parting, 1.06, np.where(y < nose, 1.12, 1.0))
    D = [np.zeros((n, 3)) for _ in shapes]
    for d, s in zip(D, shapes):
        for v, q in s.items():
            d[v] = q
    jaw = D[1][:, 1]
    zone = (isface | isbag) & (ax < 30) & (y > parting - 40) & (y < parting + 28) & (S[:, 2] > 28)
    src = {1: np.where(zone & isface & (y >= taken) & (jaw > -6))[0], 2: np.where(zone & isface & (y < taken) & (jaw < -6))[0]}
    flat = np.array([1, 1, 0.35])
    tree = cKDTree(S)
    around = np.where(zone | ((ax < 60) & (y > parting - 65) & (y < parting + 35) & (S[:, 2] > 0) & (isface | isbag)))[0]
    nb = [[j for j in lst if side[j] == side[i] or ax[i] > 21 or abs(y[i] - parting + 2) > 20]
          for i, lst in zip(around, tree.query_ball_point(S[around], 4.0))]

    # the teeth: the lower jaw's by the way over the gums
    bag = np.isin(root, mouth_in)
    tb = t[bag[t].all(1)]
    gb = graph(tb)
    seed = lambda m: np.where(bag & m & (W[:, 2] > 25))[0]  # noqa: E731
    a1 = dijkstra(gb, directed=False, indices=seed(W[:, 1] > parting + 9), min_only=True)
    a2 = dijkstra(gb, directed=False, indices=seed(W[:, 1] < parting - 6), min_only=True)
    lower = (a2 < a1)[inv]

    under = np.where(isface & (y > parting - 100) & (y < parting - 10) & (S[:, 2] > -60) & (ax < 90))[0]
    given = np.where(isface & (y > parting - 125) & (y < parting + 5) & (ax < 110))[0]
    vox = {}
    for i in given:
        vox.setdefault(tuple((S[i] / 5).astype(int)), []).append(i)
    vox = list(vox.values())
    vp = np.array([S[v].mean(0) for v in vox])
    vt = cKDTree(vp).query_ball_point(S[under], 25.5)

    out = [d.copy() for d in D]
    for k in range(1, min(7, len(D))):
        if not np.abs(D[k]).any():
            continue
        N = D[k].copy()
        N[:, 1] *= new_ / old
        for s in (1, 2):
            me = np.where(zone & (side == s))[0]
            q = S[me].copy()
            q[:, 1] -= np.clip(1 - np.abs(y[me] - parting) / (16 if s == 1 else 22), 0, 1) * (parting - taken + 0.7) * np.clip((30 - ax[me]) / 8, 0, 1)
            dist, j = cKDTree(S[src[s]] * flat).query(q * flat, k=6)
            w = 1 / (dist + 0.6) ** 2
            w /= w.sum(1, keepdims=True)
            o = D[k][src[s]].copy()
            o[:, 1] /= old[src[s]]
            got = (o[j] * w[..., None]).sum(1)
            got[:, 1] *= 1.08
            f = (np.clip((29 - ax[me]) / 9, 0, 1) * np.clip((26 - np.abs(y[me] - parting + 2)) / 8, 0, 1))[:, None]
            N[me] = N[me] * (1 - f) + got * f
        for _ in range(4):
            M = N.copy()
            for i, lst in zip(around, nb):
                if lst:
                    M[i] = 0.4 * N[i] + 0.6 * N[lst].mean(0)
            N = M
        acc, num = np.zeros((len(W), 3)), np.zeros(len(W))
        np.add.at(acc, inv, N)
        np.add.at(num, inv, 1)
        N = np.where((isface | isbag)[:, None], (acc / num[:, None])[inv], N)
        chin_d = N[isface & (ax < 9) & (np.abs(y - parting + 23) < 8) & (S[:, 2] > 70)].mean(0)
        vd = np.array([N[v].mean(0) for v in vox])
        sm = np.zeros((len(under), 3))
        for i, lst in enumerate(vt):
            w = np.exp(-((vp[lst] - S[under[i]]) ** 2).sum(1) / (2 * 8.5 ** 2))
            sm[i] = (w[:, None] * vd[lst]).sum(0) / w.sum()
        m = np.clip((parting - 14 - y[under]) / 12, 0, 1)[:, None]
        N[under] = N[under] * (1 - m) + sm * m
        hinge = np.clip((S[:, 2] - 8) / 62, 0, 1)[:, None]
        N[isbag] = np.where(lower[isbag][:, None], chin_d * [0.3, 1.0, 0.6] * hinge[isbag], 0)
        out[k] = N
        log("  shape %d: the chin %.1f %.1f, the lower lip at most %.1f" % (k, chin_d[1], chin_d[2], N[zone & isface & (side == 2)][:, 1].min()))
    return [{int(v): tuple(d[v]) for v in np.where(np.abs(d).max(1) > 0.2)[0]} for d in out]


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("inp")
    a.add_argument("out")
    a.add_argument("--entry", type=int, default=6)
    a.add_argument("--parting", type=float, default=1555.0)
    a.add_argument("--taken", type=float, default=1549.2)
    a.add_argument("--taken-map", default="1519,1547,1583")
    o = a.parse_args()


    arc = U.Archive(Path(o.inp).read_bytes(), ">")
    E = [bytes(arc.entry(i)) for i in range(len(arc.offsets))]
    head = E[o.entry]
    at = struct.unpack_from(">I", head, 0x2C)[0]
    shapes = split(head, o.parting, o.taken, [float(v) for v in o.taken_map.split(",")])
    table, _ = SS.shape_table(shapes, head[0x28])
    E[o.entry] = SS.with_shapes(head[:at], table)  # (its table was the last thing in it)
    data = U.build_archive(arc, U.build_body(E, arc.types))
    Path(o.out).write_bytes(data)
    print("%s: %d -> %d bytes" % (o.out, Path(o.inp).stat().st_size, len(data)))


if __name__ == "__main__":
    main()
