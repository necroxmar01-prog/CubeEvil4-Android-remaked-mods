#!/usr/bin/env python3
"""Leon's TMP as in the 2023 game (DevJunior, 22.12.2026, video 130183: "que recrees algunas animaciones para la tpm de
este video"), added to a pack's melee/move.dat, on the shouldered aim it already has (0xDC..0xDE, tmp_aim_rows.py):

    0xFD..0xFF  the shot over the aim down / level / up (patch 1004): the gun's kick into the shoulder on the pack's
                aim pose. Frame 0 is the aim itself: the game takes the bullet's line from it; a held trigger starts it
                anew every 3 frames.
    0xD0..0xD2  the reload at the three levels (long_weapon_reloads.py: 0810_reload over the game's length), led out of
                the shouldered aim and back into it (LEAD frames; the runtime leaves it 9 frames before its end)

    tmp_remake_moves.py PACK/melee/move.dat OUT/melee/move.dat --leon pl00.drs --weapons MOTLIST_DIR \\
        --general cha0_general.motlist.663 --wep11 wep11.drs [--kick 1.0]

Disc files and the remake's files are read, never put into the repository."""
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
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

KICK = (0.0, 1.0, 0.72, 0.42, 0.22, 0.10, 0.04, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0)  # by frame; 0: the bullet's line is the aim's
RISE, BACK_MM, GIVE = 2.4, 14.0, 1.0  # degrees, mm, degrees at its height
LEGS = (0, 17, 18, 19, 20, 21, 22, 23, 24, 25)
LEAD = 7      # the reload's first frames out of the aim
BACK = 12     # its last ones into the aim, done TAIL + 1 frames before its end
TAIL = 9      # runtime/locomotion.cpp re4_move_reload_tail kTail


def mix(a, b, w):
    axis, ang = P.axis_angle(a.T @ b)
    return a @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))


def build(model, tol, rows, order, held):
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
    mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
    mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + [j for j in held.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    return fcv.serialise(mot)


def shots(model, tol, aims, kick):
    """The remake kicks this gun in code (its 0500_shoot moves nobody: under 1 degree), so the kick is made here: the gun
    straight back into the shoulder and its muzzle up on the frame after the shot, half gone when a held trigger fires
    again (3 frames), the chest giving way a little, both hands kept on the gun."""
    out = []
    for code, src in ((0xFD, 0xDC), (0xFE, 0xDD), (0xFF, 0xDE)):
        aim = aims[src]
        g = fcv.parse(aim)
        order = sorted({j.parts_no for j in g.joints if j.parts_no not in L.HELD})
        base, hip = T.locals_of(model, aim, 0, False)
        rot0, pos0 = P.fk(model, (base, hip))
        bar = rot0[10] @ T.BARREL
        side = np.cross(bar, [0.0, 1.0, 0.0])
        side /= np.linalg.norm(side)
        rows, rise, back = [], [], []
        for w in KICK:
            w *= kick
            loc = dict(base)
            lean = P.rot_axis(side, math.radians(GIVE * w))  # the chest back
            par = model.parts[2].parent
            loc[2] = rot0[par].T @ lean @ rot0[2]
            rot, _pos = P.fk(model, (loc, hip))
            pr = model.parts[3].parent  # the head stays on the sights
            loc[3] = rot[pr].T @ rot0[3]
            up = P.rot_axis(side, math.radians(RISE * w))
            right = pos0[10] - bar * BACK_MM * w + np.array([0.0, 2.0 * w, 0.0])
            left = right + up @ (pos0[16] - pos0[10])
            rot, _pos = P.fk(model, (loc, hip))
            T.bend(model, loc, (hip,), 10, right, rot[2] @ T.POLES[10], up @ rot0[10])
            T.bend(model, loc, (hip,), 16, left, rot[2] @ T.POLES[16], up @ rot0[16])
            rot, pos = P.fk(model, (loc, hip))
            b = rot[10] @ T.BARREL
            rise.append(math.degrees(math.asin(b[1]) - math.asin(bar[1])))
            back.append(float((pos0[10] - pos[10]) @ bar))
            rows.append((loc, hip))
        data = build(model, tol, rows, order, g)
        print("0x%02x: %d frames, %d bytes; the barrel %s deg up, the gun %s mm back" % (
            code, len(rows) - 1, len(data), " ".join("%.1f" % x for x in rise[:8]), " ".join("%.0f" % x for x in back[:8])))
        out.append((code, data, len(rows) - 1))
    return out


def reloads(model, tol, weapons, ref, wep11, aim):
    out = []
    a_loc, a_hip = T.locals_of(model, aim, 0, False)
    a_rot = P.fk(model, (a_loc, a_hip))[0]
    for code, data, n in L.reloads(model, tol, weapons, ref, {"wep11": wep11}):
        g = fcv.parse(data)
        order = sorted({j.parts_no for j in g.joints if j.parts_no not in L.HELD})
        rows = []
        lead, back = max(4, LEAD * n // 70), max(6, BACK * n // 70)
        end = n - TAIL - 1
        for f in range(n + 1):
            loc, _hip = T.locals_of(model, data, f, False)
            # the aim's stance under it (the feet stay; only the body above the hips works), the waist facing as the reload's
            waist = P.fk(model, (loc, a_hip))[0][1]
            loc = {**loc, **{q: a_loc[q] for q in LEGS if q in a_loc}, 1: a_rot[0].T @ waist}
            w = max(1.0 - T.smooth(f / float(lead)), T.smooth((f - (end - back)) / float(back)))
            rows.append(({q: mix(loc[q], a_loc[q], w) for q in order}, a_hip))
        out.append((code, build(model, tol, rows, order, g), n))
        print("0x%02x: the reload out of the aim in %d frames, back in it by frame %d of %d, %d bytes" % (
            code, lead, end, n, len(out[-1][1])))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--weapons", required=True)
    ap.add_argument("--general", required=True)
    ap.add_argument("--wep11", required=True, help="the disc's em/wep11.drs")
    ap.add_argument("--kick", type=float, default=1.0, help="the recoil's strength")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    rows, ents, steps = L.read_move(a.pack)
    have = {r[0]: ents[struct.unpack_from(">H", r, 2)[0]] for r in rows}
    if not all(c in have for c in (0xDC, 0xDD, 0xDE)):
        raise SystemExit("the pack has no shouldered TMP aim (tmp_aim_rows.py)")
    new = shots(model, a.tolerance, have, a.kick)
    new += reloads(model, a.tolerance, a.weapons, gen[0], a.wep11, have[0xDC])
    codes = {c for c, _d, _n in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data, last in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
