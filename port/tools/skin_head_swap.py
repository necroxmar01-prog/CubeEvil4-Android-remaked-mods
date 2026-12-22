#!/usr/bin/env python3
"""A skin's head, face and hair (with the hair's own bones) onto another skin's body, the collar and the neck made to
meet, the textures at the size of their sources and graded (DevJunior, 21.12.2026: the "Leon Clásico Musculoso" as
handsome as the 2023 Leon of his picture, "y con mejor rigging": its hair was 58000 triangles on one bone).

    skin_head_swap.py BODY.drs HEAD.drs OUT.drs [--texture N=PNG ...] [--hair-colour PNG] [--hair-alpha PNG]
                      [--hair-ramp SHADOW:MIDDLE:LIGHT] [--hair-normals 0..1] [--hair-grow 0..1] [--hair-sleek K] [--hair-fringe LONG IN] [--jaw K] [--hair-cover GAP] [--cloth 0,6]

Entries 2 (head), 3 (its textures), 4 (face pieces) and 5 (hair) come from HEAD. --texture: image N of the palette from
a PNG (1024 at most, a full mipmap chain). --hair-*: the strands' colour and mask, with mipmaps that keep the hair
covered when it is seen small (skin_hair_fbx.py). Skins and mod files never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_slim as S  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

AXIS = np.array([0.0, -25.0])  # the neck's axis (x, z)
GAP = 4.0       # the collar this far outside the neck at its rim
INSIDE = 6.0    # the neck's base this far inside the collar


def polar(p):
    d = p[:, [0, 2]] - AXIS
    return np.degrees(np.arctan2(d[:, 0], d[:, 1])), np.hypot(d[:, 0], d[:, 1])


def ring(az, r, q, width=14.0):
    """The radius at the azimuths q: the largest near each, smoothed round the ring."""
    grid = np.arange(-180.0, 180.0, 5.0)
    v = np.full(len(grid), np.nan)
    for i, t in enumerate(grid):
        m = np.abs((az - t + 180.0) % 360.0 - 180.0) < width
        if m.any():
            v[i] = np.percentile(r[m], 90)
    ok = ~np.isnan(v)
    v = np.interp(grid, grid[ok], v[ok], period=360.0)
    k = np.array([1.0, 2.0, 3.0, 2.0, 1.0]) / 9.0
    v = np.convolve(np.concatenate([v[-2:], v, v[:2]]), k, "valid")
    return np.interp(q, grid, v, period=360.0)


def fit_neck(body, head, cloth):
    """The collar widened to the neck (nothing below 1500, all of it from 1590), then the neck's base drawn inside it."""
    hp = G.positions(head)
    haz, hr = polar(hp)
    back = np.abs(haz) > 65.0  # (in front the jaw is over the collar)
    rim = back & (np.abs(hp[:, 1] - 1640.0) < 7.0) & (hr < 95.0)
    bp = G.positions(body)
    baz, br = polar(bp)
    near = (bp[:, 1] > 1500.0) & (br < 90.0)
    want = ring(haz[rim], hr[rim], baz) + GAP
    w = np.clip((bp[:, 1] - 1500.0) / 90.0, 0.0, 1.0)
    w = w * w * (3.0 - 2.0 * w)
    side = np.clip((np.abs(baz) - 50.0) / 35.0, 0.0, 1.0)
    out, moved = bytearray(body), 0
    new = br.copy()
    for i in np.where(near)[0]:
        r = br[i] + max(0.0, want[i] - br[i]) * w[i] * side[i]
        if r > br[i] + 0.05:
            q = bp[i].copy()
            q[[0, 2]] = AXIS + (q[[0, 2]] - AXIS) * r / br[i]
            G.set_position(out, i, q)
            new[i] = r
            moved += 1
    # the neck: under the collar's rim inside it
    top = np.full(len(hp), -1e9)
    lim = np.full(len(hp), 1e9)
    for i in np.where((hp[:, 1] < 1645.0) & (np.abs(haz) > 40.0))[0]:
        m = near & (np.abs((baz - haz[i] + 180.0) % 360.0 - 180.0) < 24.0)
        if m.any():
            top[i] = bp[m, 1].max()
            # (the rim, or the collar at this height where it is narrower; under it the shoulders widen, the neck not)
            c = m & ((np.abs(bp[:, 1] - hp[i, 1]) < 25.0) | (bp[:, 1] > top[i] - 25.0))
            lim[i] = new[c].min()
    h2, inside = bytearray(head), 0
    for i in np.where(top > 0)[0]:
        f = np.clip((top[i] - hp[i, 1]) / 6.0, 0.0, 1.0)
        r = hr[i] + min(0.0, lim[i] - INSIDE - 0.5 * max(0.0, top[i] - 6.0 - hp[i, 1]) - hr[i]) * f
        if r < hr[i] - 0.05:
            q = hp[i].copy()
            q[[0, 2]] = AXIS + (q[[0, 2]] - AXIS) * r / hr[i]
            G.set_position(h2, i, q)
            inside += 1
    print("the collar: %d positions out to the neck; the neck: %d inside the collar" % (moved, inside))
    return bytes(out), bytes(h2)


