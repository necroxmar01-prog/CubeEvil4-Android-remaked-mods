#!/usr/bin/env python3
"""Less forehead under a Leon skin's fringe (DevJunior, 02.12.2026: "ayúdame a que no se le vea mucha frente"): the
hair's front strands are combed over the gap where the forehead shows and brought a little down. Only the hair's
positions (entry 5) move; its triangles, normals, weights (the hair physics) and every other entry keep their bytes.

  skin_fringe.py IN.drs OUT.drs [--close MM] [--drop MM] [--report]

Where the forehead shows comes from the model itself: the head (entry 2) is looked at from the front, the hair's
triangles drawn into a depth map (0.5 mm); a forehead position (above the brows, below the hairline) shows where no
hair lies more than 2 mm in front of it. The gap's middle (x) and its top (the parting's end) come from those.
 --close  the strands either side of the gap move toward its middle, up to this far at the brows; nothing at the
          gap's top (the roots stay), fading with the distance from the gap (a 30 mm wide band), front strands only
 --drop   the front strands' tips this far down (and a third of it forward, away from the skin), roots fixed
The forehead's share that shows (front and 17 degrees from above) is printed before and after.

Disc and mod files never go into the repository; this script only reads and writes the paths given."""
import argparse
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import uhd_skin_convert as U  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_face as F  # noqa: E402

HEAD, HAIR = 2, 5
RES = 0.5


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def triangle_indices(blob):
    """Every triangle the model draws as its three position indices (n x 3; strips, lists, quads)."""
    import struct
    u = lambda o: struct.unpack_from(">I", blob, o)[0]
    per = 4 if u(0x20) & 0x80000000 else 3
    out = []
    p = u(0x1C)
    for _ in range(struct.unpack_from(">H", blob, 0x1A)[0]):
        s, e = p + 0x20, p + 0x20 + u(p + 0x18)
        while s < e and blob[s] != 0:
            op, cnt = blob[s], struct.unpack_from(">H", blob, s + 1)[0]
            idx = [struct.unpack_from(">H", blob, s + 3 + k * per * 2)[0] for k in range(cnt)]
            s += 3 + cnt * per * 2
            if op == 0x98:
                out += [(idx[k], idx[k + 1], idx[k + 2]) for k in range(cnt - 2)]
            elif op == 0x90:
                out += [(idx[k], idx[k + 1], idx[k + 2]) for k in range(0, cnt, 3)]
            elif op == 0x80:
                for k in range(0, cnt, 4):
                    out += [(idx[k], idx[k + 1], idx[k + 2]), (idx[k], idx[k + 2], idx[k + 3])]
        p = e
    return np.array(out, int).reshape(-1, 3)


def forehead(head):
    H = np.asarray(G.positions(head), float)
    m = (H[:, 1] > 1742) & (H[:, 1] < 1830) & (H[:, 2] > 55) & (np.abs(H[:, 0]) < 45)
    return H[m]


def visible(fore, tris, tilt=0.0):
    """Which forehead positions show from the front (the view `tilt` radians from above)."""
    c, s = np.cos(tilt), np.sin(tilt)

    def rot(Q):
        Q = Q.copy()
        y, z = Q[..., 1] - 1720.0, Q[..., 2].copy()
        Q[..., 1] = y * c + z * s + 1720.0
        Q[..., 2] = -y * s + z * c
        return Q

    Fr, T = rot(fore), rot(tris)
    x0, y0, W, Hh = -90.0, 1650.0, int(180 / RES), int(220 / RES)
    zb = np.full((Hh, W), -1e9)
    for t in T:
        xs, ys = (t[:, 0] - x0) / RES, (t[:, 1] - y0) / RES
        ix0, ix1 = int(max(0, np.floor(xs.min()))), int(min(W - 1, np.ceil(xs.max())))
        iy0, iy1 = int(max(0, np.floor(ys.min()))), int(min(Hh - 1, np.ceil(ys.max())))
        if ix1 < ix0 or iy1 < iy0:
            continue
        gx, gy = np.meshgrid(np.arange(ix0, ix1 + 1) + 0.5, np.arange(iy0, iy1 + 1) + 0.5)
        (ax, ay), (bx, by), (cx, cy) = zip(xs, ys)
        d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(d) < 1e-9:
            continue
        l1 = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / d
        l2 = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / d
        l3 = 1 - l1 - l2
        inside = (l1 >= -0.02) & (l2 >= -0.02) & (l3 >= -0.02)
        z = l1 * t[0, 2] + l2 * t[1, 2] + l3 * t[2, 2]
        sub = zb[iy0:iy1 + 1, ix0:ix1 + 1]
        np.maximum(sub, np.where(inside, z, -1e9), out=sub)
    ix, iy = ((Fr[:, 0] - x0) / RES).astype(int), ((Fr[:, 1] - y0) / RES).astype(int)
    ok = (ix >= 0) & (ix < W) & (iy >= 0) & (iy < Hh)
    vis = np.ones(len(Fr), bool)
    vis[ok] = zb[iy[ok], ix[ok]] < Fr[ok, 2] + 2.0
    return vis


