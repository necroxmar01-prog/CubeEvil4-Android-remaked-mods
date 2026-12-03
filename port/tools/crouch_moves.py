#!/usr/bin/env python3
"""Leon's crouching of the 2023 game (wish of DevJunior, 03.12.2026: "para complementar el sistema de sigilo, falta el
estado agachado y que se pueda mover con el"), added to a pack's melee/move.dat for runtime/locomotion.cpp:

    0xA4 1160_stand_loop        the crouched stand, one seamless cycle
    0xA5 1403_walk_F_loop       the crouched walk forward, one seamless cycle (its footsteps)
    0xA6 0169_switching_crouch  going down from standing
    0xA7 1169_switching_stand   getting up

Each is fitted to Leon's skeleton as his other movements are (re9_finisher_pack.Fit, map "leon", two of the remake's
frames a game frame); the loops by re9_finisher_pack.find_loop, the walk with its root's travel (flags 1: the game
matches its pace, runtime/locomotion.cpp kCrouchPace of his walk) and its feet (the rows' two u16 after the frames).

    crouch_moves.py PACK/melee/move.dat OUT/melee/move.dat --leon pl00.drs --general cha0_general.motlist.663

Rows of these codes already in the pack are replaced; the others are kept as they are. Disc files and the remake's
files never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# (code, cha0_general motion, (first, last) cycle lengths searched in source frames or None for a clip, flags)
CROUCH = [(0xA4, "1160_stand_loop", (150, 300), 0), (0xA5, "1403_walk_F_loop", (60, 140), 1),
          (0xA6, "0169_switching_crouch", None, 0), (0xA7, "1169_switching_stand", None, 0)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", help="the pack's move.dat")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (.drs[:entry], the body)")
    ap.add_argument("--general", required=True, help="the remake's cha0_general.motlist.663")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, mots = R.read_motlist(Path(a.general))
    new = []
    for code, name, lengths, flags in CROUCH:
        m = next((x for x in mots if x.name.endswith(name)), None)
        if m is None:
            print("%s: not in %s" % (name, a.general))
            continue
        if lengths:
            first, length = P.find_loop(m, lengths)
            fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True,
                        frames=list(np.arange(first, first + length + 1e-6, 2.0)), loop=True)
            feet = P.plants(m, first, length) if flags & 1 else [0xFFFF, 0xFFFF]
            st = [(i, f) for i, f in P.contacts(m, fit.frames) if i < len(fit.frames) - 1] if flags & 1 else []
        else:
            first, length = 0, m.frames - 1
            fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
            feet, st = [0xFFFF, 0xFFFF], []
        data = fcv.serialise(fit.motion(fit.scale))
        c = fit.check(data)
        last = len(fit.frames) - 1
        end = fit.track(fit.scale)[-1]
        print("crouch 0x%X %-22s source %d..%d, %3d game frames, %6d bytes, ends %+.0f mm ahead, feet %s, steps %s; "
              "check mean/worst %.1f/%.1f deg" % (code, name, first, first + length, last + 1, len(data), end[2],
                                                  feet, [i for i, _f in st], c[0], c[1]))
        stk = struct.pack(">B", len(st[:24])) + b"".join(struct.pack(">H", i | (0x4000 if f else 0)) for i, f in st[:24])
        new.append((code, flags, data, last, feet, stk))
    rows, ents, steps = L.read_move(a.pack)
    codes = {n[0] for n in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, flags, data, last, feet, stk in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, flags, len(ents) - 1, last, feet[0], feet[1], 0))
        steps.append(stk)
    L.write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
