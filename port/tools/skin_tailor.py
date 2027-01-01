#!/usr/bin/env python3
"""Clothes made anew on Leon's own body (wish of DevJunior, 10.12.2026, three pictures of Dante over Leon: "lo único
que busco desde 0 es la camisa, la chaqueta y los accesorios que no concuerdan con el modelo original de Leon,
quiero que quede lo más igual al de las imágenes"):

    skin_tailor.py jacket SKIN.drs OUT.drs [--into 6] [--colour 92,20,22] [--size 1024]

jacket: a short red leather biker jacket: the body's shirt and arms (entry 0, textures --mats) taken as the form,
pushed out along their normals (--gap) where the jacket goes (above the hem --hem, sleeves to |x| --sleeve, the
front open by --open), with a thick edge all round, a lining inside, wide lapels and a standing collar, rolled
cuffs and a band at the hem. One new texture (palette 1), painted by where each texel lies on the jacket: leather
(grain, creases), seams with stitches, epaulettes, embossed flames on the chest and the sleeves, zips along the
front, the lining dark; the jacket's own form lit in (skin_face.add_remaster). Every position takes the weights of
the body's nearest four (skin_hair_fbx.skin_weights). The model --into (Leon: 6, drawn in every costume) is
replaced; its old parts go.

Skins never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_face as F  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_head_fbx as HF  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

BODY, BODY_TPL = 0, 1


# ---- meshes -----------------------------------------------------------------------------------------------------------


class Mesh:
    """Positions V (n x 3), faces Fc (m x 3, the game's winding: cross product along the outside), per-face uv
    corners UV (m x 3 x 2) and the region tag of each face."""

    def __init__(self):
        self.V = np.zeros((0, 3))
        self.Fc = np.zeros((0, 3), int)
        self.UV = np.zeros((0, 3, 2))
        self.tag = np.zeros(0, int)

    def add(self, V, Fc, UV, tag):
        base = len(self.V)
        self.V = np.concatenate([self.V, V])
        self.Fc = np.concatenate([self.Fc, np.asarray(Fc, int) + base])
        self.UV = np.concatenate([self.UV, UV])
        self.tag = np.concatenate([self.tag, np.full(len(Fc), tag)])
        return base


def weld(P, tol=0.6):
    """Corner positions (m x 3 x 3) -> (vertices, faces) welded within tol."""
    flat = P.reshape(-1, 3)
    key = np.round(flat / tol).astype(np.int64)
    _, first, inv = np.unique(key, axis=0, return_index=True, return_inverse=True)
    return flat[first], inv.reshape(-1, 3)


def vertex_normals(V, Fc):
    fn = np.cross(V[Fc[:, 1]] - V[Fc[:, 0]], V[Fc[:, 2]] - V[Fc[:, 0]])
    N = np.zeros_like(V)
    for k in range(3):
        np.add.at(N, Fc[:, k], fn)
    return N / (np.linalg.norm(N, axis=1, keepdims=True) + 1e-12)


def boundary_edges(Fc):
    """Directed edges used by one face only (in the face's order)."""
    e = np.concatenate([Fc[:, [0, 1]], Fc[:, [1, 2]], Fc[:, [2, 0]]])
    key = np.sort(e, 1)
    _, inv, cnt = np.unique(key, axis=0, return_inverse=True, return_counts=True)
    return e[cnt[inv.reshape(-1)] == 1]


def loops(edges):
    nxt = {}
    for a, b in edges:
        nxt.setdefault(a, []).append(b)
    seen, out = set(), []
    for a, _ in edges:
        if a in seen:
            continue
        loop, v = [], a
        while v not in seen and v in nxt:
            seen.add(v)
            loop.append(v)
            v = nxt[v][0]
        if len(loop) > 2:
            out.append(loop)
    return out


def smooth_offsets(V, Fc, D, iters=3, lam=0.4, fixed=None):
    """The offsets D (n x 3) smoothed over the mesh's neighbours (the jacket less faceted than the body)."""
    nb = [set() for _ in range(len(V))]
    for a, b, c in Fc:
        nb[a] |= {b, c}
        nb[b] |= {a, c}
        nb[c] |= {a, b}
    for _ in range(iters):
        avg = np.array([D[list(n)].mean(0) if n else D[i] for i, n in enumerate(nb)])
        upd = D + lam * (avg - D)
        if fixed is not None:
            upd[fixed] = D[fixed]
        D = upd
    return D


# ---- the jacket's form ------------------------------------------------------------------------------------------------


def body_tris(entries, mats, keep=None, entry=BODY):
    """The body's triangles (corner positions, m x 3 x 3) with these textures, one copy each."""
    b = entries[entry]
    P = np.concatenate([U.gc_triangles(b, m)[0] for m in mats])
    key = np.round(np.sort(P.reshape(len(P), -1), 1), 1)
    _, first = np.unique(key, axis=0, return_index=True)
    P = P[np.sort(first)]
    if keep is not None:
        P = P[keep(P.mean(1))]
    return P


def raycast(T, O, D, nearest=False):
    """Per ray (origins O, unit directions D) the farthest hit on the triangles T (outermost surface; nearest: the
    first), nan if none."""
    v0, e1, e2 = T[:, 0], T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]
    out = np.full(len(O), np.nan)
    for s in range(0, len(O), 128):
        o, d = O[s:s + 128, None, :], D[s:s + 128, None, :]
        p = np.cross(d, e2[None])
        det = (e1[None] * p).sum(-1)
        ok = np.abs(det) > 1e-9
        inv = np.where(ok, 1.0 / np.where(ok, det, 1.0), 0.0)
        tv = o - v0[None]
        u = (tv * p).sum(-1) * inv
        q = np.cross(tv, e1[None])
        v = (d * q).sum(-1) * inv
        t = (e2[None] * q).sum(-1) * inv
        hit = ok & (u >= -1e-4) & (v >= -1e-4) & (u + v <= 1 + 1e-4) & (t > 0)
        if nearest:
            best = -np.where(hit, t, np.inf).min(1)
            best = np.where(np.isfinite(best), -best, np.nan)
            out[s:s + 128] = best
            continue
        tt = np.where(hit, t, -np.inf)
        best = tt.max(1)
        out[s:s + 128] = np.where(np.isfinite(best), best, np.nan)
    return out


def fill_nan(R, axis_wrap=True):
    """Holes (no hit) in a radius grid (rows x cols) filled from their row's neighbours, then their column's."""
    R = R.copy()
    for _ in range(40):
        bad = np.isnan(R)
        if not bad.any():
            break
        acc = np.zeros_like(R)
        cnt = np.zeros_like(R)
        for sh, ax in ((1, 1), (-1, 1), (1, 0), (-1, 0)):
            if ax == 1 and axis_wrap:
                nb = np.roll(R, sh, 1)
            else:
                nb = np.roll(R, sh, ax)
                if ax == 0:
                    (nb[0] if sh == 1 else nb[-1])[:] = np.nan
                else:
                    (nb[:, 0] if sh == 1 else nb[:, -1])[:] = np.nan
            g = np.isfinite(nb)
            acc += np.where(g, nb, 0)
            cnt += g
        R = np.where(bad & (cnt > 0), acc / np.maximum(cnt, 1), R)
    return np.nan_to_num(R, nan=np.nanmean(R))


def smooth_grid(R, sigma, wrap_cols):
    from scipy.ndimage import gaussian_filter
    return gaussian_filter(R, sigma, mode=("nearest", "wrap" if wrap_cols else "nearest"))


def grid_faces(rows, cols, wrap=False):
    f = []
    for r in range(rows - 1):
        for c in range(cols - (0 if wrap else 1)):
            c2 = (c + 1) % cols
            a, b, d, e = r * cols + c, r * cols + c2, (r + 1) * cols + c, (r + 1) * cols + c2
            f += [(a, b, d), (b, e, d)]
    return np.array(f, int)


def jacket(entries, a):
    mesh = Mesh()
    zc = -18.0
    torso_t = body_tris(entries, a.mats + [6], keep=lambda c: np.abs(c[:, 0]) < 235)
    arm_t = body_tris(entries, a.mats + [6], keep=lambda c: np.abs(c[:, 0]) > 150)
    # ---- the torso: below a.waist rows by height (level rays), above it rays from a point on the axis climbing
    # over the chest and the shoulders to the neck; columns round the body from one front edge to the other
    ncol = a.cols
    half_open = lambda y: a.open + (y - a.hem) * a.open_flare
    low = np.linspace(a.hem, a.waist, int((a.waist - a.hem) / a.row) + 1)
    nup = a.up_rows
    C = np.array([0.0, a.waist, zc])
    th0s = np.arcsin(np.clip(half_open(low) / 125.0, 0, 0.9))
    th0_top = th0s[-1]
    TH = np.zeros((len(low) + nup, ncol))
    PTS = np.zeros((len(low) + nup, ncol, 3))
    for i, y in enumerate(low):
        th = np.linspace(th0s[i], 2 * np.pi - th0s[i], ncol)
        TH[i] = th
        O = np.tile([0.0, y, zc], (ncol, 1))
        D = np.stack([np.sin(th), np.zeros(ncol), np.cos(th)], 1)
        r = raycast(torso_t, O, D)
        PTS[i] = O + D * r[:, None]
    # the upper rows: per column the elevation where the hit reaches the neckline (bisection on a fine sweep)
    th = np.linspace(th0_top, 2 * np.pi - th0_top, ncol)
    els = np.radians(np.linspace(0, 82, 60))
    hits = np.zeros((len(els), ncol, 3))
    for k, e in enumerate(els):
        D = np.stack([np.sin(th) * np.cos(e), np.full(ncol, np.sin(e)), np.cos(th) * np.cos(e)], 1)
        r = raycast(torso_t, np.tile(C, (ncol, 1)), D)
        hits[k] = C + D * r[:, None]
    hits = np.where(np.isfinite(hits), hits, np.nan)
    for c in range(ncol):
        col = hits[:, c]
        # the neckline: where the hits come within --neck-r of the neck's axis (or reach --neck)
        good = np.isfinite(col[:, 1])
        last = 0
        for k in range(len(els)):
            if not good[k]:
                continue
            if col[k, 1] > a.neck or (col[k, 1] > 1520 and np.hypot(col[k, 0], col[k, 2] + 22.0) < a.neck_r):
                break
            last = k
        ks = np.linspace(0, last, nup + 1)[1:]
        for j, kk in enumerate(ks):
            k0 = int(np.floor(kk))
            k1 = min(k0 + 1, last)
            f = kk - k0
            p0, p1 = col[k0], col[k1]
            if not np.isfinite(p0).all():
                p0 = p1
            if not np.isfinite(p1).all():
                p1 = p0
            PTS[len(low) + j, c] = p0 * (1 - f) + p1 * f
        TH[len(low):, c] = th[c]
    # holes: from the neighbours
    for d in range(3):
        G_ = PTS[..., d]
        PTS[..., d] = fill_nan(np.where(np.isfinite(G_), G_, np.nan), axis_wrap=False)
    # outwards: the surface's own normals (from the grid), smoothed; pushed out by the gap
    nr = len(PTS)
    from scipy.ndimage import gaussian_filter
    S = np.stack([gaussian_filter(PTS[..., d], (0.8, 1.0), mode="nearest") for d in range(3)], -1)
    S = np.where(np.linalg.norm(S - C, axis=-1, keepdims=True) > np.linalg.norm(PTS - C, axis=-1, keepdims=True) - 3,
                 S, PTS)
    du = np.gradient(S, axis=1)
    dv = np.gradient(S, axis=0)
    Nn = np.cross(dv, du)
    radial = S - np.array([0.0, 0.0, zc])
    radial[..., 1] = np.where(np.arange(nr)[:, None] >= len(low), S[..., 1] - a.waist, 0.0) * 0.5
    Nn *= np.sign((Nn * radial).sum(-1, keepdims=True) + 1e-9)
    Nn /= np.linalg.norm(Nn, axis=-1, keepdims=True) + 1e-9
    bandadd = np.zeros(nr)
    bandadd[:4] = (2.5, 4.0, 4.0, 2.5)
    Vg = S + Nn * (a.gap + bandadd)[:, None, None]
    Vin = Vg - Nn * 2.5
    Fg = grid_faces(nr, ncol)
    uv = np.stack([np.tile(np.linspace(0, 1, ncol), nr), np.repeat(np.linspace(0, 1, nr), ncol)], 1)
    UVt = uv[Fg] * np.array([1.0, 0.55])
    mesh.add(Vg.reshape(-1, 3), Fg, UVt, 0)
    orient(mesh, len(Fg), np.repeat(Nn.reshape(-1, 3)[Fg[:, 0]][:, None], 1, 1)[:, 0])
    # the lining only along the front edges (the rest is never seen)
    cidx = Fg % ncol
    near = (cidx.min(1) < a.lining_cols) | (cidx.max(1) > ncol - 1 - a.lining_cols) | (Fg.max(1) < 3 * ncol)
    Fl = Fg[near][:, ::-1]
    mesh.add(Vin.reshape(-1, 3), Fl, np.full((len(Fl), 3, 2), 0.985), 1)
    orient(mesh, len(Fl), -Nn.reshape(-1, 3)[Fl[:, 0]])
    edge_strip(mesh, Vg[0], Vin[0], 2)
    for c in (0, ncol - 1):
        edge_strip(mesh, Vg[:, c], Vin[:, c], 2)
    a._torso = (Vg, Nn, TH)
    # ---- the sleeves: rows along the arm, columns round it
    for side in (-1.0, 1.0):
        xs = np.linspace(a.sleeve_from, a.sleeve, int((a.sleeve - a.sleeve_from) / 20.0) + 1)
        nphi = 26
        phi = np.linspace(0, 2 * np.pi, nphi, endpoint=False)
        RS = np.zeros((len(xs), nphi))
        for i, x in enumerate(xs):
            O = np.tile([side * x, 1508.0, -30.0], (nphi, 1))
            D = np.stack([np.zeros(nphi), np.cos(phi), np.sin(phi)], 1)
            RS[i] = raycast(arm_t, O, D)
        RS[RS > 125] = np.nan
        RS = fill_nan(RS)
        RSs = np.maximum(smooth_grid(RS, (1.0, 1.2), True), RS - 3.0) + a.gap + 2.0
        n = len(xs)
        for k, add in enumerate((3.0, 8.0, 10.0, 8.0, 3.0)):  # the rolled cuff
            if n - 5 + k >= 0:
                RSs[n - 5 + k] += add
        def sleeve_pts(Rg, dr=0.0):
            Y = 1508.0 + np.cos(phi)[None] * (Rg + dr)
            Z = -30.0 + np.sin(phi)[None] * (Rg + dr)
            X = np.repeat(side * xs[:, None], nphi, 1)
            return np.stack([X, Y, Z], -1).reshape(-1, 3)
        Fs = grid_faces(n, nphi, wrap=True)
        Vs = sleeve_pts(RSs)
        cu = np.tile(np.linspace(0, 1, nphi + 1)[:nphi], n)
        cv = np.repeat(np.linspace(0, 1, n), nphi)
        uvS = np.stack([cu, cv], 1)[Fs]
        # the seam where the columns wrap: its last column at u 1
        wrapf = (Fs % nphi == 0) & (np.roll(Fs, 1, 1) % nphi != 0)
        uvS = uvS.copy()
        for f in range(len(Fs)):
            if (Fs[f] % nphi).max() == nphi - 1 and (Fs[f] % nphi).min() == 0:
                uvS[f, Fs[f] % nphi == 0, 0] = 1.0
        u0 = 0.0 if side < 0 else 0.5
        uvS = np.stack([u0 + uvS[..., 0] * 0.5, 0.55 + uvS[..., 1] * 0.25], -1)
        mesh.add(Vs, Fs, uvS, 3 if side < 0 else 4)
        orient_out(mesh, len(Fs), axis="x", centre=np.array([0.0, 1508.0, -30.0]))
        Fl = Fs[Fs.min(1) >= (n - 3) * nphi][:, ::-1]
        mesh.add(sleeve_pts(RSs, -2.5), Fl, np.full((len(Fl), 3, 2), 0.985), 1)
        orient_out(mesh, len(Fl), axis="x", centre=np.array([0.0, 1508.0, -30.0]), inward=True)
        ring = Vs.reshape(n, nphi, 3)[-1]
        ring_in = sleeve_pts(RSs, -2.5).reshape(n, nphi, 3)[-1]
        edge_strip(mesh, np.concatenate([ring, ring[:1]]), np.concatenate([ring_in, ring_in[:1]]), 2)
    # ---- the lapels and the collar
    lapels_collar(mesh, a)
    return mesh


def orient_out(mesh, count, axis, centre, inward=False):
    idx = np.arange(len(mesh.Fc) - count, len(mesh.Fc))
    Fc = mesh.Fc[idx]
    V = mesh.V
    fn = np.cross(V[Fc[:, 1]] - V[Fc[:, 0]], V[Fc[:, 2]] - V[Fc[:, 0]])
    w = V[Fc].mean(1) - centre
    if axis == "y":
        w[:, 1] = 0.0
    else:
        w[:, 0] = 0.0
    if inward:
        w = -w
    flip = (fn * w).sum(1) < 0
    mesh.Fc[idx[flip]] = Fc[flip][:, ::-1]


def edge_strip(mesh, outer, inner, tag):
    """A strip from a run of outside points to their lining twins (a leather edge's thickness); both sides drawn."""
    k = len(outer)
    V = np.concatenate([outer, inner])
    f = []
    for i in range(k - 1):
        f += [(i, i + 1, k + i), (i + 1, k + i + 1, k + i)]
    f = np.array(f, int)
    f = np.concatenate([f, f[:, ::-1]])
    mesh.add(V, f, np.full((len(f), 3, 2), 0.955), tag)


def orient(mesh, count, want):
    """The last `count` faces turned where their cross product points against `want` (count x 3)."""
    idx = np.arange(len(mesh.Fc) - count, len(mesh.Fc))
    Fc = mesh.Fc[idx]
    V = mesh.V
    fn = np.cross(V[Fc[:, 1]] - V[Fc[:, 0]], V[Fc[:, 2]] - V[Fc[:, 0]])
    flip = (fn * want).sum(1) < 0
    mesh.Fc[idx[flip]] = Fc[flip][:, ::-1]


def lapels_collar(mesh, a):
    Vg, Nn, TH = a._torso
    nr, ncol = TH.shape
    zc = -18.0
    rows = np.nonzero(Vg[:, 0, 1] >= a.lapel_lo)[0]
    if len(rows) > 2:
        yl = Vg[rows, 0, 1]
        t = (yl - yl[0]) / max(yl[-1] - yl[0], 1.0)
        width = a.lapel * np.clip(t * 1.3, 0, 1) ** 0.9
        width = np.where(t > 0.82, width * 0.55, width)  # the notch under the collar
        for side, col in ((1, 0), (-1, ncol - 1)):
            nw = 4
            pts = np.zeros((len(rows), nw, 3))
            for i, r in enumerate(rows):
                step = np.linalg.norm(Vg[r, 1] - Vg[r, 0])
                for j in range(nw):
                    f = j / (nw - 1)
                    cc = col + side * f * width[i] / max(step, 1.0)
                    cc = float(np.clip(cc, 0, ncol - 1))
                    c0 = int(np.floor(cc))
                    c1 = min(c0 + 1, ncol - 1)
                    g = cc - c0
                    q = Vg[r, c0] * (1 - g) + Vg[r, c1] * g
                    nq = Nn[r, c0] * (1 - g) + Nn[r, c1] * g
                    pts[i, j] = q + nq * (5.0 + 3.0 * (1 - f))
            n = len(rows)
            Fg = grid_faces(n, nw)
            uv = np.stack([np.tile(np.linspace(0, 1, nw), n), np.repeat(np.linspace(0, 1, n), nw)], 1)
            u0 = 0.0 if side > 0 else 0.25
            UV = np.stack([u0 + uv[Fg][..., 0] * 0.25, 0.8 + uv[Fg][..., 1] * 0.2], -1)
            mesh.add(pts.reshape(-1, 3), Fg, UV, 6)
            want = Nn[rows][:, col].repeat(nw, 0)[Fg[:, 0]]
            orient(mesh, len(Fg), want)
            print("lapel: %d rows, %d triangles, widest %.0f" % (len(rows), len(Fg), width.max()))
            edge_strip(mesh, pts[:, -1], pts[:, -1] - Nn[rows, col] * 5.0, 2)
    # the collar: from the neckline (the top row) up and a little out, at the back and the sides
    top = nr - 1
    cols = np.nonzero(np.abs(np.pi - TH[top]) < np.pi - np.radians(a.collar_open))[0]
    if len(cols) > 2:
        P = Vg[top, cols] - Nn[top, cols] * 3.0
        out = P - np.array([0.0, P[:, 1].mean(), zc])
        out[:, 1] = 0.0
        out /= np.linalg.norm(out, axis=1, keepdims=True) + 1e-9
        levels = [(0.0, 0.0), (26.0, 3.0), (52.0, 9.0)]
        rings = [P + np.array([0.0, dy, 0.0]) + out * dr for dy, dr in levels]
        V = np.concatenate(rings)
        k = len(cols)
        Fg = grid_faces(len(levels), k)
        uv = np.stack([np.tile(np.linspace(0, 1, k), len(levels)), np.repeat(np.linspace(0, 1, len(levels)), k)], 1)
        UV = np.stack([0.5 + uv[Fg][..., 0] * 0.42, 0.8 + uv[Fg][..., 1] * 0.2], -1)
        mesh.add(V, Fg, UV, 5)
        orient(mesh, len(Fg), np.tile(out, (len(levels), 1))[Fg[:, 0]])
        Vi = np.concatenate([r - out * 3.0 for r in rings])
        mesh.add(Vi, Fg[:, ::-1], np.full((len(Fg), 3, 2), 0.985), 1)
        orient(mesh, len(Fg), -np.tile(out, (len(levels), 1))[Fg[:, 0]])
        edge_strip(mesh, rings[-1], rings[-1] - out * 3.0, 2)


# ---- the texture ------------------------------------------------------------------------------------------------------


def noise3(P, scale, seed=0):
    """A smooth value noise at points P (... x 3), period about `scale` units."""
    rng = np.random.default_rng(seed)
    g = rng.standard_normal((64, 64, 64))
    q = P / scale
    i = np.floor(q).astype(int)
    f = q - i
    f = f * f * (3 - 2 * f)
    out = 0.0
    for dx in (0, 1):
        for dy in (0, 1):
            for dz in (0, 1):
                w = (f[..., 0] if dx else 1 - f[..., 0]) * (f[..., 1] if dy else 1 - f[..., 1]) * \
                    (f[..., 2] if dz else 1 - f[..., 2])
                out = out + w * g[(i[..., 0] + dx) % 64, (i[..., 1] + dy) % 64, (i[..., 2] + dz) % 64]
    return out


def rasterize(mesh, w, h, tags):
    """Per texel the position on the mesh, its face's tag and uv (nan / -1 where no face of `tags` lies)."""
    pos = np.full((h, w, 3), np.nan)
    tagmap = np.full((h, w), -1)
    V, Fc, UV = mesh.V, mesh.Fc, mesh.UV
    for k in np.nonzero(np.isin(mesh.tag, tags))[0]:
        sx, sy = UV[k][:, 0] * w, UV[k][:, 1] * h
        x0, x1 = int(max(0, np.floor(sx.min()))), int(min(w - 1, np.ceil(sx.max())))
        y0, y1 = int(max(0, np.floor(sy.min()))), int(min(h - 1, np.ceil(sy.max())))
        if x0 > x1 or y0 > y1:
            continue
        ax_, ay, bx, by, qx, qy = sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]
        den = (by - qy) * (ax_ - qx) + (qx - bx) * (ay - qy)
        if abs(den) < 1e-12:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((by - qy) * (gx - qx) + (qx - bx) * (gy - qy)) / den
        w1 = ((qy - ay) * (gx - qx) + (ax_ - qx) * (gy - qy)) / den
        w2 = 1 - w0 - w1
        m = (w0 >= -0.04) & (w1 >= -0.04) & (w2 >= -0.04)
        P = V[Fc[k]]
        for cdim in range(3):
            v = w0 * P[0, cdim] + w1 * P[1, cdim] + w2 * P[2, cdim]
            pos[y0:y1 + 1, x0:x1 + 1, cdim][m] = v[m]
        tagmap[y0:y1 + 1, x0:x1 + 1][m] = mesh.tag[k]
    return pos, tagmap


