#!/usr/bin/env python3
"""The disc's own shot of the shotgun (the kick, then the pump) for the shouldered aim of shotgun_tactical.py (DevJunior,
23.12.2026: "la animación de la escopeta de disparo mejor cambiarla por la original").

    shotgun_original_shot.py IN/move.dat OUT/move.dat TACTICAL/wep07.drs DISC/wep07.drs --leon pl00.drs[:entry]

The disc's shots begin and end in the disc's aim, held lower than ours: taken as they are the gun would jump down and up again
at every shot. Here everything they do is taken against the disc's aim and done from ours: the trunk's turns, the gun's turn and
way against the chest, the left hand's way along the gun (the pump); the arms follow. IN has the handling already
(shotgun_for_skins.py): its rows of the shots (Leon's 0x1A / 0x1D / 0x1F, the gun's 0x2C / 0x2E) are replaced. The gun's are the
disc's, 45 frames: by that patch 1001 plays the pump's sound and throws the shell out with it.
Game and mod files never go into the repository."""
import argparse
import struct
from pathlib import Path

import numpy as np

import long_weapon_reloads as L
import re9_finisher_pack as P
import re_motion_retarget as RT
import shotgun_tactical as S
import tidy_arms as A
import tmp_aim_rows as T
import uhd_skin_convert as U
from shotgun_full_body import elbow_dir
from tools.motion import fcv, modelbin

ROW = lambda entry: 0x40 + entry - 0x14
TRUNK = (1, 2, 3, 4)


def shot(tac, disc, model, aim_entry, entry):
    loc0, hip0, rot0, pos0, gun0, left0, lturn0, poles = tac.aim(aim_entry)
    old = fcv.parse(disc.entry(entry))
    n = old.max_frame
    seen = [T.locals_of(model, disc.entry(entry), f, False) for f in range(n + 1)]
    # against the pose the disc's shot comes back to: its aim
    ref_loc, ref_hip = T.locals_of(model, disc.entry(aim_entry), 0, False)
    rrot, rpos = P.fk(model, (ref_loc, ref_hip))
    turn_yaw = rot0[2] @ rrot[2].T  # the disc's chest against ours
    rows = []
    for f, (loc, hip) in enumerate(seen):
        rot, pos = P.fk(model, (loc, hip))
        # in the shot's first frames and its last ones the disc's own difference to its aim runs out
        w = min(T.smooth(f / 2.0), 1.0, T.smooth((n - f) / 5.0))
        now = dict(loc0)
        for q in TRUNK:
            now[q] = loc0[q] @ S.slerp(np.eye(3), ref_loc[q].T @ loc[q], w)
        hp = hip0 + (hip - ref_hip) * w
        r1, p1 = P.fk(model, (now, hp))
        chest, was = r1[2], rot[2]
        # the gun against the chest: turn and way
        d_turn = (was.T @ rot[10]) @ (rrot[2].T @ rrot[10]).T
        d_way = was.T @ (pos[10] - pos[7]) - rrot[2].T @ (rpos[10] - rpos[7])
        gun = chest @ S.slerp(np.eye(3), d_turn, w) @ rot0[2].T @ gun0
        hand = p1[7] + chest @ (rot0[2].T @ (pos0[10] - pos0[7]) + d_way * w)
        # the left hand along the gun
        l_way = rot[10].T @ (pos[16] - pos[10]) - rrot[10].T @ (rpos[16] - rpos[10])
        l_turn = (rot[10].T @ rot[16]) @ (rrot[10].T @ rrot[16]).T
        T.bend(model, now, (hp,), 10, hand, chest @ poles[10], turn=gun)
        T.bend(model, now, (hp,), 16, hand + gun @ (left0 + l_way * w), chest @ poles[16],
               turn=gun @ S.slerp(np.eye(3), l_turn, w) @ lturn0)
        rows.append((now, hp))
    rows = A.tidy_rows(model, rows)
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24)}
    mot = RT.build_motion([({q: r[0].get(q, np.eye(3)) for q in tac.order}, r[1]) for r in rows], tac.order, tac.tol,
                          fixed_pos=fixed)
    mot.joints += [j for j in old.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    data = fcv.serialise(mot)
    ups = [np.degrees(np.arcsin(-h[0][1, 0])) for h in tac.hands(data)]
    print("0x%02x: the disc's shot, %d frames, %d bytes, the barrel %.0f..%.0f deg up (the aim %.0f)" % (
        entry, n, len(data), min(ups), max(ups), ups[0]))
    return data, n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for x in ("src", "dst", "tactical", "disc"):
        ap.add_argument(x, type=Path)
    ap.add_argument("--leon", required=True)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent or 0)))
    disc = U.Archive(a.disc.read_bytes(), ">")
    tac = S.Tactical(model, U.Archive(a.tactical.read_bytes(), ">"), 0.004)
    rows, ents, steps = L.read_move(a.src)
    at = {r[0]: i for i, r in enumerate(rows)}
    made = {}
    for aim, entry, _share in S.SHOTS:
        made[entry] = shot(tac, disc, model, aim, entry)
    for entry in S.GUN_SHOTS:
        m = fcv.parse(disc.entry(entry))
        k = m.max_frame + 1
        m.joints = S.part0([np.eye(3)] * k, [np.zeros(3)] * k) + m.joints  # in his hand (a reload broken off left it out)
        m.layout = list(range(len(m.joints)))
        made[entry] = (fcv.serialise(m), m.max_frame)
    for entry, (data, last) in made.items():
        i = at.get(ROW(entry))
        if i is None:
            raise SystemExit("no row 0x%02x: shotgun_for_skins.py first" % ROW(entry))
        e = struct.unpack_from(">H", rows[i], 2)[0]
        ents[e] = data + bytes(-len(data) % 32)
        rows[i] = rows[i][:4] + struct.pack(">H", last) + rows[i][6:]
    L.write_move(a.dst, rows, ents, steps)
    print("%s: %d bytes" % (a.dst, a.dst.stat().st_size))


if __name__ == "__main__":
    main()