def report(tag, fore, tris):
    shares = [visible(fore, tris, t).mean() * 100 for t in (0.0, 0.3)]
    print("%s: forehead showing %.1f %% from the front, %.1f %% from above" % (tag, *shares))
    return shares


def comb(P, gap, close_bang, close_other, drop, bang_side):
    """The front strands toward the gap's middle and down (see the module's text)."""
    gx, gtop, gbot, zf = gap
    x, y, z = P[:, 0], P[:, 1], P[:, 2]
    front = smoothstep(zf - 45, zf - 20, z)
    # how far down the strand: 0 at the gap's top (the parting's roots), 1 at the brows; below the brows (the tips
    # over the eyes) fading again, so a fringe covering an eye keeps covering that one only
    down = smoothstep(gtop + 6, gbot + 15, y) * smoothstep(gbot - 18, gbot - 2, y)
    side = np.sign(gx - x)
    close = np.where(np.sign(x - gx) == bang_side, close_bang, close_other)
    band = np.exp(-0.5 * ((x - gx) / 30.0) ** 2)
    out = P.copy()
    # a strand never crosses the middle: the move shrinks to the distance left to it
    move = np.minimum(close * band * down * front, np.abs(gx - x))
    out[:, 0] += side * move
    tip = smoothstep(gtop, gbot - 10, y) * front * (np.sign(x - gx) == bang_side)
    out[:, 1] -= drop * tip
    out[:, 2] += drop / 3.0 * tip
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inp")
    ap.add_argument("out")
    ap.add_argument("--close", type=float, default=34.0, help="the fringe's side (the side whose front hair hangs "
                    "lowest, over an eye) toward the gap, mm")
    ap.add_argument("--close-other", type=float, default=8.0, help="the other side toward the gap, mm")
    ap.add_argument("--drop", type=float, default=8.0, help="the fringe side's strands down, mm")
    a = ap.parse_args(argv)
    arc = U.Archive(Path(a.inp).read_bytes(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    head, hair = entries[HEAD], entries[HAIR]
    fore = forehead(head)
    P = np.asarray(G.positions(hair), float)
    tri = triangle_indices(hair)
    tris = P[tri]
    report("before", fore, tris)
    vis = visible(fore, tris)
    if vis.sum() < 5:
        print("the forehead hardly shows: nothing to comb")
        Path(a.out).write_bytes(Path(a.inp).read_bytes())
        return
    V = fore[vis]
    gap = (float(np.median(V[:, 0])), float(np.percentile(V[:, 1], 97)), float(np.percentile(V[:, 1], 3)),
           float(fore[:, 2].max()))
    print("gap: middle x %.0f, its top y %.0f, its bottom y %.0f (forehead front z %.0f)" % gap)
    zf = gap[3]
    fr = P[P[:, 2] > zf - 30]
    lo = [np.percentile(fr[np.sign(fr[:, 0] - gap[0]) == k, 1], 2) for k in (-1, 1)]
    bang = -1 if lo[0] < lo[1] else 1
    print("the fringe hangs on the %s side (its front hair down to y %.0f, the other side %.0f)"
          % ("-x" if bang < 0 else "+x", min(lo), max(lo)))
    Q = comb(P, gap, a.close, a.close_other, a.drop, bang)
    moved = np.linalg.norm(Q - P, axis=1)
    print("hair: %d of %d positions moved, at most %.1f" % ((moved > 0.25).sum(), len(P), moved.max()))
    report("after", fore, Q[tri])
    entries[HAIR] = F.set_positions(hair, Q)
    data = U.build_archive(arc, U.build_body(entries, arc.types))
    Path(a.out).write_bytes(data)
    print("written %s (%d bytes)" % (a.out, len(data)))


if __name__ == "__main__":
    main()
