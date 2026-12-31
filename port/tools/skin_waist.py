#!/usr/bin/env python3
"""A skin's waist gives way over a hand's breadth instead of a finger's (DevJunior, 31.12.2026: "se parte").

    skin_waist.py IN.drs OUT.drs ENTRY [ENTRY ...]

The vest's hem hung on the spine alone and stood off the trousers when he bends. Between LOW and HIGH (mm above the floor in
the model's rest) the pelvis (part 17) gets at least the share of a smooth ramp in every point of the trunk; the same ramp in
each layer, so that shirt, vest and trousers stay on each other. Mod files never go into the repository."""
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent.parent)]
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

LOW, HIGH, TRUNK, PELVIS = 1070.0, 1290.0, (0, 1, 2, 17), 17


def weights(blob):
    table, vo, n = G.model_weights(blob), struct.unpack_from(">I", blob, 0x30)[0], struct.unpack_from(">H", blob, 0x38)[0]
    return [table[struct.unpack_from(">H", blob, vo + i * 8 + 6)[0]] for i in range(n)]


def put(blob, per):
    """The weights per position into a model with the long table (more than 255 entries, 12 bytes each; its normals 16 bit with
    the entry's number behind them). A normal shared by points of different entries keeps the first one's."""
    flags, vo, no = struct.unpack_from(">I", blob, 0x20)[0], struct.unpack_from(">I", blob, 0x30)[0], struct.unpack_from(">I", blob, 0x34)[0]
    if flags & 0x20000000 or struct.unpack_from(">H", blob, 0x2A)[0] <= 0xFF:
        raise SystemExit("not a model with the long weight table")
    entries, index, at = [], {}, []
    for w in per:
        w = sorted(((b, int(round(v))) for b, v in w if round(v) > 0), key=lambda x: -x[1])
        if w:
            w[0] = (w[0][0], w[0][1] + 100 - sum(v for _b, v in w))
        key = tuple(w)
        if key not in index:
            index[key] = len(entries)
            entries.append(key)
        at.append(index[key])
    for i, k in enumerate(at):
        struct.pack_into(">H", blob, vo + i * 8 + 6, k)
    rec, done = 4 if flags & 0x80000000 else 3, set()
    for p in G.parts(blob):
        s, e = p + 0x20, p + 0x20 + struct.unpack_from(">I", blob, p + 0x18)[0]
        while s < e and blob[s] != 0:
            cnt = struct.unpack_from(">H", blob, s + 1)[0]
            for c in range(cnt):
                pi, ni = struct.unpack_from(">HH", blob, s + 3 + c * rec * 2)
                if ni not in done:
                    done.add(ni)
                    struct.pack_into(">H", blob, no + ni * 8 + 6, at[pi])
            s += 3 + cnt * rec * 2
    blob.extend(bytes(U.align(len(blob)) - len(blob)))
    struct.pack_into(">I", blob, 0x14, len(blob))
    struct.pack_into(">H", blob, 0x2A, len(entries))
    for e in entries:
        ids, rates = [b for b, _v in e] + [0] * (3 - len(e)), [v for _b, v in e] + [0] * (3 - len(e))
        blob.extend(struct.pack(">4H4B", *ids, max(1, len(e)) if e else 0, *rates, 0))
    blob.extend(bytes(U.align(len(blob)) - len(blob)))
    return len(entries)


def main():
    src, dst, *which = sys.argv[1:]
    arc = U.Archive(Path(src).read_bytes(), ">")
    new = {}
    for e in map(int, which):
        blob = bytearray(arc.entry(e))
        P, per, n = G.positions(blob), weights(blob), 0
        for i, (p, w) in enumerate(zip(P, per)):
            t = min(1.0, max(0.0, (p[1] - LOW) / (HIGH - LOW)))
            want = round(20.0 * (1.0 - t * t * (3.0 - 2.0 * t))) * 5.0
            have = sum(v for b, v in w if b == PELVIS)
            if t <= 0.0 or t >= 1.0 or have >= want or any(b not in TRUNK for b, _v in w):
                continue
            rest = [(b, v) for b, v in w if b != PELVIS]
            s = sum(v for _b, v in rest)
            if not s:
                continue
            rest = sorted(rest, key=lambda x: -x[1])[:2]
            s = sum(v for _b, v in rest)
            per[i] = [(PELVIS, want)] + [(b, v * (100.0 - want) / s) for b, v in rest]
            n += 1
        m = put(blob, per)
        new[e] = bytes(blob)
        print("entry %d: %d of %d points, %d weight entries, %d -> %d bytes" % (e, n, len(per), m, len(arc.entry(e)), len(blob)))
    ents = [new.get(i, arc.entry(i)) for i in range(len(arc.offsets))]
    body = U.build_body(ents, arc.types)
    Path(dst).write_bytes(U.build_archive(arc, body))
    print("%s: the data part %d bytes (the player's places hold %d)" % (dst, len(body), 0x800000))


if __name__ == "__main__":
    main()