def chin_normals(head):
    """The normals under the lower lip that skin_shapes.py's mouth_inside turned into the head with the lips' inner
    faces (a dark hole under the lip): the skin's own direction again."""
    u = lambda o: struct.unpack_from(">I", head, o)[0]  # noqa: E731
    p, out = G.positions(head), bytearray(head)
    s8 = bool(u(0x20) & 0x20000000)
    size, unit, form = (4, 64.0, ">3b") if s8 else (8, 16384.0, ">3h")
    acc = {}
    per = 4 if u(0x20) & 0x80000000 else 3
    for q in G.parts(head):
        s, e = q + 0x20, q + 0x20 + u(q + 0x18)
        while s < e and head[s] != 0:
            op, n = head[s], struct.unpack_from(">H", head, s + 1)[0]
            idx = [struct.unpack_from(">HH", head, s + 3 + k * per * 2) for k in range(n)]
            s += 3 + n * per * 2
            if op == 0x98:
                tris = [(k, k + 1, k + 2) if k % 2 == 0 else (k + 1, k, k + 2) for k in range(n - 2)]
            elif op == 0x90:
                tris = [(k, k + 1, k + 2) for k in range(0, n - 2, 3)]
            elif op == 0x80:
                tris = [t for k in range(0, n - 3, 4) for t in ((k, k + 1, k + 2), (k, k + 2, k + 3))]
            else:
                continue
            for t in tris:
                a, b, c = (p[idx[k][0]] for k in t)
                f = np.cross(b - a, c - a)
                for k in t:
                    v = p[idx[k][0]]
                    if abs(v[0]) < 32.0 and 1630.0 < v[1] < 1666.0 and v[2] > 60.0:
                        acc.setdefault(idx[k][1], []).append((f, v))
    sign = 1.0
    fs = np.array([np.sum([f for f, _v in x], axis=0) for x in acc.values()])
    if len(fs) and np.median(fs[:, 2]) < 0:
        sign = -1.0  # the game's triangles turn the other way
    n = 0
    for i, x in acc.items():
        o = u(0x34) + size * i
        was = np.array(struct.unpack_from(form, head, o), float) / unit
        f = sign * np.sum([f for f, _v in x], axis=0)
        if np.linalg.norm(f) < 1e-9:
            continue
        f = f / np.linalg.norm(f)
        # the lips' own faces look forward; only the mouth's inside stays dark
        if was[2] < -0.3 and f[2] > (0.0 if max(v[1] for _f, v in x) < 1647.0 else 0.38):
            f = f * 0.4 + np.array([0.0, 0.05, 1.0]) * 0.6
            struct.pack_into(form, out, o, *[int(round(t)) for t in f / np.linalg.norm(f) * unit * 0.99])
            n += 1
    return bytes(out), n