def paint_jacket(mesh, size, colour, a):
    w = h = size
    pos, tagmap = rasterize(mesh, w, h, (0, 3, 4, 5, 6))
    ok = np.isfinite(pos[..., 0])
    p = np.nan_to_num(pos)
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    ax_ = np.abs(x)
    gu, gv = np.meshgrid((np.arange(w) + 0.5) / w, (np.arange(h) + 0.5) / h)
    base = np.array(colour, np.float32)
    rng = np.random.default_rng(3)
    crease = noise3(p, 60.0, 1) * 0.05 + noise3(p * np.array([1.0, 2.2, 1.0]), 22.0, 2) * 0.035
    grain = rng.standard_normal((h, w)) * 0.025
    from scipy.ndimage import gaussian_filter
    grain = grain + gaussian_filter(rng.standard_normal((h, w)), 1.2) * 0.04
    col = base[None, None, :] * (1.0 + crease + grain)[..., None]
    wear = np.clip(noise3(p, 35.0, 4) - 1.4, 0, None) * 0.15
    col = col * (1 + wear[..., None])
    torso, sleeve = tagmap == 0, (tagmap == 3) | (tagmap == 4)
    lapel, collar = tagmap == 6, tagmap == 5
    shade = np.ones((h, w), np.float32)
    stitch = np.zeros((h, w), bool)

    def seam(mask, dist, width=1.4, stitches=True):
        nonlocal shade, stitch
        d = np.abs(dist)
        shade *= np.where(mask, 1 - 0.5 * np.clip(1 - d / width, 0, 1), 1.0)
        if stitches:
            stitch |= mask & (d > 2.4) & (d < 3.5) & ((np.floor((x + y + z) / 2.8) % 2) == 0)
    # the torso: the yoke over the shoulders, the front panels, the side panels
    seam(torso & (ax_ < 205), y - 1548.0)
    arc = 2 * np.pi * 118.0 * (1 - gu * 0)  # about the front edges' arc
    edge_mm = np.minimum(gu, 1 - gu) * 640.0
    seam(torso & (y < 1548), edge_mm - 52.0)
    seam(torso & (y < 1548), ax_ - 150.0 if False else (np.abs(np.arctan2(x, z + 18.0)) - 1.75) * 115.0)
    seam(torso, y - (a.hem + 40.0), stitches=True)  # the hem's band
    # the sleeves: the top seam, the cuff's roll
    xs = ax_
    seam(sleeve, (np.arctan2(z + 30.0, y - 1508.0) - 1.57) * 45.0, stitches=False)
    seam(sleeve, xs - (a.sleeve - 58.0))
    seam(sleeve, xs - (a.sleeve - 4.0))
    # lapels and collar: stitched 5 units in from their edges
    lu = np.where(gu < 0.25, gu / 0.25, (gu - 0.25) / 0.25)
    seam(lapel, (1 - lu) * 70.0 - 5.0)
    seam(collar, (1 - (gv - 0.8) / 0.2) * 58.0 - 5.0)
    col *= shade[..., None]
    col = np.where(stitch[..., None], col * 0.5 + np.array([50.0, 18.0, 18.0]) * 0.5, col)
    # embossed flames: the upper chest panels and the sleeves' outside near the shoulder
    fl = noise3(p * np.array([1.0, 0.5, 1.0]), 13.0, 7)
    flame = np.abs(np.sin(fl * 4.5)) < 0.16
    chest = torso & (y > 1450) & (y < 1540) & (edge_mm > 60) & (edge_mm < 130) & (z > 20)
    arm = sleeve & (xs > 250) & (xs < a.sleeve - 70) & (y > 1500)
    col = np.where((flame & (chest | arm))[..., None], col * 0.6, col)
    # epaulettes with a stud
    ep = torso & (np.abs(z + 15.0) < 15.0) & (y > 1560) & (ax_ > 105) & (ax_ < 200)
    col = np.where(ep[..., None], col * 0.8, col)
    edge_ep = torso & (np.abs(np.abs(z + 15.0) - 15.0) < 1.5) & (y > 1560) & (ax_ > 105) & (ax_ < 200)
    col = np.where(edge_ep[..., None], col * 0.55, col)
    stud = torso & (np.hypot(ax_ - 118.0, z + 15.0) < 4.5) & (y > 1555)
    col = np.where(stud[..., None], np.array([180.0, 180.0, 186.0]), col)
    # zips along both front edges below the lapels, the pull at the hem
    zp = torso & (edge_mm < 7.0) & (y < a.lapel_lo + 15)
    teeth = (np.floor(y / 2.6) % 2) == 0
    col = np.where((zp & teeth)[..., None], np.array([165.0, 162.0, 155.0]), col)
    col = np.where((zp & ~teeth)[..., None], np.array([55.0, 50.0, 46.0]), col)
    pull = torso & (edge_mm < 9.0) & (y < a.hem + 30) & (y > a.hem + 2) & (x > 0)
    col = np.where(pull[..., None], np.array([175.0, 175.0, 180.0]), col)
    # the hem's band: a buckle on the left front
    bk = torso & (np.abs(edge_mm - 70.0) < 15.0) & (y < a.hem + 38) & (x > 0)
    frame = bk & ((np.abs(edge_mm - 70.0) > 11.0) | (np.abs(y - (a.hem + 19.0)) > 13.0))
    col = np.where(frame[..., None], np.array([170.0, 170.0, 176.0]), col)
    # the cuffs a little lighter (the roll's inside out)
    cuff = sleeve & (xs > a.sleeve - 58.0)
    col = np.where(cuff[..., None], col * 1.1, col)
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = np.clip(col, 0, 255)
    out[..., 3] = 255
    lit = F.add_remaster(out, np.where((torso | sleeve)[..., None], pos, np.nan), a.relief)
    lit[~ok, :3] = np.clip(base * 0.9, 0, 255).astype(np.uint8)
    # the patches: the lining (0.985) and the edges (0.955)
    def patch(c, colr):
        x0, x1 = int((c - 0.012) * w), int((c + 0.012) * w)
        lit[x0:x1, x0:x1, :3] = colr
    patch(0.985, (30, 20, 20))
    patch(0.955, np.clip(base * 0.6, 0, 255).astype(np.uint8))
    return lit


# ---- the model --------------------------------------------------------------------------------------------------------


