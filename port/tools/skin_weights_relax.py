#!/usr/bin/env python3
"""A skin's weights mended where neighbouring points go different ways (DevJunior, 21.12.2026: "con mejor rigging").

    skin_weights_relax.py IN.drs OUT.drs [--like REF.drs:0] [--relax ENTRY:TEX,TEX..[:MM]] [--legs 0] [--over ..] [--sew ..]

--like: entry 0's weights from the nearest points of a skin with the same body and good weights (the jacket costume's
        belt hung on the jacket's swinging bones 86..109).
--legs: under the crotch a point takes no share of the other leg's bones (a thigh strap was pulled across).
--relax: the weights of a model's parts with these colour textures (all: *) blurred along the mesh over MM (45), so that
        a shoulder or an armpit bends instead of tearing; points on the same spot stay together.
Skins never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

LEGS = (range(18, 22), range(22, 26))  # the bones of the right (x < 0) and the left leg


def mesh(blob):
    """{colour texture: positions}, the edges."""
    per = 4 if struct.unpack_from(">I", blob, 0x20)[0] & 0x80000000 else 3
    by, ed = {}, set()
    for p in G.parts(blob):
        s = p + 0x20
        e = s + struct.unpack_from(">I", blob, p + 0x18)[0]
        while s < e and blob[s] != 0:
            op, n = blob[s], struct.unpack_from(">H", blob, s + 1)[0]
            i = [struct.unpack_from(">H", blob, s + 3 + k * per * 2)[0] for k in range(n)]
            s += 3 + n * per * 2
            by.setdefault(blob[p + 0xC], set()).update(i)
            tri = [(k, k + 1, k + 2) for k in (range(n - 2) if op == 0x98 else range(0, n - 2, 3))] \
                if op in (0x98, 0x90) else [t for k in range(0, n - 3, 4) for t in ((k, k + 1, k + 2), (k, k + 2, k + 3))]
            for a, b, c in tri:
                for x, y in ((i[a], i[b]), (i[b], i[c]), (i[a], i[c])):
                    if x != y:
                        ed.add((min(x, y), max(x, y)))
    return by, np.array(sorted(ed))


def table(blob):
    W, vo = G.model_weights(blob), struct.unpack_from(">I", blob, 0x30)[0]
    n = struct.unpack_from(">H", blob, 0x38)[0]
    S = np.zeros((n, 256))
    for i in range(n):
        for b, v in W[struct.unpack_from(">H", blob, vo + 8 * i + 6)[0]]:
            S[i, b] += v
    return S / S.sum(1, keepdims=True)


def sew(done, what):
    """Where two parts lie within MM of each other, every point takes the mean of both parts' weights around its place."""
    from scipy.spatial import cKDTree
    left, _, right = what.partition("=")
    right, _, mm = right.rpartition(":")
    mm, side = float(mm), []
    for x in (left, right):
        en, tt = x.split(":")
        _b, P, S, by = done[int(en)]
        side.append((int(en), np.array(sorted(range(len(P)) if tt == "*" else set().union(*(by[int(m)] for m in tt.split(",")))))))
    (ea, ia), (eb, ib) = side
    pa, pb = done[ea][1][ia], done[eb][1][ib]
    da, db = cKDTree(pb).query(pa)[0], cKDTree(pa).query(pb)[0]
    # the points at the seam speak for it: the closer to the other part, the louder
    allp = np.concatenate([pa, pb])
    alls = np.concatenate([done[ea][2][ia], done[eb][2][ib]])
    say = np.exp(-(np.concatenate([da, db]) / mm) ** 2)
    tree = cKDTree(allp)
    new = []
    for q, d in ((pa, da), (pb, db)):
        dist, j = tree.query(q, k=40)
        w = np.exp(-(dist / (0.6 * mm)) ** 2) * say[j] + 1e-9
        F = (alls[j] * w[..., None]).sum(1) / w.sum(1)[:, None]
        new.append((F, np.clip(2.0 - d / mm, 0.0, 1.0)[:, None]))
    for (en, idx), (F, m) in zip(side, new):
        S = done[en][2]
        S[idx] = S[idx] * (1.0 - m) + F * m
        print("entry %d: %d points sewn" % (en, int((m > 0).sum())))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--like")
    ap.add_argument("--over", action="append", default=[], metavar="ENTRY:TEX=REF.drs:ENTRY:TEX:LOW:HIGH",
                    help="a jacket's parts take the weights of the cloth under them (another skin's shirt and arms) "
                         "above HIGH, their own (the swinging hem) under LOW")
    ap.add_argument("--sew", action="append", default=[], metavar="ENTRY:TEX=ENTRY:TEX:MM",
                    help="two parts that only touch (a sleeve and the jacket's body): near the seam both take one "
                         "weight by place, so the armhole stays shut")
    ap.add_argument("--legs", type=int)
    ap.add_argument("--relax", action="append", default=[])
    a = ap.parse_args()
    from scipy.sparse import coo_matrix, diags
    from scipy.spatial import cKDTree
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    ents = [arc.entry(i) for i in range(len(arc.offsets))]
    todo = {int(r.split(":")[0]) for r in a.relax} | ({a.legs} if a.legs is not None else set()) | ({0} if a.like else set()) | {int(o.split(":")[0]) for o in a.over}
    done = {}
    for en in sorted(todo):
        blob = bytearray(ents[en])
        P, S = G.positions(blob), table(blob)
        by, ed = mesh(blob)
        spots = {}
        for i, q in enumerate(np.round(P, 1)):
            spots.setdefault(tuple(q), []).append(i)
        grp = np.zeros(len(P), int)
        for g, v in enumerate(spots.values()):
            grp[v] = g
        if en == 0 and a.like:
            f, _, k = a.like.rpartition(":")
            ref = U.Archive(Path(f).read_bytes(), ">").entry(int(k))
            d, j = cKDTree(G.positions(ref)).query(P)
            S = table(ref)[j]
            print("entry 0: like %s, the points %.1f mm from its at most (%.1f in the middle)" % (f, d.max(), np.median(d)))
        for o in a.over:
            to, _, src = o.partition("=")
            te, tt = to.split(":")
            if int(te) != en:
                continue
            f, re_, rt, lo, hi = src.rsplit(":", 4)
            ref = U.Archive(Path(f).read_bytes(), ">").entry(int(re_))
            rby, _e = mesh(ref)
            rp = np.array(sorted(set().union(*(rby[int(m)] for m in rt.split(",")))))
            pts = np.array(sorted(set(range(len(P))) if tt == "*" else set().union(*(by[int(m)] for m in tt.split(",")))))
            d, j = cKDTree(G.positions(ref)[rp]).query(P[pts], k=6)
            w = 1.0 / (d + 6.0) ** 2
            N = (table(ref)[rp][j] * w[..., None]).sum(1) / w.sum(1)[:, None]
            m = np.clip((P[pts, 1] - float(lo)) / (float(hi) - float(lo)), 0.0, 1.0)[:, None]
            S[pts] = S[pts] * (1.0 - m) + N * m
            print("entry %d, textures %s: %d points as the cloth under them" % (en, tt, len(pts)))
        links = np.concatenate([np.unique(np.sort(grp[ed], axis=1), axis=0)])
        links = links[links[:, 0] != links[:, 1]]
        ng = len(spots)
        A = coo_matrix((np.ones(len(links)), (links[:, 0], links[:, 1])), (ng, ng)).tocsr()
        A = A + A.T
        C = np.zeros((ng, 3))
        C[grp] = P
        T = np.zeros((ng, 256))
        np.add.at(T, grp, S)
        T /= T.sum(1, keepdims=True)
        if a.legs == en:
            around = (A @ C[:, 0] + C[:, 0]) / (np.asarray(A.sum(1)).ravel() + 1.0)
            n = 0
            for i in np.where(C[:, 1] < 890.0)[0]:
                other = LEGS[1] if around[i] < 0 else LEGS[0]
                s = T[i, list(other)].sum()
                if s > 0:
                    own = [b + (4 if around[i] > 0 else -4) for b in other]
                    T[i, own] += T[i, list(other)]
                    T[i, list(other)] = 0
                    n += 1
            print("entry %d: %d points under the crotch off the other leg" % (en, n))
        for r in a.relax:
            x = r.split(":")
            if int(x[0]) != en:
                continue
            mm = float(x[2]) if len(x) > 2 else 45.0
            pts = set(range(len(P))) if x[1] == "*" else set().union(*(by[int(m)] for m in x[1].split(",") if int(m) in by))
            mask = np.zeros(ng, bool)
            mask[grp[sorted(pts)]] = True
            lk = links[mask[links[:, 0]] & mask[links[:, 1]]]
            d = np.linalg.norm(C[lk[:, 0]] - C[lk[:, 1]], axis=1)
            # a walk along the edges: many small steps make a blur `mm` wide whatever the triangles' size
            w = np.exp(-(d / mm) ** 2)
            B = coo_matrix((w, (lk[:, 0], lk[:, 1])), (ng, ng)).tocsr()
            B = B + B.T
            steps = 6
            deg = np.asarray(B.sum(1)).ravel()
            keep = np.maximum(deg, 1e-9)
            M = diags(1.0 / (1.0 + keep)) @ B
            stay = 1.0 / (1.0 + keep)
            for _ in range(steps):
                N = M @ T + stay[:, None] * T
                T[mask] = N[mask]
            print("entry %d, textures %s: %d spots blurred" % (en, x[1], mask.sum()))
        done[en] = (blob, P, T[grp], by)
    for w in a.sew:
        sew(done, w)
    for en, (blob, P, S, _by) in sorted(done.items()):
        per = []
        for i in range(len(P)):
            top = np.argsort(-S[i])[:3]
            top = [b for b in top if S[i, b] > 0.03]
            t = S[i, top].sum()
            per.append(tuple((int(b), 100.0 * S[i, b] / t) for b in top))
        # at most 255 different weights in a model: the nearest of 250 typical ones (even steps of a fifth showed as bands)
        rows = np.zeros((len(per), 256))
        for i, w in enumerate(per):
            for b, v in w:
                rows[i, b] = v
        kinds = np.unique(np.round(rows), axis=0)
        if len(kinds) > 250:
            from scipy.cluster.vq import kmeans2
            use = np.where(rows.any(0))[0]
            mid, _l = kmeans2(rows[:, use], 250, iter=40, minit="++", seed=7)
            fine = []
            for m in mid:
                top = [x for x in np.argsort(-m)[:3] if m[x] > 3.0]
                t = m[top].sum() if top else 0.0
                if t > 0:
                    r = np.floor(100.0 * m[top] / t)
                    r[0] += 100.0 - r.sum()
                    fine.append(tuple((int(use[x]), float(v)) for x, v in zip(top, r)))
            F = np.zeros((len(fine), 256))
            for i, w in enumerate(fine):
                for b, v in w:
                    F[i, b] = v
            _d, j = cKDTree(F[:, use]).query(rows[:, use])
            per = [fine[x] for x in j]
        k, step, _b = H.write_weights(blob, per)
        print("entry %d: %d weight entries in steps of %s %%" % (en, k, step))
        ents[en] = bytes(blob)
    body = U.build_body(ents, arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("%s: data %d bytes" % (a.out, len(body)))


if __name__ == "__main__":
    main()
