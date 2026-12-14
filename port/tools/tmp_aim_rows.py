#!/usr/bin/env python3
"""The TMP aimed as the 2023 game aims it, two-handed before the chest, in a mods pack's move.dat (DevJunior,
13./14.12.2026: "que cuando tenga la tmp siempre apunte como en la imagen y no desde la cadera ... dentro del paquete de
animaciones porque yo voy a meter más modelos de tmp"; then, with the remake's motlists: "usa las que son a dos manos a
la altura del pecho").

The game aims the TMP from the hip: pl_machine.cpp blends the weapon archive's WEP 0x1B (level), 0x1F (up, the barrel 68
degrees up) and 0x21 (down, 60 degrees) by the aim's pitch, and fires with 0x1C / 0x20 / 0x22. With patch 0983 Leon
takes move.dat codes 0xDC / 0xDD / 0xDE in their place for aiming and firing (runtime/locomotion.cpp re4_move_tmp_aim),
whatever TMP model the packs hold. This tool makes them from the remake's TMP with the stock, cha0_wp4210H 0160_hold_loop
(both hands on the gun before the chest): one cycle as long as the game's aim (40 frames), the game's gun laid in the remake's
right hand as the remake holds its own (the grip from the game's level aim), the upper body turned from the waist so
that the barrel points where each of the game's three poses points it. Rows 0xDC..0xDE already there are replaced.

(14.12.2026) The weapon archive's WEP index k is its entry k - 4 (as re9_finisher_pack.py reads them); the first two
versions of this tool took the entries themselves and so other motions: the TMP held up above the head on the device.

    python3 port/tools/tmp_aim_rows.py PACK/melee/move.dat OUT/melee/move.dat --leon pl00.drs \\
        --weapons MOTLIST_DIR --general cha0_general.motlist.663 --wep11 wep11.drs

Disc files and the remake's files are read, never put into the repository.
"""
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

AIMS = [(0xDC, 0x1B), (0xDD, 0x1F), (0xDE, 0x21)]  # move.dat code, the game's pose it stands for (WEP index)
# the TMP with its stock (cha0_wp4210H): the gun up before the chest, the hands 22 cm apart; the bare TMP's (wp4200H)
# holds it low at the hip (its right hand 18 cm above the hips, the stock's 46 cm)
HOLD = ("cha0_wp4210H.motlist.663", "0160_hold_loop")
BARREL = np.array([-1.0, 0.0, 0.0])  # the game's guns lie along the right hand's -x


# (14.12.2026, the remake's picture: the stock at the shoulder, the cheek on it, the sights before the eye) the remake's
# hold laid on the game's Leon kept the hands out before the chest (the right one 30 cm ahead of the shoulder, below it):
# the right hand pulled in before the right breast and up under the chin, the left one kept where it is on the gun
# (the gun's line unchanged), the head bowed onto the gun. In the chest's frame (part 2: x Leon's left, y up, z ahead,
# mm); the elbows bent towards POLES (the right one out and down, the left one down)
SHOULDER_HAND = np.array([-115.0, 220.0, 200.0])
POLES = {10: np.array([-0.4, -1.0, -0.15]), 16: np.array([0.3, -1.0, 0.0])}
CHAIN = {10: (7, 8, 6), 16: (13, 14, 12)}
HEAD_BOW = (math.radians(12.0), math.radians(-4.0))  # the neck bowed forward, the head leant onto the stock (right)


def bend(model, local, row, hand, want, pole, turn=None):
    """One arm (CHAIN[hand]) bent so that the hand lies at `want` (model space), its elbow towards `pole`; the hand's
    turn in the world kept (or made `turn`)."""
    sh, el, twist = CHAIN[hand]
    par = [p.parent for p in model.parts]
    rot, pos = P.fk(model, (local,) + row)
    keep = rot[hand] if turn is None else turn
    s0, e0, w0 = pos[sh], pos[el], pos[hand]
    a, b = np.linalg.norm(e0 - s0), np.linalg.norm(w0 - e0)
    t = want - s0
    d = min(np.linalg.norm(t), a + b - 1.0)
    t = t / np.linalg.norm(t)
    perp = pole - np.dot(pole, t) * t
    perp /= np.linalg.norm(perp)
    ca = max(-1.0, min(1.0, (a * a + d * d - b * b) / (2.0 * a * d)))
    elbow = s0 + t * a * ca + perp * a * math.sqrt(1.0 - ca * ca)
    w = rot[par[sh]]
    q = w.T @ P.rotation_between(e0 - s0, elbow - s0) @ w
    local[sh] = q @ local.get(sh, np.eye(3))
    local[twist] = q @ local.get(twist, np.eye(3))
    rot, pos = P.fk(model, (local,) + row)
    w = rot[par[el]]
    local[el] = w.T @ P.rotation_between(pos[hand] - pos[el], want - pos[el]) @ w @ local.get(el, np.eye(3))
    rot, _pos = P.fk(model, (local,) + row)
    local[hand] = rot[par[hand]].T @ keep


