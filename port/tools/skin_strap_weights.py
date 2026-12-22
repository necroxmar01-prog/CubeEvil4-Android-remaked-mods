#!/usr/bin/env python3
"""The straps, buckles and pouches on a skin's body carried by the cloth under them (DevJunior, 21.12.2026: "con mejor
rigging", pictures 129923 / 129926: the harness broke into spikes at the shoulders when Leon moved).

    skin_strap_weights.py IN.drs OUT.drs --entry 0 --cloth 5 --straps 14,15 [--rigid 95] [--smooth 45]

A strap of its own mesh lies on the cloth but had other weights than the cloth there (the chest, the shoulder and the
holsters' swinging bones side by side), so neighbouring points went different ways. Each connected piece of the parts
drawn with the colour textures --straps takes the weights of the nearest points of --cloth: a small one (a buckle, a
pouch: no longer than --rigid mm) one weight for all of it, so that it stays as it is; a strap the cloth's, blurred over
--smooth mm. The cloth keeps its own. Skins never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


def used(blob):
    """{colour texture: positions}, and the triangles' position indices."""
    per = 4 if struct.unpack_from(">I", blob, 0x20)[0] & 0x80000000 else 3
    out, links = {}, []
    for p in G.parts(blob):
        s = p + 0x20
        e = s + struct.unpack_from(">I", blob, p + 0x18)[0]
        while s < e and blob[s] != 0:
            op, n = blob[s], struct.unpack_from(">H", blob, s + 1)[0]
            i = [struct.unpack_from(">H", blob, s + 3 + k * per * 2)[0] for k in range(n)]
            s += 3 + n * per * 2
            out.setdefault(blob[p + 0xC], set()).update(i)
            step = 3 if op == 0x90 else 4 if op == 0x80 else n
            for k in range(0, n, step):
                links += [(i[k], j) for j in i[k + 1:k + step]]
    return out, links


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--entry", type=int, default=0)
    ap.add_argument("--cloth", required=True, help="[ENTRY:]colour textures of the cloth")
    ap.add_argument("--straps", required=True, help="colour textures of the straps")
    ap.add_argument("--rigid", type=float, default=95.0)
    ap.add_argument("--smooth", type=float, default=45.0)
    a = ap.parse_args()
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components
    from scipy.spatial import cKDTree
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    ents = [arc.entry(i) for i in range(len(arc.offsets))]
    blob = bytearray(ents[a.entry])
    by, links = used(blob)
    P, W = G.positions(blob), G.model_weights(blob)
    vo = struct.unpack_from(">I", blob, 0x30)[0]
    wi = [struct.unpack_from(">H", blob, vo + 8 * i + 6)[0] for i in range(len(P))]
    src, _, mats = a.cloth.rpartition(":")
    C, CP, CW, cvo = by, P, W, None
    if src:
        cb = ents[int(src)]
        C, _l = used(cb)
        CP, CW = G.positions(cb), G.model_weights(cb)
        cvo = struct.unpack_from(">I", cb, 0x30)[0]
    cloth = sorted(set().union(*(C[int(m)] for m in mats.split(","))))
    straps = sorted(set().union(*(by[int(m)] for m in a.straps.split(","))) - (set() if src else set(cloth)))
    bones = sorted({b for w in CW for b, _r in w})
    col = {b: i for i, b in enumerate(bones)}
    F = np.zeros((len(cloth), len(bones)))
    for r, i in enumerate(cloth):
        w = CW[struct.unpack_from(">H", ents[int(src)], cvo + 8 * i + 6)[0]] if src else W[wi[i]]
        for b, v in w:
            F[r, col[b]] += v
    F /= F.sum(1, keepdims=True)
    # pieces: linked by triangles or lying on the same spot
    n = len(P)
    same = {}
    for i in straps:
        same.setdefault(tuple(np.round(P[i], 1)), []).append(i)
    pairs = links + [(v[0], j) for v in same.values() for j in v[1:]]
    pairs = np.array(pairs)
    _k, lab = connected_components(coo_matrix((np.ones(len(pairs)), (pairs[:, 0], pairs[:, 1])), (n, n)), directed=False)
    tree = cKDTree(CP[cloth])
    d, j = tree.query(P[straps], k=8)
    w = 1.0 / (d + 4.0) ** 2
    S = (F[j] * w[..., None]).sum(1) / w.sum(1)[:, None]
    lab = lab[straps]
    Q = P[straps]
    rigid = 0
    for piece in np.unique(lab):
        m = np.where(lab == piece)[0]
        if np.linalg.norm(Q[m].max(0) - Q[m].min(0)) <= a.rigid:
            S[m] = S[m].mean(0)
            rigid += 1
        else:
            dd = np.linalg.norm(Q[m][:, None] - Q[m][None], axis=2)
            g = np.exp(-(dd / a.smooth) ** 2 * 2.0)
            S[m] = (g @ S[m]) / g.sum(1, keepdims=True)
    per = [W[k] for k in wi]
    for r, i in enumerate(straps):
        top = np.argsort(-S[r])[:3]
        t = S[r][top].sum()
        per[i] = tuple((bones[b], 100.0 * S[r][b] / t) for b in top if S[r][b] > 0.01 * t)
    for i, x in enumerate(per):
        t = sum(v for _b, v in x) or 1.0
        per[i] = tuple((b, 100.0 * v / t) for b, v in x)
    k, step, bn = H.write_weights(blob, per)
    ents[a.entry] = bytes(blob)
    body = U.build_body(ents, arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("%d strap points in %d pieces (%d rigid) follow %d of the cloth; %d weight entries in steps of %s %%; data %d" % (
        len(straps), len(np.unique(lab)), rigid, len(cloth), k, step, len(body)))


if __name__ == "__main__":
    main()
