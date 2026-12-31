#!/usr/bin/env python3
"""The inside of a skin's clothes where one looks into them (DevJunior, 31.12.2026: "que no se vean espacios vacíos en el cuerpo").

    skin_inside.py IN.drs OUT.drs SEEN.npz

The game draws a triangle from its front only. Bent over, one looks into Leon's cuffs, under the open collar and into the vest's
armholes: there one saw the wall behind him, and the cuff's far edge floated beside the wrist. SEEN names, per entry of the player's
file ("e0", "e6", ...), the triangles whose back is to be seen (numbers in skin_fill_back.corners' order, texture after texture):
each gets its other side, the same corners the other way round with the normals turned, in the same picture and weights. The
sections are written anew, so that nothing dead stays behind. Mod files never go into the repository."""
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent.parent)]
import skin_fill_back as B  # noqa: E402
import room_strips as ROOM  # noqa: E402
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


def textures(d):
    out = []
    for p in G.parts(d):
        if d[p + 0xC] not in out:
            out.append(d[p + 0xC])
    return out


def runs(tris):
    """Strips (0x98) and the triangles left alone (0x90): (primitive, corners) each."""
    out, alone = [], []
    for run in ROOM.strips(tris):
        if len(run) == 3:
            alone += run
        else:
            out.append((0x98, run))
    return out + [(0x90, alone[i:i + 60000]) for i in range(0, len(alone), 60000)]


def add(blob, seen):
    d = bytearray(blob)
    u = lambda o: struct.unpack_from(">I", d, o)[0]
    if u(0x20) & 0x20000000:
        raise SystemExit("8 bit normals: not handled")
    per = 4 if u(0x20) & 0x80000000 else 3
    nn = struct.unpack_from(">H", d, 0x3A)[0]
    nrm = bytearray(d[u(0x34):u(0x34) + nn * 8])
    turned, streams, at = {}, {}, 0
    for t in textures(d):
        tris = B.corners(d, t)
        mine = [tris[i - at] for i in seen if at <= i < at + len(tris)]
        at += len(tris)
        back = []
        for a, b, c in mine:
            for _p, n, _x in (a, c, b):
                if n not in turned:
                    turned[n] = nn + len(turned)
                    v = struct.unpack_from(">3hH", d, u(0x34) + n * 8)
                    nrm += struct.pack(">3hH", *(max(-32767, min(32767, -q)) for q in v[:3]), v[3])
            back.append(tuple((p, turned[n], x) for p, n, x in (a, c, b)))
        s = bytearray()
        for op, run in runs(back):
            s += struct.pack(">BH", op, len(run))
            for p, n, x in run:
                s += struct.pack(">4H", p, n, 0, x) if per == 4 else struct.pack(">3H", p, n, x)
        streams[t] = (s, len(mine))
    if nn + len(turned) > 0xFFFF:
        raise SystemExit("too many normals")
    chain = bytearray()
    for p in G.parts(d):
        size = u(p + 0x18)
        s, n = streams.pop(d[p + 0xC], (b"", 0))
        end = p + 0x20
        while end < p + 0x20 + size and d[end]:
            end += 3 + struct.unpack_from(">H", d, end + 1)[0] * per * 2
        whole = bytearray(d[p + 0x20:end])
        whole += s
        whole += bytes(U.align(len(whole)) - len(whole))
        chain += d[p:p + 0x18] + (struct.pack(">II", len(whole), u(p + 0x1C) + n) + whole if n else d[p + 0x18:p + 0x20 + size])
    # the header and the bones as they are, then every section once (what earlier tools left behind goes)
    first = min(u(o) for o in (0x10, 0x14, 0x1C, 0x30, 0x34))
    nv, nw = struct.unpack_from(">H", d, 0x38)[0], struct.unpack_from(">H", d, 0x2A)[0]
    ntex = 1 + max(c[2] for t in textures(d) for tri in B.corners(d, t) for c in tri)
    out = d[:first]
    if u(0x0C) >= first:  # (a short table that closes the vertices)
        table = d[u(0x0C):min(u(o) for o in (0x10, 0x14, 0x1C, 0x30, 0x34) if u(o) > u(0x0C))]
        out.extend(bytes(U.align(len(out)) - len(out)))
        struct.pack_into(">I", out, 0x0C, len(out))
        out.extend(table)
    offsets = [u(o) for o in (0x0C, 0x10, 0x14, 0x1C, 0x30, 0x34, 0x40, 0x44)] + [len(d)]
    for o in (0x40, 0x44):  # (the blended bones and the table behind them)
        if u(o):
            out.extend(bytes(-len(out) % 4))
            struct.pack_into(">I", out, o, len(out))
            out.extend(d[u(o):min(x for x in offsets if x > u(o))])
    for data, o in ((d[u(0x30):u(0x30) + nv * 8], 0x30), (nrm, 0x34), (d[u(0x10):u(0x10) + ntex * 4], 0x10),
                    (d[u(0x14):u(0x14) + nw * (12 if nw > 0xFF else 8)], 0x14), (chain, 0x1C)):
        out.extend(bytes(U.align(len(out)) - len(out)))
        struct.pack_into(">I", out, o, len(out))
        out.extend(data)
    out.extend(bytes(U.align(len(out)) - len(out)))
    struct.pack_into(">H", out, 0x3A, nn + len(turned))
    return bytes(out), len(turned)


def main():
    src, dst, seen = sys.argv[1:]
    arc, which = U.Archive(Path(src).read_bytes(), ">"), np.load(seen)
    ents = [arc.entry(i) for i in range(len(arc.offsets))]
    for k in which.files:
        e, was = int(k[1:]), len(ents[int(k[1:])])
        ents[e], n = add(ents[e], [int(i) for i in which[k]])
        print("entry %d: %d triangles from both sides, %d normals more, %d -> %d bytes" % (e, len(which[k]), n, was, len(ents[e])))
    body = U.build_body(ents, arc.types)
    Path(dst).write_bytes(U.build_archive(arc, body))
    print("%s: the data part %d bytes (the player's places hold %d)" % (dst, len(body), 0x800000))


if __name__ == "__main__":
    main()