def shouldered(model, rows):
    """`rows` with the gun at the shoulder (SHOULDER_HAND)."""
    out = []
    for r in rows:
        local, rest = dict(r[0]), tuple(r[1:])
        rot, pos = P.fk(model, (local,) + rest)
        c = rot[2]
        right = pos[2] + c @ SHOULDER_HAND
        left = right + (pos[16] - pos[10])
        for hand, want in ((10, right), (16, left)):
            bend(model, local, rest, hand, want, c @ POLES[hand])
        w = rot[2]
        local[3] = w.T @ P.rot_axis(c @ np.array([1.0, 0.0, 0.0]), HEAD_BOW[0]) @ w @ local.get(3, np.eye(3))
        rot, _pos = P.fk(model, (local,) + rest)
        w = rot[3]
        local[4] = w.T @ P.rot_axis(c @ np.array([0.0, 0.0, 1.0]), HEAD_BOW[1]) @ w @ local.get(4, np.eye(3))
        out.append((local,) + rest)
    return out


DRAW = 0x1A  # the game's draw (WEP index): wep11_r3_ready00 plays it through cMot3, then set00 blends 3 frames to the aim


def locals_of(model, data, frame, ik):
    """The local turns of every part and the hips' position at `frame` of the game's motion `data`."""
    from tools.motion import evalhost
    fr = evalhost.Player(model, fcv.parse(data), ik=ik).frame(frame)
    rot = []
    for i in range(model.n_parts):
        h = np.array(fr.mat[i]).reshape(3, 4)[:, :3]
        rot.append(h / np.linalg.norm(h, axis=0))
    loc = {i: (rot[i] if p.parent < 0 else rot[p.parent].T @ rot[i]) for i, p in enumerate(model.parts)}
    return loc, np.array(fr.world[0], dtype=np.float64)


DOWN = 0x1D  # the game's lowering (WEP index): wep11_r2_down, from the hip


