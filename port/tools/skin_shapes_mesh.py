#!/usr/bin/env python3
"""The face shapes of a cutscene's head for a skin with a fine face, carried over the surfaces (DevJunior, 01.01.2027: Ada of the
"Remake Suit" does not move her mouth; he gave r105s10.evd, whose ev0201 has her 38 shapes).

    skin_shapes_mesh.py SKIN.drs OUT.drs --event r105s10.evd --event-head event/model/ev0200/ev0201.bin --entry 2
        --map 1548:1550,1588:1584,1614:1611,1647:1642,1660:1656 --eyes 1642 --blink-slots 9,10

skin_shapes.py takes the four nearest points of the event's head: on a face five times as fine as that one the skin came out in
steps and the lower lip's upper edge stayed with the upper lip. Here every point takes the movement of the nearest place on the
event's surface (between its points, not at them), smoothed along the skin's own mesh. Which lip a point belongs to follows the
mesh on both heads (the shorter way over the surface from above or from below the mouth).
--map: heights of the event's face and the skin's (chin, parting of the lips, nose tip, eyes, brow).
The lids' shapes of one eye each (--blink-slots: the one at x < 0, the one at x > 0) are made for the skin's own lids
(skin_shapes.field_blink).
--inside U0,V0,U1,V1[/...]: the event head's teeth, tongue and mouth, told by their places on its texture, go behind the skin's lips
(a skin whose lips open on nothing); they keep their own shapes. --back: how much further in. --partial SLOT:SHARE: a lid's part of the way (a look down), made from it.
Disc and mod files never go into the repository; this tool only reads and writes the paths given."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from scipy.sparse import coo_matrix, diags
from scipy.sparse.csgraph import connected_components, dijkstra
from scipy.spatial import cKDTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_shapes as SS  # noqa: E402
import skin_slim as SL  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


class Mesh:
    """A head's points welded (seams of texture and normals closed) and its largest piece in the face."""

    def __init__(self, blob, mouth):
        self.P = np.asarray(SS.gc_head(blob)[0], float)
        T = SS.model_tris(blob)
        self.W, inv = np.unique(np.round(self.P, 2), axis=0, return_inverse=True)
        self.inv = inv.ravel()
        t = self.inv[T]
        self.t = t[(t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2])]
        r, c = np.r_[self.t[:, 0], self.t[:, 1], self.t[:, 2]], np.r_[self.t[:, 1], self.t[:, 2], self.t[:, 0]]
        r, c = np.r_[r, c], np.r_[c, r]
        n = len(self.W)
        pairs = np.unique(np.stack([r, c], 1), axis=0)
        self.r, self.c = pairs[:, 0], pairs[:, 1]
        _, self.lab = connected_components(coo_matrix((np.ones(len(self.r)), (self.r, self.c)), shape=(n, n)), directed=False)
        used = np.bincount(self.lab[np.unique(self.t)])
        self.face = self.lab == used.argmax()
        # above or below the mouth, by the way over the surface
        g = coo_matrix((np.linalg.norm(self.W[self.r] - self.W[self.c], axis=1) + 1e-6, (self.r, self.c)), shape=(n, n)).tocsr()

        def seeds(y):
            q = self.face & (np.abs(self.W[:, 0]) < 14) & (np.abs(self.W[:, 1] - y) < 2.5) & (self.W[:, 2] > 30)
            return np.where(q & (self.W[:, 2] > self.W[q][:, 2].max() - 12))[0]

        above = dijkstra(g, indices=seeds(mouth + 12), min_only=True)
        below = dijkstra(g, indices=seeds(mouth - 13), min_only=True)
        self.low = below < above
        rest = ~self.face  # (loose pieces: by the nearest point of the face)
        j = cKDTree(self.W[self.face]).query(self.W[rest])[1]
        self.low[rest] = self.low[self.face][j]


