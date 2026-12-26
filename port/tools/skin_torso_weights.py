#!/usr/bin/env python3
"""Ashley's skins: the trunk tied to the right bones (DevJunior, 26.12.2026: "¿no se puede evitar las deformaciones y que la ropa
sea atravesada?").

A converted skin of another game had the whole chest (1.23 m up) on the neck's bone (part 3, its joint at 1.47 m) and no
weight on the lower spine (part 1): every turn of the head bent the chest, the skin came out through the clothes, and the
waist folded at one joint. Here every layer (skin, jumper, skirt) takes its share of the trunk from one and the same curve of
the height, the disc's own Ashley's (measured on event/model/ev0100/ev0100.bin); the arms' share stays; skin under the cloth
takes the cloth's; the skirt's upper edge stays with the hips; points in the same place get the same weights (no cracks).
Only weights change: positions, faces, shapes and pictures stay as they are.

usage: skin_torso_weights.py IN.drs OUT.drs --cloth ENTRY:TEXTURE [--models 0,4,6]
Mod files never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from scipy.spatial import cKDTree

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

N = 160
HIPS, LOW, CHEST, NECK, HEAD = 17, 1, 2, 3, 4
TRUNK = (0, HIPS, LOW, CHEST, NECK)
ARMS = tuple(range(5, 17)) + tuple(range(34, 64))
SKIRT = tuple(range(93, 141))
LEGS = tuple(range(18, 26)) + SKIRT
# height: hips, lower spine, chest, neck
CURVE = np.array([[1070, 1.0, 0, 0, 0], [1095, .86, .14, 0, 0], [1125, .50, .43, .07, 0], [1155, .18, .62, .20, 0],
                  [1185, .04, .46, .50, 0], [1215, 0, .34, .66, 0], [1250, 0, .12, .88, 0], [1285, 0, 0, 1, 0],
                  [1425, 0, 0, 1, 0], [1465, 0, 0, .62, .38], [1500, 0, 0, .15, .85], [1530, 0, 0, 0, 1.0]], float)


def corners(blob):
    """(position, normal) indices of every corner and its part's colour picture; the triangles as position indices."""
    per = 4 if struct.unpack_from(">I", blob, 0x20)[0] & 0x80000000 else 3
    c, tri = [], []
    for p in G.parts(blob):
        s, e = p + 0x20, p + 0x20 + struct.unpack_from(">I", blob, p + 0x18)[0]
        while s < e and blob[s] != 0:
            n = struct.unpack_from(">H", blob, s + 1)[0]
            v = [struct.unpack_from(">HH", blob, s + 3 + k * per * 2) for k in range(n)]
            c += [(a, b, blob[p + 0xC]) for a, b in v]
            i = [a for a, _b in v]
            if blob[s] & 0xF8 == 0x90:
                tri += [i[k:k + 3] for k in range(0, n - 2, 3)]
            else:
                tri += [i[k:k + 3] for k in range(n - 2)]
            s += 3 + n * per * 2
    return np.array(c), np.array(tri)


def load(blob):
    n = struct.unpack_from(">H", blob, 0x38)[0]
    vo = struct.unpack_from(">I", blob, 0x30)[0]
    table = G.model_weights(blob)
    W = np.zeros((n, N))
    for i in range(n):
        for b, r in table[struct.unpack_from(">H", blob, vo + i * 8 + 6)[0]]:
            W[i, b] += r
    return W / np.maximum(W.sum(1, keepdims=True), 1e-9)