def blend_row(model, tol, game, aim, order, weight):
    """The game's motion `game` turned towards the first frame of `aim` by weight(frame, last frame) (0 the game's)."""
    g = fcv.parse(game)
    n = g.max_frame
    a_loc, a_hip = locals_of(model, aim, 0, False)
    rows = []
    for f in range(n + 1):
        d_loc, d_hip = locals_of(model, game, f, True)
        w = weight(f, n)
        loc = {}
        for part in order:
            axis, ang = P.axis_angle(d_loc[part].T @ a_loc[part])
            loc[part] = d_loc[part] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
        rows.append((loc, d_hip + (a_hip - d_hip) * w))
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
    mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
    mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + [j for j in g.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    return fcv.serialise(mot)


def smooth(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


CARRY_STAND = None  # the pack's carried TMP's stand (move.dat 0xE0, long_weapon_reloads.py), set by main()


def down_row(model, tol, game_down, aim, order):
    """(14.12.2026, video 125869: "al dejar de apuntar sigue usando la cadera") the game's lowering starts at the hip:
    turned into one that starts at the shouldered aim. (Video 125883: "cuando está parado y deja de apuntar aún vuelve un
    momento a la animación de la cadera clásica y luego a la nueva") it ends, when the pack carries the TMP the
    remake's way (0xE0), in that carry's stand, not in the game's lowering to the hip: 12 frames from the aim into the
    stand's first frame. move.dat code 0xDB (patch 0983 in wep11_r2_down)."""
    if CARRY_STAND is None:
        return blend_row(model, tol, game_down, aim, order, lambda f, n: 1.0 - smooth(f / 8.0))
    g = fcv.parse(game_down)
    n = 12
    a_loc, a_hip = locals_of(model, aim, 0, False)
    c_loc, c_hip = locals_of(model, CARRY_STAND, 0, False)
    keyed = {j.parts_no for j in fcv.parse(CARRY_STAND).joints}
    rows = []
    for f in range(n + 1):
        d_loc, _d_hip = locals_of(model, game_down, min(f, g.max_frame), True)
        w = smooth(f / float(n))
        loc = {}
        for part in order:
            end = c_loc[part] if part in keyed else d_loc[part]
            axis, ang = P.axis_angle(a_loc[part].T @ end)
            loc[part] = a_loc[part] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
        rows.append((loc, a_hip + (c_hip - a_hip) * w))
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
    mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
    mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + [j for j in g.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    return fcv.serialise(mot)


def draw_row(model, tol, game_draw, aim, order):
    """(14.12.2026, video 125844: "tiene un leve corte antes de apuntar") the game's draw brings the TMP to the hip, then
    the aim jumps to the shoulder in 3 frames: the draw turned into one that ends in the shouldered aim (the first
    frame the game's, smoothly into the aim's first frame by frame 5, where ready10 hands over). move.dat code 0xDF (patch 0983 in
    wep11_r3_ready00; v2 wrote a row 0x70 of the Studio, whose checksum missed the archive the game reads: video 125851)."""
    g = fcv.parse(game_draw)
    n = g.max_frame
    a_loc, a_hip = locals_of(model, aim, 0, False)
    rows = []
    for f in range(n + 1):
        d_loc, d_hip = locals_of(model, game_draw, f, True)
        t = min(1.0, f / 5.0)  # wep11_r3_ready10 leaves the draw at frame 5 (set40 cuts it on a key)
        w = t * t * (3.0 - 2.0 * t)
        loc = {}
        for part in order:
            axis, ang = P.axis_angle(d_loc[part].T @ a_loc[part])
            loc[part] = d_loc[part] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
        rows.append((loc, d_hip + (a_hip - d_hip) * w))
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
    mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
    mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + [j for j in g.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    return fcv.serialise(mot)


def fnv(data):
    h = 2166136261
    for b in data[:256]:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


def barrel(model, row):
    return P.fk(model, row)[0][10] @ BARREL


def game_barrel(model, data, frames):
    from tools.motion import evalhost
    pl = evalhost.Player(model, fcv.parse(data), ik=False)
    d = np.zeros(3)
    for f in frames:
        h = np.array(pl.frame(f).mat[10]).reshape(3, 4)[:, :3]
        d += (h / np.linalg.norm(h, axis=0)) @ BARREL
    return d / np.linalg.norm(d)


def finish(model, tol, warc, code, wep, rows, order, out):
    """`rows` (the TMP's aim pose `code`, the game's WEP `wep`) with the upper body turned until the mean barrel lies on
    the game's, built into a motion; after the level one the draw into it and the lowering from it."""
    gdata = warc.entry(wep - 4)
    game = fcv.parse(gdata)
    n = game.max_frame
    want = game_barrel(model, gdata, range(0, n + 1, 4))
    # the upper body turned from the waist until the mean barrel lies on the game's
    for _i in range(5):
        have = np.mean([barrel(model, r) for r in rows], axis=0)
        have /= np.linalg.norm(have)
        axis, ang = P.axis_angle(P.rotation_between(have, want))
        if ang < 1e-4:
            break
        rows = [(P.spread_aim(r[0], axis, ang),) + tuple(r[1:]) for r in rows]
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
    mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
    mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + \
                 [j for j in game.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    data = fcv.serialise(mot)
    got = game_barrel(model, data, range(0, n + 1, 4))
    gap = L.left_hand_gap(model, data, range(0, n + 1, 5))
    print("0x%02x (the game's 0x%02x): %d frames, %d bytes, the barrel %.1f deg off the game's, hands %.0f..%.0f mm "
          "apart" % (code, wep, n, len(data), math.degrees(math.acos(max(-1.0, min(1.0, float(got @ want))))),
                     gap[1], gap[2]))
    out.append((code, data))
    if code == 0xDC:
        draw = draw_row(model, tol, warc.entry(DRAW - 4), data, order)
        print("draw: %d frames into the shouldered aim, %d bytes" % (fcv.parse(draw).max_frame, len(draw)))
        out.append((0xDF, draw, fnv(warc.entry(DRAW - 4))))
        down = down_row(model, tol, warc.entry(DOWN - 4), data, order)
        print("lowering: %d frames from the shouldered aim, %d bytes" % (fcv.parse(down).max_frame, len(down)))
        out.append((0xDB, down))


# (14.12.2026, DevJunior, pictures 125865..125873: "la animación de apuntado debería ser similar a la de escopeta") the
# game's own shotgun aim (wep07_r3_set00: WEP 0x1A level, 0x20 up, 0x22 down; its barrel on the right hand's -x like the
# TMP's, 0.4 / 0.7 / 3.3 deg from the TMP's) taken whole, the left hand moved from the pump onto the TMP's fore grip
# (where the game's TMP aim 0x1B holds it, in the right hand's frame)
SHOTGUN = {0xDC: 0x1A, 0xDD: 0x20, 0xDE: 0x22}


def shotgun_aims(model, tol, wep07, wep11):
    from tools.motion import evalhost
    sarc = U.Archive(Path(wep07).read_bytes(), ">")
    warc = U.Archive(Path(wep11).read_bytes(), ">")
    fr = evalhost.Player(model, fcv.parse(warc.entry(0x1B - 4)), ik=False).frame(0)
    turn = {}
    for i in (10, 16):
        h = np.array(fr.mat[i]).reshape(3, 4)[:, :3]
        turn[i] = h / np.linalg.norm(h, axis=0)
    grip = turn[10].T @ (np.array(fr.world[16]) - np.array(fr.world[10]))
    hold = turn[10].T @ turn[16]
    print("the TMP's fore grip in the right hand's frame: %s mm" % np.round(grip).tolist())
    out = []
    for code, wep in AIMS:
        sdata = sarc.entry(SHOTGUN[code] - 4)
        sg = fcv.parse(sdata)
        order = sorted({j.parts_no for j in sg.joints if j.parts_no not in L.HELD} | {12, 13, 14, 15, 16})
        rows = []
        for f in range(sg.max_frame + 1):
            loc, hip = locals_of(model, sdata, f, False)
            rot, pos = P.fk(model, (loc, hip))
            chest = rot[2]
            bend(model, loc, (hip,), 16, pos[10] + rot[10] @ grip, chest @ POLES[16], rot[10] @ hold)
            rows.append((loc, hip))
        finish(model, tol, warc, code, wep, rows, order, out)
    return out


def aims(model, tol, weapons, ref, wep11):
    warc = U.Archive(Path(wep11).read_bytes(), ">")
    level = warc.entry(0x1B - 4)
    hold = L.clip_of(weapons, HOLD[0], HOLD[1], ref)
    off = L.grip_offset(model, tol, hold, level)
    print("the game's TMP in the remake's right hand turned %.0f deg" % math.degrees(P.axis_angle(off)[1]))
    out = []
    for code, wep in AIMS:
        gdata = warc.entry(wep - 4)
        game = fcv.parse(gdata)
        n = game.max_frame
        first, length = P.find_loop(hold, (2 * n, 2 * n))
        fit = P.Fit(hold, model, "leon", 2.0, tol, hold.frames, True,
                    frames=list(np.arange(first, first + length + 1e-6, 2.0)), loop=True)
        rows = [({**r[0], 10: r[0].get(10, np.eye(3)) @ off},) + tuple(r[1:]) for r in fit.rows]
        rows = shouldered(model, rows)
        finish(model, tol, warc, code, wep, rows, fit.order, out)
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", help="the pack's melee/move.dat")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (.drs[:entry], the body)")
    ap.add_argument("--weapons", help="the folder of Leon's weapon motlists (cha0_wp4200H …)")
    ap.add_argument("--general", help="the remake's cha0_general.motlist.663 (the bones' rest)")
    ap.add_argument("--wep11", required=True, help="the disc's em/wep11.drs")
    ap.add_argument("--tolerance", type=float, default=0.004)
    ap.add_argument("--like-shotgun", metavar="WEP07",
                    help="the disc's em/wep07.drs: the game's shotgun aim for the TMP (in place of the remake's hold)")
    ap.add_argument("--classic-reload", action="store_true",
                    help="drop the remake's TMP reload (0xD0..0xD2, long_weapon_reloads.py): the game's own (DevJunior, "
                         "14.12.2026: \"la animación de recarga que sea la clásica de la tmp\")")
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    global CARRY_STAND
    prow, pents, _ps = L.read_move(a.pack)
    for r in prow:
        if r[0] == 0xE0:
            CARRY_STAND = pents[struct.unpack_from(">BBH", r)[2]]
            print("the lowering ends in the pack's TMP carry stand (0xE0)")
    if a.like_shotgun:
        new = shotgun_aims(model, a.tolerance, a.like_shotgun, a.wep11)
    else:
        if not a.weapons or not a.general:
            ap.error("--weapons and --general (or --like-shotgun)")
        _v, gen = R.read_motlist(Path(a.general))
        new = aims(model, a.tolerance, a.weapons, gen[0], a.wep11)
    rows, ents, steps = L.read_move(a.pack)
    codes = {c[0] for c in new} | ({0xD0, 0xD1, 0xD2} if a.classic_reload else set())
    sums = {c[2] for c in new if c[0] == 0xDF}  # v2's row 0x70 for the draw goes
    keep = [i for i, r in enumerate(rows) if r[0] not in codes and not
            (r[0] == 0x70 and (struct.unpack_from(">H", r, 6)[0] << 16 | struct.unpack_from(">H", r, 8)[0]) in sums)]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for c in new:
        code, data = c[0], c[1]
        ents.append(data)
        last = struct.unpack_from(">H", data, 0)[0]
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, 0, 0, 0))
        steps.append(b"\x00")
    L.write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