def closest(Q, A, B, C, tree, k=48):
    """The nearest place of the triangles A B C to each point: triangle, barycentric weights, distance."""
    k = min(k, len(A))
    cand = np.atleast_2d(tree.query(Q, k=k)[1])
    best = np.full(len(Q), np.inf)
    tri = np.zeros(len(Q), int)
    bar = np.zeros((len(Q), 3))
    for j in range(k):
        i = cand[:, j]
        a, b, c = A[i], B[i], C[i]
        ab, ac, ap = b - a, c - a, Q - a
        d00, d01, d11 = (ab * ab).sum(1), (ab * ac).sum(1), (ac * ac).sum(1)
        d20, d21 = (ap * ab).sum(1), (ap * ac).sum(1)
        den = np.maximum(d00 * d11 - d01 * d01, 1e-12)
        v, w = (d11 * d20 - d01 * d21) / den, (d00 * d21 - d01 * d20) / den
        inside = (v >= 0) & (w >= 0) & (v + w <= 1)
        opts = [np.stack([1 - v - w, v, w], 1)]
        for p, q, ip, iq in ((a, b, 0, 1), (a, c, 0, 2), (b, c, 1, 2)):
            e = q - p
            s = np.clip(((Q - p) * e).sum(1) / np.maximum((e * e).sum(1), 1e-12), 0, 1)
            o = np.zeros((len(Q), 3))
            o[:, ip], o[:, iq] = 1 - s, s
            opts.append(o)
        for m, o in enumerate(opts):
            d = np.linalg.norm(o[:, :1] * a + o[:, 1:2] * b + o[:, 2:] * c - Q, axis=1)
            take = (d < best) & (inside if m == 0 else True)
            best[take], tri[take], bar[take] = d[take], i[take], o[take]
    return tri, bar, best


def carry(skin, event, shapes, ymap, mouth, gain=1.0, smooth=10, corner=17.0, near=14.0, far=26.0):
    e_y, s_y = np.array(ymap, float).T
    E = event.W.copy()
    E[:, 1] = np.interp(E[:, 1], e_y, s_y) + np.minimum(E[:, 1] - e_y[0], 0) + np.maximum(E[:, 1] - e_y[-1], 0)
    # the faces' fronts on each other, in depth, by column of height
    ys, sz = SS.front_profile(skin.W[skin.face], s_y[0] - 20, s_y[-1] + 40)
    ye, ez = SS.front_profile(E[event.face], s_y[0] - 20, s_y[-1] + 40, half=5.0)
    dz = np.convolve(np.pad(sz - ez, 5, mode="edge"), np.ones(11) / 11, "valid")
    E[:, 2] += np.interp(E[:, 1], ys, dz) * np.clip(E[:, 2] / 30.0, 0, 1)
    # the event's outer surface: no loose pieces, nothing inside the mouth
    hide = ~event.face
    box = np.where((np.abs(E[:, 0]) < 26) & (np.abs(E[:, 1] - mouth) < 18) & event.face)[0]
    for i in box:
        n = box[(np.abs(E[box, 0] - E[i, 0]) < 3) & (np.abs(E[box, 1] - E[i, 1]) < 4)]
        hide[i] |= E[n, 2].max() - E[i, 2] > 6.0
    t = event.t[~hide[event.t].any(1)]
    Q = skin.W
    tri, bar = np.zeros((len(Q), 3), int), np.zeros((len(Q), 3))
    dist = np.zeros(len(Q))
    for low in (False, True):
        s = skin.low == low
        tt = t[(event.low[t] == low).any(1)]
        # a triangle over the parting: its far lip's corners are not this lip's
        zone = (np.abs(E[tt][:, :, 0]).min(1) < corner) & (np.abs(E[tt][:, :, 1] - mouth).min(1) < 12)
        tt = tt[~(zone & (event.low[tt] != low).any(1))]
        A, B, C = E[tt[:, 0]], E[tt[:, 1]], E[tt[:, 2]]
        i, b, d = closest(Q[s], A, B, C, cKDTree((A + B + C) / 3))
        tri[s], bar[s], dist[s] = tt[i], b, d
    fade = 1 - np.clip((dist - near) / (far - near), 0, 1)
    # smoothed along the skin's mesh, not from lip to lip
    cut = (skin.low[skin.r] != skin.low[skin.c]) & (np.abs(Q[skin.r, 0]) < corner)
    r, c = skin.r[~cut], skin.c[~cut]
    n = len(Q)
    A = coo_matrix((np.ones(len(r)), (r, c)), shape=(n, n)).tocsr()
    deg = np.maximum(np.asarray(A.sum(1)).ravel(), 1)
    A = diags(1 / deg) @ A
    alone = np.asarray(A.sum(1)).ravel() < 0.5
    scale_y = lambda y: np.interp(y, (s_y[1:] + s_y[:-1]) / 2, np.diff(s_y) / np.diff(e_y))
    scale = scale_y(Q[:, 1])
    out = []
    first = np.full(len(event.W), -1)
    first[event.inv[::-1]] = np.arange(len(event.inv))[::-1]
    for slot, sh in enumerate(shapes):
        D = np.zeros((len(event.W), 3))
        for v, d in sh.items():
            D[event.inv[v]] = d
        got = (D[tri] * bar[:, :, None]).sum(1) * fade[:, None]
        got[:, 1] *= scale
        got *= gain if slot < 9 else 1.0
        for _ in range(smooth):
            new = 0.5 * got + 0.5 * (A @ got)
            new[alone] = got[alone]
            got = new
        out.append(got)
    return out, E, scale_y, A, alone


