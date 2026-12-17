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

(03.12.2026, DevJunior, a video of the remake: "da volteretas en lugar de hacer el paso ligero que se ve en el video")
the remake's light steps of cha0_general, --general, as four more (runtime/dodge.cpp's default style since then):

    0xF8 0330_step_F   forward      0xF9 0331_step_B   back      0xFA 0332_step_L   left      0xFB 0333_step_R   right

at the remake's own pace (two of its frames a game frame), travel at most STEP_TRAVEL mm, cut STEP_SETTLE game frames
after its first burst.
Without --clips only the steps are made (the rows of the other dodges stay as they are).

(11.12.2026, DevJunior: "necesito cambiar la animación de cuando se rueda … una donde se lanzaba por el aire y rodaba
en el suelo, se vería mejor esa animación para un escape rápido") --dive: the dive the PC mod "Dodge Roll and Sprint"
plays as its dodge roll (its DodgeRoll.lua: moves.dive_roll = general_0372_window_Jumpout, Leon's dive through a
window: off his feet, through the air, a roll on the floor and up), from --general, as one more:

    0xFC 0372_window_Jumpout   the dive roll (runtime/dodge.cpp: the forward roll's place when the pack has it)

its travel (5.2 m in the remake, a window's) cut to DIVE_TRAVEL mm, at --speed.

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

STEPS = [(0xF8, "0330_step_F"), (0xF9, "0331_step_B"), (0xFA, "0332_step_L"), (0xFB, "0333_step_R")]
STEP_TRAVEL = 1500.0   # mm at most over the kept part
STEP_SETTLE = 4        # game frames kept after the step's burst (the clip strides on after it)
STEP_INVULNERABLE = 9   # game frames (a step is no roll: a short window, the perfect dodge's)

DIVE = (0xFC, "0372_window_Jumpout")
DIVE_TRAVEL = 3200.0  # mm (the remake's 5.2 m: a window's; the mod's own share is set by the player, 100 % there)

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
    ap.add_argument("--clips", help="the mod's cha0_enemy_mod.motlist.663 (the escapes; without it only the steps)")
    ap.add_argument("--general", required=True, help="the remake's cha0_general.motlist.663 (the bones' rest)")
    ap.add_argument("--speed", type=float, default=1.15, help="played this much faster than the remake (snappier)")
    ap.add_argument("--dive", action="store_true", help="the dive roll (0xFC) from --general")
    ap.add_argument("--dive-travel", type=float, default=DIVE_TRAVEL, help="the dive's travel, mm")
    ap.add_argument("--dive-lift", type=float, default=1.0,
                    help="the dive's height over the hips at rest, this share of the remake's (16.12.2026: 0.5)")
    ap.add_argument("--no-steps", action="store_true", help="the pack's light steps kept as they are")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    mots = R.read_motlist(Path(a.clips))[1] if a.clips else []
    new = []
    for code, name in [] if a.no_steps else STEPS:
        m = next((x for x in gen if x.name.endswith(name)), None)
        if m is None:
            print("%s: not in %s" % (name, a.general))
            continue
        fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
        track = fit.track(fit.scale)
        p = np.array([[t[0], t[2]] for t in track])
        step = np.r_[0.0, np.linalg.norm(np.diff(p, axis=0), axis=1)]
        whole = float(step.sum())
        # the clips go on into more strides (3 to 4 m): the light step is the first burst, up to where its speed
        # first falls to a low (frame 11 to 13), and a few frames on
        peak = int(np.argmax(step[:16]))
        done = next((i for i in range(peak + 1, min(len(step) - 1, 24)) if step[i] <= step[i + 1]), peak + 6)
        end = min(len(step) - 1, done + STEP_SETTLE)
        whole = float(step[:end + 1].sum())
        if end < len(step) - 1:
            fit = P.Fit(m, model, "leon", 2.0, a.tolerance, end * 2.0 + 1.0, True)
            track = fit.track(fit.scale)
        k = min(1.0, STEP_TRAVEL / whole) if whole > 1.0 else 1.0
        data = fcv.serialise(fit.motion(fit.scale * k))  # (the root's travel scaled, its height too: a lower hop)
        c = fit.check(data)
        track = [(t[0] * k, t[1], t[2] * k, t[3]) for t in fit.track(fit.scale)]
        cancel, inv, moved = marks(track)
        inv = min(inv, STEP_INVULNERABLE)
        last = len(fit.frames) - 1
        cancel = max(inv + 1, min(cancel, done))  # the aim or a shot right after the step's burst
        print("step 0x%X %-12s %3d game frames, %6d bytes, travels %4.0f mm (the remake's %.0f), cancel from %d, "
              "invulnerable to %d; check mean/worst %.1f/%.1f deg" % (code, name, last, len(data), moved, whole, cancel,
                                                                     inv, c[0], c[1]))
        new.append((code, data, last, cancel, inv))
    for code, name in DODGES if mots else []:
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
    if a.dive:
        code, name = DIVE
        m = next((x for x in gen if x.name.endswith(name)), None)
        if m is None:
            sys.exit("%s: not in %s" % (name, a.general))
        P.rest_from(m, gen[0])
        step = 2.0 * a.speed
        frames = list(np.arange(0.0, m.frames - 1e-6, step)) + [m.frames - 1.0]
        fit = P.Fit(m, model, "leon", step, a.tolerance, m.frames, False, frames=frames)
        # (DevJunior, 16.12.2026: "bajar la altura y darle un poco más de distancia de recorrido") the hips above their
        # height at rest raised only --dive-lift of the remake's (a window's leap), the travel --dive-travel
        rest = float(model.parts[0].pos[1])
        peak = max(float(r[1][1]) for r in fit.rows)
        fit.rows = [(r[0], np.array([r[1][0], rest + (r[1][1] - rest) * a.dive_lift if r[1][1] > rest else r[1][1],
                                     r[1][2]])) + tuple(r[2:]) for r in fit.rows]
        print("dive: the hips' highest %.0f mm over their rest, now %.0f" % (peak - rest, (peak - rest) * a.dive_lift))
        p = np.array([[t[0], t[2]] for t in fit.track(fit.scale)])
        whole = float(np.linalg.norm(np.diff(p, axis=0), axis=1).sum())
        k = min(1.0, a.dive_travel / whole) if whole > 1.0 else 1.0
        data = fcv.serialise(fit.motion(fit.scale * k))
        c = fit.check(data)
        track = [(t[0] * k, t[1], t[2] * k, t[3]) for t in fit.track(fit.scale)]
        cancel, inv, moved = marks(track)
        last = len(frames) - 1
        # he may run on once he is up again ("no tenga diley para seguirse moviendo fluido"): the first frame after the
        # roll's lowest where his hips are back at 80 % of their height at rest (the root still drifts after it)
        top = float(model.parts[0].pos[1])
        hips = [float(r[1][1]) for r in fit.rows]
        low = len(hips) // 4 + int(np.argmin(hips[len(hips) // 4:]))
        up = next((i for i in range(low, len(hips)) if hips[i] >= 0.8 * top), cancel)
        cancel = max(inv + 1, min(cancel, up))
        print("dive 0x%X %-20s %3d game frames, %6d bytes, travels %4.0f mm (the remake's %.0f); cancel from %d, "
              "invulnerable to %d; check mean/worst %.1f/%.1f deg" % (code, name, last, len(data), moved, whole, cancel,
                                                                     inv, c[0], c[1]))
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
