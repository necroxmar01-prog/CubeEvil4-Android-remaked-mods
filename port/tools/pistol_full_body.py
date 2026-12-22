#!/usr/bin/env python3
"""The handguns' aim idle and fire of the 2023 game with the remake's whole body, arms included (Remake movement
framework, stage 2; DevJunior, 20.12.2026: "rehacer con cuerpo completo"). The try of 26.11.2026 (re9_finisher_pack.py
pistol_poses) kept the game's arms and turned the remake's torso until they held the gun on the game's line: the body
moved out of step with the arms and the head bent over the gun ("quita lo de tener la postura levantada, no queda
bien"). Here the remake's arms stay with its torso (both hands on the gun as the remake holds it) and the whole upper
body (waist and chest, half each) turns until the right hand, which holds the gun, lies as in the game's pose: the
laser and the shots keep the game's line for each of its three poses (down, level, up) while the body is the remake's.
The head looks where the game's pose has it look.

    pistol_full_body.py PACK_MOVE.dat OUT_MOVE.dat --leon pl00.drs --general cha0_general.motlist.663
                        --weapons FOLDER (cha0_wp4000H.motlist.663) --wep01 wep01.drs [--wep06 wep06.drs]

The rows go into the pack's move.dat in place of any of the same code (runtime/locomotion.cpp re4_move_hg_pose, patch
0956): 0xB8 + k aim and 0xBC + k fire for the 21-frame fire of wep01..04 and 38 (made from wep01), 0xC0 + k / 0xC4 + k
for the 23-frame one of wep05 and 06 (from wep06, when given); k 0 down, 1 level, 2 up. Every other row of the pack
stays as it is. Game files never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

SETS = [(0xB8, 0xBC, "wep01"), (0xC0, 0xC4, "wep06")]


def hand_turn_ik(model, data, frames, part=10):
    """The mean model-space turn of `part` over `frames` of the game's motion `data` played with its IK (the game's
    aim poses place the hands with IK effector keys: without them the arms stand at rest)."""
    from tools.motion import evalhost
    pl = evalhost.Player(model, fcv.parse(data), ik=True)
    acc = np.zeros((3, 3))
    for f in frames:
        h = np.array(pl.frame(f).mat[part]).reshape(3, 4)[:, :3]
        acc += h / np.linalg.norm(h, axis=0)
    u_, _s, vt = np.linalg.svd(acc)
    return u_ @ vt


def ours(rows, order, tol, fixed):
    """FCV of `rows` as they are: the remake's whole body, arms and hands included."""
    return fcv.serialise(RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed))


def turn_body_to(rows, model, order, tol, fixed, want_rot, frames, steps=5):
    """`rows` with the waist (1) and the chest (2) turned, half each, until the remake's own right hand lies as
    `want_rot` (model space)."""
    for _i in range(steps):
        have = P.hand_turn(model, ours(rows, order, tol, fixed), frames)
        axis, ang = P.axis_angle(want_rot @ have.T)
        if ang < 1e-4:
            break
        half = P.rot_axis(axis, ang * 0.5)
        rows = [({**row[0], 1: half @ row[0][1],
                  2: (half @ row[0][1]).T @ half @ (half @ row[0][1]) @ row[0][2]},) + tuple(row[1:])
                for row in rows]
    return rows


def point_dir(model, data, frames, ik):
    """The mean direction from the right shoulder (7) to the right hand (10) over `frames` (model space): where the arm
    points the gun."""
    from tools.motion import evalhost
    pl = evalhost.Player(model, fcv.parse(data), ik=ik)
    d = np.zeros(3)
    for f in frames:
        p = pl.frame(f)
        v = np.array(p.world[10]) - np.array(p.world[7])
        d += v / np.linalg.norm(v)
    return d / np.linalg.norm(d)


