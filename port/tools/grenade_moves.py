#!/usr/bin/env python3
"""Leon's grenade of the 2023 game (wish of DevJunior, 04.12.2026: "falta aplicar las animaciones cuando utiliza
granadas"), added to a pack's melee/move.dat for runtime/locomotion.cpp re4_move_grenade (patch 0972,
wep/pl_grenade.cpp):

    0xA8 0140_hold_start_L0   the grenade comes up (the game's draw, PL_ARC 0xF of the grenade's archive)
    0xA9 0160_hold_loop       the aim idle, aimed down (the game's three-way aim 0x11)
    0xAA                      ... level (0x14)
    0xAB                      ... up (0x17)
    0xAD 0158_hold_end        lowered again when the aim is let go (0x10, patch 1009)
    0xAC 1400_throwing        the throw (0x12 / 0x15 / 0x18 and the last one's 0x13 / 0x16 / 0x19)

from cha0_wp5400H (the remake's hand grenade). Fitted to Leon's skeleton as his other movements are
(re9_finisher_pack.Fit, map "leon", two of the remake's frames a game frame). The aim's down and up: the hold with the
upper body bent from the waist and the chest (half each) by PITCH degrees, so the three-way blend of the game
(mot3 by the aim's pitch m3r) leans him as he aims. The throw: started RELEASE_LEAD game frames before its release
(the right hand's fastest frame) so that the grenade leaves the hand on the game's frame 5 (pl_grenade.cpp
wep19_r3_fire10's throwFrame), ended where the hand has come back to rest (SETTLED: the aim follows from there; the
remake's last second of standing is left out); the game's other times (the next grenade shown on 25, the aim back on 30, the last one
off to the footwork on 15) fall into its follow-through. Both in place: the root's travel is left out (the game moves
him while aiming by its own steps).

    grenade_moves.py PACK/melee/move.dat OUT/melee/move.dat --leon pl00.drs --grenade cha0_wp5400h.motlist.663

Rows of these codes already in the pack are replaced; the others are kept as they are. Disc files and the remake's
files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

DRAW, AIM, THROW, LOWER = 0xA8, 0xA9, 0xAC, 0xAD
PITCH = 22.0          # degrees the aim's down / up lean the upper body
RELEASE_LEAD = 5      # game frames of the throw before the release (pl_grenade.cpp throwFrame)
HAND = 10             # Leon's right hand
SETTLED = 20.0        # mm a game frame: the hand back at rest after the throw (the clip ends there)
SETTLE_AFTER = 15     # game frames after the release before the hand may count as settled


def rot_axis(axis, ang):
    axis = np.asarray(axis, dtype=np.float64)
    axis = axis / np.linalg.norm(axis)
    K = np.array([[0, -axis[2], axis[1]], [axis[2], 0, -axis[0]], [-axis[1], axis[0], 0]])
    return np.eye(3) + math.sin(ang) * K + (1.0 - math.cos(ang)) * (K @ K)


def bend(rows, model, deg):
    """`rows` with the waist (1) and the chest (2) turned about the body's side axis by deg / 2 each (the turn in
    model space, as re9_finisher_pack.turn_torso_to applies it)."""
    half = rot_axis((1.0, 0.0, 0.0), math.radians(deg) * 0.5)
    return [({**row[0], 1: half @ row[0][1], 2: (half @ row[0][1]).T @ half @ (half @ row[0][1]) @ row[0][2]},)
            + tuple(row[1:]) for row in rows]


def hand_height(rows, model):
    return float(np.mean([P.fk(model, r)[1][HAND][1] for r in rows]))


def still(fit, scale):
    """The fit's root track without its travel and turn (in place)."""
    tr = fit.track(scale)
    x0, y0, z0, yaw0 = tr[0]
    return [(x0, y, z0, yaw0) for (_x, y, _z, _yaw) in tr]


def serialise(fit, rows=None):
    rows = rows if rows is not None else fit.rows
    fixed = None
    if fit.game_like:
        fixed = {p: fit.model.parts[p].pos for p in (10, 16, 20, 24) if p in fit.order}
    return fcv.serialise(RT.build_motion(rows, fit.order, fit.tol, root=still(fit, fit.scale), fixed_pos=fixed))


def release_frame(fit, model):
    """The game frame of the throw where the right hand moves fastest (the grenade leaves it), and the first frame
    after it where the hand has settled again (SETTLED) or the last."""
    hand = np.array([P.fk(model, r)[1][HAND] for r in fit.rows])
    sp = np.linalg.norm(np.diff(hand, axis=0), axis=1)
    rel = int(np.argmax(sp)) + 1
    end = len(fit.rows) - 1
    for i in range(rel + SETTLE_AFTER, len(sp)):
        if sp[i] < SETTLED:
            end = i + 1
            break
    return rel, end


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", help="the pack's move.dat")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (.drs[:entry], the body)")
    ap.add_argument("--grenade", required=True, help="the remake's cha0_wp5400h.motlist.663")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, mots = R.read_motlist(Path(a.grenade))

    def motion(name):
        m = next((x for x in mots if x.name.endswith(name)), None)
        if m is None:
            raise SystemExit("%s: not in %s" % (name, a.grenade))
        return m

    new = []
    # the draw: the whole clip
    m = motion("0140_hold_start_L0")
    fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
    data = serialise(fit)
    c = fit.check(data)
    new.append((DRAW, data, len(fit.frames) - 1))
    print("grenade 0x%X draw: %d game frames, %d bytes; check mean/worst %.1f/%.1f deg" % (
        DRAW, len(fit.frames), len(data), c[0], c[1]))
    m = motion("0158_hold_end")
    fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
    data = serialise(fit)
    new.append((LOWER, data, len(fit.frames) - 1))
    print("grenade 0x%X lowered: %d game frames, %d bytes" % (LOWER, len(fit.frames), len(data)))
    # the aim: one still pose (the hold loop does not move), down / level / up
    m = motion("0160_hold_loop")
    fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
    level = fit.rows
    for k, deg in enumerate((-PITCH, 0.0, PITCH)):  # (a positive turn leans him back: the hand up)
        rows = bend(level, model, deg) if deg else level
        data = serialise(fit, rows)
        new.append((AIM + k, data, len(fit.frames) - 1))
        print("grenade 0x%X aim %s: %d game frames, %d bytes, the hand %.0f mm high" % (
            AIM + k, ("down", "level", "up")[k], len(fit.frames), len(data), hand_height(rows, model)))
    # the throw: from RELEASE_LEAD frames before the release to the end
    m = motion("1400_throwing")
    whole = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
    rel, end = release_frame(whole, model)
    start = max(0, rel - RELEASE_LEAD)
    frames = list(np.arange(whole.frames[start], whole.frames[end] + 1e-6, 2.0))
    fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True, frames=frames)
    data = serialise(fit)
    c = fit.check(data)
    new.append((THROW, data, len(fit.frames) - 1))
    print("grenade 0x%X throw: the release on game frame %d of the clip, taken %d..%d: %d game frames, %d bytes "
          "(the release on %d); check mean/worst %.1f/%.1f deg" % (THROW, rel, start, end, len(fit.frames), len(data),
                                                                   rel - start, c[0], c[1]))
    rows, ents, steps = L.read_move(a.pack)
    codes = {n[0] for n in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data, last in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(struct.pack(">B", 0))
    L.write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
