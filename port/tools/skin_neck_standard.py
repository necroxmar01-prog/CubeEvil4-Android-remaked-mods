#!/usr/bin/env python3
"""One neck for all of Leon's skins: brings a skin's head down (or up) to the standard height.

All skins share the game's skeleton, so the standard is a height above the floor (DevJunior, 26.12.2026: "Baja el cuello
aún se ve muy alto, crea un standar"; the measure is the Requiem skin's, v25, which he had corrected twice):

    chin 1602 (42 above the neck's bone, 1560)

A collar that reaches the chin (the game's own Leon's) hides the neck: there the chin stays above its edge.

    skin_neck_standard.py measure FILE.drs...
    skin_neck_standard.py apply IN.drs OUT.drs [--chin 1602] [--collar-up 12]

The head (entry 2), eyes (4), hair (5) and whatever the clothes hang on the head (a hat) go down whole; the neck is
shortened between the chin and the throat's pit, which stays; what would then stand out of the collar is drawn in.
"""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parent), str(Path(__file__).resolve().parents[1])]
import skin_body_fbx as B  # noqa: E402
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

CHIN, PIT, HEAD_BONE, AXIS = 1602., 1505., 4, -20.
smooth = lambda t: (lambda u: u * u * (3 - 2 * u))(np.clip(t, 0, 1))


def load(path):
    arc = U.Archive(Path(path).read_bytes(), '>')
    return arc, [bytes(arc.entry(i)) for i in range(len(arc.offsets))]


def sample(entries, which, n):
    t = np.concatenate([np.asarray(q[1], float) for e in which if len(entries[e]) >= 200 for q in B.model_corners(entries[e])])
    r = np.random.default_rng(0)
    a = np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1)
    return np.einsum('tc,tcj->tj', r.dirichlet((1, 1, 1), n), t[r.choice(len(t), n, p=a / a.sum())])


def chin(entries):
    """The height at which the front line of the face leaves the chin for the throat."""
    h = sample(entries, (2,), 300000)
    h = h[np.abs(h[:, 0]) < 5]
    ys = np.arange(1570, 1660, 1.)
    z = np.array([h[np.abs(h[:, 1] - y) < 2, 2].max(initial=-99.) for y in ys])
    front = z[(ys > 1590) & (ys < 1650)].max()
    return ys[np.where(z > front - 22)[0][0]]


def polar(p):
    return np.arctan2(p[:, 0], p[:, 2] - AXIS), np.hypot(p[:, 0], p[:, 2] - AXIS)


def head_share(blob):
    """Of each point, how much of it hangs on the head's bone and those above it."""
    w, at = G.model_weights(blob), struct.unpack_from('>I', blob, 0x30)[0]
    n = len(G.positions(blob))
    return np.array([sum(r for b, r in w[struct.unpack_from('>H', blob, at + i * 8 + 6)[0]] if b == HEAD_BONE or 27 <= b < 90)
                     for i in range(n)])


def write(blob, old, new):
    b = bytearray(blob)
    for i in np.where(np.abs(new - old).max(1) > .02)[0]:
        G.set_position(b, int(i), new[i])
    return bytes(b)


def collar(entries, na=72, step=5.):
    """The clothes' innermost point round the neck, by angle and height."""
    c = sample(entries, (0, 6), 900000)
    a, r = polar(c)
    m = (c[:, 1] > 1480) & (c[:, 1] < 1680) & (r < 125) & (r > 25)
    grid = np.full((na, 40), np.inf)
    np.minimum.at(grid, (((a[m] + np.pi) / (2 * np.pi) * na).astype(int) % na, ((c[m, 1] - 1480) / step).astype(int)), r[m])
    return grid


def standard(entries, goal=CHIN):
    """The chin's height for this skin: the standard's, or just above a collar closed in front."""
    g = collar(entries)
    front = g[33:39, :30]
    edge = [1480 + 5 * (np.where(np.isfinite(c))[0].max() + 1) for c in front if np.isfinite(c).any()]
    return max(goal, np.median(edge) + 12) if len(edge) == len(front) else goal