def aim_to(rows, model, order, tol, fixed, want, frames, steps=6):
    """`rows` with the upper body (waist, chest, shoulders; the neck back by a share: re9_finisher_pack spread_aim)
    turned until the right arm points along `want` (the game's pose's)."""
    for _i in range(steps):
        have = point_dir(model, ours(rows, order, tol, fixed), frames, False)
        axis, ang = P.axis_angle(P.rotation_between(have, want))
        if ang < 1e-3:
            break
        rows = [(P.spread_aim(row[0], axis, ang),) + tuple(row[1:]) for row in rows]
        total = ang if _i == 0 else total
    if TRACE:
        print("  aim_to: first turn %.1f deg" % math.degrees(total))
    return rows


TRACE = False
NECK_SHARE = 0.8   # of the neck's and the head's turn together, the neck's (the game's poses: 0.8 and more)
HEAD_SHARE = 0.5  # the share of the aim's turn up / down the head follows (the eyes the rest)
SPREAD = (0.2, 0.2, 0.6)  # waist, chest, shoulders: the share of the aim's turn (re9_finisher_pack: 0.35, 0.35, 0.3)

RELOAD_BASE = {"wep01": 0xB0, "wep06": 0xB4}  # move.dat codes of the handguns' reloads (runtime/locomotion.cpp)


def neck_carries(rows, share=NECK_SHARE):
    """`rows` with the head's turn on its neck moved down into the neck (3), `share` of the two together there, the head
    (4) turned in the world as before (DevJunior, 20.12.2026, video 129668: "la cabeza se corta al apuntar y se desvía
    del cuello… como si tuviera costuras": the remake turns its head 30-44 degrees on the neck, the game 6-20, its
    neck 30; a skin's neck stretched open between 3 and 4)."""
    out = []
    for r in rows:
        local = dict(r[0])
        both = local[3] @ local[4]
        axis, ang = P.axis_angle(both)
        local[3] = P.rot_axis(axis, ang * share)
        local[4] = local[3].T @ both
        out.append((local,) + tuple(r[1:]))
    return out


def head_follow(rows, model, head0, turn, neck=0.4):
    """`rows` with the head (4) turned in the world to `turn` @ `head0`, `neck` of the way by the neck (3)."""
    out = []
    for r in rows:
        local, rest = dict(r[0]), tuple(r[1:])
        rot, _pos = P.fk(model, (local,) + rest)
        want = turn @ head0
        axis, ang = P.axis_angle(want @ rot[4].T)
        if ang > 1e-6:
            local[3] = rot[2].T @ P.rot_axis(axis, ang * neck) @ rot[3]
            rot, _pos = P.fk(model, (local,) + rest)
            local[4] = rot[3].T @ want
        out.append((local,) + rest)
    return out


def hands_as_game(rows, model, gdata):
    """`rows` with the right hand turned each frame as the game's pose (IK) turns it, so the gun in it points where the
    game's does (DevJunior's test 20.12.2026: with the remake's wrist the pistol stood upright before the face and the
    laser swung with the remake's sway), and the left hand bent onto the gun where the game's left hand holds it
    relative to the right one, turned as the game's."""
    from tools.motion import evalhost
    pl = evalhost.Player(model, fcv.parse(gdata), ik=True)
    last = fcv.parse(gdata).max_frame
    par = [p.parent for p in model.parts]
    out = []
    for i, r in enumerate(rows):
        g = pl.frame(min(i, last))
        def grot(q):
            m = np.array(g.mat[q]).reshape(3, 4)[:, :3]
            return m / np.linalg.norm(m, axis=0)
        hr, hl = grot(10), grot(16)
        rel = hr.T @ (np.array(g.world[16]) - np.array(g.world[10]))
        local, rest = dict(r[0]), tuple(r[1:])
        rot, _pos = P.fk(model, (local,) + rest)
        local[10] = rot[par[10]].T @ hr
        rot, pos = P.fk(model, (local,) + rest)
        T.bend(model, local, rest, 16, pos[10] + hr @ rel, rot[2] @ T.POLES[16], turn=hl)
        out.append((local,) + rest)
    return out


