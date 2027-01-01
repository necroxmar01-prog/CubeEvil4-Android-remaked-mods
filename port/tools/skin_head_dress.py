#!/usr/bin/env python3
"""Hair and skin of a PC game's player file (.pac: MOD model, DDS pictures) for a skin whose face has the same picture layout.

  skin_head_dress.py IN.drs OUT.drs --pac pl000.pac --like LEON.drs [--coat 0:3,6:3,6:5] [--swing .55]

(DevJunior, 01.01.2027: "conseguí esto para mejorar la cara y cabello".) The face keeps its own mesh, its mouth and its lids:
- its picture: the other's even skin below, its own sharper brows, eyes, lips and ears above, four times as large;
- its outline and the hair rounder (each triangle in four, on the curved surface);
- the hair: put on by the points both faces share (same place in the picture), both sides of it, the inner one in the shade;
  its strands hang on the game's own hair bones as LEON's do (`--swing` of it), a coat's collar holds it in.
Run skin_shapes.py afterwards. Mod files never go into the repository."""
import argparse
import io
import struct
from pathlib import Path

import numpy as np
from PIL import Image

import skin_face_alive as L
import skin_hair_fbx as H
from scipy.ndimage import map_coordinates as A_map
import skin_mix as M

A, B, G, T, U = M.A, M.B, M.G, M.T, M.U


def pac(b):
    n = struct.unpack_from("<I", b, 4)[0]
    o = struct.unpack_from("<%dI" % n, b, 8)
    return [b[x:min([y for y in o if y > x] + [len(b)])] if x else b"" for x in o]


def model(m):
    """Its meshes: positions (mm), normals, texture coordinates (v up), triangles."""
    out = []
    for i in range(m[0x10]):
        o = 0x40 + i * 0x40
        off = struct.unpack_from("<Q", m, o + 8)[0]
        for k in range(m[o]):
            q = off + k * 0x50
            n, tex = struct.unpack_from("<HH", m, q)
            a = struct.unpack_from("<5Q", m, q + 16)
            if not n:
                continue
            P, N = (np.frombuffer(m, "<f4", n * 3, x).reshape(-1, 3).astype(float) for x in a[:2])
            P = P * 10
            uv = np.frombuffer(m, "<i2", n * 2, a[2]).reshape(-1, 2) / 4096.0 * [1, -1] + [0, 1]
            skip = np.frombuffer(m, "<u2", n, a[4]) >> 15
            F = np.array([(j - 2, j - 1, j) for j in range(2, n) if not skip[j]], int).reshape(-1, 3)
            f = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]])
            turn = (f * N[F].sum(1)).sum(1) < 0
            F = np.where(turn[:, None], F[:, [0, 2, 1]], F)[np.linalg.norm(f, axis=1) > 1e-6]
            out.append(dict(tex=tex, P=P, N=N, UV=uv, F=F))
    return out


def pictures(t):
    at, i = [], -1
    while (i := t.find(b"DDS ", i + 1)) >= 0:
        at.append(i)
    return [Image.open(io.BytesIO(t[a:b])).convert("RGBA") for a, b in zip(at, at[1:] + [len(t)])]


def cmpr(image, mips=True):
    hd = bytearray(0x24)
    struct.pack_into(">HHI", hd, 0, image.height, image.width, 14)
    struct.pack_into(">IIII", hd, 0xC, 1, 1, 5, 1)
    hd[0x22] = int(np.log2(max(image.size)))
    return G.encode_image(image, bytes(hd))


def large(a, size):
    return np.stack([np.asarray(Image.fromarray(a[..., c].astype(np.float32)).resize((size, size), Image.BICUBIC)) for c in range(a.shape[2])], -1)


def skin(own, other, size=1024):
    own, other = (large(np.asarray(x, float)[..., :3], size) for x in (own, other))
    blur = lambda a, s: np.stack([A.gaussian_filter(a[..., c], s) for c in range(3)], -1)
    # the other's tone to ours, patch by patch very softly; then its even surface
    even = other + blur(own, size / 7) - blur(other, size / 7)
    detail = own - blur(own, size / 60)
    edge = A.gaussian_filter(np.abs(detail).mean(-1), size / 110)
    share = A.smooth((edge - 3.2) / 5.0)
    y, x = np.mgrid[:size, :size] / size
    share = np.maximum(share, A.smooth((x - .63) / .01))  # eye, teeth and ear as they were
    out = even * (1 - share[..., None]) + own * share[..., None]
    out += .55 * (out - blur(out, 2.2)) * share[..., None]
    r = np.random.default_rng(3)
    pore = A.gaussian_filter(r.normal(0, 1, (size, size)), 1.1) * 2.6 + A.gaussian_filter(r.normal(0, 1, (size, size)), 5) * 7
    out *= 1 + .011 * (pore * (1 - share))[..., None]
    return Image.fromarray(np.dstack([out.clip(0, 255), np.full((size, size), 255.0)]).astype(np.uint8))