def body_weights(body, Q, k=4):
    """Per point Q its weights (dict bone -> share) from the body's nearest k positions."""
    from scipy.spatial import cKDTree
    P = G.positions(body)
    W = G.model_weights(body)
    vo = struct.unpack_from(">I", body, 0x30)[0]
    pw = [W[struct.unpack_from(">H", body, vo + i * 8 + 6)[0]] for i in range(len(P))]
    d, j = cKDTree(P).query(Q, k=k)
    out = []
    for dd, jj in zip(d, j):
        acc = {}
        for dist, q in zip(dd, jj):
            f = 1.0 / (dist * dist + 1.0)
            for bb, r in pw[q]:
                acc[bb] = acc.get(bb, 0.0) + f * r
        tot = sum(acc.values()) or 1.0
        out.append({bb: v / tot for bb, v in acc.items()} or {2: 1.0})
    return out


def build(template, news, body, keep_old=False, head=None, extra=()):
    """A model with the template's header and bones: its own parts (keep_old) and per (mesh, texture index) of
    `news` one part of the mesh's triangles; weights: the old corners keep theirs, the new positions take the body's
    nearest four."""
    import skin_body_fbx as B
    Ps, Ns, Ts, Ws, groups = [], [], [], [], []
    po = to = 0
    p0 = next((p for p in G.parts(template) if not G.is_empty(template, p)), None)  # (only for `news`)
    if keep_old:
        for p, Pc, Nc, UVc, wc in B.model_corners(template):
            n = len(Pc)
            idx = np.arange(n * 3).reshape(-1, 3)
            Ps.append(Pc.reshape(-1, 3)), Ns.append(Nc.reshape(-1, 3)), Ts.append(UVc.reshape(-1, 2))
            Ws.extend(wc)
            groups.append((template[p:p + 0x18], np.stack([idx + po, idx + po, idx + to], 2)))
            po += n * 3
            to += n * 3
    for hdr, Pc, Nc, UVc, wc in extra:  # corners from other models (their header, positions, ..., weights)
        n = len(Pc)
        idx = np.arange(n * 3).reshape(-1, 3)
        Ps.append(Pc.reshape(-1, 3)), Ns.append(Nc.reshape(-1, 3)), Ts.append(UVc.reshape(-1, 2))
        Ws.extend(wc)
        groups.append((bytes(hdr), np.stack([idx + po, idx + po, idx + to], 2)))
        po += n * 3
        to += n * 3
    for mesh, tex_index in news:
        Nv = vertex_normals(mesh.V, mesh.Fc)
        nF = len(mesh.Fc)
        T = mesh.UV.reshape(-1, 2).copy()
        T[:, 1] = 1.0 - T[:, 1]  # build_model takes v up
        corner = np.arange(nF * 3).reshape(-1, 3)
        Ps.append(mesh.V), Ns.append(Nv), Ts.append(T)
        wv = body_weights(body, mesh.V)
        if head is not None and (mesh.tag == 9).any():
            neck = np.unique(mesh.Fc[mesh.tag == 9])
            hw = body_weights(head, mesh.V[neck])
            for i, w in zip(neck, hw):
                wv[i] = w
        Ws.extend(wv)
        hdr = bytearray(template[p0:p0 + 0x18])
        hdr[0xC] = tex_index
        hdr[0xD] = 0xFF
        hdr[0xE] = 0xFF
        hdr[0xB] &= ~4 & 0xFF
        groups.append((bytes(hdr), np.stack([mesh.Fc + po, mesh.Fc + po, corner + to], 2)))
        po += len(mesh.V)
        to += len(T)
    P, N, T = np.concatenate(Ps), np.concatenate(Ns), np.concatenate(Ts)
    model = bytearray(HF.build_model(template, P, N, T, groups))
    per = []
    for wd in Ws:
        top = sorted(wd.items(), key=lambda x: -x[1])[:3]
        tot = sum(v for _, v in top) or 1.0
        per.append(tuple((bb, 100.0 * v / tot) for bb, v in top))
    order = B.model_positions_order(P, model)
    ne, step, bones = H.write_weights(model, [per[i] for i in order])
    return bytes(model), ne, bones


def add_texture(entries, img, tpl=BODY_TPL):
    imgs = G.tpl_images(entries[tpl])
    hdr = bytearray(next(h for h, d in imgs if struct.unpack_from(">HHI", h)[2] == 0xE))
    struct.pack_into(">IIII", hdr, 0xC, 0, 0, 5, 1)  # clamp, trilinear
    hdr[0x21], hdr[0x22] = 0, int(np.log2(max(img.size)))
    imgs.append(G.encode_image(img, bytes(hdr)))
    entries[tpl] = G.build_tpl(imgs)
    return len(imgs) - 1


# ---- bullets on the chest strap ---------------------------------------------------------------------------------------


def bullets(entries, a):
    """A row of cartridges standing in loops on the harness's chest strap: brass casings with copper points."""
    st = body_tris(entries, [a.strap_mat], entry=a.strap_entry) if a.count else None
    mesh = Mesh()
    n = a.count
    xs = (np.arange(n) - (n - 1) / 2.0) * a.spacing if n else []
    sides = 10
    ang = np.linspace(0, 2 * np.pi, sides, endpoint=False)
    ang2 = np.linspace(0, 2 * np.pi, 20, endpoint=False)
    if not a.count:
        xs = []
    for x in xs:
        O = np.array([[x, a.strap_y, -300.0]])
        zf = -300.0 + raycast(st, O, np.array([[0.0, 0.0, 1.0]]))[0]
        if not np.isfinite(zf):
            continue
        c = np.array([x, a.strap_y, zf + a.radius * 0.7])
        prof = [(-a.height / 2, a.radius, 0.02), (a.height / 2 - 2, a.radius, 0.48),
                (a.height / 2, a.radius * 0.85, 0.52), (a.height / 2 + 4, a.radius * 0.8, 0.6),
                (a.height / 2 + 10, a.radius * 0.45, 0.72), (a.height / 2 + 13, 0.6, 0.74)]
        V, UVr = [], []
        for dy, r, v in prof:
            for k, t in enumerate(ang):
                V.append(c + np.array([np.sin(t) * r, dy, np.cos(t) * r]))
                UVr.append((k / sides, v))
        V = np.array(V)
        Fg = grid_faces(len(prof), sides, wrap=True)
        UV = np.array(UVr)[Fg]
        UV[..., 0] = np.where((Fg % sides == 0) & ((Fg % sides).max(1, keepdims=True) == sides - 1), 1.0, UV[..., 0])
        UV[..., 0] *= 0.5
        mesh.add(V, Fg, UV, 7)
        orient(mesh, len(Fg), (V[Fg].mean(1) - c) * np.array([1.0, 0.0, 1.0]))
        # the loop of leather round its middle
        lp = [(-6.0, a.radius + 1.6, 0.8), (6.0, a.radius + 1.6, 0.98)]
        V2 = np.array([c + np.array([np.sin(t) * r, dy, np.cos(t) * r]) for dy, r, v in lp for t in ang])
        F2 = grid_faces(2, sides, wrap=True)
        UV2 = np.array([(k / sides * 0.24 + 0.51, v) for dy, r, v in lp for k in range(sides)])[F2]
        mesh.add(V2, F2, UV2, 8)
        orient(mesh, len(F2), (V2[F2].mean(1) - c) * np.array([1.0, 0.0, 1.0]))
    if a.neck_tube:
        # a throat under a head without one in front (its chin is its lowest edge): skin from the collar up
        ys = [1540.0, 1570.0, 1600.0, 1630.0, 1650.0]
        V = np.array([[np.sin(t) * 52.0, yy, np.cos(t) * 48.0 - 20.0] for yy in ys for t in ang2])
        Fg = grid_faces(len(ys), len(ang2), wrap=True)
        UV = np.array([(0.77 + 0.2 * k / len(ang2), 0.05 + 0.9 * j / (len(ys) - 1)) for j in range(len(ys))
                       for k in range(len(ang2))])[Fg]
        mesh.add(V, Fg, UV, 9)
        orient(mesh, len(Fg), (V[Fg].mean(1) - np.array([0.0, 0.0, -20.0])) * np.array([1.0, 0.0, 1.0]))
    # the texture: brass, the copper point, the leather loop; lit from the front left
    w = h = 128
    u, v = np.meshgrid((np.arange(w) + 0.5) / w, (np.arange(h) + 0.5) / h)
    t = (u % 0.5) * 2 * 2 * np.pi
    light = 0.55 + 0.45 * np.clip(np.cos(t - 0.5), 0, 1) + 0.35 * np.clip(np.cos(t - 0.5), 0, 1) ** 12
    brass = np.array([176.0, 138.0, 70.0])
    copper = np.array([150.0, 82.0, 52.0])
    leather = np.array([68.0, 26.0, 21.0])
    col = np.where((v < 0.5)[..., None], brass, copper)
    col = np.where(((v > 0.46) & (v < 0.5))[..., None], brass * 0.6, col)
    col = col * light[..., None]
    col = np.where((u >= 0.5)[..., None], leather * (0.7 + 0.3 * light)[..., None], col)
    skin = np.array([float(c) for c in a.skin_colour.split(",")])
    throat = 1.0 - 0.25 * np.clip((v - 0.6) / 0.4, 0, 1)  # the shade under the chin
    col = np.where((u >= 0.76)[..., None], skin * throat[..., None], col)
    img = np.zeros((h, w, 4), np.uint8)
    img[..., :3] = np.clip(col, 0, 255)
    img[..., 3] = 255
    return mesh, Image.fromarray(img, "RGBA")


# ---- the tactical harness of the vest costume ---------------------------------------------------------------------------


def surface_point(T, p, d):
    """Where the ray from p along d first meets the surface's outermost side seen from p's side: the farthest hit
    of the reversed ray from far beyond (the outside), as a point; nan if none."""
    far = p + d * 400.0
    t = raycast(T, far[None], -d[None], nearest=True)[0]
    return far - d * t if np.isfinite(t) else np.full(3, np.nan)


def ribbon(mesh, path, normals, width, tag, v_scale, side_dir=None):
    """A strap along a polyline (points, outward normals), `width` wide across (side_dir, else the path's side),
    uv u across 0..1, v along (mm / v_scale); both faces drawn (the back darker by its tag + 10)."""
    path, normals = np.asarray(path), np.asarray(normals)
    k = len(path)
    t = np.gradient(path, axis=0)
    t /= np.linalg.norm(t, axis=1, keepdims=True) + 1e-9
    if side_dir is None:
        sd = np.cross(t, normals)
    else:
        sd = np.tile(side_dir, (k, 1))
    sd /= np.linalg.norm(sd, axis=1, keepdims=True) + 1e-9
    L = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    V = np.concatenate([path - sd * width / 2, path + sd * width / 2])
    f = []
    for i in range(k - 1):
        f += [(i, i + 1, k + i), (i + 1, k + i + 1, k + i)]
    Fc = np.array(f, int)
    uv = np.concatenate([np.stack([np.zeros(k), L / v_scale], 1), np.stack([np.ones(k), L / v_scale], 1)])
    mesh.add(V, Fc, uv[Fc], tag)
    want = np.concatenate([normals, normals])[Fc[:, 0]]
    orient(mesh, len(Fc), want)
    return L[-1]


def box(mesh, centre, size, up, out, tag):
    """A box (pouch) of size (across, along up, out) at centre, its back on the body."""
    up = up / np.linalg.norm(up)
    out = out / np.linalg.norm(out)
    side = np.cross(up, out)
    hx, hy, hz = np.array(size) / 2.0
    corners = np.array([centre + sx * hx * side + sy * hy * up + sz * hz * out
                        for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)])
    quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
    V, Fc, UV = [], [], []
    for qi, q in enumerate(quads):
        b = len(V)
        V += [corners[j] for j in q]
        UV += [(0, 0), (1, 0), (1, 1), (0, 1)]
        Fc += [(b, b + 1, b + 2), (b, b + 2, b + 3)]
    V, Fc = np.array(V), np.array(Fc, int)
    mesh.add(V, Fc, np.array(UV, float)[Fc], tag)
    orient(mesh, len(Fc), V[Fc].mean(1) - centre)