def jaw(model, k, centre=0.6):
    """A slimmer face: the cheeks and the jaw drawn in towards the middle from the cheekbones down (k of the width at
    the jaw), the chin a little finer. The neck's own skin below and behind stays where the collar meets it; the
    face's shapes are differences to these positions and go with them."""
    out, P = bytearray(model), G.positions(model)
    st = lambda v, a, b: (lambda t: t * t * (3 - 2 * t))(np.clip((v - a) / (b - a), 0, 1))  # noqa: E731
    w = (1 - st(P[:, 1], 1655.0, 1708.0)) * st(P[:, 2], -5.0, 45.0) * st(P[:, 1], 1596.0, 1618.0)
    x = P[:, 0] - centre
    far = 0.35 + 0.65 * st(np.abs(x), 12.0, 40.0)  # the mouth keeps most of its width
    n = 0
    for i in np.where(w > 0.003)[0]:
        q = P[i].copy()
        q[0] = centre + x[i] * (1 - k * w[i] * far[i])
        # the mouth: a little narrower and fuller, its corners up
        near = np.exp(-((P[i, 1] - 1652.0) / 9.0) ** 4) * st(P[i, 2], 62.0, 78.0) * (1 - st(abs(x[i]), 26.0, 38.0))
        q[0] -= x[i] * .07 * near
        q[1] += near * (1.7 * st(abs(x[i]), 12.0, 24.0) + .16 * (P[i, 1] - 1654.5) * (1 - st(abs(x[i]), 14.0, 26.0)))
        q[2] += near * 1.1 * (1 - st(abs(x[i]), 8.0, 24.0))
        G.set_position(out, int(i), q)
        n += 1
    print("jaw: %d positions" % n)
    return bytes(out)


def sleek(hair, head, loose, fringe, inward, centre=(0.0, 1745.0, -20.0)):
    """The hair combed: strays lie down on the head of hair (what sticks out over its neighbours keeps `loose` of it),
    and the fringe over the right eye (x < 0) falls `fringe` times as far down and in towards the nose, always clear
    of the face."""
    from scipy.spatial import cKDTree
    out = bytearray(hair)
    P = G.positions(hair).copy()
    c = np.array(centre)
    if loose < 1.0:
        v = P - c
        r = np.linalg.norm(v, axis=1)
        d = v / r[:, None]
        tree = cKDTree(d)
        near = tree.query_ball_point(d, 0.17)
        lim = np.array([np.percentile(r[n], 72) for n in near])
        lim = np.array([lim[n].mean() for n in near])
        r2 = np.where(r > lim, lim + (r - lim) * loose, r)
        P = c + d * r2[:, None]
    if fringe != 1.0 or inward:
        # full weight in front on the right, none past the temple and across the parting
        side = np.clip((22.0 - P[:, 0]) / 22.0, 0, 1) * np.clip((P[:, 0] + 92.0) / 22.0, 0, 1)
        front = np.clip((P[:, 2] - 5.0) / 65.0, 0, 1)
        w = side * front
        w = w * w * (3.0 - 2.0 * w)
        down = np.clip(1775.0 - P[:, 1], 0, None)
        P[:, 0] += w * inward * down * np.clip((-P[:, 0] - 8.0) / 30.0, 0, 1)
        P[:, 1] -= w * (fringe - 1.0) * down
        F = G.positions(head)
        F = F[F[:, 2] > 20.0]
        dist, j = cKDTree(F[:, :2]).query(P[:, :2], k=6)
        need = F[j, 2].max(1) + 4.0
        hit = (w > 0.02) & (dist[:, 0] < 9.0) & (P[:, 2] < need)
        # shared with the neighbours, so that a lock moves as one
        push = np.where(hit, (need - P[:, 2]) * np.minimum(1.0, 3.0 * w), 0.0)
        near = cKDTree(P).query_ball_point(P, 14.0)
        most = np.array([push[k].max() for k in near])
        P[:, 2] += np.maximum(np.array([most[k].mean() for k in near]), push)
    old = G.positions(hair)
    for i in np.where(np.linalg.norm(P - old, axis=1) > 0.05)[0]:
        G.set_position(out, int(i), P[i])
    print("hair combed: %d positions, %.1f at most" % ((np.linalg.norm(P - old, axis=1) > 0.05).sum(),
                                                         np.linalg.norm(P - old, axis=1).max()))
    return bytes(out)