def trunk(P, W, shorts):
    """The trunk's share from the curve; at the skirt's upper edge the legs' share goes to the hips."""
    y = P[:, 1]
    out = W.copy()
    if shorts:
        # shorts tied to the bones of the disc's skirt: those swing (sitting, they rose over the waist); to the thighs
        s = out[:, SKIRT].sum(1)
        out[:, SKIRT] = 0
        leg = 0.97 * np.clip((1000.0 - y) / 115.0, 0, 1) * np.clip(np.abs(P[:, 0]) / 40.0, 0, 1)
        right = P[:, 0] < 0
        out[right, 18] += (s * leg)[right]
        out[~right, 22] += (s * leg)[~right]
        out[:, HIPS] += s * (1 - leg)
    k = np.clip((y - 925.0) / 85.0, 0, 1)
    k = (k * k * (3 - 2 * k))[:, None]
    out[:, HIPS] += (W[:, LEGS] * k).sum(1)
    out[:, LEGS] *= 1 - k
    # the breast's skin hung on the head's bone too: that ends at the neck
    k = 1 - np.clip((y - 1440.0) / 70.0, 0, 1)
    out[:, CHEST] += W[:, HEAD] * k
    out[:, HEAD] *= 1 - k
    part = out[:, TRUNK].sum(1)
    use = (y > 1040) & (y < 1560) & (part > 0) & (out[:, HEAD] < 0.02)
    out[np.ix_(use, TRUNK)] = 0
    for c, b in enumerate((HIPS, LOW, CHEST, NECK), 1):
        out[use, b] += part[use] * np.interp(y[use], CURVE[:, 0], CURVE[:, c])
    return out


def same_place(P, W, tri, rounds, where):
    """One weight for the points in one place; `rounds` of evening out over the mesh inside `where`."""
    _q, at = np.unique(np.round(P * 5).astype(int), axis=0, return_inverse=True)
    at = at.reshape(-1)
    m = at.max() + 1
    cnt = np.bincount(at, minlength=m)[:, None].astype(float)
    A = np.zeros((m, W.shape[1]))
    np.add.at(A, at, W)
    A /= cnt
    inside = np.zeros(m, bool)
    inside[at[where]] = True
    e = np.concatenate([tri[:, [0, 1]], tri[:, [1, 2]], tri[:, [2, 0]]])
    e = np.unique(np.sort(at[e], axis=1), axis=0)
    e = e[e[:, 0] != e[:, 1]]
    deg = np.bincount(e.reshape(-1), minlength=m)[:, None].astype(float)
    for _ in range(rounds):
        S = np.zeros_like(A)
        np.add.at(S, e[:, 0], A[e[:, 1]])
        np.add.at(S, e[:, 1], A[e[:, 0]])
        S = np.where(deg > 0, S / np.maximum(deg, 1), A)
        A = np.where(inside[:, None], 0.5 * A + 0.5 * S, A)
    return A[at]


def store(blob, W, crn):
    """The three greatest shares in steps of 5 %, in the table's own form and place."""
    old = len(G.model_weights(blob))
    index, entries, pw = {}, [], np.zeros(len(W), int)
    for i, w in enumerate(W):
        top = [b for b in np.argsort(-w)[:3] if w[b] > 0.02] or [CHEST]
        r = w[top] / w[top].sum()
        r = [int(round(x * 20)) * 5 for x in r]
        r[0] += 100 - sum(r)
        key = tuple(sorted((int(b), v) for b, v in zip(top, r) if v > 0))
        if key not in index:
            index[key] = len(entries)
            entries.append(key)
        pw[i] = index[key]
    if len(entries) > old:
        raise SystemExit("%d weight entries, the model has room for %d" % (len(entries), old))
    wide = old > 0xFF
    if not wide:
        raise SystemExit("a small weight table: not handled")
    entries += [entries[0]] * (0x100 - len(entries))  # (the wide form begins at 256)
    at = struct.unpack_from(">I", blob, 0x14)[0]
    for i, e in enumerate(entries):
        ids, rates = [b for b, _ in e] + [0] * (3 - len(e)), [r for _, r in e] + [0] * (3 - len(e))
        struct.pack_into(">4H4B", blob, at + i * 12, *ids, len(e), *rates, 0)
    struct.pack_into(">H", blob, 0x2A, len(entries))
    vo, no = struct.unpack_from(">I", blob, 0x30)[0], struct.unpack_from(">I", blob, 0x34)[0]
    for i, w in enumerate(pw):
        struct.pack_into(">H", blob, vo + i * 8 + 6, w)
    if struct.unpack_from(">I", blob, 0x20)[0] & 0x20000000:
        raise SystemExit("s8 normals with a wide table: not handled")
    seen = set()
    for a, b, _t in crn:
        if b not in seen:
            seen.add(b)
            struct.pack_into(">H", blob, no + b * 8 + 6, pw[a])
    return old, len(set(index))


