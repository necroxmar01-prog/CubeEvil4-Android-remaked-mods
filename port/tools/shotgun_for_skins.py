#!/usr/bin/env python3
"""The shotgun's tactical handling for the gun whatever its skin (DevJunior, 22.12.2026: "la recarga especial debe de ser con todas
las skins de escopeta no tendrán animación propia todavía"): the motions port/tools/shotgun_tactical.py made for the disc's gun,
put into move.dat as rows 0x40 + (entry - 0x14); runtime/locomotion.cpp (tactical) hands them to whatever shotgun is out.

    shotgun_for_skins.py IN/move.dat OUT/move.dat TACTICAL/wep07.drs DISC/wep07.drs"""
import struct
import sys
from pathlib import Path

import long_weapon_reloads as L
import uhd_skin_convert as U
from tools.motion import fcv

FIRST, COUNT = 0x14, 0x1B


def main():
    if len(sys.argv) != 5:
        raise SystemExit(__doc__)
    src, dst, made, disc = map(Path, sys.argv[1:])
    rows, ents, steps = L.read_move(src)
    keep = [i for i, r in enumerate(rows) if not 0x40 <= r[0] < 0x40 + COUNT]
    if len(keep) != len(rows):
        raise SystemExit("the pack has the shotgun's handling already: start from one without")
    a, b = U.Archive(made.read_bytes(), ">"), U.Archive(disc.read_bytes(), ">")
    n = size = 0
    for e in range(FIRST, FIRST + COUNT):
        d = a.entry(e)
        if d == b.entry(e):
            continue
        last = fcv.parse(d).max_frame
        d = d + bytes(-len(d) % 32)
        ents.append(d)
        rows.append(struct.pack(">BBHHHHH", 0x40 + e - FIRST, 0, len(ents) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\0")
        n, size = n + 1, size + len(d)
    if fcv.parse(a.entry(0x2C)).max_frame != 44:
        raise SystemExit("%s: no tactical shotgun (its shot is not 44 frames)" % made)
    L.write_move(dst, rows, ents, steps)
    print("%s: %d motions of the shotgun, %d bytes; all %d" % (dst, n, size, dst.stat().st_size))


if __name__ == "__main__":
    main()