def corners(blob):
    """Index records of every triangle corner (position, normal[, colour], texture) and the texture places."""
    rec = np.array([t for _, tris in SL.part_lists(blob) for t in tris])
    at = struct.unpack_from(">I", blob, 0x10)[0]
    clr = rec.shape[2] == 4
    raw = np.frombuffer(blob, ">i2" if clr else ">u2", (rec[:, :, -1].max() + 1) * 2, at).reshape(-1, 2)
    return rec, raw[rec[:, :, -1]] / (256.0 if clr else 32768.0)


def add_part(b, P, N, UV, tris, image, weight):
    """The model with a part more: points P, normals N, texture places UV (one each), all on the weight entry `weight`."""
    sec = SL.sections(b)
    size, per = SL.record_sizes(b)
    if per != 4 or size["nrm"] != 4:
        raise SystemExit("the head's format: not handled")
    sc = float(1 << b[0x28])
    nv, nn = struct.unpack_from(">HH", b, 0x38)
    nt = max(r[3] for _, ts in SL.part_lists(b) for t in ts for r in t) + 1
    data = {k: bytes(b[o:o + n]) for k, (o, n) in sec.items()}
    data["vtx"] = data["vtx"][:nv * 8] + b"".join(struct.pack(">4h", *[int(round(c * sc)) for c in p], weight) for p in P)
    data["nrm"] = data["nrm"][:nn * 4] + b"".join(struct.pack(">3bB", *[int(round(c * 63)) for c in q], weight) for q in N)
    data["tex"] = data["tex"][:nt * 4] + b"".join(struct.pack(">2h", *[int(round(c * 256)) for c in t]) for t in UV)
    first = next(iter(G.parts(b)))
    hdr = bytearray(b[first:first + 0x18])
    hdr[0xC] = image
    stream = struct.pack(">BH", 0x90, len(tris) * 3)
    for t in tris:
        for i in t:
            stream += struct.pack(">4H", nv + i, nn + i, 0, nt + i)
    stream += bytes(U.align(len(stream)) - len(stream))
    end = max(p + 0x20 + struct.unpack_from(">I", b, p + 0x18)[0] for p in G.parts(b))
    data["parts"] = bytes(b[sec["parts"][0]:end]) + bytes(hdr) + struct.pack(">II", len(stream), len(tris)) + stream
    data.pop("shape", None)
    out = bytearray(b[:0x60])
    struct.pack_into(">I", out, 0x2C, 0)
    struct.pack_into(">HH", out, 0x38, nv + len(P), nn + len(N))
    struct.pack_into(">H", out, 0x1A, struct.unpack_from(">H", b, 0x1A)[0] + 1)
    for name, off in (("head", 0), ("vtx", 0x30), ("nrm", 0x34), ("clr", 0xC), ("tex", 0x10), ("wgt", 0x14), ("parts", 0x1C),
                      ("blend", 0x40), ("flip", 0x44)):
        if name in data:
            step = 4 if name in ("blend", "flip") else 32
            out += bytes(-len(out) % step)
            struct.pack_into(">I", out, off, len(out))
            out += data[name]
    return bytes(out + bytes(-len(out) % 32))


def event_palette(path, name):
    d = Path(path).read_bytes()
    at = -1
    while True:
        at = d.find(name.encode() + b"\x00", at + 1)
        if at < 0:
            raise SystemExit("%s: not in the event" % name)
        o, n = struct.unpack_from(">II", d, at + 0x30)
        if 0 < o < len(d) and d[o:o + 4] == b"\x00\x20\xaf\x30":
            return d[o:o + n]


