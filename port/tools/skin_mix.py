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


def covered(c, over, inside=30.0, outside=60.0, sleeve=0.0, under=7.0):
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
    for _ in range(2):  # two rows stay under the edge
        k = hit[F].all(1)
        bad = np.unique(F[~k])
        hit[bad] = False
    gone = hit[F].all(1)
    if sleeve:
        gone |= np.abs(V[F][..., 0]).min(1) > sleeve
    k = np.nonzero(~gone)[0]
    print("under the clothes: %d of %d triangles left out, the rest pressed by up to %.0f mm" % (gone.sum(), len(F), press.max()))
    return moved[F[k]], N[k], t[k], [w[i * 3 + j] for i in k for j in range(3)]


def collar(P, over, top=1700.0, gap=6.0):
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
    out = out * (1 - seam) + (lum * 1.9 + 14) * np.array([.92, .97, 1.06]) * seam
    return out * (1 - fur) + (lum * .42) * np.array([.95, .98, 1.05]) * fur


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
    out, vest = {0: [], 6: []}, []
    for e in out:
        for p, P, N, t, w in B.model_corners(E[e]):
            k = (e, E[e][p + 0xC])
            if k in over:
                P = slim(P)
            if k in over:
                vest.append(P)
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
                if o in ("sit", "chain", "sitarms", "collar", "slim"):
                    how = o
                elif "," in o:
                    c = boxed(c, [float(x) for x in o.split(",")])
                else:
                    to = int(o)
            P, N, t, w = c
            if not len(P):
                continue
            if how == "slim":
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