def strands(im, size=1024):
    a = np.asarray(im, float)
    c, al = a[..., :3], a[..., 3]
    k = (al > 40).astype(float)  # colour out over the cut edges
    for turn in range(12):
        sg = 1.5 * 1.35 ** turn
        w = A.gaussian_filter(k, sg)
        fill = np.stack([A.gaussian_filter(c[..., i] * k, sg) for i in range(3)], -1) / np.maximum(w, 1e-3)[..., None]
        c = np.where(k[..., None] > 0, c, fill)
        k = np.maximum(k, (w > .05))
    big = large(c, size)
    big += .8 * (big - np.stack([A.gaussian_filter(big[..., i], 2.5) for i in range(3)], -1))
    # The game never looks at a picture's own alpha (part flag 4 and a second picture do that, trans.cpp alphaSetup): the strands'
    # surroundings came out as black spikes (v8, v9). So this one is filled with their colour and the outline goes to cut_out.
    alpha = large(al[..., None], size // 2)[..., 0]
    alpha = ((alpha - 110) * 1.6 + 128).clip(0, 255)
    big = big.clip(0, 255) * .82  # (the crown stayed white under the strongest lights)
    return Image.fromarray(big.clip(0, 255).astype(np.uint8)).convert("RGBA"), Image.fromarray(alpha.astype(np.uint8))


def rounder(P, N, t, w):
    """PN subdivision, corner for corner (seams of the picture stay seams): four triangles for one."""
    t = np.asarray(t, float).reshape(-1, 3, 2)
    N = N / (np.linalg.norm(N, axis=-1, keepdims=True) + 1e-9)
    key = {}
    for p, n in zip(np.round(P.reshape(-1, 3), 1), N.reshape(-1, 3)):  # one normal a point where they nearly agree
        key.setdefault(tuple(p), []).append(n)

    def normal(p, n):
        a = np.array(key[tuple(np.round(p, 1))])
        a = a[a @ n > .6].sum(0)
        return a / np.linalg.norm(a)
    edges = {}
    for f in np.round(P, 1):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            e = tuple(sorted((tuple(f[a]), tuple(f[b]))))
            edges[e] = edges.get(e, 0) + 1
    Po, No, To, Wo = [], [], [], []
    for i in range(len(P)):
        p, uv, ww = P[i], t[i], w[i * 3:i * 3 + 3]
        n = [normal(p[a], N[i, a]) for a in range(3)]
        mid = []
        for a, b in ((0, 1), (1, 2), (2, 0)):
            d = p[b] - p[a]
            u = (2 * p[a] + p[b] - (d @ n[a]) * n[a]) / 3
            v = (2 * p[b] + p[a] + (d @ n[b]) * n[b]) / 3
            q = (p[a] + 3 * u + 3 * v + p[b]) / 8
            if edges[tuple(sorted((tuple(np.round(p[a], 1)), tuple(np.round(p[b], 1)))))] == 1:
                q = (p[a] + p[b]) / 2  # an open edge (lips, lids) stays where it is
            m = n[a] + n[b]
            wa, wb = ww[a], ww[b]
            mid.append((q, m / (np.linalg.norm(m) + 1e-9), (uv[a] + uv[b]) / 2, {k: (wa.get(k, 0) + wb.get(k, 0)) / 2 for k in set(wa) | set(wb)}))
        c = [(p[a], n[a], uv[a], ww[a]) for a in range(3)]
        for tri in ((c[0], mid[0], mid[2]), (mid[0], c[1], mid[1]), (mid[2], mid[1], c[2]), (mid[0], mid[1], mid[2])):
            for q in tri:
                Po.append(q[0]), No.append(q[1]), To.append(q[2]), Wo.append(q[3])
    return np.array(Po).reshape(-1, 3, 3), np.array(No).reshape(-1, 3, 3), np.array(To).reshape(-1, 3, 2), Wo


def cut_out(P, N, t, mask, size=9.0, least=128):
    """Strands cut along the mask's outline in the mesh itself. Cut by a picture (part flag 4) the hair came out burnt white on the
    device (v12, DevJunior, 01.01.2027: "cabello brilloso"); as a plain part (v9) it had the character light's tone."""
    a = A.gaussian_filter(np.asarray(mask, float), 1.6)
    h, w = a.shape
    at = lambda q: A_map(a, [((1 - q[..., 1]) * h - .5).ravel(), (q[..., 0] * w - .5).ravel()], order=1, mode="wrap").reshape(q.shape[:-1]) - least
    n_ = 6
    grid = np.array([(1 - (i + j) / n_, i / n_, j / n_) for i in range(n_ + 1) for j in range(n_ + 1 - i)])
    C = np.concatenate([P, N, t], -1)
    out = []
    for _ in range(6):
        v = at(np.einsum("gk,tkc->tgc", grid, C[..., 6:]))
        out.append(C[(v > 0).all(1)])
        C = C[(v > 0).any(1) & (v <= 0).any(1)]
        e = np.linalg.norm((C[..., 6:] - np.roll(C[..., 6:], -1, 1)) * [w, h], axis=-1).max(1)
        fine = C[e <= size]
        v = at(fine[..., 6:])
        for c, d in zip(fine, v):
            ring = []
            for i in range(3):
                j = (i + 1) % 3
                if d[i] > 0:
                    ring.append(c[i])
                if (d[i] > 0) != (d[j] > 0):
                    f = d[i] / (d[i] - d[j])
                    ring.append(c[i] * (1 - f) + c[j] * f)
            out += [np.array([[ring[0], ring[i], ring[i + 1]]]) for i in range(1, len(ring) - 1)]
        C = C[e > size]
        if not len(C):
            break
        # in two at the longest edge in the picture: neighbours split the same edge at the same place
        L = np.linalg.norm((C[..., 6:] - np.roll(C[..., 6:], -1, 1)) * [w, h], axis=-1).argmax(1)
        C = np.stack([np.roll(c, -k, 0) for c, k in zip(C, L)])
        m = (C[:, 0] + C[:, 1]) / 2
        C = np.concatenate([np.stack([C[:, 0], m, C[:, 2]], 1), np.stack([m, C[:, 1], C[:, 2]], 1)])
    else:
        v = at(C[..., 6:].mean(1))
        out.append(C[v > 0])
    C = np.concatenate([x for x in out if len(x)])
    area = np.linalg.norm(np.cross(C[:, 1, :3] - C[:, 0, :3], C[:, 2, :3] - C[:, 0, :3]), axis=1)
    C = C[area > .05]
    return C[..., :3], C[..., 3:6], C[..., 6:]


def brown(big):
    """Red leather to a worn dark brown; rivets, buckles and stitches as they are (DevJunior, 01.01.2027)."""
    r_, g, b = (A.gaussian_filter(big[..., c], 1.5) for c in range(3))
    m = A.smooth((r_ / np.maximum((g + b) / 2, 6) - 1.2) / .35)[..., None]
    lum = (big @ [.3, .59, .11])[..., None]
    low = np.stack([A.gaussian_filter(lum[..., 0], 14)], -1)
    worn = (low * .92 + (lum - low) * 1.15) * np.array([1.17, .96, .86])  # greyish, as on the picture he sent
    return big * (1 - m) + worn * m


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src")
    ap.add_argument("dst")
    ap.add_argument("--pac", required=True)
    ap.add_argument("--like", required=True)
    ap.add_argument("--coat", default="")
    ap.add_argument("--swing", type=float, default=.55)
    ap.add_argument("--halve", default="", help="pictures of the body to half their size (room)")
    ap.add_argument("--brown", type=int, default=-1, help="picture of the body, a red harness: to brown leather, twice as large")
    a = ap.parse_args()
    arc, E = M.entries(a.src)
    files = pac(Path(a.pac).read_bytes())
    meshes, pics = model(files[1]), pictures(files[0])
    high = [m for m in meshes if m["P"][:, 1].min() > 1560 and m["P"][:, 1].max() > 1680]
    face = max(high, key=lambda m: len(m["F"]))
    hair = [m for m in high if m["tex"] != face["tex"] and pics[min(m["tex"], len(pics) - 1)].width == 256 and m["tex"] == max(high, key=lambda q: q["P"][:, 1].max())["tex"]]
    parts = [(bytes(E[2][p:p + 0x18]), P, N, t, w) for p, P, N, t, w in B.model_corners(E[2])]
    big = max(range(len(parts)), key=lambda i: len(parts[i][1]))
    # the points both faces share
    Q, uv = parts[big][1].reshape(-1, 3), np.asarray(parts[big][3]).reshape(-1, 2)
    c = face["F"].reshape(-1)
    fp, fu = face["P"][c], face["UV"][c]
    d, j = A.cKDTree(np.column_stack([fu, np.sign(fp[:, 0].round()) * 2])).query(np.column_stack([uv, np.sign(Q[:, 0].round()) * 2]))
    ok = (d < .004) & (np.linalg.norm(Q - fp[j], axis=1) < 45)
    X, Y = fp[j[ok]], Q[ok]
    s, o = [], []
    for k in range(3):
        m_ = np.polyfit(X[:, k], Y[:, k], 1) if k else np.array([(X[:, 0] @ Y[:, 0]) / (X[:, 0] @ X[:, 0]), 0])
        s.append(m_[0]), o.append(m_[1])
    s, o = np.array(s), np.array(o)
    print("faces: %d shared corners, scale %s, off by %.1f mm in the middle" % (ok.sum(), s.round(3), np.median(np.linalg.norm(X * s + o - Y, axis=1))))
    tpl = list(G.tpl_images(E[3]))
    n_face = parts[big][0][0xC]
    hd, dd = tpl[n_face]
    h_, w_, f_ = struct.unpack_from(">HHI", hd)
    tpl[n_face] = cmpr(skin(U.decode_gx(h_, w_, f_, dd), pics[face["tex"]]))
    h, P, N, t, w = parts[big]
    parts[big] = (h,) + rounder(P, N, t, w)
    # the hair
    hm = bytearray([(bytes(E[5][p:p + 0x18])) for p, *_ in B.model_corners(E[5])][0])
    colour, mask = strands(pics[hair[0]["tex"]])
    tpl[hm[0xC]] = cmpr(colour)
    hm = bytes(hm)
    like = M.entries(a.like)[1]
    lk = max(B.model_corners(like[5]), key=lambda c: len(c[1]))
    LP, lw = lk[1].reshape(-1, 3), lk[4]
    pick = np.random.default_rng(1).permutation(len(LP))[:40000]
    tree = A.cKDTree(LP[pick])
    coat = [c[1] for spec in a.coat.split(",") if spec for e, m in [M.pair(spec)] for c in B.model_corners(E[e]) if E[e][c[0] + 0xC] == m]
    out = []
    for m in hair:
        P = m["P"][m["F"]] * s + o
        N = m["N"][m["F"]] / s
        N /= np.linalg.norm(N, axis=-1, keepdims=True) + 1e-9
        w = [{4: 1.0}] * (len(P) * 3)
        P, N, t, w = rounder(P, N, m["UV"][m["F"]], w)
        P, N, t = cut_out(P, N, t, mask)
        if coat:
            P = M.collar(P, np.concatenate(coat))
        R = P.reshape(-1, 3)
        d, j = tree.query(R, k=12)
        w = []
        for q in range(len(R)):
            free = a.swing * float(A.smooth(np.array((1775 - R[q, 1]) / 110)))
            acc = {4: 1 - free}
            g = 1 / (d[q] ** 2 + 40)
            g /= g.sum()
            for x, y in zip(g, j[q]):
                for b, v in lw[pick[y]].items():
                    acc[b] = acc.get(b, 0) + free * x * v
            w.append(acc)
        # the game's light comes from above and has hardly any fill: what faces down is drawn black (DevJunior, 01.01.2027: "el juego
        # dibuja artefactos negros en el cabello"). Strands are lit as the head's round is, never from below; their inner side alike.
        N = N.copy()
        N[..., 1] = np.maximum(N[..., 1], .34)
        N = L.unit(N)
        shade = N
        back = [w[i * 3 + k] for i in range(len(P)) for k in (0, 2, 1)]
        out += [(hm, P, N, t, w), (hm, P[:, [0, 2, 1]] - N[:, [0, 2, 1]] * .4, shade[:, [0, 2, 1]], t[:, [0, 2, 1]], back)]
    P, N, t = (np.concatenate([c[k] for c in out]) for k in (1, 2, 3))
    out = [(hm, P, N, t, [x for c in out for x in c[4]])]
    if a.brown >= 0:
        body = list(G.tpl_images(E[1]))
        body[a.brown] = A.finer(body[a.brown], 2, brown)
        E[1] = G.build_tpl(body)
    if a.halve:
        body = list(G.tpl_images(E[1]))
        for n_ in map(int, a.halve.split(",")):
            hd, dd = body[n_]
            h_, w_, f_ = struct.unpack_from(">HHI", hd)
            hd = bytearray(hd)
            hd[0x22] = int(np.log2(max(h_, w_) // 2))
            body[n_] = G.encode_image(U.decode_gx(h_, w_, f_, dd).convert("RGBA").resize((w_ // 2, h_ // 2), Image.LANCZOS), bytes(hd))
        E[1] = G.build_tpl(body)
    E[3] = G.build_tpl(tpl)
    E[2] = T.build(E[2], [], None, extra=parts)[0]
    E[5], n, k = T.build(E[5], [], None, extra=out)
    data = U.build_archive(arc, U.build_body(E, arc.types))
    Path(a.dst).write_bytes(data)
    print("%s: face %d, hair %d triangles; %d bytes" % (a.dst, sum(len(c[1]) for c in parts), len(P), len(data)))


if __name__ == "__main__":
    main()