def inside(entries, entry, palette, blob, E, tpl, rects, back, fit):
    """The event's mouth into the head's model; returns (model, [(point of the head, point of the event)])."""
    from PIL import Image
    import skin_tailor as TL
    rec, uv = corners(blob)
    img = Image.fromarray(np.asarray(U.decode_gx(*U.disc_textures(tpl)[0])).astype(np.uint8)).convert("RGB")
    sheet = Image.new("RGB", (128, 64 * len(rects)))
    ids, P, N, UV, tris, pairs = {}, [], [], [], [], []
    nb = struct.unpack_from(">I", blob, 0x34)[0]
    s8 = struct.unpack_from(">I", blob, 0x20)[0] & 0x20000000
    for k, (u0, v0, u1, v1) in enumerate(rects):
        box = [u0 * img.width, v0 * img.height, u1 * img.width, v1 * img.height]
        sheet.paste(img.resize((128, 64), Image.LANCZOS, box), (0, 64 * k))
        mid = uv.mean(1)
        for t, q in zip(rec, uv):
            m = q.mean(0)
            if not (u0 <= m[0] <= u1 and v0 <= m[1] <= v1):
                continue
            one = []
            for c, w in zip(t, q):
                key = (k,) + tuple(int(x) for x in c)
                if key not in ids:
                    ids[key] = len(P)
                    i = int(c[0])
                    n = np.array(struct.unpack_from(">3b", blob, nb + int(c[1]) * 4), float) if s8 else \
                        np.array(struct.unpack_from(">3h", blob, nb + int(c[1]) * 8), float)
                    N.append(n / max(np.linalg.norm(n), 1e-6))
                    P.append(E[i] - np.array([0, 0, back]))
                    UV.append(((w[0] - u0) / (u1 - u0), (k + (w[1] - v0) / (v1 - v0)) / len(rects)))
                    pairs.append(i)
                one.append(ids[key])
            tris.append(one)
    P = fit(np.array(P))
    if sheet.height & (sheet.height - 1):
        tall = 1 << sheet.height.bit_length()
        UV = [(u, v * sheet.height / tall) for u, v in UV]
        full = Image.new("RGB", (128, tall))
        full.paste(sheet, (0, 0))
        sheet = full
    image = TL.add_texture(entries, sheet.convert("RGBA"), palette)
    head = entries[entry]
    w = next(i for i, e in enumerate(G.model_weights(head)) if len(e) == 1 and e[0][0] == 4)
    nv = struct.unpack_from(">H", head, 0x38)[0]
    print("the mouth's inside: %d points, %d triangles, image %d" % (len(P), len(tris), image))
    return add_part(head, P, N, UV, tris, image, w), [(nv + k, i) for k, i in enumerate(pairs)]