def armor(entries, a):
    """Picture 3: suspender straps over both shoulders (black webbing, red loops), two straps across the chest with
    buckles, shoulder pads of carbon with a red band, a holster on the left of the chest and a magazine pouch on the
    right."""
    torso_t = body_tris(entries, [a.mat], keep=lambda c: np.abs(c[:, 0]) < 240)
    arm_t = body_tris(entries, [a.mat, 0], keep=lambda c: np.abs(c[:, 0]) > 150)
    mesh = Mesh()
    gap = 4.0
    for sx in ((-1.0, 1.0) if "straps" in a.parts else ()):
        x = sx * a.strap_x
        # front: up from the belt to the shoulder; over the top; down the back
        path, nrm = [], []
        for y in np.arange(1160.0, 1561.0, 20.0):
            q = surface_point(torso_t, np.array([x, y, 0.0]), np.array([0.0, 0.0, 1.0]))
            if np.isfinite(q).all():
                path.append(q + np.array([0, 0, gap]))
                nrm.append((0.0, 0.0, 1.0))
        for ang in np.radians(np.arange(20.0, 161.0, 14.0)):
            d = np.array([0.0, np.sin(ang), np.cos(ang)])
            q = surface_point(torso_t, np.array([x, 1530.0, -20.0]), d)
            if np.isfinite(q).all() and q[1] > 1555:
                path.append(q + d * gap)
                nrm.append(d)
        for y in np.arange(1560.0, 1159.0, -20.0):
            q = surface_point(torso_t, np.array([x, y, 0.0]), np.array([0.0, 0.0, -1.0]))
            if np.isfinite(q).all():
                path.append(q + np.array([0, 0, -gap]))
                nrm.append((0.0, 0.0, -1.0))
        ribbon(mesh, path, nrm, a.strap_w, 10, 400.0, side_dir=np.array([1.0, 0.0, 0.0]))
        for yl in a.loops:  # red leather loops round the strap on the chest
            q = surface_point(torso_t, np.array([x, yl, 0.0]), np.array([0.0, 0.0, 1.0]))
            if np.isfinite(q).all():
                box(mesh, q + np.array([0, 0, gap + 1.0]), (a.strap_w + 6.0, 16.0, 7.0), np.array([0, 1.0, 0]),
                    np.array([0, 0, 1.0]), 17)
    # the straps across the chest
    for yy in (a.cross_y if "straps" in a.parts else ()):
        path, nrm = [], []
        for x in np.arange(-a.strap_x - 25, a.strap_x + 26, 12.0):
            q = surface_point(torso_t, np.array([x, yy, 0.0]), np.array([0.0, 0.0, 1.0]))
            if np.isfinite(q).all():
                path.append(q + np.array([0, 0, gap + 2.5]))
                nrm.append((0.0, 0.0, 1.0))
        ribbon(mesh, path, nrm, 26.0, 11, 400.0, side_dir=np.array([0.0, 1.0, 0.0]))
        # the buckle in the middle
        q = surface_point(torso_t, np.array([0.0, yy, 0.0]), np.array([0.0, 0.0, 1.0]))
        box(mesh, q + np.array([0, 0, gap + 5.0]), (30.0, 30.0, 5.0), np.array([0, 1.0, 0]),
            np.array([0, 0, 1.0]), 12)
    # shoulder pads
    for sx in ((-1.0, 1.0) if "pads" in a.parts else ()):
        xs = np.linspace(a.pad_from, a.pad_to, 8)
        phis = np.radians(np.linspace(-80, 95, 14))  # round the arm from front-down over the top to the back
        G_ = np.zeros((len(xs), len(phis), 3))
        Nn = np.zeros_like(G_)
        for i, x in enumerate(xs):
            for j, ph in enumerate(phis):
                d = np.array([0.0, np.sin(ph + np.pi / 2), np.cos(ph + np.pi / 2)])
                d = np.array([0.0, np.cos(ph), np.sin(ph)])  # 0 up, + to the back
                d = np.array([0.0, np.cos(ph), -np.sin(ph)])  # 0 up, - to the front
                c = np.array([sx * x, 1508.0, -30.0])
                t = raycast(arm_t if x > 200 else np.concatenate([arm_t, torso_t]), c[None], d[None])[0]
                r = (t if np.isfinite(t) else 80.0)
                # a dome: higher over the middle of the pad
                dome = a.pad_gap + 6.0 * np.sin(np.pi * i / (len(xs) - 1)) * np.cos(ph * 0.9)
                G_[i, j] = c + d * (r + dome)
                Nn[i, j] = d
        Fg = grid_faces(len(xs), len(phis))
        uv = np.stack([np.tile(np.linspace(0, 1, len(phis)), len(xs)), np.repeat(np.linspace(0, 1, len(xs)), len(phis))], 1)
        mesh.add(G_.reshape(-1, 3), Fg, uv[Fg], 13)
        orient(mesh, len(Fg), Nn.reshape(-1, 3)[Fg[:, 0]])
        mesh.add(G_.reshape(-1, 3) - Nn.reshape(-1, 3) * 3.0, Fg[:, ::-1], np.full((len(Fg), 3, 2), 0.5), 14)
        orient(mesh, len(Fg), -Nn.reshape(-1, 3)[Fg[:, 0]])
    # holster (left of the chest: +x is Leon's left) and magazine pouch (right)
    for sx, size, tag in (((1.0, (52.0, 150.0, 38.0), 15), (-1.0, (58.0, 95.0, 32.0), 16))
                          if "pouches" in a.parts else ()):
        y = 1330.0 if tag == 15 else 1350.0
        q = surface_point(torso_t, np.array([sx * (a.strap_x + 10), y, 0.0]), np.array([0.0, 0.0, 1.0]))
        box(mesh, q + np.array([0, 0, gap + size[2] / 2]), size, np.array([0, 1.0, 0]), np.array([0, 0, 1.0]), tag)
    # the texture: per tag, by uv
    w = h = a.size
    img = np.zeros((h, w, 3), np.float32)
    # regions: each tag's uv squeezed into a cell of a 4 x 4 grid
    cells = {10: 0, 11: 1, 12: 2, 13: 3, 14: 4, 15: 5, 16: 6, 17: 7}
    UV = mesh.UV.copy()
    for tg, cid in cells.items():
        sel = mesh.tag == tg
        cu, cv = cid % 4, cid // 4
        uu = UV[sel][..., 0]
        vv = np.full_like(UV[sel][..., 1], 0.5) if tg in (10, 11) else UV[sel][..., 1]
        UV[sel, :, 0] = (cu + 0.03 + np.clip(uu, 0, 1) * 0.94) / 4.0
        UV[sel, :, 1] = (cv + 0.03 + np.clip(vv, 0, 1) * 0.94) / 4.0
    mesh.UV = UV
    gu, gv = np.meshgrid((np.arange(w) + 0.5) / w * 4, (np.arange(h) + 0.5) / h * 4)
    cu, cv = np.floor(gu).astype(int), np.floor(gv).astype(int)
    fu, fv = (gu - cu - 0.03) / 0.94, (gv - cv - 0.03) / 0.94
    cid = cv * 4 + cu
    rng = np.random.default_rng(5)
    weave = 1.0 + 0.08 * np.sign(np.sin(fv * 400.0 * np.pi / 3.0)) * np.sign(np.sin(fu * 40)) + \
        rng.standard_normal((h, w)) * 0.03
    black = np.array([30.0, 30.0, 32.0])
    red = np.array([105.0, 18.0, 22.0])
    col = black[None, None] * weave[..., None]
    # straps: stitched edges, red loops every 90 units
    strap = (cid == 0) | (cid == 1)
    edge = strap & ((fu < 0.1) | (fu > 0.9))
    col = np.where(edge[..., None], col * 0.7, col)
    along = fv * 400.0
    col = np.where((cid == 7)[..., None], red * weave[..., None], col)
    col = np.where(((cid == 7) & ((fv < 0.1) | (fv > 0.9)))[..., None], red * 0.6, col)
    # buckles: silver frames
    bk = cid == 2
    frame = bk & ((np.abs(fu - 0.5) > 0.32) | (np.abs(fv - 0.5) > 0.32))
    col = np.where(bk[..., None], black * 0.8, col)
    col = np.where(frame[..., None], np.array([160.0, 160.0, 165.0]), col)
    # pads: carbon (a diagonal weave) and a red band near the lower edge, studs
    pad = cid == 3
    tw = ((np.floor((fu * 60 + fv * 60)) + np.floor((fu * 60 - fv * 60))) % 2)
    carbon = np.array([46.0, 46.0, 50.0]) * (0.8 + 0.35 * tw)[..., None]
    col = np.where(pad[..., None], carbon, col)
    band = pad & (fv > 0.12) & (fv < 0.24)
    col = np.where(band[..., None], red, col)
    rim = pad & ((fv < 0.05) | (fv > 0.95) | (fu < 0.04) | (fu > 0.96))
    col = np.where(rim[..., None], np.array([22.0, 22.0, 24.0]), col)
    stud = pad & (((fu * 7) % 1 - 0.5) ** 2 + ((fv - 0.9) * 7) ** 2 < 0.06)
    col = np.where(stud[..., None], np.array([150.0, 150.0, 155.0]), col)
    col = np.where((cid == 4)[..., None], black * 0.5, col)
    # holster and pouch: a flap line, a snap
    for c in (5, 6):
        m = cid == c
        col = np.where((m & (np.abs(fv - 0.72) < 0.02))[..., None], black * 0.5, col)
        snap = m & ((fu - 0.5) ** 2 + (fv - 0.82) ** 2 < 0.004)
        col = np.where(snap[..., None], np.array([150.0, 150.0, 155.0]), col)
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = np.clip(col, 0, 255)
    out[..., 3] = 255
    return mesh, Image.fromarray(out, "RGBA")


def shirt(entries, a):
    """A plain black tee with a V neck on the body's shirt (texture --mat of entry 0): the high collar's triangles
    (above --neck) go (the head's neck shows), the texture anew at --size: the old shirt's large folds as shade
    (its seams and panels blurred away), a fine cotton grain, the V's skin and its ribbed edge."""
    import skin_slim as S
    from scipy.ndimage import gaussian_filter
    E = a.entry
    b = entries[E]
    P = G.positions(b)
    kept, gone = [], 0
    for p, tris in S.part_lists(b):
        keep = []
        if b[p + 0xC] in a.drop:
            gone += len(tris)
            kept.append([])
            continue
        for t in tris:
            if b[p + 0xC] == a.mat:
                c = P[[r[0] for r in t]].mean(0)
                # only the collar round the neck (the shoulders' tops reach as high further out)
                if c[1] > a.neck and np.hypot(c[0], c[2] + 22.0) < a.neck_r:
                    gone += 1
                    continue
            keep.append(t)
        kept.append(keep)
    entries[E] = S.rebuild(b, kept)
    if a.neck_reach:
        import skin_body_fbx as B
        entries[2], nn = B.extend_neck(entries[2], a.neck_reach, band=14.0)
        print("head: %d positions of the neck's lower edge down by up to %.0f" % (nn, a.neck_reach))
    imgs = G.tpl_images(entries[BODY_TPL])
    hdr, dat = imgs[a.mat]
    old = U.decode_gx(*struct.unpack_from(">HHI", hdr), dat).convert("RGB")
    w, h = (int(v) for v in a.size.split("x"))
    old = np.asarray(old.resize((w, h), Image.BICUBIC)).astype(np.float32)
    pos = F.uv_positions([entries[E]], a.mat, w, h)
    ok = np.isfinite(pos[..., 0])
    p = np.nan_to_num(pos)
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    if a.cloth_colour:
        old = np.where(ok[..., None], np.array([float(v) for v in a.cloth_colour.split(",")]), old)
    lum = old.mean(-1)
    big = gaussian_filter(lum, max(w, h) / a.blur)
    shade = big / max(float(big[ok].mean()), 1.0)
    shade = 1.0 + (shade - 1.0) * a.folds
    rng = np.random.default_rng(11)
    knit = 1.0 + gaussian_filter(rng.standard_normal((h, w)), 0.6) * 0.06
    shade = np.clip(shade * knit, 0.4, 1.6)
    cloth = np.array([float(v) for v in a.colour.split(",")])
    col = cloth[None, None, :] * shade[..., None]
    # the V: from the neck's sides down to its point
    ax_ = np.abs(x)
    yv = a.v_low + (a.neck - a.v_low) * np.clip(ax_ / a.v_width, 0, 1) ** 1.15
    front = z > 10
    skin = ok & front & (y > yv) & (y <= a.neck + 2)
    rib = ok & front & (y > yv - 6.0) & ~skin & (y > a.v_low - 8)
    sk = np.array([float(v) for v in a.skin_colour.split(",")])
    # the chest under the V: the collarbones' shade
    clav = np.exp(-((y - (1560.0 - ax_ * 0.15)) / 7.0) ** 2) * (ax_ > 15)
    skin_col = sk[None, None, :] * (1.0 - 0.18 * clav - 0.10 * np.clip((1585 - y) / 90.0, 0, 1))[..., None]
    col = np.where(skin[..., None], skin_col, col)
    col = np.where(rib[..., None], cloth * 0.75 * (1 + 0.15 * (np.floor(np.hypot(x, y) / 2.0) % 2))[..., None]
                   if False else cloth * 0.7, col)
    # the hems of the short sleeves
    hemsl = ok & (np.abs(ax_ - a.sleeve_hem) < 6.0)
    col = np.where(hemsl[..., None], col * 0.75, col)
    if a.wrinkles:  # soft creases across the waist, the armpits and the elbows' insides
        wr = noise3(p * np.array([0.5, 1.8, 0.5]), 22.0, 12)
        crease = np.clip(1 - np.abs(np.sin(wr * 3.0)) / 0.35, 0, 1)
        zone = np.clip(1 - np.abs(y - 1200.0) / 70.0, 0, 1) + np.clip(1 - np.hypot(np.abs(x) - 200.0, y - 1470.0) / 60.0, 0, 1) \
            + np.clip(1 - np.abs(np.abs(x) - 440.0) / 40.0, 0, 1) * (y < 1500)
        col = col * (1 - a.wrinkles * 0.25 * crease * np.clip(zone, 0, 1))[..., None]
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = np.clip(np.where(ok[..., None], col, old), 0, 255)
    out[..., 3] = 255
    if a.bake:  # the shirt's own form lit in; |x| so a texture shared by both halves is lit alike
        sym = np.stack([np.abs(pos[..., 0]), pos[..., 1], pos[..., 2]], -1)
        keep = out.copy()
        out = F.add_remaster(out, np.where((ok & ~skin)[..., None], sym, np.nan), a.bake)
        out[skin] = keep[skin]
    hdr = bytearray(hdr)
    struct.pack_into(">I", hdr, 0x14, 5)
    hdr[0x21], hdr[0x22] = 0, int(np.log2(max(w, h)))
    imgs[a.mat] = G.encode_image(Image.fromarray(out, "RGBA"), bytes(hdr))
    entries[BODY_TPL] = G.build_tpl(imgs)
    print("shirt: %d collar triangles gone; texture %d anew %dx%d, %d texels of skin in the V" % (
        gone, a.mat, w, h, int(skin.sum())))
    if a.preview:
        Image.fromarray(out).save(a.preview)


# ---- the classic jacket, retextured --------------------------------------------------------------------------------


def raster_tris(Pc, UV, w, h):
    """Per texel the position on these triangles (corner positions m x 3 x 3, uv m x 3 x 2 with v down)."""
    pos = np.full((h, w, 3), np.nan)
    for k in range(len(Pc)):
        sx, sy = UV[k][:, 0] * w, UV[k][:, 1] * h
        x0, x1 = int(max(0, np.floor(sx.min()))), int(min(w - 1, np.ceil(sx.max())))
        y0, y1 = int(max(0, np.floor(sy.min()))), int(min(h - 1, np.ceil(sy.max())))
        if x0 > x1 or y0 > y1:
            continue
        ax_, ay, bx, by, qx, qy = sx[0], sy[0], sx[1], sy[1], sx[2], sy[2]
        den = (by - qy) * (ax_ - qx) + (qx - bx) * (ay - qy)
        if abs(den) < 1e-12:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1) + 0.5, np.arange(y0, y1 + 1) + 0.5)
        w0 = ((by - qy) * (gx - qx) + (qx - bx) * (gy - qy)) / den
        w1 = ((qy - ay) * (gx - qx) + (ax_ - qx) * (gy - qy)) / den
        w2 = 1 - w0 - w1
        m = (w0 >= -0.03) & (w1 >= -0.03) & (w2 >= -0.03)
        for cdim in range(3):
            v = w0 * Pc[k, 0, cdim] + w1 * Pc[k, 1, cdim] + w2 * Pc[k, 2, cdim]
            pos[y0:y1 + 1, x0:x1 + 1, cdim][m] = v[m]
    return pos


def leather_from(old, pos, colour, a, flames=True):
    """The classic jacket's texture as red leather: its own detail (seams, pockets, creases: its brightness against
    its blurred self) and large shading kept, the fur of the collar made leather, metal (zips, pulls) kept grey;
    embossed flames on the chest and the sleeves, a stud on each epaulette."""
    from scipy.ndimage import gaussian_filter
    h, w = old.shape[:2]
    ok = np.isfinite(pos[..., 0])
    p = np.nan_to_num(pos)
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    lum = old.mean(-1) + 1.0
    r_, g_, b_ = old[..., 0], old[..., 1], old[..., 2]
    sat = old.max(-1) - old.min(-1)
    fur = (lum > 1.45 * np.median(lum[ok])) & (r_ > b_ * 1.25) & (sat > 18)
    fur = gaussian_filter(fur.astype(float), 2.0) > 0.3
    metal = (sat < 10) & (lum > 1.9 * np.median(lum[ok])) & ~fur
    blur = gaussian_filter(lum, w / 40.0)
    detail = np.clip(lum / np.maximum(blur, 1.0), 0.4, 1.8)
    big = blur / np.median(blur[ok])
    shade = np.clip(big, 0.5, 1.6) ** 0.6
    rng = np.random.default_rng(9)
    grain = 1.0 + gaussian_filter(rng.standard_normal((h, w)), 0.8) * 0.06
    det = np.where(fur, grain, detail ** a.detail * grain)
    base = np.array(colour, np.float32)
    col = base[None, None] * (det * shade)[..., None]
    ax_ = np.abs(x)
    fl = noise3(p * np.array([1.0, 0.5, 1.0]), 13.0, 7)
    flame = np.abs(np.sin(fl * 4.5)) < 0.16
    chest = ok & (z > 40) & (y > 1440) & (y < 1560) & (ax_ > 70) & (ax_ < 170)
    arm = ok & (ax_ > 250) & (ax_ < a.cut - 70) & (y > 1500)
    if flames:
        col = np.where((flame & (chest | arm) & ~fur)[..., None], col * 0.6, col)
        stud = ok & (np.abs(ax_ - 140.0) < 5.0) & (np.abs(z + 10.0) < 5.0) & (y > 1585)
        col = np.where(stud[..., None], np.array([185.0, 185.0, 190.0]), col)
    mcol = np.array([150.0, 148.0, 145.0]) * (lum / max(float(lum[metal].mean()) if metal.any() else 1.0, 1.0))[..., None]
    col = np.where(metal[..., None], mcol, col)
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = np.clip(np.where(ok[..., None], col, base * 0.8), 0, 255)
    out[..., 3] = 255
    return out, int(fur.sum()), int(metal.sum())


