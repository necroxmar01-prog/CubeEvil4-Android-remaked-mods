#!/usr/bin/env python3
"""The parts of a skin's shirt and belt that its maker left out under the jacket, put back from the same skin without the jacket
(DevJunior, 22.12.2026, pictures 130073 / 130074: "Leon presenta un hueco en el nuevo skin": bent over in the sprint and
the roll one looks up under the jacket, where the shirt and the belt have no back).

    skin_fill_back.py JACKET.drs PLAIN.drs OUT.drs --map 5=8:7 0=2 3=7 ...

--map FROM=TO[:INSET]: a texture of PLAIN's body and the same one's number in JACKET's; the triangles JACKET lacks join
the part of TO, INSET mm inwards (clear of the jacket), their weights the nearest entries the body has. Skins never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


def corners(d, tex):
    """The triangles of a texture as (position, normal, uv) indices, turned as the game draws them."""
    per = 4 if struct.unpack_from(">I", d, 0x20)[0] & 0x80000000 else 3
    out = []
    for p in G.parts(d):
        if d[p + 0xC] != tex:
            continue
        s, e = p + 0x20, p + 0x20 + struct.unpack_from(">I", d, p + 0x18)[0]
        while s < e and d[s]:
            op, k = d[s], struct.unpack_from(">H", d, s + 1)[0]
            r = [struct.unpack_from(">%dH" % per, d, s + 3 + i * per * 2) for i in range(k)]
            r = [(c[0], c[1], c[-1]) for c in r]
            s += 3 + k * per * 2
            if op == 0x98:
                out += [(r[i], r[i + 1], r[i + 2]) if i % 2 == 0 else (r[i + 1], r[i], r[i + 2]) for i in range(k - 2)]
            elif op == 0x90:
                out += [tuple(r[i:i + 3]) for i in range(0, k, 3)]
            elif op == 0x80:
                for i in range(0, k, 4):
                    out += [(r[i], r[i + 1], r[i + 2]), (r[i], r[i + 2], r[i + 3])]
            else:
                raise SystemExit("primitive 0x%02x: not handled" % op)
    return out


def normals(d):
    n, o = struct.unpack_from(">H", d, 0x3A)[0], struct.unpack_from(">I", d, 0x34)[0]
    if struct.unpack_from(">I", d, 0x20)[0] & 0x20000000:
        return np.frombuffer(d, ">i1", n * 4, o).reshape(-1, 4)[:, :3] / 64.0
    return np.frombuffer(d, ">i2", n * 4, o).reshape(-1, 4)[:, :3] / 16384.0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("jacket")
    ap.add_argument("plain")
    ap.add_argument("out")
    ap.add_argument("--map", nargs="+", required=True)
    a = ap.parse_args()
    arc, plain = (U.Archive(Path(p).read_bytes(), ">") for p in (a.jacket, a.plain))
    ents = [arc.entry(i) for i in range(len(arc.offsets))]
    d, s = bytearray(ents[0]), plain.entry(0)
    fd, fs = (struct.unpack_from(">I", x, 0x20)[0] for x in (d, s))
    if (fd ^ fs) & 0x80000000:
        raise SystemExit("one body has vertex colours, the other none: not handled")
    P, Q = G.positions(d), G.positions(s)

    def key(tri, pos):
        return tuple(sorted(tuple(np.round(pos[c[0]]).astype(int)) for c in tri))
    maps = [(int(f), int(t), float(i or 0)) for f, t, i in
            (m.replace("=", ":").split(":") + [""] * (1 - m.count(":")) for m in a.map)]
    have = {key(t, P) for tex in {d[x + 0xC] for x in G.parts(d)} for t in corners(d, tex)}
    extra = {to: ([t for t in corners(s, src) if key(t, Q) not in have], inset) for src, to, inset in maps}
    per = 4 if fd & 0x80000000 else 3
    colour = 0
    N = normals(s)
    table, want = G.model_weights(d), G.model_weights(s)
    vs = struct.unpack_from(">I", s, 0x30)[0]
    bones = 1 + max(b for w in table + want for b, _r in w)

    def dense(ws):
        m = np.zeros((len(ws), bones))
        for i, w in enumerate(ws):
            for b, r in w:
                m[i, b] += r
        return m
    D, S = dense(table), dense(want)
    near = np.abs(S[:, None] - D[None]).sum(2)
    pick, off = near.argmin(1), near.min(1)
    shift = float(1 << d[0x28])
    u = lambda o: struct.unpack_from(">I", d, o)[0]
    nv, nn = struct.unpack_from(">HH", d, 0x38)
    s8 = bool(fd & 0x20000000)
    ntex = 1 + max(c[2] for p in {q[0] for q in [(d[x + 0xC],) for x in G.parts(d)]} for t in corners(d, p) for c in t)
    vtx = bytearray(d[u(0x30):u(0x30) + nv * 8])
    nrm = bytearray(d[u(0x34):u(0x34) + nn * (4 if s8 else 8)])
    tex = bytearray(d[u(0x10):u(0x10) + ntex * 4])
    ts = struct.unpack_from(">I", s, 0x10)[0]
    pi, ni, ti, worst, count = {}, {}, {}, 0.0, 0
    streams = {}
    for to, (new, inset) in extra.items():
        inward = {}
        for t in new:
            for c in t:
                inward.setdefault(c[0], []).append(N[c[1]])
        stream = bytearray(struct.pack(">BH", 0x90, len(new) * 3)) if new else bytearray()
        count += len(new)
        for t in new:
            for p, n, x in t:
                w = struct.unpack_from(">H", s, vs + p * 8 + 6)[0]
                if (p, inset) not in pi:
                    m = np.mean(inward[p], axis=0)
                    q = (Q[p] - m / max(np.linalg.norm(m), 1e-6) * inset) * shift
                    pi[p, inset] = nv + len(pi)
                    vtx += struct.pack(">3hH", *(int(round(v)) for v in q), int(pick[w]))
                    worst = max(worst, off[w])
                if (n, w) not in ni:
                    ni[n, w] = nn + len(ni)
                    nrm += struct.pack(">3bB", *(int(round(v * 64)) for v in N[n]), int(pick[w])) if s8 else \
                        struct.pack(">3hH", *(int(round(v * 16384)) for v in N[n]), int(pick[w]))
                if x not in ti:
                    ti[x] = ntex + len(ti)
                    tex += s[ts + x * 4:ts + x * 4 + 4]
                c = (pi[p, inset], ni[n, w], colour, ti[x])
                stream += struct.pack(">4H", *c) if per == 4 else struct.pack(">3H", c[0], c[1], c[3])
        streams[to] = (stream, len(new))
    chain = bytearray()
    for p in G.parts(d):
        size = u(p + 0x18)
        stream, n = streams.pop(d[p + 0xC], (b"", 0))
        end = p + 0x20
        while end < p + 0x20 + size and d[end]:
            end += 3 + struct.unpack_from(">H", d, end + 1)[0] * per * 2
        whole = bytearray(d[p + 0x20:end]) + stream
        whole += bytes(U.align(len(whole)) - len(whole))
        chain += d[p:p + 0x18] + (struct.pack(">II", len(whole), u(p + 0x1C) + n) + whole if n else d[p + 0x18:p + 0x20 + size])
    if streams:
        raise SystemExit("no part of the textures %s" % sorted(streams))
    for data, at in ((vtx, 0x30), (nrm, 0x34), (tex, 0x10), (chain, 0x1C)):
        d.extend(bytes(U.align(len(d)) - len(d)))
        struct.pack_into(">I", d, at, len(d))
        d.extend(data)
    d.extend(bytes(U.align(len(d)) - len(d)))
    struct.pack_into(">HH", d, 0x38, nv + len(pi), nn + len(ni))
    ents[0] = bytes(d)
    body = U.build_body(ents, arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("%s: %d triangles put back (%d points), weights at most %.0f %% off, data %d bytes" % (
        a.out, count, len(pi), worst / 2, len(body)))


if __name__ == "__main__":
    main()
