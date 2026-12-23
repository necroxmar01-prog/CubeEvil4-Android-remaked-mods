#!/usr/bin/env python3
"""Leon's walk and run with a long gun out as in Resident Evil 6 (DevJunior, 22.12.2026: "quería cambiar la animación de
correr con las armas largas para usar la animación de re6 y también la de caminar"): RE6's own long gun movements (idle_ar,
walk_ar, jog_ar ...) as a second set in move.dat beside the one for the other weapons, which stays.

    re6_long_gun_moves.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general LIST --weapons FOLDER

runtime/locomotion.cpp takes it while a long gun other than the TMP is out: codes 0x10 / 0x12 / 0x16 / 0x18 the stand, walk, jog
and back step, 0x20..0x2B the starts, stops, turns and the sprint, 0x2C..0x2F the arms with the shotgun and 0x30..0x33 with
the semi-automatic rifle (both hands on the gun as the game's aim holds it), frames as the movements'."""
import argparse
import struct
from pathlib import Path

import long_weapon_reloads as L
import re6_movement_pack as M
import re_motlist as R
import uhd_skin_convert as U
from tools.motion import modelbin

CODES = {0x00: 0x10, 0x02: 0x12, 0x06: 0x16, 0x08: 0x18, **{0x80 + i: 0x20 + i for i in range(12)},
         **{0x98 + i: 0x2C + i for i in range(4)}, **{0xE8 + i: 0x30 + i for i in range(4)}}


def long_name(clip):
    return "+".join("%s_ar%s" % (c.partition("@")[0], "@" + c.partition("@")[2] if "@" in c else "") for c in clip.split("+"))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for a in ("--re6", "--leon", "--general", "--weapons"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.005)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    M.ROWS = [(code, long_name(clip), pace, loop) for code, clip, pace, loop in M.ROWS]
    new, _motions = M.build(lib, model, a.tolerance, a.weapons)
    rows, ents, steps = L.read_move(Path(a.pack))
    gone = [i for i, r in enumerate(rows) if r[0] in CODES.values()]
    if gone:
        raise SystemExit("the pack has a long gun set already: start from one without")
    size = 0
    for code, flags, last, feet, data, st in new:
        if code not in CODES:
            continue
        ents.append(data)
        size += len(data)
        rows.append(struct.pack(">BBHHHHH", CODES[code], flags, len(ents) - 1, last, feet[0], feet[1], 0))
        steps.append(struct.pack(">B", len(st[:24])) +
                     b"".join(struct.pack(">H", i | (0x4000 if f else 0)) for i, f in st[:24]))
    L.write_move(Path(a.out), rows, ents, steps)
    print("%s: %d rows, the long gun set %d bytes, all %d" % (a.out, len(rows), size, Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