def push_out(Pc, Nc, T, gap, a_radius=40.0):
    """Corner positions (m x 3 x 3) lying inside the surface T moved out along their normals to `gap` over it
    (within 45 units), the push shared with the neighbours within 15."""
    from scipy.spatial import cKDTree
    P = Pc.reshape(-1, 3)
    N = Nc.reshape(-1, 3)
    N = N / (np.linalg.norm(N, axis=1, keepdims=True) + 1e-9)
    t = raycast(T, P - N * 2.0, N)
    push = np.where(np.isfinite(t) & (t < 45.0), t - 2.0 + gap, 0.0)
    push = np.clip(push, 0, None)
    tree = cKDTree(P)
    sm = np.array([push[tree.query_ball_point(P[i], a_radius)].max() for i in range(len(P))])
    return (P + N * sm[:, None]).reshape(Pc.shape), int((sm > 0.1).sum()), float(sm.max())


def borrow(entries, spec):
    """FILE:ENTRY:MATS: those parts of another skin's model as corners (header, positions, normals, uv, weights),
    their textures copied into this skin's palette 1."""
    import skin_body_fbx as B
    f, e, mats = spec.split(":")
    other = U.Archive(Path(f).read_bytes(), ">")
    blob = other.entry(int(e))
    mats = {int(m) for m in mats.split(",")}
    oimgs = G.tpl_images(other.entry(BODY_TPL))
    imgs = G.tpl_images(entries[BODY_TPL])
    remap = {}
    out = []
    for p, Pc, Nc, UVc, wc in B.model_corners(blob):
        t = blob[p + 0xC]
        if t not in mats:
            continue
        if t not in remap:
            imgs.append(oimgs[t])
            remap[t] = len(imgs) - 1
        hdr = bytearray(blob[p:p + 0x18])
        hdr[0xC] = remap[t]
        out.append((hdr, Pc, Nc, UVc, wc))
    entries[BODY_TPL] = G.build_tpl(imgs)
    print("borrowed from %s entry %s: %d parts, textures %s" % (f, e, len(out), remap))
    return out


def classic(entries, src, a):
    import skin_body_fbx as B
    import skin_slim as S
    sE = [src.entry(i) for i in range(len(src.offsets))]
    jacket_e, body_e = sE[6], sE[0]
    if a.drop_body:  # the long sleeves on the skin's own body (the jacket takes them, cut)
        b = entries[BODY]
        entries[BODY] = S.rebuild(b, [[] if b[p + 0xC] in a.drop_body else tris for p, tris in S.part_lists(b)])
        print("body: parts with textures %s gone" % a.drop_body)
    if a.arms_from:
        arms = borrow(entries, a.arms_from)
        model, ne, bones = build(entries[BODY], [], entries[BODY], keep_old=True, extra=arms)
        entries[BODY] = model
        print("body: bare arms added (%d triangles)" % sum(len(q[1]) for q in arms))
    simgs = G.tpl_images(sE[BODY_TPL])
    olds = [(jacket_e, q) for q in B.model_corners(jacket_e)]
    olds += [(body_e, q) for q in B.model_corners(body_e) if body_e[q[0] + 0xC] in a.sleeve_mats]
    keep = []
    for blob, (p, Pc, Nc, UVc, wc) in olds:
        cen = Pc.mean(1)
        m = np.abs(cen[:, 0]) < a.cut
        if not m.any():
            continue
        w3 = [wc[i * 3 + k] for i in np.nonzero(m)[0] for k in range(3)]
        keep.append((bytearray(blob[p:p + 0x18]), Pc[m], Nc[m], UVc[m], w3))
    # the textures anew: the jacket's colour texture(s) as red leather, at --size
    imgs_tex = {}
    for t in sorted({hdr[0xC] for hdr, *_ in keep}):
        hd, dat = simgs[t]
        old = U.decode_gx(*struct.unpack_from(">HHI", hd), dat).convert("RGB")
        w = h = a.size if t == a.main else a.size // 2
        old = np.asarray(old.resize((w, h), Image.BICUBIC)).astype(np.float32)
        Pcs = np.concatenate([q[1] for q in keep if q[0][0xC] == t])
        UVs = np.concatenate([q[3] for q in keep if q[0][0xC] == t]).copy()
        UVs[..., 1] = 1.0 - UVs[..., 1]
        pos = raster_tris(Pcs, UVs, w, h)
        colour = [float(v) for v in a.colour.split(",")]
        img, nf, nm = leather_from(old, pos, colour, a)
        if t == a.main:
            img = F.add_remaster(img, pos, a.relief)
        k = add_texture(entries, Image.fromarray(img, "RGBA"))
        imgs_tex[t] = k
        print("jacket texture %d -> palette image %d (%dx%d): %d texels of fur made leather, %d of metal kept" % (
            t, k, w, h, nf, nm))
    for hdr, *_ in keep:
        hdr[0xC] = imgs_tex[hdr[0xC]]
    # the sleeves' rolled cuffs at the cut
    sleeve_t = np.concatenate([q[1] for q in keep])
    mesh = Mesh()
    for side in (-1.0, 1.0):
        xs = np.linspace(a.cut - 48.0, a.cut - 2.0, 5)
        nphi = 24
        phi = np.linspace(0, 2 * np.pi, nphi, endpoint=False)
        RS = np.zeros((len(xs), nphi))
        for i, x in enumerate(xs):
            O = np.tile([side * x, 1508.0, -30.0], (nphi, 1))
            D = np.stack([np.zeros(nphi), np.cos(phi), np.sin(phi)], 1)
            RS[i] = raycast(sleeve_t, O, D)
        RS[~np.isfinite(RS) | (RS > 140)] = np.nan
        RS = fill_nan(RS)
        RS = np.maximum.accumulate(RS[::-1], 0)[::-1] * 0 + RS.max(0)[None]
        for i, add in enumerate((2.0, 8.0, 10.0, 8.0, 2.0)):
            RS[i] += add
        Vv = np.array([[side * x, 1508.0 + np.cos(f) * r, -30.0 + np.sin(f) * r] for x, rr in zip(xs, RS)
                       for f, r in zip(phi, rr)])
        Fg = grid_faces(len(xs), nphi, wrap=True)
        uv = np.stack([np.tile(np.linspace(0.05, 0.95, nphi), len(xs)), np.repeat(np.linspace(0.1, 0.9, len(xs)), nphi)], 1)
        mesh.add(Vv, Fg, uv[Fg], 3)
        orient(mesh, len(Fg), (Vv[Fg].mean(1) - np.array([0.0, 1508.0, -30.0])) * np.array([0.0, 1.0, 1.0]))
        # its inside
        Vi = np.array([[side * x, 1508.0 + np.cos(f) * (r - 3.0), -30.0 + np.sin(f) * (r - 3.0)]
                       for x, rr in zip(xs, RS) for f, r in zip(phi, rr)])
        mesh.add(Vi, Fg[:, ::-1], uv[Fg], 3)
        orient(mesh, len(Fg), -(Vi[Fg].mean(1) - np.array([0.0, 1508.0, -30.0])) * np.array([0.0, 1.0, 1.0]))
    cw = 128
    cuff = np.zeros((cw, cw, 4), np.uint8)
    rng = np.random.default_rng(4)
    v = (np.arange(cw) + 0.5)[:, None] / cw
    shade = 0.85 + 0.3 * np.sin(np.clip((v - 0.1) / 0.8, 0, 1) * np.pi)
    cc = np.array([float(c) for c in a.colour.split(",")]) * 1.1
    cuff[..., :3] = np.clip(cc[None, None] * shade[..., None] * (1 + rng.standard_normal((cw, cw, 1)) * 0.04), 0, 255)
    cuff[..., 3] = 255
    for edge in (0.12, 0.88):
        cuff[int(edge * cw) - 1:int(edge * cw) + 1, :, :3] = (cuff[int(edge * cw), :, :3] * 0.55).astype(np.uint8)
    kc = add_texture(entries, Image.fromarray(cuff, "RGBA"))
    # the shoulder holster: out of the body (entry 0) or borrowed from another skin, onto the jacket
    body = entries[BODY]
    moved = []
    if a.harness_from:
        harness = borrow(entries, a.harness_from)
    else:
        harness = [(bytearray(body[q[0]:q[0] + 0x18]),) + tuple(q[1:]) for q in B.model_corners(body)
                   if body[q[0] + 0xC] in a.harness_mats]
        if harness:
            kept_parts = []
            for p, tris in S.part_lists(body):
                kept_parts.append([] if body[p + 0xC] in a.harness_mats else tris)
            entries[BODY] = S.rebuild(body, kept_parts)
    jt = np.concatenate([q[1] for q in keep])
    for hdr, Pc, Nc, UVc, wc in harness:
        P2, n, most = push_out(Pc, Nc, jt, a.harness_gap)
        moved.append((hdr, P2, Nc, UVc, wc))
        print("holster part (texture %d): %d corners pushed over the jacket, at most %.0f" % (hdr[0xC], n, most))
    # the jacket's sleeves were part of the body's model on the disc; the skin's body (pl08's) has bare arms
    model, ne, bones = build(jacket_e, [(mesh, kc)], entries[BODY], keep_old=False, extra=keep + moved)
    entries[a.into] = model
    entries[BODY], n_in = S.inside(entries[BODY], model, near=a.inside_near, inset=5.0, low=1100.0)
    print("body: %d positions poking through the jacket pushed under it" % n_in)
    print("classic jacket: %d of its triangles (sleeves cut at |x| %.0f), cuffs %d, holster %d; bones %s" % (
        sum(len(q[1]) for q in keep), a.cut, len(mesh.Fc), sum(len(q[1]) for q in moved), bones))


