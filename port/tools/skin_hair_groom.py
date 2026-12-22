#!/usr/bin/env python3
"""A hair of its own for Leon, card by card (DevJunior, 22.12.2026: a hybrid of the classic hair, remastered, not the
remake's): a parting on his left, a long straight curtain over the right eye, a shorter one on the left, the ears free,
the nape short. No mod's hair mesh is used: the cards follow the skin's own skull.

    skin_hair_groom.py IN.drs OUT.drs [--seed N] [--volume MM] [--cards MM] [--strands FILE [--locks N]]

The strands start along the parting, run over the skull to the brow's height and hang straight from there; six layers,
the inner ones wide and dense, the outer ones in locks, a few loose hairs. The hair texture (colour, mask: entry 3) is
the one skin_head_swap.py left, with the mask of skin_hair_strands.py (its five cards side by side, roots below). The
weights, the game's hair chains among them, come from the hair that was there. Skins never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

C = np.array([0.0, 1752.0, -12.0])  # the middle of the skull
EQ = 1768.0                          # from here the hair hangs
# the mask's cards: u from, to; v of the tips, the roots (in parts of the texture)
DENSE = [(7 / 512, 121 / 512, .372, .975), (125 / 512, 232 / 512, .396, .97)]
LOCK = [(247 / 512, 321 / 512, .412, .965), (414 / 512, 504 / 512, .402, .965)]
WISP = (336 / 512, 388 / 512, .43, .955)
# the height of the tips by the direction (0: the face, < 0: his right side)
TIPS = np.array([(-180, 1650), (-150, 1654), (-126, 1672), (-113, 1708), (-106, 1748), (-95, 1750), (-89, 1726),
                 (-76, 1714), (-58, 1704), (-40, 1690), (-26, 1678), (-14, 1676), (-3, 1692),
                 (30, 1742), (38, 1726), (52, 1710), (72, 1708), (88, 1724), (95, 1750), (106, 1748), (113, 1708),
                 (126, 1672), (150, 1654), (180, 1650)], float)
RIGHT, LEFT = -3.0, 31.0             # the inner edges of the two curtains


def parting(z, real=True):
    """Where the parting runs (x) by how far to the front: measured on the strand hair, or the own groom's."""
    return np.interp(z, [-45, 0, 15, 30, 45, 82], [17, 22, 24, 28, 31, 30]) if real else 12.0 + .048 * z


def unit(v):
    return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)


def around(az, el=0.0):
    a, e = np.radians(az), np.radians(el)
    return np.array([np.sin(a) * np.cos(e), np.sin(e), np.cos(a) * np.cos(e)])


class Skull:
    """How far out the head reaches in a direction (without the ears and the nose)."""

    def __init__(self, head):
        from scipy.spatial import cKDTree
        P = G.positions(head)
        ear = (np.abs(P[:, 0]) > 71) & (P[:, 1] < 1786) & (P[:, 2] < 15)
        P = P[(P[:, 1] > 1728) & ~ear]
        d = P - C
        r = np.linalg.norm(d, axis=1)
        grid = unit(np.random.default_rng(1).normal(size=(6000, 3)))
        near = cKDTree(d / r[:, None]).query_ball_point(grid, 0.16)
        top = np.array([r[n].max() if n else np.nan for n in near])
        ok = ~np.isnan(top)
        self.grid, self.r = grid[ok], top[ok]
        self.tree = cKDTree(self.grid)
        near = self.tree.query_ball_point(self.grid, 0.22)
        self.r = np.array([self.r[n].mean() for n in near])

    def __call__(self, d):
        dist, j = self.tree.query(d, k=8)
        w = 1.0 / (dist + 0.02)
        return (self.r[j] * w).sum(-1) / w.sum(-1)


def slerp(a, b, t):
    o = np.arccos(np.clip(a @ b, -1, 1))
    if o < 1e-4:
        return np.repeat(a[None], len(t), 0)
    return (np.sin((1 - t) * o)[:, None] * a + np.sin(t * o)[:, None] * b) / np.sin(o)