def pendant(blob):
    """A model whose table is small (hair and a pendant on the breast): what hangs whole on the neck's bone but lies lower
    than it goes to the chest's."""
    at = struct.unpack_from(">I", blob, 0x14)[0]
    W, P = load(blob), G.positions(blob)
    n = 0
    for i, e in enumerate(G.model_weights(blob)):
        if e == ((NECK, 100),) and P[W[:, NECK] > 0.99, 1].max() < 1440:
            blob[at + i * 8] = CHEST
            n += 1
    return n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inp")
    ap.add_argument("out")
    ap.add_argument("--cloth", required=True)
    ap.add_argument("--models", default="0,4,6")
    ap.add_argument("--shorts", action="store_true", help="the skirt bones' share to hips and thighs")
    a = ap.parse_args()
    arc = U.Archive(Path(a.inp).read_bytes(), ">")
    E = [bytes(arc.entry(i)) for i in range(len(arc.offsets))]
    ce, ct = (int(x) for x in a.cloth.split(":"))
    M = {}
    for e in (int(x) for x in a.models.split(",")):
        b = bytearray(E[e])
        if len(G.model_weights(b)) <= 0xFF:
            print("model %d: %d pendants to the chest" % (e, pendant(b)))
            E[e] = bytes(b)
            continue
        c, t = corners(b)
        P = G.positions(b)
        M[e] = [b, c, t, P, trunk(P, load(b), a.shorts)]
    # all models as one mesh: an arm in two of them must not open where they meet
    order, first, at = list(M), {}, 0
    for e in order:
        first[e] = at
        at += len(M[e][3])
    P = np.concatenate([M[e][3] for e in order])
    W = np.concatenate([M[e][4] for e in order])
    t = np.concatenate([M[e][2] + first[e] for e in order])
    cloth = np.zeros(len(P), bool)
    cloth[first[ce] + np.unique(M[ce][1][M[ce][1][:, 2] == ct, 0])] = True
    body = np.zeros(len(P), bool)
    body[first[ce]:first[ce] + len(M[ce][3])] = True
    arm = W[:, ARMS].sum(1)
    W = same_place(P, W, t, 8, body & ~cloth & (P[:, 1] > 760) & (P[:, 1] < 1150) & (arm < 0.01))
    W = same_place(P, W, t, 3, cloth)
    tree = cKDTree(P[cloth])
    # what lies close under the cloth moves with it, the nearer the more; arms and neck keep their own beyond its edge
    d, i = tree.query(P, k=4)
    near = np.clip((46.0 - d[:, 0]) / 34.0, 0, 1) * np.clip((1522.0 - P[:, 1]) / 14.0, 0, 1)
    near[cloth] = 0
    near *= np.where(body, np.where(arm > 0.01, 1.0, np.clip((P[:, 1] - 1030.0) / 30.0, 0, 1)), 1.0)
    w = 1.0 / (d + 1.0)
    w /= w.sum(1, keepdims=True)
    W = W * (1 - near[:, None]) + (W[cloth][i] * w[..., None]).sum(1) * near[:, None]
    W = same_place(P, W, t, 10, ~cloth & (d[:, 0] > 6) & (d[:, 0] < 75) & (P[:, 1] > 1200) & (P[:, 1] < 1480) & (arm > 0.01))
    for e in order:
        M[e][4] = W[first[e]:first[e] + len(M[e][3])]
    for e, (b, c, _t, _P, W) in M.items():
        old, new = store(b, W, c)
        print("model %d: %d weight entries -> %d" % (e, old, new))
        E[e] = bytes(b)
    o = U.build_archive(arc, U.build_body(E, arc.types))
    Path(a.out).write_bytes(o)
    print("%s: %d bytes" % (a.out, len(o)))


if __name__ == "__main__":
    main()
