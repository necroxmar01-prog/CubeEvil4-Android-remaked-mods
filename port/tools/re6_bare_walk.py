#!/usr/bin/env python3
"""Leon's walk with nothing in his hands as in Resident Evil 6 (DevJunior, 28.12.2026: "también quiero la animación de
caminata de re6 que usa para no estar herido cuando no tiene arma"): RE6's own walk, its start and its stop, whole body.

    re6_bare_walk.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general LIST --weapons FOLDER

move.dat 0x78 the walk, 0x79 its start, 0x7A its stop; runtime/locomotion.cpp takes them while weapon_no is 0. Run
re6_hurt_walk.py after it: the hurt walk with bare hands lies over this one. Game files never go into the repository."""
import argparse
import struct
from pathlib import Path

import long_weapon_reloads as L
import re6_movement_pack as M
import re_motlist as R
import uhd_skin_convert as U
from tools.motion import modelbin

CODES = {0x02: 0x78, 0x80: 0x79, 0x81: 0x7A}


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
    M.ROWS = [r for r in M.ROWS if r[0] in CODES]
    new, _motions = M.build(lib, model, a.tolerance, a.weapons, tuple(CODES))
    rows, ents, steps = L.read_move(Path(a.pack))
    keep = [i for i, r in enumerate(rows) if r[0] not in CODES.values()]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, flags, last, feet, data, st in new:
        if code not in CODES:
            continue
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", CODES[code], flags, len(ents) - 1, last, feet[0], feet[1], 0))
        steps.append(struct.pack(">B", len(st[:24])) +
                     b"".join(struct.pack(">H", i | (0x4000 if f else 0)) for i, f in st[:24]))
        print("0x%02x: %d frames, flags %d, feet %s, %d bytes" % (CODES[code], last, flags, feet, len(data)))
    L.write_move(Path(a.out), rows, ents, steps)
    print(a.out, Path(a.out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