def lift(entries, up, r0=85., r1=112.):
    """The collar higher by `up`: all from its edge, nothing at the chest and on the shoulders."""
    for e in (0, 6):
        p = G.positions(entries[e]).astype(float)
        _, r = polar(p)
        q = p.copy()
        q[:, 1] += up * smooth((p[:, 1] - 1505) / 85) * smooth((r1 - r) / (r1 - r0)) * (p[:, 1] < 1660)
        entries[e] = write(entries[e], p, q)


def draw_in(p, grid, gap=3.5, na=72):
    """The neck's points kept inside the collar; above its edge the change fades out."""
    a, r = polar(p)
    ai, yi = ((a + np.pi) / (2 * np.pi) * na).astype(int) % na, ((p[:, 1] - 1480) / 5).astype(int)
    d = np.zeros(len(p))
    lim = np.min([grid[(ai + k) % na, np.clip(yi, 0, 39)] for k in (-1, 0, 1)], 0)
    below = (p[:, 1] > 1480) & (p[:, 1] < 1660)
    d[below] = np.clip(r - (lim - gap), 0, 30)[below]
    top = np.zeros(na)
    edge = np.array([1480 + 5 * (np.where(np.isfinite(g))[0].max() + 1) if np.isfinite(g).any() else 0 for g in grid])
    near = below & (p[:, 1] > edge[ai] - 14)
    np.maximum.at(top, ai[near], d[near])
    top = np.convolve(np.r_[top[-3:], top, top[:3]], np.array([1, 2, 3, 4, 3, 2, 1]) / 16, 'valid')
    fade = smooth(1 - (p[:, 1] - edge[ai]) / 28) * (p[:, 1] > edge[ai] - 14)
    d = np.minimum(np.maximum(d, top[ai] * fade), np.clip(r - 22, 0, None))
    s = (r - d) / np.maximum(r, 1e-6)
    q = p.copy()
    q[:, 0] *= s
    q[:, 2] = AXIS + (p[:, 2] - AXIS) * s
    return q, d


def apply(entries, goal=CHIN):
    at = chin(entries)
    down = at - standard(entries, goal)
    if abs(down) < 7:   # near enough: not touched
        return at, 0., 0
    drop = lambda p: p - np.c_[np.zeros(len(p)), down * smooth((p[:, 1] - PIT) / (at - 8 - PIT)), np.zeros(len(p))]
    old = G.positions(entries[2]).astype(float)
    new, d = draw_in(drop(old), collar(entries))
    entries[2] = write(entries[2], old, new)
    for e in (4, 5):
        if len(entries[e]) > 64:
            p = G.positions(entries[e]).astype(float)
            entries[e] = write(entries[e], p, p - [0, down, 0])
    for e in (0, 6):   # a hat, glasses
        p = G.positions(entries[e]).astype(float)
        on = (head_share(entries[e]) > .9) & (p[:, 1] > 1660)
        if on.any():
            q = p.copy()
            q[on, 1] -= down
            entries[e] = write(entries[e], p, q)
    return at, down, int((d > .5).sum())


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument('what', choices=('measure', 'apply'))
    a.add_argument('files', nargs='+')
    a.add_argument('--chin', type=float, default=CHIN)
    a.add_argument('--collar-up', type=float, default=0.)
    o = a.parse_args()
    if o.what == 'measure':
        for f in o.files:
            c = chin(load(f)[1])
            print(f'{f}: chin {c:.0f}, {c - standard(load(f)[1], o.chin):+.0f} from the standard')
        return
    if len(o.files) != 2:
        a.error('apply takes IN.drs OUT.drs')
    arc, entries = load(o.files[0])
    if o.collar_up:
        lift(entries, o.collar_up)
    at, down, drawn = apply(entries, o.chin)
    out = U.build_archive(arc, U.build_body(entries, arc.types))
    Path(o.files[1]).parent.mkdir(parents=True, exist_ok=True)
    Path(o.files[1]).write_bytes(out)
    print(f'{o.files[1]}: chin {at:.0f} -> {chin(entries):.0f} (down {down:.0f}), {drawn} points of the neck drawn in, '
          f'data {sum(map(len, entries))}')


if __name__ == '__main__':
    main()
