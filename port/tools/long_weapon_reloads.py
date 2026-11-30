#!/usr/bin/env python3
"""The reloads of the 2023 game for the TMP and the rifles (wish of DevJunior, 29.11.2026: "help me with the
animations of the submachine gun and the sniper"), added to a pack's melee/move.dat.

Each the remake's own reload of Leon (cha0_wp4200H 0810_reload: the TMP; cha0_wp4401H 0810_reload: the Stingray,
a magazine as the game's rifles have, for both rifles) is played over the game's reload at each level
(weapon_lv_reload 0..2), stretched to its length, so that the game's frames for the magazine, the rounds and the
sounds stay as they are, as the handguns' (re9_finisher_pack.pistol_reloads):

    TMP (pl_machine.cpp wep11_r2_reload, WEP_ARC 0x1E / 0x23 / 0x24: 70 / 58 / 35 frames)  move.dat 0xD0 + level
    bolt-action rifle (pl_rifle.cpp wep09_r2_reload, 0x17 / 0x1D / 0x1E: 120 / 98 / 70)   move.dat 0xD4 + level
    semi-automatic rifle (wep10, the same routine: 70 / 57 / 40)                           move.dat 0xD8 + level

The game's gun lies in the remake's right hand as in the remake's hold loop (grip from the game's level aim), the legs
and hips stand as at the reload's first frame, the body faces as the game's reload faces, the waist turned each frame
as the game's (the handguns' lesson: "the reload makes him turn"). The game's own hand-held parts (32: the gun's place,
110: the magazine in the left hand) keep the game's keys. runtime/locomotion.cpp re4_move_long_reload takes a row
only for a game motion as long as the one it was made for (another disc, another weapon: the game's).

    long_weapon_reloads.py PACK/melee/move.dat OUT/melee/move.dat --leon pl00.drs --weapons MOTLIST_DIR \\
        --general cha0_general.motlist.663 --wep09 wep09.drs --wep10 wep10.drs --wep11 wep11.drs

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

import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# (name, code base, archive, remake motlist, reload clip, hold motlist, hold clip, game aim (WEP_ARC), reloads)
SETS = [
    ("TMP", 0xD0, "wep11", "cha0_wp4200H.motlist.663", "0810_reload", "cha0_wp4200H.motlist.663", "0160_hold_loop",
     0x1F, (0x1E, 0x23, 0x24)),
    ("bolt-action rifle", 0xD4, "wep09", "cha0_wp4401H.motlist.663", "0810_reload", None, None,
     0x15, (0x17, 0x1D, 0x1E)),
    ("semi-automatic rifle", 0xD8, "wep10", "cha0_wp4401H.motlist.663", "0810_reload", None, None,
     0x15, (0x17, 0x1D, 0x1E)),
]
HELD = (32, 110)  # the game's own hand-held parts


def clip_of(motdir, motlist, name, ref):
    _v, mots = R.read_motlist(P.motlist_in(motdir, motlist))
    m = next(x for x in mots if x.name.endswith(name))
    P.rest_from(m, ref)
    return m


def grip_offset(model, tol, hold, aim, upto=120.0):
    """The turn that lays the game's gun in the remake's right hand as the remake's hold (its hold loop, or the
    reload's first frames for a gun without one) holds its gun."""
    grip = P.grip_frame(model, aim, range(0, fcv.parse(aim).max_frame + 1, 4))
    hf = P.Fit(hold, model, "leon", 2.0, tol, hold.frames, True,
               frames=list(np.arange(0, min(hold.frames, upto), 4.0 if upto > 8 else 1.0)))
    fixed = P.grip_fix(hf.rows, model, grip)
    acc = np.zeros((3, 3))
    for r0, r1 in zip(hf.rows, fixed):
        acc += P.fk(model, r0)[0][10].T @ P.fk(model, r1)[0][10]
    u_, _s, vt = np.linalg.svd(acc)
    return u_ @ vt


def left_hand_gap(model, data, frames):
    """Mean distance (mm) of the left hand (16) from the line of the right hand (10) to the gun's place (32)."""
    from tools.motion import evalhost
    pl = evalhost.Player(model, fcv.parse(data), ik=False)
    out = []
    for f in frames:
        p = pl.frame(f)
        out.append(np.linalg.norm(np.array(p.world[16]) - np.array(p.world[10])))
    return float(np.mean(out)), float(np.min(out)), float(np.max(out))