def hair_normals(hair, share, centre=(0.0, 1745.0, -20.0)):
    """The hair lit as one smooth head of hair instead of card by card (dark and bright ribbons side by side): each
    normal `share` of the way to the skull's own direction there. s8 or s16 normals;
    the weight index behind each stays."""
    out = bytearray(hair)
    P = G.positions(hair)
    per = 4 if struct.unpack_from(">I", hair, 0x20)[0] & 0x80000000 else 3
    no = struct.unpack_from(">I", hair, 0x34)[0]
    count = struct.unpack_from(">H", hair, 0x3A)[0]
    end = min(x for x in struct.unpack_from(">16I", hair, 0) + (struct.unpack_from(">I", hair, 0x44)[0], len(hair))
              if no < x <= len(hair) and x - no >= 4 * count)
    wide = end - no >= 8 * count
    form, step, top = (">3h", 8, 32767) if wide else (">3b", 4, 127)
    at = {}
    for p in G.parts(hair):
        s = p + 0x20
        e = s + struct.unpack_from(">I", hair, p + 0x18)[0]
        while s < e and hair[s] != 0:
            for k in range(struct.unpack_from(">H", hair, s + 1)[0]):
                v, n = struct.unpack_from(">HH", hair, s + 3 + k * per * 2)
                at.setdefault(n, []).append(v)
            s += 3 + struct.unpack_from(">H", hair, s + 1)[0] * per * 2
    for n, vs in at.items():
        d = P[vs].mean(0) - centre
        d = d / (np.array([80.0, 105.0, 100.0]) ** 2)
        d /= np.linalg.norm(d)
        old = np.array(struct.unpack_from(form, hair, no + step * n), float)
        size = np.linalg.norm(old)
        if size < 1:
            continue
        m = d * share + old / size * (1.0 - share)
        m = m / max(np.linalg.norm(m), 1e-6) * size
        struct.pack_into(form, out, no + step * n, *(int(x) for x in np.clip(np.rint(m), -top, top)))
    return bytes(out), len(at)


def mipped(im, hdr, fmt=0xE, enc=H.enc_cmpr):
    lv = [im] + [im.resize(s, Image.BOX) for s in H.mip_sizes(*im.size)[1:]]
    return H.encode_levels(lv, fmt, hdr, enc)