def strand(skull, az, lift, volume, rng, n, long=0.0, loose=1.0, lean=0.0, wave=0.0, real=False):
    """Points of one strand's middle, from the parting to the tip, and how far along each is."""
    edge = RIGHT if az < 10 else LEFT
    back = np.clip((abs(az) - abs(edge)) / (118.0 - abs(edge)), 0, 1) ** 0.9
    u = np.clip(back + rng.uniform(-.05, .07), 0, 1)
    side = -1.0 if az < 10 else 1.0
    root = unit(np.array([parting(82.0 - 124.0 * u, real) + side * 1.0, 0, 0]) + np.array([0, 1812.0 + 46.0 * np.sin(np.pi * min(1, .02 + .74 * u)),
                82.0 - 124.0 * u]) - C)
    mid = np.array([np.sin(np.radians(az)) * 88, EQ - C[1], np.cos(np.radians(az)) * 104])
    mid = unit(mid)
    tip = np.interp(az, TIPS[:, 0], TIPS[:, 1]) + long
    arc = np.arccos(np.clip(root @ mid, -1, 1)) * 100.0
    hang = max(EQ - tip, 2.0)
    k = max(4, int(round(n * arc / (arc + hang))))
    t = np.linspace(0, 1, k)
    d = slerp(root, mid, t)
    s = t * arc
    rise = 1.0 - (1.0 - np.clip(s / 34.0, 0, 1)) ** 2
    flat = 1.0 - .45 * np.exp(-((abs(az) - 100.0) / 13.0) ** 2)
    volume = volume * flat
    over = (2.0 + (lift * volume - 2.0) * rise) * loose
    top = C + d * (skull(d) + over)[:, None]
    m = max(3, n - k + 1)
    h = np.linspace(0, 1, m)[1:]
    last = top[-1]
    out = np.array([last[0] - C[0], last[2] - C[2]])
    # it leaves the skull the way it came and turns down at once; the tips lean in a little
    sl = top[-1] - top[-2]
    sl = sl / max(np.linalg.norm(sl), 1e-6)
    belly = np.sin(np.pi * np.clip(h * 1.15, 0, 1)) * min(3.0, hang * .05)
    shrink = 1.0 + belly / 100.0 - (0.085 if abs(az) < 100 else 0.27) * h ** 1.6 + wave * np.sin(2.6 * np.pi * h) * h
    # the curtains sweep on towards the nose as they fall, most in front
    turn = np.radians(-np.sign(az) * 7.0 * np.clip((95.0 - abs(az)) / 60.0, 0, 1) * np.clip((abs(az) - 12.0) / 18.0, -1, 1)
                      + lean * h) * h
    ox, oz = out[0] * np.cos(turn) + out[1] * np.sin(turn), out[1] * np.cos(turn) - out[0] * np.sin(turn)
    down = np.column_stack([C[0] + ox * shrink, last[1] - hang * h, C[2] + oz * shrink])
    # the sideways swing of the curtain dies out
    sw = np.array([sl[0], 0, sl[2]]) * min(9.0, hang * .16)
    down += sw[None] * (1 - np.exp(-3 * h))[:, None]
    line = np.vstack([top, down])
    for _ in range(2):  # no kink at the brow's height
        line[1:-1] = .25 * line[:-2] + .5 * line[1:-1] + .25 * line[2:]
    seg = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
    return line, seg / seg[-1]


