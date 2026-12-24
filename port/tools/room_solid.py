"""Upright boxes in a room's collision (SAT: figures, EAT: shots), for objects room_prop.py puts there.

A collision file: header (0x14 bytes), positions, normals, edges, triangles (floors, slopes, walls), then a tree of
XZ boxes whose leaves list triangle numbers. The new walls go to the end of the walls, so no number changes; every
leaf they touch lists them too. rebuild() without boxes gives the file back byte for byte."""
import math
import struct

import numpy as np

HEAD = 0x14


def parse(d):
    nv, nn, ne, x8, np_, nf, ns, nw, nb = struct.unpack_from(">9H", d, 2)
    at = HEAD
    parts = []
    for n, size in ((nv, 12), (nn, 12), (ne, 12), (np_, 20)):
        parts.append(d[at:at + n * size])
        at += n * size

    def chain(q):
        out = []
        while True:
            box = struct.unpack_from(">6f", d, q)
            a, b, c, flag, step = struct.unpack_from(">4HI", d, q + 0x18)
            if flag & 1:
                out.append([box, flag, chain(q + 0x24)])
            else:
                out.append([box, flag, (a, b, list(struct.unpack_from(">%dH" % (a + b + c), d, q + 0x24)))])
            if not step:
                return out
            q += step

    return dict(head=d[:2], x8=x8, nf=nf, ns=ns, nb=nb, parts=parts, tree=chain(at))


def build(s):
    def chain(blocks):
        out = b""
        for k, (box, flag, data) in enumerate(blocks):
            if flag & 1:
                n, body = (0, 0, 0), chain(data)
            else:
                a, b, idx = data
                n, body = (a, b, len(idx) - a - b), struct.pack(">%dH" % len(idx), *idx)
            body += bytes(-len(body) % 4)
            step = 0x24 + len(body) if k + 1 < len(blocks) else 0
            out += struct.pack(">6f4HI", *box, *n, flag, step) + body
        return out

    v, n, e, p = s["parts"]
    np_ = len(p) // 20
    assert np_ <= 0x1FFF, "too many triangles"
    return (s["head"] + struct.pack(">9H", len(v) // 12, len(n) // 12, len(e) // 12, s["x8"], np_, s["nf"], s["ns"],
                                    np_ - s["nf"] - s["ns"], s["nb"]) + v + n + e + p + chain(s["tree"]))


def add_box(s, x, z, width, depth, turn, low, high, attribute=0):
    """Four walls around (x, z): `width` along the box's x axis, `depth` along its z axis, turned as an object."""
    v, n, e, p = s["parts"]
    nv, nn, ne, np_ = len(v) // 12, len(n) // 12, len(e) // 12, len(p) // 20
    c, k = math.cos(math.radians(turn)), math.sin(math.radians(turn))
    corner = [np.array([x + c * a + k * b, 0.0, z - k * a + c * b]) for a, b in
              ((width / 2, depth / 2), (-width / 2, depth / 2), (-width / 2, -depth / 2), (width / 2, -depth / 2))]
    up, lo = np.array([0.0, high, 0.0]), np.array([0.0, low, 0.0])
    new = []
    for i in range(4):
        a, b = corner[i], corner[(i + 1) % 4]  # seen from outside: a right, b left, as the room's own boxes
        for tri, cancel in (((a + up, b + up, a + lo), 0x40000000), ((a + lo, b + up, b + lo), 0x20000000)):
            f = np.cross(tri[1] - tri[0], tri[2] - tri[0])
            f /= np.linalg.norm(f)
            mid = (a + b) / 2 - np.array([x, 0.0, z])
            assert f @ mid > 0, "the wall faces inwards"
            v += b"".join(struct.pack(">3f", *q) for q in tri)
            n += struct.pack(">3f", *f)
            e += b"".join(struct.pack(">3f", *(tri[(j + 1) % 3] - tri[j])) for j in range(3))
            p += struct.pack(">8HI", nv, nv + 1, nv + 2, nn, ne, ne + 1, ne + 2, 0, cancel | attribute)
            new.append((np_, min(q[0] for q in tri), max(q[0] for q in tri), min(q[2] for q in tri),
                        max(q[2] for q in tri)))
            nv, nn, ne, np_ = nv + 3, nn + 1, ne + 3, np_ + 1
    s["parts"] = [v, n, e, p]
    hits = 0

    def leaves(blocks):
        nonlocal hits
        for box, flag, data in blocks:
            if flag & 1:
                leaves(data)
                continue
            for i, x0, x1, z0, z1 in new:
                if x1 >= box[0] and x0 <= box[0] + box[3] and z1 >= box[2] and z0 <= box[2] + box[5]:
                    data[2].append(i)
                    hits += 1

    leaves(s["tree"])
    assert hits >= len(new), "the box lies outside the room's collision"


def entry(d, boxes):
    """The archive entry (one file or a header with several; the room itself is the first) with the boxes added."""
    many = d[0] != 0xFF and d[0] & 0x80
    ofs = list(struct.unpack_from(">%dI" % d[1], d, 4)) if many else [0]
    ends = sorted(ofs) + [len(d)]
    files = [d[o:ends[ends.index(o) + 1]] for o in ofs]
    s = parse(files[0])
    same = build(s)
    assert files[0].startswith(same) and set(files[0][len(same):]) <= {0, 0xCD}, "this collision file has another form"
    for b in boxes:
        add_box(s, *b)
    files[0] = build(s)
    if not many:
        return files[0]
    out = bytearray(d[:min(ofs)])
    for i, f in enumerate(files):
        out += bytes(-len(out) % 4)
        struct.pack_into(">I", out, 4 + 4 * i, len(out))
        out += f
    return bytes(out)
