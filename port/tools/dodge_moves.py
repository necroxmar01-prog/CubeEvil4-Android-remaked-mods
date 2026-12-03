#!/usr/bin/env python3
"""The dodges of the 2023 game (wish of DevJunior, 01.12.2026: "the dodge at any time", with the clips of the PC mod
"Dodge Roll and Sprint" he sent: cha0_enemy_mod.motlist.663, Leon's escapes of the remake's QTEs), added to a pack's
melee/move.dat for runtime/dodge.cpp:

    0xF0 escape_B_VerB   back, ducking (the quick one)        0xF4 escape_R_VerA   to his right
    0xF1 escape_B_VerA   back handspring                      0xF5 escape_crouch   down under a swing, on the spot
    0xF2 escape_B_VerC   backflip                             0xF6 escape_FF       forward roll
    0xF3 escape_L_VerA   to his left                          0xF7 escape_FB       forward, turning round

Each is fitted to Leon's skeleton as the mod's kicks are (re9_finisher_pack.Fit, the root's travel kept as the
motion's root motion, two of the remake's frames a game frame); each row's first u16 after the frames is the game
frame from which another action may cut the dodge short (where the travel is done: the root moves less than 4 mm a
frame from there on and at least 45 % of the clip has played), the second the last frame of its invulnerability (the
travel's fastest part: 70 % of the clip's whole way covered).

    dodge_moves.py PACK/melee/move.dat OUT/melee/move.dat --leon pl00.drs --clips cha0_enemy_mod.motlist.663 \\
        --general cha0_general.motlist.663 [--speed 1.15]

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

DODGES = [(0xF0, "escape_B_VerB"), (0xF1, "escape_B_VerA"), (0xF2, "escape_B_VerC"), (0xF3, "escape_L_VerA"),
          (0xF4, "escape_R_VerA"), (0xF5, "escape_crouch"), (0xF6, "escape_FF"), (0xF7, "escape_FB")]


def marks(track):
    """(cancel, invulnerable to) game frames of a root track (per frame x, y, z mm)."""
    p = np.array([[t[0], t[2]] for t in track])
    step = np.r_[0.0, np.linalg.norm(np.diff(p, axis=0), axis=1)]
    whole = float(step.sum())
    n = len(step)
    done = np.cumsum(step)
    inv = int(np.argmax(done >= 0.7 * whole)) if whole > 50.0 else int(0.4 * n)
    cancel = n - 1
    for f in range(int(0.45 * n), n):
        if step[f:].max(initial=0.0) < 4.0:
            cancel = f
            break
    return max(cancel, inv + 1), max(6, inv), whole


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", help="the pack's move.dat")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (.drs[:entry], the body)")
    ap.add_argument("--clips", required=True, help="the mod's cha0_enemy_mod.motlist.663")
    ap.add_argument("--general", required=True, help="the remake's cha0_general.motlist.663 (the bones' rest)")
    ap.add_argument("--speed", type=float, default=1.15, help="played this much faster than the remake (snappier)")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    _v, mots = R.read_motlist(Path(a.clips))
    new = []
    for code, name in DODGES:
        m = next((x for x in mots if x.name.endswith(name)), None)
        if m is None:
            print("%s: not in %s" % (name, a.clips))
            continue
        P.rest_from(m, gen[0])
        step = 2.0 * a.speed
        frames = list(np.arange(0.0, m.frames - 1e-6, step)) + [m.frames - 1.0]
        fit = P.Fit(m, model, "leon", step, a.tolerance, m.frames, False, frames=frames)
        data = fcv.serialise(fit.motion(fit.scale))
        c = fit.check(data)
        track = fit.track(fit.scale)
        cancel, inv, whole = marks(track)
        last = len(frames) - 1
        end = track[-1]
        print("dodge 0x%X %-14s %3d game frames, %6d bytes, travels %4.0f mm (ends at %+.0f, %+.0f, turned %+.0f deg); "
              "cancel from %d, invulnerable to %d; check mean/worst %.1f/%.1f deg" % (
                  code, name, last, len(data), whole, end[0], end[2], np.degrees(end[3]), cancel, inv, c[0], c[1]))
        new.append((code, data, last, cancel, inv))
    rows, ents, steps = L.read_move(a.pack)
    codes = {c for c, *_r in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data, last, cancel, inv in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, cancel, inv, 0))
        steps.append(b"\x00")
    L.write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