def reloads(model, tol, motdir, ref, archives):
    out = []
    for name, base, arcname, motlist, clipname, holdlist, holdname, aim, entries in SETS:
        if arcname not in archives:
            continue
        warc = U.Archive(Path(archives[arcname]).read_bytes(), ">")
        clip = clip_of(motdir, motlist, clipname, ref)
        # the Stingray has no hold loop of its own (wp4400's is another rifle, held otherwise): its reload's start
        off = (grip_offset(model, tol, clip_of(motdir, holdlist, holdname, ref), warc.entry(aim - 4)) if holdlist
               else grip_offset(model, tol, clip, warc.entry(aim - 4), upto=4.0))
        print("%s grip: the game's gun in the remake's hand turned %.0f deg" % (name, math.degrees(P.axis_angle(off)[1])))
        for lv, e in enumerate(entries):
            gdata = warc.entry(e - 4)
            game = fcv.parse(gdata)
            n = game.max_frame
            frames = [min(clip.frames - 1.0, g * (clip.frames - 1.0) / n) for g in range(n + 1)]
            fit = P.Fit(clip, model, "leon", 2.0, tol, clip.frames, True, frames=frames)
            rows = [({**r[0], 10: r[0].get(10, np.eye(3)) @ off},) + tuple(r[1:]) for r in fit.rows]
            rows = [({**r[0], **{q: rows[0][0][q] for q in P.RELOAD_STILL if q in rows[0][0]}}, rows[0][1])
                    + tuple(r[2:]) for r in rows]
            rows = P.face_ahead(rows, model, 18, P.game_yaw(model, gdata, 18))
            gy = [P.game_yaw(model, gdata, 1, g) for g in range(n + 1)]
            rows = P.hold_part_yaw(rows, model, 1, gy)
            fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in fit.order}
            mot = RT.build_motion(rows, fit.order, tol, root=None, fixed_pos=fixed)
            mot.joints = [j for j in mot.joints if j.parts_no not in HELD] + \
                         [j for j in game.joints if j.parts_no in HELD]
            mot.layout = list(range(len(mot.joints)))
            data = fcv.serialise(mot)
            gm = left_hand_gap(model, gdata, range(0, n + 1, 5))
            nm = left_hand_gap(model, data, range(0, n + 1, 5))
            print("%s reload level %d: %d game frames, %d bytes; hands apart %.0f..%.0f mm (the game's %.0f..%.0f)" % (
                name, lv, n, len(data), nm[1], nm[2], gm[1], gm[2]))
            out.append((base + lv, data, n))
    return out


def read_move(path):
    """(rows, entries, steps) of a move.dat: rows as the 12-byte MOV1 records, entries the FCV bodies."""
    b = Path(path).read_bytes()
    cnt = struct.unpack_from(">I", b, 0)[0]
    offs = [struct.unpack_from(">I", b, 16 + 4 * i)[0] for i in range(cnt)] + [len(b)]
    ents = [b[offs[i]:offs[i + 1]] for i in range(cnt)]
    tab = ents[0]
    if tab[:4] != b"MOV1":
        raise SystemExit("%s: no MOV1 table" % path)
    n = struct.unpack_from(">I", tab, 4)[0]
    rows = [tab[8 + 12 * i:20 + 12 * i] for i in range(n)]
    stk = tab[8 + 12 * n:]
    steps = []
    if stk[:4] == b"STK1":
        q = 4
        for _i in range(n):
            k = stk[q]
            steps.append(stk[q:q + 1 + 2 * k])
            q += 1 + 2 * k
    else:
        steps = [b"\x00"] * n
    return rows, ents, steps


def write_move(path, rows, ents, steps):
    if len(rows) > 64:
        raise SystemExit("move.dat: %d movements, the game takes 64" % len(rows))
    ents = list(ents)
    ents[0] = b"MOV1" + struct.pack(">I", len(rows)) + b"".join(rows) + b"STK1" + b"".join(steps)
    body = U.build_body(ents, [b"MOV\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    if len(body) > 0x200000:
        raise SystemExit("move.dat: %d bytes, the game takes 2 MB" % len(body))
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(body)
    print("%s: %d bytes, %d movements" % (path, len(body), len(rows)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", help="the pack's move.dat")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (.drs[:entry], the body)")
    ap.add_argument("--weapons", required=True, help="the folder of Leon's weapon motlists (cha0_wp4200H …)")
    ap.add_argument("--general", required=True, help="the remake's cha0_general.motlist.663 (the bones' rest)")
    ap.add_argument("--wep09")
    ap.add_argument("--wep10")
    ap.add_argument("--wep11")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    archives = {k: getattr(a, k) for k in ("wep09", "wep10", "wep11") if getattr(a, k)}
    new = reloads(model, a.tolerance, a.weapons, gen[0], archives)
    rows, ents, steps = read_move(a.pack)
    codes = {c for c, _d, _n in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data, last in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    write_move(a.out, rows, ents, steps)


if __name__ == "__main__":
    main()
