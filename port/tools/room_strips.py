#!/usr/bin/env python3
"""The same room drawn with fewer vertices: every scenery model's triangles as strips and quads instead of single
triangles. Shapes, textures and places stay; only the drawing lists change.

    python3 port/tools/room_strips.py ROOM.das --out OUT.das     (or a block file, r100_01.dat)

The other room tools write models as plain triangles, three vertices each, also those that came from the disc as strips
(about 1.5 a triangle). The core converts every vertex of the scenery each picture, so that costs processor time.
Every model is checked: the same triangles, corner by corner and with the same facing, as before."""
import argparse
import collections
import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..")]
import room_prop as R  # noqa: E402
import skin_slim as SL  # noqa: E402
import yz2_pack as Y  # noqa: E402


def turned(t):
    """The triangle from its smallest corner on, its facing kept."""
    k = min(range(3), key=lambda i: t[i])
    return t[k:] + t[:k]


def strips(tris):
    """Strips (lists of corners) that together draw the triangles."""
    edge = collections.defaultdict(list)
    for i, t in enumerate(tris):
        for k in range(3):
            edge[t[k], t[(k + 1) % 3]].append((i, t[(k + 2) % 3]))
    used = [False] * len(tris)

    def follow(i, k):
        t = tris[i]
        s, took, mine = [t[k], t[(k + 1) % 3], t[(k + 2) % 3]], [i], {i}
        while len(s) < 60000:
            # the n-th triangle of a strip faces the other way round: its corners are p, q for even n, else q, p
            key = (s[-2], s[-1]) if (len(s) - 2) % 2 == 0 else (s[-1], s[-2])
            for j, r in edge.get(key, ()):
                if not used[j] and j not in mine:
                    s.append(r)
                    took.append(j)
                    mine.add(j)
                    break
            else:
                return s, took
        return s, took

    def free(i):
        t = tris[i]
        return sum(any(not used[j] and j != i for j, _ in edge.get((t[(k + 1) % 3], t[k]), ())) for k in range(3))

    out = []
    # from the triangles with the fewest neighbours: the ends of the surfaces
    for i in sorted(range(len(tris)), key=free):
        if used[i]:
            continue
        s, took = max((follow(i, k) for k in range(3)), key=lambda x: len(x[1]))
        for j in took:
            used[j] = True
        out.append(s)
    return out


def stream(tris, per):
    """The drawing list: long strips as they are, two triangles as a quad, single ones together."""
    quads, single, out = [], [], bytearray()
    for s in strips(tris):
        if len(s) == 3:
            single += s
        elif len(s) == 4:
            quads += [s[1], s[3], s[2], s[0]]
        else:
            out += struct.pack(">BH", 0x98, len(s)) + b"".join(struct.pack(">%dH" % per, *r) for r in s)
    for op, v, most in ((0x80, quads, 65532), (0x90, single, 65535 // 3 * 3)):
        for a in range(0, len(v), most):
            out += struct.pack(">BH", op, len(v[a:a + most])) + b"".join(struct.pack(">%dH" % per, *r) for r in v[a:a + most])
    return bytes(out)


def drawn(b):
    """(vertices, primitives) of a model's drawing lists."""
    _, per = SL.record_sizes(b)
    n = calls = 0
    for p in SL.G.parts(b):
        s, e = p + 0x20, p + 0x20 + struct.unpack_from(">I", b, p + 0x18)[0]
        while s < e and b[s]:
            c = struct.unpack_from(">H", b, s + 1)[0]
            n, calls, s = n + c, calls + 1, s + 3 + c * per * 2
    return n, calls


def model(b):
    """The model with new drawing lists where they are shorter."""
    _, per = SL.record_sizes(b)
    parts = SL.part_lists(b)
    if not parts:
        return b
    first = parts[0][0]
    size = lambda p: 0x20 + struct.unpack_from(">I", b, p + 0x18)[0]  # noqa: E731
    end = parts[-1][0] + size(parts[-1][0])
    if any(p + size(p) != q for (p, _), (q, _) in zip(parts, parts[1:])):
        return b
    body = bytearray()
    for p, tris in parts:
        old = b[p + 0x20:p + size(p)]
        new = stream([t for t in tris], per) if tris else b""
        new += bytes(-len(new) % 32)
        if len(new) >= len(old):
            new = old
        body += b[p:p + 0x18] + struct.pack(">I", len(new)) + b[p + 0x1C:p + 0x20] + new
    gone = end - first - len(body)
    if gone <= 0:
        return b
    out = bytearray(b[:first] + body + b[end:])
    # the sections behind the drawing lists move up; offsets in the header point at them
    known = (0x00, 0x0C, 0x10, 0x14, 0x1C, 0x2C, 0x30, 0x34)
    if struct.unpack_from(">I", b, 0x3C)[0] == 0x20030818:
        known += (0x40, 0x44)
    for at in known:
        v = struct.unpack_from(">I", b, at)[0]
        if end <= v < len(b):
            struct.pack_into(">I", out, at, v - gone)
    was, now = parts, SL.part_lists(bytes(out))
    for (_, x), (_, y) in zip(was, now):
        assert collections.Counter(map(turned, x)) == collections.Counter(map(turned, y)), "a triangle changed"
    return bytes(out)


def scenery(d, memo):
    n, works, b, t, m = R.tables(d)
    first = struct.unpack_from(">I", d, b)[0]
    ofs = list(struct.unpack_from(">%dI" % (first // 4), d, b))
    if not any(ofs):
        return d
    order = sorted({o for o in ofs if o})
    ends = order[1:] + [t - b]
    table, body, moved = bytearray(d[b:b + first]), bytearray(), {}
    for o, e in zip(order, ends):
        old = d[b + o:b + e]
        if old not in memo:
            memo[old] = model(old)
        moved[o] = first + len(body)
        body += memo[old] + bytes(-len(memo[old]) % 32)
    for i, o in enumerate(ofs):
        struct.pack_into(">I", table, 4 * i, moved.get(o, 0))
    head = bytearray(d[:b])
    t2 = b + len(table) + len(body)
    struct.pack_into(">II", head, 8, t2, m - t + t2 if m >= t else m)
    return bytes(head + table + body) + d[t:]




def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("room")
    a.add_argument("--out", required=True)
    o = a.parse_args()
    d = open(o.room, "rb").read()
    memo = {}
    body = Y.yz2.decode(d, 0x400)[0]
    entries, tags = Y.archive(body)
    for i, t in enumerate(tags):
        if t == b"SMD\0":
            entries[i] = scenery(entries[i], memo)
    new = Y.build_archive(body, entries)
    old, back = Y.archive(body)[0], Y.archive(new)[0]
    assert all(tags[i] == b"SMD\0" or back[i] == old[i] for i in range(len(old)))
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(Y.rebuild(d, new))
    was, now = (sum(drawn(k)[0] for k in x) for x in (memo.keys(), memo.values()))
    print("models: %d -> %d vertices; room %d -> %d bytes" % (was, now, len(body), len(new)))


if __name__ == "__main__":
    main()