def poses(weapons, ref, model, tol, archives, re6=None):
    if re6:  # DevJunior, 22.12.2026: "utiliza las animaciones de re6 para reemplazar las animaciones de combate"
        import re6_movement_pack as M
        lib = M.Library(re6, ref)
        hold, shoot = lib.motion("aim_hold"), lib.motion("aim_fire", 1.0, under="aim_hold")
    else:
        _v, mots = R.read_motlist(P.motlist_in(weapons, P.WEP_PISTOL))
        hold = next(x for x in mots if x.name.endswith("0160_hold_loop"))
        shoot = next(x for x in mots if x.name.endswith("0500_shoot"))
        P.rest_from(hold, ref)
        P.rest_from(shoot, ref)
    out = []
    for aim_base, fire_base, name in SETS:
        if name not in archives:
            print("%s not given: its handguns keep the game's aim and fire" % name)
            continue
        warc = U.Archive(Path(archives[name]).read_bytes(), ">")
        for k in range(3):
            # the aim: the remake's hold loop, one cycle as long as the game's pose, pointed where the game's points
            gaim = warc.entry(0x26 + k - 4)
            n = fcv.parse(gaim).max_frame
            if re6:  # its loop whole, over the game's length
                frames = list(np.linspace(0.0, hold.frames, n + 1))
            else:
                first, length = P.find_loop(hold, (2 * n, 2 * n))
                frames = list(np.arange(first, first + length + 1e-6, 2.0))
            fit = P.Fit(hold, model, "leon", 2.0, tol, hold.frames, True, frames=frames, loop=True)
            order = fit.order
            fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
            gf = list(range(0, n + 1, 4))
            want = point_dir(model, gaim, gf, True)
            # (DevJunior, 20.12.2026: "se ve muy encorvado") the game's own aim stands bent, the head bowed over the gun:
            # the remake's head kept (upright at the sights; the neck takes back half the turn, spread_aim), and the
            # turn to the game's arm direction put more into the shoulders than into the waist and the chest
            keep = P.AIM_SPREAD
            P.AIM_SPREAD = SPREAD
            try:
                rows = aim_to(fit.rows, model, order, tol, fixed, want, gf)
            finally:
                P.AIM_SPREAD = keep
            # (DevJunior, 20.12.2026, video 129652: "cuando intento apuntar hacia arriba ya no se mueve la cabeza") the
            # head follows the aim: its turn in the level pose (k 0), turned as the arm turns from the level pose to this
            # one (HEAD_SHARE of it), 40 % of that in the neck
            if k == 0 and re6:  # RE6's gun line is another than the game's: the turn onto it took the eyes off it
                h = P.fk(model, rows[0])[0][4]
                see = h @ np.array([0.0, 0.0, 1.0])
                yaw = math.atan2(see[0], see[2])
                print("the head turned back by %.0f deg onto the gun's line" % math.degrees(yaw))
                head_ref = (RT.rot_y(-yaw) @ h, want)
                rows = head_follow(rows, model, head_ref[0], np.eye(3))
            elif k == 0:
                head_ref = (P.fk(model, rows[0])[0][4], want)
            else:
                ax, an = P.axis_angle(P.rotation_between(head_ref[1], want))
                rows = head_follow(rows, model, head_ref[0], P.rot_axis(ax, an * HEAD_SHARE))
            rows = neck_carries(rows)
            rows = hands_as_game(rows, model, gaim)
            data = ours(rows, order, tol, fixed)
            off = math.degrees(P.axis_angle(P.rotation_between(point_dir(model, data, gf, False), want))[1])
            print("handgun aim %d (%s, PL_ARC 0x%x): %d game frames, %d bytes, the arm %.1f deg off the game's" % (
                k, name, 0x26 + k, n, len(data), off))
            out.append((aim_base + k, data))
            # the shot: the remake's recoil (0500_shoot: each bone's turn from its first frame) on this aim's first
            # frame, the body standing as in the aim; as long as the game's fire
            gfire = warc.entry(0x29 + k - 4)
            nf = fcv.parse(gfire).max_frame
            sf = [min(shoot.frames - 1.0, g * (shoot.frames - 1.0) / nf) for g in range(nf + 1)]
            sfit = P.Fit(shoot, model, "leon", 2.0, tol, shoot.frames, True, frames=sf)
            s0 = sfit.rows[0][0]
            base = rows[0]
            fire = []
            for r in sfit.rows:
                local = dict(base[0])
                for q, m in r[0].items():
                    if q in local and q in s0 and q not in P.RELOAD_STILL and q != 0:
                        local[q] = local[q] @ (s0[q].T @ m)
                fire.append((local,) + tuple(base[1:]))
            fire = hands_as_game(fire, model, gfire)
            fdata = ours(fire, order, tol, fixed)
            print("handgun fire %d (%s, PL_ARC 0x%x): %d game frames, %d bytes" % (k, name, 0x29 + k, nf, len(fdata)))
            out.append((fire_base + k, fdata))
            if k == 0:
                level = data  # PL_ARC 0x26 aims level (0x27 up, 0x28 down; DevJunior 20.12.2026: the draw into 0x27 raised
                # the gun over his head)
        # (20.12.2026, video 129641: "sigue habiendo un reacomodo en el cuerpo y en los brazos") the game's draw (WEP 0x22)
        # ended in the game's body, the remake's aim took over in 3 frames; and the lowering (WEP 0x24) left it in 3: the
        # draw turned into one that ends in the level aim by frame 4 (wep02_r3_ready10 hands over there), the lowering
        # into one that starts in it and is the game's again by frame 8 (patch 0994)
        draw = T.blend_row(model, tol, warc.entry(0x22 - 4), level, order, lambda f, n: T.smooth(f / 4.0))
        down = T.blend_row(model, tol, warc.entry(0x24 - 4), level, order, lambda f, n: 1.0 - T.smooth(f / 8.0))
        print("handgun draw / lowering (%s): %d / %d frames" % (
            name, fcv.parse(draw).max_frame, fcv.parse(down).max_frame))
        out.append((aim_base + 3, draw))
        out.append((fire_base + 3, down))
        # (video 129647: "sigue habiendo ese acomodo incluso al recargar la pistola") the game's reloads (PL_ARC 0x2D..0x2F
        # by weapon_lv_reload) start from the remake's aim and end in it: in from it by frame 6, back into it over the
        # last 8 frames (move.dat 0xB0 + level, 0xB4 + level for wep05/06; patch 0955 takes them by the game's length)
        if re6:  # RE6's reload in place of the game's, out of this aim and back into it
            entries = [0x2D + lv for lv in range(3)]
            for row in M.reload_rows(lib, model, tol, level, warc, entries, RELOAD_BASE[name]):
                out.append((row[0], row[4]))
            continue
        for lv in range(3):
            g = warc.entry(0x2D + lv - 4)
            n = fcv.parse(g).max_frame
            rel = T.blend_row(model, tol, g, level, order,
                              lambda f, n: max(1.0 - T.smooth(f / 6.0), T.smooth((f - (n - 8)) / 8.0)))
            print("handgun reload level %d (%s): %d frames" % (lv, name, n))
            out.append((RELOAD_BASE[name] + lv, rel))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--general", required=True)
    ap.add_argument("--weapons")
    ap.add_argument("--re6", help="the RE6 Movement mod's re6_combat/leon: its aim and shot instead of the remake's")
    ap.add_argument("--wep01", required=True)
    ap.add_argument("--wep06")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    archives = {"wep01": a.wep01}
    if a.wep06:
        archives["wep06"] = a.wep06
    new = poses(a.weapons, gen[0], model, a.tolerance, archives, a.re6)
    if a.re6:  # the elbows' hinge, the forearms' share of the hands' turn
        import tidy_arms as A
        new = [(c, A.tidy_motion(model, d, a.tolerance)[0] or d) for c, d in new]
    rows, ents, steps = L.read_move(a.pack)
    codes = {c for c, _d in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, fcv.parse(data).max_frame, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