def hip_belt(entries, a):
    """A leather belt slung round the hips at a slant (picture of DevJunior, 10.12.2026: high on the left hip, low on
    the right one at the back), on the trousers (texture --mat of the body), with a quick-release buckle in front, an
    emblem buckle and a small red pouch at the back."""
    T = body_tris(entries, [a.mat], keep=lambda c: (c[:, 1] > 850) & (c[:, 1] < 1200))
    mesh = Mesh()
    th = np.linspace(-np.pi, np.pi, 73)
    path, nrm = [], []
    for t in th:
        y = a.y + a.tilt * np.sin(t + a.phase)
        d = np.array([np.sin(t), 0.0, np.cos(t)])
        o = np.array([0.0, y, -15.0])
        r = raycast(T, o[None], d[None])[0]
        if not np.isfinite(r):
            continue
        path.append(o + d * (r + a.gap))
        nrm.append(d)
    path, nrm = np.array(path), np.array(nrm)
    ribbon(mesh, path, nrm, a.width, 10, 1600.0, side_dir=np.array([0.0, 1.0, 0.0]))

    def at(t):
        k = int(np.argmin(np.abs(np.angle(np.exp(1j * (th[:len(path)] - t))))))
        return path[k], nrm[k]
    q, n = at(np.radians(a.front_buckle))
    box(mesh, q + n * 4.0, (34.0, a.width + 6.0, 6.0), np.array([0.0, 1.0, 0.0]), n, 12)
    q, n = at(np.radians(a.back_buckle))
    box(mesh, q + n * 4.0, (30.0, a.width + 4.0, 6.0), np.array([0.0, 1.0, 0.0]), n, 18)
    q, n = at(np.radians(a.pouch))
    box(mesh, q + n * 14.0, (55.0, 45.0, 22.0), np.array([0.0, 1.0, 0.0]), n, 17)
    # the texture: 4 x 4 cells as armor(): 0 the strap (brown leather, stitched edges), 2 the buckle (silver frame),
    # 6 the emblem (silver), 7 the pouch (red leather)
    cells = {10: 0, 12: 2, 18: 6, 17: 7}
    UV = mesh.UV.copy()
    for tg, cid in cells.items():
        sel = mesh.tag == tg
        uu = UV[sel][..., 0]
        vv = np.full_like(uu, 0.5) if tg == 10 else UV[sel][..., 1]
        UV[sel, :, 0] = (cid % 4 + 0.03 + np.clip(uu, 0, 1) * 0.94) / 4.0
        UV[sel, :, 1] = (cid // 4 + 0.03 + np.clip(vv, 0, 1) * 0.94) / 4.0
    mesh.UV = UV
    w = h = 256
    gu, gv = np.meshgrid((np.arange(w) + 0.5) / w * 4, (np.arange(h) + 0.5) / h * 4)
    cu, cv = np.floor(gu).astype(int), np.floor(gv).astype(int)
    fu, fv = (gu - cu - 0.03) / 0.94, (gv - cv - 0.03) / 0.94
    cid = cv * 4 + cu
    rng = np.random.default_rng(8)
    grain = 1.0 + rng.standard_normal((h, w)) * 0.05
    brown = np.array([float(c) for c in a.colour.split(",")])
    col = brown[None, None] * grain[..., None]
    col = np.where(((cid == 0) & ((fu < 0.12) | (fu > 0.88)))[..., None], col * 0.65, col)
    holes = (cid == 0) & (np.abs(fu - 0.5) < 0.08)
    col = np.where(holes[..., None], col * 0.8, col)
    silver = np.array([165.0, 165.0, 170.0])
    frame = (cid == 2) & ((np.abs(fu - 0.5) > 0.3) | (np.abs(fv - 0.5) > 0.3))
    col = np.where((cid == 2)[..., None], brown * 0.6, col)
    col = np.where(frame[..., None], silver, col)
    emb = (cid == 6)
    pattern = (np.abs(np.sin(fu * 9) * np.cos(fv * 7)) > 0.35)
    col = np.where(emb[..., None], np.where(pattern[..., None], silver, silver * 0.45), col)
    red = np.array([110.0, 26.0, 28.0])
    col = np.where((cid == 7)[..., None], red * grain[..., None], col)
    col = np.where(((cid == 7) & (np.abs(fv - 0.7) < 0.03))[..., None], red * 0.55, col)
    out = np.zeros((h, w, 4), np.uint8)
    out[..., :3] = np.clip(col, 0, 255)
    out[..., 3] = 255
    return mesh, Image.fromarray(out, "RGBA")


def retex(entries, a):
    """A texture of palette 1 anew as leather of one colour at --size: its own detail (stitches, edges, holes) kept
    and sharpened (--detail), its large shade kept, metal (buckles, studs) grey; lit by the models' form."""
    users = [e for e in (0, 6, 9, 12) if e < len(entries) and entries[e]]
    imgs = G.tpl_images(entries[BODY_TPL])
    hdr, dat = imgs[a.slot]
    old = U.decode_gx(*struct.unpack_from(">HHI", hdr), dat).convert("RGB")
    w, h = (int(v) for v in a.size.split("x"))
    old = np.asarray(old.resize((w, h), Image.BICUBIC)).astype(np.float32)
    pos = F.uv_positions([entries[e] for e in users], a.slot, w, h)
    img, nf, nm = leather_from(old, pos, [float(v) for v in a.colour.split(",")], a, flames=False)
    if a.relief:
        img = F.add_remaster(img, pos, a.relief)
    hdr = bytearray(hdr)
    struct.pack_into(">I", hdr, 0x14, 5)
    hdr[0x21], hdr[0x22] = 0, int(np.log2(max(w, h)))
    imgs[a.slot] = G.encode_image(Image.fromarray(img, "RGBA"), bytes(hdr))
    entries[BODY_TPL] = G.build_tpl(imgs)
    print("retex: texture %d anew %dx%d as %s leather, %d texels of metal kept" % (a.slot, w, h, a.colour, nm))


def relax(entries, a):
    """The positions of model --entry (its parts with --mats) above --y within --r of the neck's axis smoothed
    towards their neighbours' middle (--iters times, --lam): a collar of jagged flaps made calm. The same position
    in several parts moves once; normals stay."""
    import skin_slim as S
    b = bytearray(entries[a.entry])
    P = G.positions(bytes(b)).astype(np.float64)
    nb = [set() for _ in range(len(P))]
    for p, tris in S.part_lists(bytes(b)):
        if a.mats and b[p + 0xC] not in a.mats:
            continue
        for t in tris:
            ids = [r[0] for r in t]
            for i in ids:
                nb[i].update(j for j in ids if j != i)
    r = np.hypot(P[:, 0], P[:, 2] + 22.0)
    sel = np.nonzero((P[:, 1] > a.y) & (r < a.r) & np.array([len(n) > 0 for n in nb]))[0]
    Q = P.copy()
    for _ in range(a.iters):
        avg = Q.copy()
        for i in sel:
            avg[i] = Q[list(nb[i])].mean(0)
        f = np.clip((Q[sel, 1] - a.y) / 20.0, 0, 1)[:, None]  # fading in above --y
        Q[sel] = Q[sel] + a.lam * f * (avg[sel] - Q[sel])
    for i in sel:
        G.set_position(b, int(i), Q[i])
    entries[a.entry] = bytes(b)
    print("relax: entry %d, %d positions smoothed, at most %.1f moved" % (
        a.entry, len(sel), float(np.abs(Q - P).max()) if len(sel) else 0.0))


def bulk(entries, a):
    """(DevJunior's device with Requiem v19, 10.12.2026: "encorvado con los hombros abajo, el cuello adelgazado, parece
    desnutrido") the RE9 body on Leon's skeleton (skin_body_fbx --fit-body) built up as Leon of RE4 is:
    --inflate DIST: skin_graft.inflate "athletic" on model 0 (chest, back and deltoids wide, the waist hardly, the legs
    in proportion; a field over space, so the harness on the shirt moves with it);
    --shoulders DY: the shoulders' top raised (|x| 70..250 above y 1420, in full from 110 to 200 and above 1500; the
    RE9 slope sat 28 under Leon's line at |x| 150);
    --back DZ: the upper back forward (behind z -40, y 1350..1640, in full behind -80 from 1440 to 1580: the hunch);
    --neck F: the head's neck (model 2 under y 1650) and the shirt's collar (model 0, |x| < 110 above 1540) wider by
    F about the neck's axis (the middle of the head's lowest ring), fading out to the jaw at 1670 and to the shoulders
    at 1540."""
    import skin_graft as GG
    b0 = bytearray(entries[0])
    if a.inflate:
        n = GG.inflate(b0, a.inflate, "athletic")
        print("bulk: model 0 athletic by %.0f, %d positions" % (a.inflate, n))
    P = G.positions(bytes(b0)).astype(np.float64)
    Q = P.copy()
    clip = lambda v: np.clip(v, 0, 1)
    ax = np.abs(P[:, 0])
    y = P[:, 1]
    if a.shoulders:
        wx = clip((ax - 70) / 40) * clip((250 - ax) / 50)
        wy = clip((y - 1420) / 80)
        Q[:, 1] += a.shoulders * wx * wy
    if a.back:
        wz = clip((-P[:, 2] - 40) / 40)
        wy = clip((y - 1350) / 90) * clip((1640 - y) / 60)
        Q[:, 2] += a.back * wz * wy * clip((300 - ax) / 80)
    # --back-profile / --front-profile Y:DZ,...: the back (behind z -40) and the front (before z 40) of the torso
    # (|x| < 300) moved in depth by height, piecewise linear (0 outside): its posture as Leon's of the disc, upright
    # with the chest out (v20: the lower back 20 too far back and the shoulder blades 12 too far forward: a hunch)
    for spec, side in ((a.back_profile, -1.0), (a.front_profile, 1.0)):
        if not spec:
            continue
        pts = sorted((float(k), float(v)) for k, v in (q.split(":") for q in spec.split(",")))
        ys = [pts[0][0] - 60] + [k for k, _ in pts] + [pts[-1][0] + 60]
        ds = [0.0] + [v for _, v in pts] + [0.0]
        wz = clip((side * P[:, 2] - 40) / 40)
        Q[:, 2] += np.interp(y, ys, ds) * wz * clip((300 - ax) / 80)
    head = bytearray(entries[2])
    H = G.positions(bytes(head)).astype(np.float64)
    if a.neck and a.neck != 1.0:
        low = H[H[:, 1] < H[:, 1].min() + 15]
        c = np.array([low[:, 0].mean(), 0.0, low[:, 2].mean()])
        def widen(X, w):
            d = X - c
            d[:, 1] = 0
            return X + d * ((a.neck - 1.0) * w)[:, None]
        wh = clip((1670 - H[:, 1]) / 40)
        H2 = widen(H, wh)
        for i in np.nonzero(wh > 0)[0]:
            G.set_position(head, int(i), H2[i])
        r = np.hypot(P[:, 0] - c[0], P[:, 2] - c[2])
        wc = clip((Q[:, 1] - 1540) / 40) * clip((140 - r) / 30)
        Q = widen(Q, wc)
        print("bulk: neck about (%.0f, %.0f) x%.2f: head %d, collar %d positions" % (
            c[0], c[2], a.neck, int((wh > 0).sum()), int((wc > 0).sum())))
        entries[2] = bytes(head)
    if a.waist:
        # --waist DY: the trousers' waist and the belt up (low-rise RE9 trousers: the belt 35 under Leon's, the torso
        # long and the legs short): heights from 990 to 1320 piecewise, 1090 to 1090 + DY (the shirt above shorter)
        ys, yd = [990.0, 1090.0, 1320.0], [990.0, 1090.0 + a.waist, 1320.0]
        body = clip((330 - ax) / 60)
        inside = (Q[:, 1] > ys[0]) & (Q[:, 1] < ys[-1])  # (np.interp holds its ends outside: only inside)
        Q[:, 1] += np.where(inside, np.interp(Q[:, 1], ys, yd) - Q[:, 1], 0.0) * body
    for i in np.nonzero(np.abs(Q - P).max(1) > 0.05)[0]:
        G.set_position(b0, int(i), Q[i])
    if a.matte:
        # (DevJunior's device with v20, 10.12.2026: "tiene un brillo que parece que le echaron aceite") the parts of
        # model 0 made by skin_body_fbx took the template part's header: flag 3 with a second texture (0xD, the old
        # body's shine map; after --prune 1 any texture): drawn without it, as the disc's plain parts (0, 0xFF)
        n = 0
        for p in G.parts(bytes(b0)):
            if b0[p + 0xB] & 1 or b0[p + 0xD] != 0xFF:
                b0[p + 0xB] = 0
                b0[p + 0xD] = 0xFF
                n += 1
        print("bulk: model 0 matte, %d parts without their second texture" % n)
    entries[0] = bytes(b0)
    if a.throat and a.throat != 1.0:
        # (v20: "el cuello se ve delgado en cierta parte") the head's throat lay back at z 0..27 under the jaw
        # (skin_head_fbx tucked it into Leon's old high collar), the RE9 shirt's open collar 40..60 in front of it: the
        # neck's front half (z over its middle, -50) from 1500 up to the jaw brought forward by the factor --throat,
        # in full up to 1600, fading out to 1625 (the chin and jaw, the beard under it, stay)
        hb = bytearray(entries[2])
        H = G.positions(bytes(hb)).astype(np.float64)
        cz = -50.0
        w = clip((1625 - H[:, 1]) / 25) * clip((H[:, 2] - cz) / 20)
        sel = np.nonzero(w > 0)[0]
        for i in sel:
            z2 = cz + (H[i, 2] - cz) * (1.0 + (a.throat - 1.0) * w[i])
            G.set_position(hb, int(i), np.array([H[i, 0], H[i, 1], z2]))
        entries[2] = bytes(hb)
        print("bulk: throat forward x%.2f, %d positions" % (a.throat, len(sel)))
    print("bulk: shoulders +%.0f, back +%.0f, waist +%.0f" % (a.shoulders, a.back, a.waist))


def follow(entries, a):
    """The positions of model --entry's parts with textures --mats (a harness on a shirt) take the weight entry of the
    nearest position of the parts with --from (the shirt) within --near mm, the normals drawn with them too: in the
    game's pose (arms down) they bend with the cloth under them instead of the shirt, its armpits weighted to the upper
    arms, rising over them (DevJunior's device and the RE9 body, 10.12.2026: the front straps under the shirt; in the
    rest pose the harness lies 1..20 mm over it)."""
    import skin_slim as S
    from scipy.spatial import cKDTree
    b = bytearray(entries[a.entry])
    P = G.positions(bytes(b))
    mine, theirs = set(), set()
    for p, tris in S.part_lists(bytes(b)):
        t = b[p + 0xC]
        for tr in tris:
            (mine if t in a.mats else theirs if t in a.src else set()).update(int(r[0]) for r in tr)
    mine, theirs = np.array(sorted(mine)), np.array(sorted(theirs - mine))
    if not len(mine) or not len(theirs):
        print("follow: nothing")
        return
    vo = struct.unpack_from(">I", b, 0x30)[0]
    no = struct.unpack_from(">I", b, 0x34)[0]
    d, j = cKDTree(P[theirs]).query(P[mine])
    new = {}
    for i, dist, k in zip(mine, d, j):
        if dist <= a.near:
            new[int(i)] = struct.unpack_from(">H", b, vo + int(theirs[k]) * 8 + 6)[0]
    for i, w in new.items():
        struct.pack_into(">H", b, vo + i * 8 + 6, w)
    if struct.unpack_from(">I", b, 0x20)[0] & 0x20000000:  # s8 normals carry the weight entry too
        rec = 4 if struct.unpack_from(">I", b, 0x20)[0] & 0x80000000 else 3
        for p in G.parts(bytes(b)):
            size = struct.unpack_from(">I", b, p + 0x18)[0]
            s0, e = p + 0x20, p + 0x20 + size
            while s0 < e and b[s0] != 0:
                cnt = struct.unpack_from(">H", b, s0 + 1)[0]
                for c in range(cnt):
                    pi, ni = struct.unpack_from(">HH", b, s0 + 3 + c * rec * 2)
                    if pi in new:
                        b[no + ni * 4 + 3] = new[pi] & 0xFF
                s0 += 3 + cnt * rec * 2
    entries[a.entry] = bytes(b)
    print("follow: entry %d, %d of %d positions of textures %s weighted as the nearest of %s (within %.0f)" % (
        a.entry, len(new), len(mine), a.mats, a.src, a.near))


def tuck(entries, a):
    """The positions of model --entry's parts with textures --mats (a shirt) pulled in behind those with --over (a
    harness lying on it), seen from a centre in the chest (--centre x,y,z): directions in cells of --cell degrees
    (azimuth and elevation), each cell the outermost distance of the harness there (its corners and points on its
    triangles), widened by --widen cells (a shirt triangle that spans a strap with its corners beside it goes under
    too); a shirt position in such a cell further out than that, by at most --reach, goes to --gap behind it along its
    direction from the centre, the pull fading over --fade mm below --low (the trousers' waist). DevJunior's device
    and the RE9 body of "Leon No Jacket.blend", 10.12.2026: the reduced shirt lay over the harness's straps."""
    import skin_slim as S
    b = bytearray(entries[a.entry])
    P = G.positions(bytes(b)).astype(np.float64)
    C = np.array(a.centre, np.float64)
    used, pts = set(), []
    for p, tris in S.part_lists(bytes(b)):
        t = b[p + 0xC]
        for tr in tris:
            ids = [int(r[0]) for r in tr]
            if t in a.mats:
                used.update(ids)
            elif t in a.over:
                A, B, D = P[ids[0]], P[ids[1]], P[ids[2]]
                for w in ((1, 0, 0), (0, 1, 0), (0, 0, 1), (.5, .5, 0), (0, .5, .5), (.5, 0, .5), (1/3., 1/3., 1/3.)):
                    pts.append(w[0] * A + w[1] * B + w[2] * D)
    if not used or not pts:
        print("tuck: nothing")
        return

    def cells(X):
        v = X - C
        r = np.linalg.norm(v, axis=1)
        az = np.degrees(np.arctan2(v[:, 0], v[:, 2]))
        el = np.degrees(np.arcsin(np.clip(v[:, 1] / np.maximum(r, 1e-9), -1, 1)))
        return np.floor((az + 180) / a.cell).astype(int), np.floor((el + 90) / a.cell).astype(int), r

    Q = np.array(pts)
    ia, ie, rq = cells(Q)
    na, ne = int(np.ceil(360 / a.cell)) + 1, int(np.ceil(180 / a.cell)) + 1
    grid = np.full((na, ne), -1.0)
    np.maximum.at(grid, (ia, ie), rq)
    wide = grid.copy()
    for da in range(-a.widen, a.widen + 1):
        for de in range(-a.widen, a.widen + 1):
            wide = np.maximum(wide, np.roll(np.roll(grid, da, 0), de, 1))
    sel = np.array(sorted(used))
    ja, je, rs = cells(P[sel])
    rv = wide[ja % na, np.clip(je, 0, ne - 1)]
    want = rv - a.gap
    hit = (rv > 0) & (rs > want) & (rs - rv < a.reach)
    fade = np.clip((P[sel, 1] - (a.low - a.fade)) / max(a.fade, 1e-9), 0, 1)
    moved = 0
    most = 0.0
    for k in np.nonzero(hit)[0]:
        i = int(sel[k])
        d = (P[i] - C) / max(rs[k], 1e-9)
        nr = rs[k] + (want[k] - rs[k]) * fade[k]
        if rs[k] - nr > 0.05:
            G.set_position(b, i, C + d * nr)
            moved += 1
            most = max(most, rs[k] - nr)
    entries[a.entry] = bytes(b)
    print("tuck: entry %d, %d of %d positions of textures %s pulled in behind %s, at most %.1f" % (
        a.entry, moved, len(sel), a.mats, a.over, most))


def lift(entries, a):
    """Positions of model --entry's parts with textures --mats lying under the surface of its parts with --over (a
    shoulder strap under a shirt that its reduction made a few millimetres fuller; DevJunior's device, 10.12.2026)
    moved out along their normals to --gap over it (searched --reach along the normal), each push shared as a maximum
    with the lifted positions within --radius (a strap moves as one piece, it does not crumple)."""
    import skin_slim as S
    from scipy.spatial import cKDTree
    b = bytearray(entries[a.entry])
    P = G.positions(bytes(b)).astype(np.float64)
    nn = struct.unpack_from(">H", b, 0x3A)[0]
    no = struct.unpack_from(">I", b, 0x34)[0]
    if struct.unpack_from(">I", b, 0x20)[0] & 0x20000000:
        N = np.frombuffer(bytes(b), ">i1", nn * 4, no).reshape(-1, 4)[:, :3] / 64.0
    else:
        N = np.frombuffer(bytes(b), ">i2", nn * 4, no).reshape(-1, 4)[:, :3] / 16384.0
    acc = np.zeros_like(P)
    cover = []
    for p, tris in S.part_lists(bytes(b)):
        t = b[p + 0xC]
        for tr in tris:
            if t in a.mats:
                for r in tr:
                    acc[int(r[0])] += N[int(r[1])]
            elif t in a.over:
                cover.append([P[int(r[0])] for r in tr])
    sel = np.nonzero(np.linalg.norm(acc, axis=1) > 1e-9)[0]
    if not len(sel) or not cover:
        print("lift: nothing to lift")
        return
    T = np.array(cover)
    D = acc[sel] / np.linalg.norm(acc[sel], axis=1, keepdims=True)
    if a.under:
        # (--under) the other way round: --mats (a shirt) pulled in under --over (the harness lying on it): along
        # their inward normal, the over surface found within --reach, the position put --gap under it
        D = -D
    t = raycast(T, P[sel] - D * 1.0, D, nearest=not a.under)
    push = np.where(np.isfinite(t) & (t < a.reach), t - 1.0 + a.gap, 0.0)
    push = np.clip(push, 0.0, None)
    tree = cKDTree(P[sel])
    sm = np.array([push[tree.query_ball_point(P[i], a.radius)].max() for i in sel])
    for k, i in enumerate(sel):
        if sm[k] > 0.05:
            G.set_position(b, int(i), P[i] + D[k] * sm[k])
    entries[a.entry] = bytes(b)
    print("lift: entry %d, %d of %d positions of textures %s %s %s, at most %.1f" % (
        a.entry, int((sm > 0.05).sum()), len(sel), a.mats, "in under" if a.under else "out from under", a.over,
        float(sm.max())))


def tone(entries, a):
    """The skin of texture --slot of palette --tpl to the skin tone of texture --like (TPL:SLOT) (DevJunior's device,
    10.12.2026: "las texturas de sus brazos y cuerpo no coinciden": Leon's arms darker and browner than Dante's face):
    each colour channel scaled so that the skin-like texels (red over green over blue, not too dark) have the other's
    mean, details kept; at least --size wide (upscaled). A changed image is no longer one of the disc's, so an HD
    texture pack does not put Leon's own back over it."""
    def skin_mean(img):
        c = img[..., :3]
        m = (img[..., 3] > 128) & (c[..., 0] > c[..., 1]) & (c[..., 1] > c[..., 2]) & (c[..., 0] > 60) & \
            (c[..., 0] - c[..., 2] > 15)
        return c[m].mean(0) if m.sum() > 50 else c[img[..., 3] > 128].mean(0)

    def load(t, k):
        hdr, dat = G.tpl_images(entries[t])[k]
        return hdr, np.asarray(U.decode_gx(*struct.unpack_from(">HHI", hdr), dat).convert("RGBA")).astype(np.float32)

    lt, _, ls = a.like.partition(":")
    _, ref = load(int(lt), int(ls))
    want = skin_mean(ref)
    hdr, img = load(a.tpl, a.slot)
    have = skin_mean(img)
    gain = np.clip(want / np.maximum(have, 1.0), 0.5, 2.2)
    img[..., :3] = np.clip(img[..., :3] * gain[None, None], 0, 255)
    im = Image.fromarray(img.astype(np.uint8), "RGBA")
    if im.size[0] < a.size:
        f = a.size // im.size[0]
        im = im.resize((im.size[0] * f, im.size[1] * f), Image.LANCZOS)
    imgs = G.tpl_images(entries[a.tpl])
    imgs[a.slot] = G.encode_image(im, imgs[a.slot][0])
    entries[a.tpl] = G.build_tpl(imgs)
    print("tone: palette %d texture %d, skin %s -> %s (gain %s), %dx%d" % (
        a.tpl, a.slot, np.round(have).tolist(), np.round(want).tolist(), np.round(gain, 2).tolist(), *im.size))


def turned(b, cos_least=0.0):
    """Per non-empty part of model b: (header offset, triangles, the mask of those whose corner order points against
    their normals (cosine below -cos_least))."""
    import skin_slim as S
    lists = S.part_lists(b)
    P = G.positions(b).astype(np.float64)
    u = lambda o: struct.unpack_from(">I", b, o)[0]
    nn = struct.unpack_from(">H", b, 0x3A)[0]
    if u(0x20) & 0x20000000:
        N = np.frombuffer(b, ">i1", nn * 4, u(0x34)).reshape(-1, 4)[:, :3] / 64.0
    else:
        N = np.frombuffer(b, ">i2", nn * 4, u(0x34)).reshape(-1, 4)[:, :3] / 16384.0
    out = []
    for p, tris in lists:
        if not tris:
            out.append((p, tris, np.zeros(0, bool)))
            continue
        r = np.array(tris)
        g = np.cross(P[r[:, 1, 0]] - P[r[:, 0, 0]], P[r[:, 2, 0]] - P[r[:, 0, 0]])
        vn = N[r[:, :, 1]].sum(1)
        gl, vl = np.linalg.norm(g, axis=1), np.linalg.norm(vn, axis=1)
        ok = (gl > 1e-9) & (vl > 1e-9)
        cos = np.where(ok, (g * vn).sum(1) / np.maximum(gl * vl, 1e-12), 0.0)
        out.append((p, tris, ok & (cos < -cos_least)))
    return out


def inside_out(P, tris, N=None, outward=0):
    """Closed pieces of a part (triangles joined by their positions, nearly every edge shared by two) whose volume by
    their corner order is negative: drawn inside out (normals and corners both turned: a gem, a chain link); their
    triangles turned. Returns (triangles, pieces turned, the indices of the triangles in closed pieces, of those
    turned (per piece))."""
    n = len(tris)
    parent = {}

    def find(x):
        while parent.setdefault(x, x) != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for t in tris:
        a0, b0, c0 = (int(r[0]) for r in t)
        for x, y in ((a0, b0), (b0, c0)):
            rx, ry = find(x), find(y)
            if rx != ry:
                parent[rx] = ry
    groups = {}
    for k, t in enumerate(tris):
        groups.setdefault(find(int(t[0][0])), []).append(k)
    out = list(tris)
    turned_n = 0
    closed, inside = set(), []
    for ks in groups.values():
        if len(ks) < 4:
            continue
        edges = {}
        for k in ks:
            ids = [int(r[0]) for r in tris[k]]
            for i in range(3):
                e = tuple(sorted((ids[i], ids[(i + 1) % 3])))
                edges[e] = edges.get(e, 0) + 1
        if sum(1 for v in edges.values() if v == 2) < 0.9 * len(edges):
            # open: with `outward`, a small one in front of or beside the body (a gem on an amulet) whose triangles
            # all face the body's middle line (x 0, z -22) is turned to face away from it
            shared = sum(1 for v in edges.values() if v == 2) / max(len(edges), 1)
            # (a shell like the gem, 0.83 of its edges shared; not a strap loop's 4-triangle inner side)
            if outward and N is not None and 20 <= len(ks) <= outward and shared >= 0.6:
                r = np.array([tris[k] for k in ks])
                A, B, C = P[r[:, 0, 0]], P[r[:, 1, 0]], P[r[:, 2, 0]]
                gn = np.cross(B - A, C - A)
                gn /= np.maximum(np.linalg.norm(gn, axis=1, keepdims=True), 1e-9)
                cen = (A + B + C).mean(0) / 3.0
                away = np.array([cen[0], 0.0, cen[2] + 22.0])
                if np.linalg.norm(away) > 90.0:
                    away /= np.linalg.norm(away)
                    if float((gn @ away).mean()) < -0.5 and float((N[r[:, :, 1]].sum(1) @ away).mean()) < 0:
                        for k in ks:
                            t = out[k]
                            out[k] = (t[0], t[2], t[1])
                        turned_n += 1
                        inside.append(ks)
            continue  # open (a face, a sleeve): no inside to tell
        closed.update(ks)
        T = np.array([[P[int(r[0])] for r in tris[k]] for k in ks])
        T = T - T.reshape(-1, 3).mean(0)
        vol = float(np.einsum("ij,ij->i", T[:, 0], np.cross(T[:, 1], T[:, 2])).sum()) / 6.0
        area = float(np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1).sum()) / 2.0
        if vol < -0.02 * area ** 1.5:
            for k in ks:
                t = out[k]
                out[k] = (t[0], t[2], t[1])
            turned_n += 1
            inside.append(ks)
    return out, turned_n, closed, inside