def behind(skin, W, Q, gap):
    """The points Q put at least `gap` behind the face with its points at W, seen from the front (two cells round each)."""
    from scipy.ndimage import minimum_filter
    xs, ys = np.arange(-50.0, 50.1, 1.0), np.arange(Q[:, 1].min() - 8, Q[:, 1].max() + 8.1, 1.0)
    face = skin.t[skin.face[skin.t].all(1)]
    z = SS._front(W, face[(W[face][:, :, 2] > 0).all(1)], xs, ys)
    z = np.where(z < -1e8, 1e9, z)  # (an open mouth: nothing in front)
    z = minimum_filter(z, 5)
    i = np.clip(np.round(Q[:, 1] - ys[0]).astype(int), 0, len(ys) - 1)
    j = np.clip(np.round(Q[:, 0] - xs[0]).astype(int), 0, len(xs) - 1)
    out = Q.copy()
    out[:, 2] = np.minimum(out[:, 2], z[i, j] - gap)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inp")
    ap.add_argument("out")
    ap.add_argument("--event", required=True)
    ap.add_argument("--event-head", required=True)
    ap.add_argument("--entry", type=int, default=2)
    ap.add_argument("--map", required=True)
    ap.add_argument("--mouth-gain", type=float, default=1.0)
    ap.add_argument("--smooth", type=int, default=10)
    ap.add_argument("--eyes", type=float)
    ap.add_argument("--blink-slots", default="")
    ap.add_argument("--partial", action="append", default=[], metavar="SLOT:SHARE")
    ap.add_argument("--inside", default="")
    ap.add_argument("--back", type=float, default=3.0)
    ap.add_argument("--lid-shell", default="7:13")
    ap.add_argument("--lid-smooth", type=int, default=0)
    ap.add_argument("--lid-gain", type=float, default=1.0)
    ap.add_argument("--gap", type=float, default=4.0)
    ap.add_argument("--palette", type=int, default=3)
    ap.add_argument("--threshold", type=float, default=0.12)
    a = ap.parse_args(argv)
    ymap = [tuple(float(x) for x in p.split(":")) for p in a.map.split(",")]
    _, shapes, _ = SS.event_head(a.event, a.event_head)
    arc = U.Archive(Path(a.inp).read_bytes(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    head = entries[a.entry]
    skin, event = Mesh(head, ymap[1][1]), Mesh(SS.LAST_EVENT_BLOB, ymap[1][0])
    event_blob = SS.LAST_EVENT_BLOB
    moves, E, scale_y, A, alone = carry(skin, event, shapes, ymap, ymap[1][1], a.mouth_gain, a.smooth)
    table = []
    for got in moves:
        d = got[skin.inv]
        table.append({int(v): tuple(d[v]) for v in np.where(np.abs(d).max(1) > a.threshold)[0]})
    if a.blink_slots:
        lo, hi = (float(x) for x in a.lid_shell.split(":"))
        blink, line = SS.field_blink(head, a.eyes, least=50, shell=(lo, hi))
        d = np.zeros((len(skin.W), 3))
        for v, q in blink.items():
            d[skin.inv[v]] = q
        rim = np.linalg.norm(d, axis=1)
        for _ in range(a.lid_smooth):  # (the folds over the lid even; the edge itself keeps its way)
            m = (A @ d)
            keep = np.clip(rim / max(rim.max(), 1e-6) * 1.6 - 0.6, 0, 1)[:, None]
            d = np.where(alone[:, None], d, d * (0.5 + 0.5 * keep) + m * (0.5 - 0.5 * keep))
        d *= a.lid_gain
        blink = {int(v): tuple(d[i]) for v, i in enumerate(skin.inv) if np.abs(d[i]).max() > a.threshold}
        print(line)
        sides = {}
        for k, s in zip((-1, 1), (int(x) for x in a.blink_slots.split(","))):
            sides[k] = {v: d for v, d in blink.items() if skin.P[v, 0] * k > 0}
            table[s] = sides[k]
        for p in a.partial:
            s, share = p.split(":")
            x = np.mean([event.P[v, 0] for v in shapes[int(s)]])
            table[int(s)] = {v: tuple(c * float(share) for c in d) for v, d in sides[1 if x > 0 else -1].items()}
    if a.inside:
        rects = [tuple(float(x) for x in q.split(",")) for q in a.inside.split("/")]
        tpl = event_palette(a.event, a.event_head[:-3] + "tpl")
        head, pairs = inside(entries, a.entry, a.palette, event_blob, E[event.inv], tpl, rects, a.back, lambda q: behind(skin, skin.W, q, a.gap))
        rest = np.asarray(G.positions(head), float)[pairs[0][0]:]
        for slot, sh in enumerate(shapes):
            d = np.array([sh.get(i, (0.0, 0.0, 0.0)) for _, i in pairs]) * (a.mouth_gain if slot < 9 else 1.0)
            d[:, 1] *= scale_y(E[event.inv[[i for _, i in pairs]]][:, 1])
            if slot < 9 or slot > 22:
                d = behind(skin, skin.W + moves[slot], rest + d, a.gap) - rest
            for (v, _), q in zip(pairs, d):
                if np.abs(q).max() > a.threshold:
                    table[slot][v] = tuple(q)
    blob = bytearray(head)
    struct.pack_into(">I", blob, 0x2C, 0)
    raw, counts = SS.shape_table(table, head[0x28])
    print("shapes: %s positions moved (of %d)" % ("/".join(map(str, counts)), len(skin.P)))
    entries[a.entry] = SS.with_shapes(bytes(blob), raw)
    data = U.build_archive(arc, U.build_body(entries, arc.types))
    Path(a.out).write_bytes(data)
    print("%s: %d bytes, data part %d bytes (the places hold 8388608)" % (a.out, len(data), U.Archive(data, ">").parts[0][1]))


if __name__ == "__main__":
    main()