def ramp(im, stops):
    """The strands' picture through SHADOW:MIDDLE:LIGHT by its brightness (their own variation kept)."""
    a = np.asarray(im.convert("L"), float)
    on = a > 8
    lo, mid, hi = np.percentile(a[on], (3, 50, 98))
    x = np.interp(a, [lo, mid, hi], [0.0, 0.5, 1.0])
    s = np.array(stops, float)
    out = np.where(x[..., None] < 0.5, s[0] + (s[1] - s[0]) * (x[..., None] * 2.0),
                   s[1] + (s[2] - s[1]) * (x[..., None] * 2.0 - 1.0))
    src = np.asarray(im.convert("RGB"), float)
    tint = (src + 12.0) / (src.mean(axis=2, keepdims=True) + 12.0)
    out = out * (0.75 + 0.25 * tint)
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGB").convert("RGBA")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("body")
    ap.add_argument("head")
    ap.add_argument("out")
    ap.add_argument("--texture", action="append", default=[], metavar="N=PNG")
    ap.add_argument("--hair-colour")
    ap.add_argument("--hair-alpha")
    ap.add_argument("--hair-ramp", default="40,31,27:100,82,70:168,147,130")
    ap.add_argument("--hair-grow", type=float, default=0.5, help="the strands' rims this strong (0: as in the picture)")
    ap.add_argument("--hair-cover", type=float, default=0.0, help="no hair closer than this over the skull")
    ap.add_argument("--jaw", type=float, default=0.0, help="the jaw this share slimmer (0.08)")
    ap.add_argument("--hair-sleek", type=float, default=1.0, help="strays keep this share of what they stick out")
    ap.add_argument("--hair-fringe", type=float, nargs=2, default=[1.0, 0.0], metavar=("LONG", "IN"),
                    help="the fringe over the right eye LONG times as long, and IN per unit down towards the nose")
    ap.add_argument("--hair-normals", type=float, default=0.0, help="0..1: lit as one smooth head of hair")
    ap.add_argument("--cloth", default="0", help="the body's models with the collar")
    a = ap.parse_args()
    b = U.Archive(Path(a.body).read_bytes(), ">")
    h = U.Archive(Path(a.head).read_bytes(), ">")
    ents = [b.entry(i) for i in range(len(b.offsets))]
    for i in (2, 3, 4, 5):
        ents[i] = h.entry(i)
    ents[0], ents[2] = fit_neck(ents[0], ents[2], a.cloth)
    ents[2], n = chin_normals(ents[2])
    print("under the lower lip: %d normals out of the head again" % n)
    tex = G.tpl_images(ents[3])
    for t in a.texture:
        k, _, f = t.partition("=")
        im = Image.open(f).convert("RGBA")
        if max(im.size) > 1024:
            raise SystemExit("%s: %s, GX takes 1024 at most" % (f, im.size))
        im.putalpha(255)
        tex[int(k)] = mipped(im, tex[int(k)][0])
        print("texture %s: %s" % (k, im.size))
    if a.jaw:
        ents[2] = jaw(ents[2], a.jaw)
    if a.hair_sleek != 1.0 or a.hair_fringe != [1.0, 0.0]:
        ents[5] = sleek(ents[5], ents[2], a.hair_sleek, *a.hair_fringe)
    if a.hair_cover:
        r = S.cover(ents[5], ents[2], gap=a.hair_cover, cone=5.0)
        ents[5] = r[0]
        print("hair over the skull:", *r[1:])
    if a.hair_normals:
        ents[5], n = hair_normals(ents[5], a.hair_normals)
        print("hair: %d normals towards the skull's" % n)
    hair = ents[5]
    parts = {(hair[p + 0xC], hair[p + 0xE], hair[p + 0x14]) for p in G.parts(hair)}
    ref = max(p[2] for p in parts)
    if a.hair_colour:
        col = ramp(Image.open(a.hair_colour), [[float(x) for x in s.split(",")] for s in a.hair_ramp.split(":")])
        # the empty strip over the strands: their nearest row (no dark rims when filtered)
        px = np.asarray(col).copy()
        dark = np.asarray(Image.open(a.hair_colour).convert("L"), float).max(axis=1) < 9
        first = int(np.argmin(dark))
        px[:first] = px[first + 4]
        col = Image.fromarray(px, "RGBA")
        for c in sorted({p[0] for p in parts}):
            f = 1.0 if c == min(p[0] for p in parts) else 0.86  # the inner layer a little darker
            q = np.asarray(col, float) * [f, f, f, 1.0]
            tex[c] = mipped(Image.fromarray(q.astype(np.uint8), "RGBA"), tex[c][0])
    if a.hair_alpha:
        im = Image.open(a.hair_alpha).convert("RGBA").split()
        im = im[3] if im[3].getextrema()[0] < 250 else im[0]
        base = np.asarray(im, float) / 255.0
        grown = np.asarray(im.filter(ImageFilter.MaxFilter(3)), float) / 255.0
        base = np.maximum(base, grown * a.hair_grow)
        lv = H.coverage_mips(base, ref, 0.6)
        r = ref / 255.0
        lv = [np.where(x >= r, np.minimum(1.0, r + (x - r) * 2.5), x) for x in lv]
        lv = [Image.fromarray((x * 255 + 0.5).astype(np.uint8), "L") for x in lv]
        for m in sorted({p[1] for p in parts}):
            tex[m] = H.encode_levels(lv, 1, tex[m][0], H.enc_i8)
    ents[3] = G.build_tpl(tex)
    body = U.build_body(ents, b.types)
    Path(a.out).write_bytes(U.build_archive(b, body))
    print("%s: data %d bytes" % (a.out, len(body)))


if __name__ == "__main__":
    main()