def wind(entries, a):
    """Triangles turned the wrong way made right (DevJunior's device, 10.12.2026: Dante's face and chain drawn wrong):
    the game culls the back of every triangle (GX, as CubeEvil4 Studio's check with STUDIO_CULL=back), so a triangle
    whose corners run the other way round than its normals say is invisible from outside (the XPS face: 697 of 703).
    Per part of every model: such triangles (cosine below --cos) get two corners swapped; left are parts with a share
    of them under --least, two-sided ones (a share near half: hair cards drawn from both sides) and, with --disc, parts
    the disc's same model has as they are (the same triangles and the same number turned: the game's own)."""
    import skin_slim as S
    disc = None
    if a.disc:
        darc = U.Archive(Path(a.disc).read_bytes(), ">")
        disc = [darc.entry(i) for i in range(len(darc.offsets))]
    for e in range(len(entries)):
        b = entries[e]
        if a.entries and e not in a.entries:
            continue
        try:
            parts = turned(b, a.cos)
        except Exception:
            continue
        same = set()
        if disc and e < len(disc):
            try:
                same = {(len(t), int(m.sum())) for _, t, m in turned(disc[e], a.cos) if t}
            except Exception:
                same = set()
        kept, changed = [], False
        P = G.positions(b).astype(np.float64)
        flip_n, keep_n = set(), set()  # normals of the pieces turned inside out, of everything else
        nn_ = struct.unpack_from(">H", b, 0x3A)[0]
        no_ = struct.unpack_from(">I", b, 0x34)[0]
        if struct.unpack_from(">I", b, 0x20)[0] & 0x20000000:
            Nn = np.frombuffer(b, ">i1", nn_ * 4, no_).reshape(-1, 4)[:, :3] / 64.0
        else:
            Nn = np.frombuffer(b, ">i2", nn_ * 4, no_).reshape(-1, 4)[:, :3] / 16384.0
        for p, tris, bad in parts:
            if not tris or (len(tris), int(bad.sum())) in same:
                kept.append(tris)
                continue
            closed = set()
            if a.closed:
                # closed pieces by their volume (their normals may be turned with them), the rest by its normals
                tris, n, closed, inside = inside_out(P, tris, Nn, a.outward)
                flipped_ks = set()
                for ks in inside:
                    # the piece's normals turned too when they now point against its corners (a chain link: both
                    # were inward), not when they pointed out already (the XPS face: corners alone wrong)
                    r = np.array([tris[k] for k in ks])
                    g = np.cross(P[r[:, 1, 0]] - P[r[:, 0, 0]], P[r[:, 2, 0]] - P[r[:, 0, 0]])
                    if float((g * Nn[r[:, :, 1]].sum(1)).sum(1).mean()) < 0:
                        flipped_ks.update(ks)
                for k, t in enumerate(tris):
                    (flip_n if k in flipped_ks else keep_n).update(int(r[1]) for r in t)
                if n:
                    changed = True
                    print("wind: entry %d, texture %d: %d closed pieces inside out, turned" % (e, b[p + 0xC], n))
            bad = np.array([bool(x) and k not in closed for k, x in enumerate(bad)])
            share = float(bad.sum()) / max(len(tris) - len(closed), 1)
            if bad.any() and not (share < a.least or 0.35 <= share <= 0.65):
                tris = [(t[0], t[2], t[1]) if bad[k] else t for k, t in enumerate(tris)]
                changed = True
                print("wind: entry %d, texture %d: %d of %d triangles turned" % (e, b[p + 0xC], int(bad.sum()),
                                                                                 len(tris)))
            kept.append(tris)
        if changed:
            only = flip_n - keep_n
            if only:
                # their normals pointed inside with them: turned too (only those no other triangle uses)
                bb = bytearray(b)
                no = struct.unpack_from(">I", bb, 0x34)[0]
                s8 = bool(struct.unpack_from(">I", bb, 0x20)[0] & 0x20000000)
                for i in only:
                    if s8:
                        for c in range(3):
                            o = no + i * 4 + c
                            bb[o] = (-struct.unpack_from(">b", bb, o)[0]) & 0xFF
                    else:
                        for c in range(3):
                            o = no + i * 8 + c * 2
                            v = struct.unpack_from(">h", bb, o)[0]
                            struct.pack_into(">h", bb, o, max(-32768, min(32767, -v)))
                b = bytes(bb)
                print("wind: entry %d: %d normals of the pieces turned inside out turned with them" % (e, len(only)))
            entries[e] = S.rebuild(b, kept)
    return entries