def groom(skull, volume, step, seed, under=False):
    rng = np.random.default_rng(seed)
    V, N, T, tris = [], [], [], []

    def card(line, along, half, uv, mirror, bow):
        tan = unit(np.gradient(line, axis=0))
        out = unit((line - C) * np.array([1.25, .55, 1.0]))
        side = unit(np.cross(tan, out))
        w = half * np.interp(along, [0, .12, .4, 1], [.55, .75, 1, .95])
        u0, u1, vt, vr = uv
        if mirror:
            u0, u1 = u1, u0
        b = len(V)
        for i in range(len(line)):
            for c in (-1, 0, 1):
                p = line[i] + side[i] * w[i] * c - out[i] * bow * abs(c)
                V.append(p)
                N.append(unit(out[i] * 1.0 + side[i] * .22 * c))
                T.append((u0 + (u1 - u0) * (c + 1) / 2, 1.0 - (vr + (vt - vr) * along[i])))
        for i in range(len(line) - 1):
            for c in (0, 1):
                a = b + 3 * i + c
                tris.append([(a, a, a), (a + 1, a + 1, a + 1), (a + 3, a + 3, a + 3)])
                tris.append([(a + 1, a + 1, a + 1), (a + 4, a + 4, a + 4), (a + 3, a + 3, a + 3)])

    # layer: how high, spacing, half width, cards of the mask, how much longer the tips
    layers = [(.22, 1.35, 13.0, DENSE, 6.0), (.42, 1.15, 12.0, DENSE, 2.0), (.60, 1.0, 11.0, DENSE, 0.0),
              (.76, 1.0, 10.0, DENSE + LOCK, 1.0), (.90, 1.0, 9.0, LOCK + DENSE, 3.0), (1.0, 1.5, 8.0, LOCK, 5.0)]
    if under:  # only a coat close to the skull, under a hair that has its own shape: no gap shows the head
        layers = [(.10, .9, 13.0, DENSE, 14.0), (.24, .9, 13.0, DENSE, 10.0), (.58, .55, 8.0, DENSE, 0.0),
                  (.80, .55, 7.0, DENSE, 0.0)]
    for k, (lift, gap, half, cards, up) in enumerate(layers):
        az = LEFT + rng.uniform(0, 3)
        while az < 360 + RIGHT:
            a = az if az <= 180 else az - 360
            if under and (LEFT - 2 > a > RIGHT - 45 or 0 < a < 44):
                az += 2.0
                continue
            lock = np.floor((az + 3.1 * k) / 7.5)
            lr = np.random.default_rng(int(lock) * 31 + 7 + 977 * k)
            off = (az + 3.1 * k - (lock + .5) * 7.5) / 3.75           # -1 .. 1 across the lock: its middle is the longest
            aim = a - off * 3.75 * (.30 + .30 * lift) + rng.normal(0, .7)
            point = 9.0 * lift * abs(off) ** 1.5
            aim = min(aim, RIGHT + 1.5) if a < 10 else max(aim, LEFT - 1.5)
            line, along = strand(skull, aim, lift + rng.uniform(-.05, .05), volume, rng, 13,
                                 lean=lr.normal(0, 5.5) * (.4 + .6 * lift) + rng.normal(0, 1.2), wave=lr.normal(0, .012),
                                 real=under, long=up + lr.uniform(-9, 14) * (.3 + .7 * lift) + point + rng.uniform(-3, 5))
            if under and k > 1:
                # the parting itself: short locks from the line up and over, diving under the strands' beginnings
                seg = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
                at = np.linspace(0, rng.uniform(40, 54), 7)
                line = np.stack([np.interp(at, seg, line[:, c]) for c in range(3)], 1)
                line -= unit(line - C) * (np.interp(at / at[-1], [0, .45, 1], [0, 0, 1]) * 9.0)[:, None]
                along = .27 + .30 * at / at[-1]
            card(line, .16 + .84 * along if under and k < 2 else along, half * rng.uniform(.9, 1.1), cards[rng.integers(len(cards))], rng.random() < .5, .9)
            az += np.degrees(step * gap / 95.0) * rng.uniform(.85, 1.15)
    # loose hairs: thin, a little off the rest, over the parting's front too
    for i in range(0 if under else 44):
        a = rng.choice([rng.uniform(-100, RIGHT + 9), rng.uniform(LEFT - 11, 100), rng.uniform(120, 240)])
        a = a if a <= 180 else a - 360
        line, along = strand(skull, a, 1.0, volume + 1.5, rng, 13, long=rng.uniform(-8, 14),
                             lean=rng.normal(0, 8), wave=rng.normal(0, .02))
        card(line, along, 2.6, WISP, rng.random() < .5, 0)
    return np.array(V), np.array(N), np.array(T), np.array(tris)