def trim(entries, a):
    """The triangles of model --entry with textures --mats whose middle lies below --below or above --above go
    (Leon's trousers and shoes under other ones); with --behind Z those further back than Z and with --wider X those
    further out than |X| go, below --keep-above only (a shirt under a coat: its front and collar are all one sees)."""
    import skin_slim as S
    b = entries[a.entry]
    P = G.positions(b)
    kept, gone = [], 0
    for p, tris in S.part_lists(b):
        if b[p + 0xC] not in a.mats:
            kept.append(tris)
            continue
        keep = []
        for t in tris:
            c = P[[r[0] for r in t]].mean(0)
            low = a.keep_above is None or c[1] < a.keep_above
            if (a.below is not None and c[1] < a.below) or (a.above is not None and c[1] > a.above) or \
                    (a.behind is not None and low and c[2] < a.behind) or \
                    (a.wider is not None and low and abs(c[0]) > a.wider) or \
                    (a.below is None and a.above is None and a.behind is None and a.wider is None):
                gone += 1
                continue
            keep.append(t)
        kept.append(keep)
    entries[a.entry] = S.rebuild(b, kept)
    print("trim: entry %d, %d triangles of textures %s gone" % (a.entry, gone, a.mats))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="what", required=True)
    j = sub.add_parser("jacket")
    j.add_argument("skin")
    j.add_argument("out")
    j.add_argument("--into", type=int, default=6)
    j.add_argument("--mats", default="5,0", help="the body's shirt and arms textures (Leon pl08: 5, 0)")
    j.add_argument("--colour", default="62,17,18")
    j.add_argument("--size", type=int, default=1024)
    j.add_argument("--gap", type=float, default=13.0)
    j.add_argument("--hem", type=float, default=1150.0)
    j.add_argument("--sleeve", type=float, default=395.0)
    j.add_argument("--open", type=float, default=58.0)
    j.add_argument("--open-flare", type=float, default=0.06)
    j.add_argument("--neck", type=float, default=1665.0, help="no row above this")
    j.add_argument("--lapel", type=float, default=75.0)
    j.add_argument("--lapel-lo", type=float, default=1400.0)
    j.add_argument("--sleeve-from", type=float, default=175.0)
    j.add_argument("--waist", type=float, default=1430.0, help="above this the rows climb over the shoulders")
    j.add_argument("--row", type=float, default=22.0, help="the rows' spacing below --waist")
    j.add_argument("--up-rows", type=int, default=10)
    j.add_argument("--neck-r", type=float, default=78.0, help="the neckline's distance from the neck's axis")
    j.add_argument("--cols", type=int, default=64)
    j.add_argument("--lining-cols", type=int, default=12)
    j.add_argument("--collar-open", type=float, default=38.0, help="the collar leaves this angle each side of the "
                   "front free (degrees)")
    j.add_argument("--relief", type=float, default=1.0)
    j.add_argument("--preview", help="the texture as a PNG")
    t = sub.add_parser("shirt")
    t.add_argument("skin")
    t.add_argument("out")
    t.add_argument("--mat", type=int, default=5)
    t.add_argument("--neck", type=float, default=1574.0)
    t.add_argument("--neck-r", type=float, default=82.0, help="the collar: within this of the neck's axis")
    t.add_argument("--v-low", type=float, default=1485.0)
    t.add_argument("--v-width", type=float, default=70.0)
    t.add_argument("--colour", default="30,29,30")
    t.add_argument("--skin-colour", dest="skin_colour", default="174,128,98")
    t.add_argument("--sleeve-hem", type=float, default=325.0)
    t.add_argument("--entry", type=int, default=0, help="the model with the shirt (Leon pl08: 0; the RE9 shirt: 12)")
    t.add_argument("--cloth-colour", help="R,G,B: the shirt in this colour first (a texture of one flat colour)")
    t.add_argument("--wrinkles", type=float, default=0.0, help="soft creases at the waist, armpits, elbows (0..1)")
    t.add_argument("--bake", type=float, default=0.0, help="the shirt's form lit into the texture (0..1)")
    t.add_argument("--blur", type=float, default=90.0, help="the old shirt's shade blurred by size / this (smaller: "
                   "plainer)")
    t.add_argument("--folds", type=float, default=0.8, help="how much of that shade stays (0 flat .. 1)")
    t.add_argument("--drop", type=lambda v: [int(x) for x in v.split(",") if x], default=[],
                   help="the body's parts with these textures go (Leon pl08's shoulder holster: 6)")
    t.add_argument("--neck-reach", type=float, default=0.0, help="the head's neck longer at its lower edge")
    t.add_argument("--size", default="1024x512")
    t.add_argument("--preview")
    bl = sub.add_parser("bullets")
    bl.add_argument("skin")
    bl.add_argument("out")
    bl.add_argument("--into", type=int, default=12)
    bl.add_argument("--strap-mat", type=int, default=6, help="the harness's texture (its chest strap carries them)")
    bl.add_argument("--strap-y", type=float, default=1408.0)
    bl.add_argument("--strap-entry", type=int, default=0, help="the model the strap is in (the body: 0)")
    bl.add_argument("--count", type=int, default=8)
    bl.add_argument("--spacing", type=float, default=14.0)
    bl.add_argument("--radius", type=float, default=5.2)
    bl.add_argument("--height", type=float, default=30.0)
    bl.add_argument("--replace", action="store_true", help="the model's own parts go")
    bl.add_argument("--neck-tube", action="store_true", help="also a throat of skin under a head that has none in front")
    bl.add_argument("--skin-colour", default="166,122,93")
    ar = sub.add_parser("armor")
    ar.add_argument("skin")
    ar.add_argument("out")
    ar.add_argument("--into", type=int, default=12)
    ar.add_argument("--mat", type=int, default=5, help="the body's shirt")
    ar.add_argument("--strap-x", type=float, default=82.0)
    ar.add_argument("--strap-w", type=float, default=40.0)
    ar.add_argument("--cross-y", type=lambda v: [float(x) for x in v.split(",")], default=[1300.0, 1250.0])
    ar.add_argument("--loops", type=lambda v: [float(x) for x in v.split(",")], default=[1520.0, 1455.0])
    ar.add_argument("--clear", type=lambda v: [int(x) for x in v.split(",") if x], default=[],
                    help="entries whose parts go first (a costume part whose textures were another palette's)")
    ar.add_argument("--pad-from", type=float, default=150.0)
    ar.add_argument("--pad-to", type=float, default=300.0)
    ar.add_argument("--size", type=int, default=512)
    ar.add_argument("--parts", type=lambda v: set(v.split(",")), default={"straps", "pads", "pouches"},
                    help="which: straps (and the straps across with buckles), pads, pouches")
    ar.add_argument("--pad-gap", type=float, default=10.0, help="the pads' distance over the sleeve")
    ar.add_argument("--preview")
    be = sub.add_parser("belt")
    be.add_argument("skin")
    be.add_argument("out")
    be.add_argument("--into", type=int, default=12)
    be.add_argument("--mat", type=int, default=8, help="the trousers' texture (Leon pl08: 8)")
    be.add_argument("--y", type=float, default=1030.0, help="the belt's mean height")
    be.add_argument("--tilt", type=float, default=55.0, help="half its rise round the hips")
    be.add_argument("--phase", type=float, default=-0.9, help="where it is highest (radians)")
    be.add_argument("--gap", type=float, default=7.0)
    be.add_argument("--width", type=float, default=36.0)
    be.add_argument("--front-buckle", type=float, default=-25.0, help="degrees round from the front (+: Leon's left)")
    be.add_argument("--back-buckle", type=float, default=-150.0)
    be.add_argument("--pouch", type=float, default=-120.0)
    be.add_argument("--colour", default="70,46,32")
    rt = sub.add_parser("retex")
    rt.add_argument("skin")
    rt.add_argument("out")
    rt.add_argument("--slot", type=int, required=True, help="the texture of palette 1 (Leon pl08's holster: 6)")
    rt.add_argument("--colour", default="72,28,26")
    rt.add_argument("--size", default="512x512")
    rt.add_argument("--detail", type=float, default=1.3)
    rt.add_argument("--relief", type=float, default=0.6)
    rt.add_argument("--cut", type=float, default=400.0)
    i4 = sub.add_parser("i4", help="alpha masks (I8) of a palette as I4: half the bytes, 16 steps")
    i4.add_argument("skin")
    i4.add_argument("out")
    i4.add_argument("--tpl", type=int, default=3)
    i4.add_argument("--min-texels", type=int, default=65536)
    bk = sub.add_parser("bulk")
    bk.add_argument("skin")
    bk.add_argument("out")
    bk.add_argument("--inflate", type=float, default=0.0)
    bk.add_argument("--shoulders", type=float, default=0.0)
    bk.add_argument("--back", type=float, default=0.0)
    bk.add_argument("--neck", type=float, default=1.0)
    bk.add_argument("--back-profile", default="")
    bk.add_argument("--waist", type=float, default=0.0)
    bk.add_argument("--matte", action="store_true")
    bk.add_argument("--throat", type=float, default=0.0)
    bk.add_argument("--front-profile", default="")
    fo = sub.add_parser("follow")
    fo.add_argument("skin")
    fo.add_argument("out")
    fo.add_argument("--entry", type=int, default=0)
    fo.add_argument("--mats", type=lambda v: [int(x) for x in v.split(",") if x], required=True)
    fo.add_argument("--from", dest="src", type=lambda v: [int(x) for x in v.split(",") if x], required=True)
    fo.add_argument("--near", type=float, default=35.0)
    tk = sub.add_parser("tuck")
    tk.add_argument("skin")
    tk.add_argument("out")
    tk.add_argument("--entry", type=int, default=0)
    tk.add_argument("--mats", type=lambda v: [int(x) for x in v.split(",") if x], required=True)
    tk.add_argument("--over", type=lambda v: [int(x) for x in v.split(",") if x], required=True)
    tk.add_argument("--centre", type=lambda v: [float(x) for x in v.split(",")], default=[0.0, 1330.0, -20.0])
    tk.add_argument("--cell", type=float, default=2.0)
    tk.add_argument("--widen", type=int, default=2)
    tk.add_argument("--gap", type=float, default=3.0)
    tk.add_argument("--reach", type=float, default=60.0)
    tk.add_argument("--low", type=float, default=1150.0)
    tk.add_argument("--fade", type=float, default=60.0)
    lf = sub.add_parser("lift")
    lf.add_argument("skin")
    lf.add_argument("out")
    lf.add_argument("--entry", type=int, default=0)
    lf.add_argument("--mats", type=lambda v: [int(x) for x in v.split(",") if x], required=True)
    lf.add_argument("--over", type=lambda v: [int(x) for x in v.split(",") if x], required=True)
    lf.add_argument("--gap", type=float, default=2.5)
    lf.add_argument("--reach", type=float, default=30.0)
    lf.add_argument("--radius", type=float, default=20.0)
    lf.add_argument("--under", action="store_true", help="--mats in under --over instead of out over it")
    tn = sub.add_parser("tone")
    tn.add_argument("skin")
    tn.add_argument("out")
    tn.add_argument("--tpl", type=int, default=1)
    tn.add_argument("--slot", type=int, required=True)
    tn.add_argument("--like", required=True, help="TPL:SLOT, the texture whose skin tone to take (Dante: 3:23)")
    tn.add_argument("--size", type=int, default=128, help="at least this wide (upscaled)")
    wd = sub.add_parser("wind")
    wd.add_argument("skin")
    wd.add_argument("out")
    wd.add_argument("--entries", type=lambda v: [int(x) for x in v.split(",") if x], default=[])
    wd.add_argument("--cos", type=float, default=0.0, help="a triangle facing against its normals beyond this")
    wd.add_argument("--least", type=float, default=0.005, help="a part's share of them below this: left")
    wd.add_argument("--outward", type=int, default=0, help="with --closed: open pieces up to this many triangles "
                    "facing the body's middle line turned away from it (a gem on an amulet)")
    wd.add_argument("--closed", action="store_true", help="also closed pieces drawn inside out (inside_out)")
    wd.add_argument("--disc", help="the disc's archive: its own parts (texture and triangle count) are left")
    rl = sub.add_parser("relax")
    rl.add_argument("skin")
    rl.add_argument("out")
    rl.add_argument("--entry", type=int, default=12)
    rl.add_argument("--mats", type=lambda v: [int(x) for x in v.split(",") if x], default=[])
    rl.add_argument("--y", type=float, default=1540.0)
    rl.add_argument("--r", type=float, default=110.0)
    rl.add_argument("--iters", type=int, default=4)
    rl.add_argument("--lam", type=float, default=0.5)
    tr = sub.add_parser("trim")
    tr.add_argument("skin")
    tr.add_argument("out")
    tr.add_argument("--entry", type=int, default=0)
    tr.add_argument("--mats", type=lambda v: [int(x) for x in v.split(",")], required=True)
    tr.add_argument("--below", type=float)
    tr.add_argument("--above", type=float)
    tr.add_argument("--behind", type=float)
    tr.add_argument("--wider", type=float)
    tr.add_argument("--keep-above", type=float)
    cl = sub.add_parser("classic")
    cl.add_argument("skin")
    cl.add_argument("out")
    cl.add_argument("--src", required=True, help="the disc's pl00.drs (Leon's jacket: entry 6 and the sleeves in 0)")
    cl.add_argument("--into", type=int, default=6)
    cl.add_argument("--sleeve-mats", type=lambda v: [int(x) for x in v.split(",")], default=[3])
    cl.add_argument("--main", type=int, default=3, help="the jacket's colour texture (the lining's: the other)")
    cl.add_argument("--cut", type=float, default=400.0, help="the sleeves end at this |x| (rolled up)")
    cl.add_argument("--colour", default="58,15,16")
    cl.add_argument("--detail", type=float, default=1.0)
    cl.add_argument("--relief", type=float, default=0.8)
    cl.add_argument("--size", type=int, default=1024)
    cl.add_argument("--harness-mats", type=lambda v: [int(x) for x in v.split(",") if x], default=[6],
                    help="the body's shoulder holster (pl08: 6): moved into the jacket's model, over it")
    cl.add_argument("--harness-gap", type=float, default=3.0)
    cl.add_argument("--harness-from", help="FILE:ENTRY:MATS the holster from another skin (pl08.drs:0:6)")
    cl.add_argument("--arms-from", help="FILE:ENTRY:MATS bare arms from another skin into the body (pl08.drs:0:0)")
    cl.add_argument("--drop-body", type=lambda v: [int(x) for x in v.split(",") if x], default=[],
                    help="the body's parts with these textures go first (the disc pl00's long sleeves: 3)")
    cl.add_argument("--inside-near", type=float, default=45.0, help="the body's positions within this of the jacket and poking through go under it")
    a = ap.parse_args(argv)
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    if a.what == "bullets":
        mesh, img = bullets(entries, a)
        k = add_texture(entries, img)
        tpl = entries[a.into]
        model, ne, bones = build(tpl, [(mesh, k)], entries[BODY], keep_old=not a.replace, head=entries[2])
        entries[a.into] = model
        print("bullets: %d positions, %d triangles into entry %d (its own parts kept), texture %d" % (
            len(mesh.V), len(mesh.Fc), a.into, k))
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "belt":
        mesh, img = hip_belt(entries, a)
        k = add_texture(entries, img)
        model, ne, bones = build(entries[a.into], [(mesh, k)], entries[BODY], keep_old=True)
        entries[a.into] = model
        print("belt: %d positions, %d triangles into entry %d, texture %d; bones %s" % (
            len(mesh.V), len(mesh.Fc), a.into, k, bones))
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "retex":
        retex(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "i4":
        imgs = G.tpl_images(entries[a.tpl])
        for k, (hdr, dat) in enumerate(imgs):
            h, w, fmt = struct.unpack_from(">HHI", hdr)
            if fmt != 0x1 or w * h < a.min_texels:
                continue
            base = U.decode_gx(h, w, fmt, dat).convert("L")
            levels = [base] + [base.resize(sz, Image.BOX) for sz in H.mip_sizes(w, h)[1:]] if hdr[0x22] > hdr[0x21] \
                else [base]
            imgs[k] = H.encode_levels([im.convert("RGB") for im in levels], 0x0, hdr,
                                      lambda im: H.enc_i4(im))
            print("palette %d image %d: I8 -> I4 %dx%d, %d -> %d bytes" % (a.tpl, k, w, h, len(dat), len(imgs[k][1])))
        entries[a.tpl] = G.build_tpl(imgs)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "bulk":
        bulk(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "follow":
        follow(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "tuck":
        tuck(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "lift":
        lift(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "tone":
        tone(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "wind":
        wind(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "relax":
        relax(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "trim":
        trim(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "classic":
        src = U.Archive(Path(a.src).read_bytes(), ">")
        classic(entries, src, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    if a.what == "armor":
        for e in a.clear:
            blob = bytearray(entries[e])
            G.empty_parts(blob, lambda m: True)
            entries[e] = bytes(blob)
            print("entry %d: its parts emptied" % e)
        mesh, img = armor(entries, a)
        k = add_texture(entries, img)
        model, ne, bones = build(entries[a.into], [(mesh, k)], entries[BODY], keep_old=True)
        entries[a.into] = model
        print("armor: %d positions, %d triangles into entry %d, texture %d; bones %s" % (
            len(mesh.V), len(mesh.Fc), a.into, k, bones))
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        if a.preview:
            img.save(a.preview)
        return
    if a.what == "shirt":
        shirt(entries, a)
        body = U.build_body(entries, arc.types)
        Path(a.out).write_bytes(U.build_archive(arc, body))
        print("%s: data part %d bytes" % (a.out, len(body)))
        return
    a.mats = [int(v) for v in a.mats.split(",")]
    mesh = jacket(entries, a)
    tex = paint_jacket(mesh, a.size, [float(v) for v in a.colour.split(",")], a)
    if a.preview:
        Image.fromarray(tex).save(a.preview)
    k = add_texture(entries, Image.fromarray(tex, "RGBA"))
    template = entries[a.into] if entries[a.into] and any(not G.is_empty(entries[a.into], p)
                                                          for p in G.parts(entries[a.into])) else entries[BODY]
    model, ne, bones = build(template, [(mesh, k)], entries[BODY])
    entries[a.into] = model
    print("jacket: %d positions, %d triangles, texture %d (%dx%d); %d weight entries, bones %s" % (
        len(mesh.V), len(mesh.Fc), k, a.size, a.size, ne, bones))
    body = U.build_body(entries, arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("%s: data part %d bytes (the player's places hold %d)" % (a.out, len(body), 0x800000))


if __name__ == "__main__":
    main()