def from_strands(path, head, cards, points, seed, wide):
    """Cards along the locks of a real strand hair (RE4 Remake .strands.20): its roots laid on the skull (size and
    place by nearest points), strands that run together gathered into `cards` locks, each lock a ribbon along its
    middle as wide as the lock."""
    from scipy.cluster.vq import kmeans2
    from scipy.spatial import cKDTree
    import strands_to_cards as SC
    S = SC.read_strands(path)
    roots = np.array([q[0] for q in S]) * 1000.0
    P = G.positions(head)
    P = P[P[:, 1] > 1690.0]
    k, t = 1.0, np.array([0.0, P[:, 1].max() - roots[:, 1].max(), 0.0])
    sub, tree = roots[::7], cKDTree(P)
    for _ in range(60):
        d, j = tree.query(sub * k + t)
        w = d < np.percentile(d, 85)
        x, y = sub[w], P[j[w]]
        mx, my = x.mean(0), y.mean(0)
        k = ((x - mx) * (y - my)).sum() / ((x - mx) ** 2).sum()
        t = my - k * mx
    Q = np.array([SC.resample(q * 1000.0 * k + t, points) for q in S if len(q) > 3])
    long = np.linalg.norm(np.diff(Q, axis=1), axis=2).sum(1)
    Q = Q[long > 28.0]
    print("%d strands, scale %.4f, moved by %s, the roots %.1f mm from the skull in the middle"
          % (len(Q), k, np.round(t, 1), np.median(d)))
    rng = np.random.default_rng(seed)
    w = np.interp(np.linspace(0, 1, points), [0, .5, 1], [.8, 1.0, 1.3])[None, :, None]
    F = (Q * w).reshape(len(Q), -1)
    mid, lab = kmeans2(F, F[rng.choice(len(F), cards, replace=False, p=(lambda p: p / p.sum())(long[long > 28.0] ** 1.5))], iter=6, minit="matrix")
    V, N, T, tris = [], [], [], []
    for c in range(cards):
        q = Q[lab == c]
        if len(q) < 4:
            continue
        line = q.mean(0)
        line[1:-1] = .25 * line[:-2] + .5 * line[1:-1] + .25 * line[2:]
        # the longest strands of the lock give the tip
        line[-1] = .5 * line[-1] + .5 * np.percentile(q[:, -1], 50, axis=0) + .25 * (line[-1] - line[-2])
        tan = unit(np.gradient(line, axis=0))
        out = unit((line - C) * np.array([1.25, .55, 1.0]))
        side = unit(np.cross(tan, out))
        off = np.abs(((q - line[None]) * side[None]).sum(2))
        half = np.clip(wide * np.sqrt((off ** 2).mean(0)) + 1.2, 2.2, 15.0)
        half = np.convolve(np.r_[half[0], half, half[-1]], [.25, .5, .25], "valid")
        along = np.r_[0, np.cumsum(np.linalg.norm(np.diff(line, axis=0), axis=1))]
        along /= along[-1]
        isl = DENSE[rng.integers(2)] if rng.random() < .55 or half.max() > 9 else LOCK[rng.integers(2)]
        u0, u1, vt, vr = isl
        need = min(1.0, half.max() * 2 * 6.0 / 512 / (u1 - u0))  # six texels a millimetre: every hair equally fine
        a = u0 + (u1 - u0) * (1 - need) * rng.random()
        ua, ub = a, a + (u1 - u0) * need
        if rng.random() < .5:
            ua, ub = ub, ua
        # the outside of the lock, not its middle: it covers what lies under it
        line = line + out * (1.0 + .5 * np.abs(((q - q.mean(0)) * out[None]).sum(2)).mean(0))[:, None]
        # a lock starts under the others; only the roots by the parting and the crown show their dark
        reach = np.linalg.norm(np.diff(line, axis=0), axis=1).sum()
        r = line[0] - np.array([parting(line[0][2]), 0, 0])
        part = np.exp(-(max(0.0, abs(r[0]) - 20.0) / 12.0) ** 2) * np.clip((r[1] - 1806.0) / 20.0, 0, 1)
        # by the parting a lock reaches back to the line and lies down on the skull there (a lock's middle starts short)
        pull = np.interp(along, [0, .14, .30], [1.0, .5, 0.0])[:, None] * part
        back = -unit(line[1] - line[0])
        line = line + back * pull * min(13.0, abs(r[0]) * .75 + 3.0) - out * pull * 3.0
        first = .40 - .16 * part
        dip = np.interp(along, [0, .16, .34], [1.0, .45, 0.0]) * (1.0 - part)
        line = line - out * (dip * min(6.0, .08 * reach))[:, None]
        half = half * np.interp(along, [0, .2, 1], [.6, 1, 1])
        b = len(V)
        for i in range(points):
            for x, u in ((-1, ua), (1, ub)):
                V.append(line[i] + side[i] * half[i] * x - out[i] * .035 * half[i] ** 2 / 2)
                N.append(unit(out[i] + side[i] * .22 * x))
                T.append((u, 1.0 - (vr + (vt - vr) * (first + (1.0 - first) * along[i] ** (1.0 - .35 * part)))))
        for i in range(points - 1):
            a = b + 2 * i
            tris.append([(a,) * 3, (a + 1,) * 3, (a + 2,) * 3])
            tris.append([(a + 1,) * 3, (a + 3,) * 3, (a + 2,) * 3])
    return np.array(V), np.array(N), np.array(T), np.array(tris)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--seed", type=int, default=4)
    ap.add_argument("--volume", type=float, default=17.0, help="how high the hair stands over the skull")
    ap.add_argument("--cards", type=float, default=8.0, help="from card to card")
    ap.add_argument("--strands", help="a RE4 Remake strand hair (.strands.20) to follow instead of the own groom")
    ap.add_argument("--locks", type=int, default=950)
    ap.add_argument("--points", type=int, default=9)
    ap.add_argument("--wide", type=float, default=1.9)
    ap.add_argument("--physics", type=float, default=0.6, help="how much of the old hair's swing it takes over")
    a = ap.parse_args()
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    e = [arc.entry(i) for i in range(len(arc.offsets))]
    if a.strands:
        V, N, T, tris = from_strands(a.strands, e[2], a.locks, a.points, a.seed, a.wide)
        v, n, t, r = groom(Skull(e[2]), a.volume, a.cards, a.seed, under=True)
        tris = np.concatenate([tris, r + len(V)])
        V, N, T = np.concatenate([V, v]), np.concatenate([N, n]), np.concatenate([T, t])
    else:
        V, N, T, tris = groom(Skull(e[2]), a.volume, a.cards, a.seed)
    old = bytearray(e[5])
    struct.pack_into(">I", old, 0x20, struct.unpack_from(">I", old, 0x20)[0] | 0x20000000)  # s8 normals
    parts = list(G.parts(old))
    old[parts[0]:parts[0] + 0x18] = old[parts[1]:parts[1] + 0x18] if len(parts) > 1 else old[parts[0]:parts[0] + 0x18]
    new = H.build_hair(bytes(old), V, N, T, tris)
    k = H.skin_weights(new, e[5], physics=a.physics)
    e[5] = bytes(new)
    body = U.build_body(e, arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("hair: %d cards' triangles, %d positions, %d weight entries, bones %s; data %d bytes"
          % (len(tris), len(G.positions(e[5])), k[0], k[2], len(body)))


if __name__ == "__main__":
    main()
