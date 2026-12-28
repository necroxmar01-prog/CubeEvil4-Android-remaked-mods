#!/usr/bin/env python3
"""Leon hurt as in Resident Evil 6 (DevJunior, 28.12.2026: "quisiera sus animaciones de dañado / poca vida donde caminan
estéticamente, se ven geniales incluso con armas largas ... solo afecta si caminan o trotan e incluso sin arma, pero no
tocan las de correr"): bent over, the left hand on his ribs, the right arm with the gun hanging at his side.

    re6_hurt_walk.py IN/move.dat OUT/move.dat --leon pl00.drs --re6 PlayerBase.arc --re6-model uPl00LeonUsa.arc
                     uPl00HandRightLeonUsa.arc uPl00HandLeftLeonUsa.arc

RE6 keeps them as upper bodies (pl0000InA: 5 standing, 15 walking, 49 jogging, looking ahead) over the legs of its plain
movements (pl0000BhA 4, 14, 48, 60 frames a second). move.dat gets rows 0x71, second byte set * 4 + k: the set 0 empty
hands, 1 a handgun, 2 a long gun; k 0 stand, 1 walk, 2 jog, 3 back step. Each has the frames of the movement it lies over
(the long guns' own set where the pack has one), in step with its right foot: the trunk and the arms RE6's, the gun's
barrel forward and down beside his leg. runtime/locomotion.cpp hurtUpper plays them. Game files never go into the
repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import fists_pack as F  # noqa: E402
import long_weapon_reloads as L  # noqa: E402
import re6_lmt as L6  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from pistol_original_carry import strikes  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

CODE = 0x71
MOVES = [((0x00, 0x10), 4, 5), ((0x02, 0x12), 14, 15), ((0x06, 0x16), 48, 49), ((0x08, 0x18), 14, 15)]
ARMS = range(5, 17)
# the hand holds the gun as in his plain walk (its turn against the forearm there), then the barrel is brought at most so many
# degrees towards (under the horizon, outward from straight ahead); None: the bare hand. Until 28.12.2026 the hand was turned to
# the barrel alone: the wrist bent by 35 to 59 degrees (DevJunior: "la mano no se ve bien con el arma")
BARREL = [None, (62.0, 8.0, 12.0), (46.0, 8.0, 24.0)]
# RE6 turns the head by its own look-at, its clip alone looks 72 to 103 degrees to his left (DevJunior: "está volteada la cabeza en
# lugar de hacia enfrente"): ahead, this far down, and this share of the clip's own sway
HEAD_DOWN, NECK_DOWN, SWAY = 12.0, 24.0, 0.25
# the left hand's place against RE6's, the elbow (the skins' vests are wider than RE6's Leon): mm ahead, mm left, rad out
ROOM = (5.0, 20.0, 0.25)
RIGHT_OUT = (40.0, 40.0, 50.0)  # mm: the right hand further from the leg, per set


def bend(model, rot, pos, chain, by, out):
    """World turns of an arm (upper, fore, its half, hand) with the hand `by` further, the elbow turned by `out`."""
    s, e0, h0 = pos[chain[0]], pos[chain[1]], pos[chain[3]]
    l1, l2 = np.linalg.norm(e0 - s), np.linalg.norm(h0 - e0)
    way = h0 + by - s
    d = way / np.linalg.norm(way)
    n = min(np.linalg.norm(way), (l1 + l2) * 0.995)
    up = e0 - s
    side = up - d * (up @ d)
    side /= np.linalg.norm(side)
    side = side * math.cos(out) + np.cross(d, side) * math.sin(out)
    along = (l1 * l1 - l2 * l2 + n * n) / (2 * n)
    e = s + d * along + side * math.sqrt(max(l1 * l1 - along * along, 0.0))
    h = s + d * n
    one = lambda v: v / np.linalg.norm(v)
    a, b = P.rotation_between(one(up), one(e - s)), P.rotation_between(one(h0 - e0), one(h - e))
    rot = dict(enumerate(rot)) if not isinstance(rot, dict) else dict(rot)
    rot[chain[0]] = a @ rot[chain[0]]
    rot[chain[1]] = b @ rot[chain[1]]
    rot[chain[2]] = b @ rot[chain[2]]
    return rot


def level(turn):
    """(yaw to his left, pitch down, roll) of a world turn, radians."""
    yaw, pitch = math.atan2(turn[0, 2], turn[2, 2]), math.asin(max(-1.0, min(1.0, -turn[1, 2])))
    rest = looking(yaw, pitch, 0.0).T @ turn
    return yaw, pitch, math.atan2(rest[1, 0], rest[0, 0])


def looking(yaw, pitch, roll):
    x, y, z = (np.array(v) for v in ((1.0, 0.0, 0.0), (0.0, 1.0, 0.0), (0.0, 0.0, 1.0)))
    return P.rot_axis(y, yaw) @ P.rot_axis(x, pitch) @ P.rot_axis(z, roll)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--re6", required=True)
    ap.add_argument("--re6-model", nargs="+", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    arc = U.Archive(Path(a.leon).read_bytes(), ">")
    model = modelbin.parse(arc.entry(0))
    model.check_tree()
    par = [p.parent for p in model.parts]
    stand = F.straight_stand(model, P.game_stand(model, arc.entry(F.STAND)))
    re6 = L6.read_arc(Path(a.re6).read_bytes())
    lmt = lambda n: L6.read_lmt(L6.arc_file(re6, "soft/chara/pl/pl0000/motsoft/pl0000" + n, L6.TYPE_LMT))
    legs, hurt = lmt("BhA"), lmt("InA")
    mods = []
    for p in a.re6_model:
        mods += [raw for _n, it in sorted(L6.read_arc(Path(p).read_bytes()).items()) for th, raw in it if th == L6.TYPE_MOD]
    skeleton = L6.Skeleton(*mods)
    clips = {}
    for lo, up in {(lo, up) for _c, lo, up in MOVES}:
        m = L6.motion_of({lo: legs[lo], up: hurt[up]}, skeleton, lo, up, name="hurt_%d" % up)
        fit = P.Fit(m, model, "re6", 1.0, a.tolerance, m.frames)
        fit.natural_hands(stand)
        clips[up] = fcv.serialise(fit.motion(fit.scale))
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">BBH", r)[2]] for r in rows}
    fixed = {q: model.parts[q].pos for q in (10, 16)}
    cache = {}

    def re6_pose(up, f):
        if (up, f) not in cache:
            cache[(up, f)] = T.locals_of(model, clips[up], f, False)
        return cache[(up, f)]

    plain = T.locals_of(model, have[0x02], 0, False)[0][10]  # the hand on the forearm in his plain walk
    ways = {}
    for up in clips:  # how the head and neck stand in RE6's clip on average: only their sway about it is kept
        n = fcv.parse(clips[up]).max_frame
        turns = [P.fk(model, re6_pose(up, f))[0] for f in range(n)]
        for q in (3, 4):
            ways[up, q] = np.mean([level(t[q]) for t in turns], axis=0)

    new = []
    for s in range(3):
        for k, (codes, _lo, up) in enumerate(MOVES):
            code = codes[1] if s == 2 and codes[1] in have else codes[0]
            if s == 0 and k == 1 and 0x78 in have:
                code = 0x78  # his walk with bare hands (re6_bare_walk.py)
            base, clip = have[code], clips[up]
            n, dn = fcv.parse(base).max_frame, fcv.parse(clip).max_frame
            if k:
                (mine, _n), (its, _d) = strikes(model, base, False), strikes(model, clip, False)
                at = np.array(mine + [mine[0] + n], float)
            out = []
            for f in range(n + 1):
                if k:
                    g = f if f >= at[0] else f + n
                    i = min(int(np.searchsorted(at, g, "right")) - 1, len(at) - 2)
                    phase = (g - at[i]) / (at[i + 1] - at[i])
                    d = (its[0] + (1.0 - phase if k == 3 else phase) * dn) % dn
                else:
                    d = f / n * dn
                d0 = int(d) % dn
                (la, ha), (lb, _h), w = re6_pose(up, d0), re6_pose(up, (d0 + 1) % dn if k else min(d0 + 1, dn)), d - int(d)
                src = {}
                for q in range(17):
                    axis, ang = P.axis_angle(la[q].T @ lb[q])
                    src[q] = la[q] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
                loc, hip = T.locals_of(model, base, f, False)
                loc = dict(loc)
                want, _p = P.fk(model, (src, ha))
                for q in range(1, 5):  # the trunk, neck and head as RE6's in the world
                    rot, _p = P.fk(model, (loc, hip))
                    if q > 2:
                        sway = (np.array(level(want[q])) - ways[up, q]) * SWAY
                        down = math.radians(HEAD_DOWN if q == 4 else NECK_DOWN)
                        want[q] = looking(sway[0], down + sway[1], sway[2])
                    loc[q] = rot[par[q]].T @ want[q]
                for q in ARMS:
                    loc[q] = src[q]
                rot, pos = P.fk(model, (loc, hip))
                chest = rot[2]
                left = bend(model, rot, pos, (13, 14, 15, 16), chest[:, 2] * ROOM[0] + chest[:, 0] * ROOM[1], ROOM[2])
                right = bend(model, rot, pos, (7, 8, 9, 10), rot[0][:, 0] * (0.0 if k == 2 else -RIGHT_OUT[s]), 0.0)  # (jogging RE6's own swings wide)
                turn = {q: rot[q] for q in range(17)}
                turn.update({q: left[q] for q in (13, 14, 15)})
                turn.update({q: right[q] for q in (7, 8, 9)})
                if BARREL[s]:
                    down, side, most = (math.radians(x) for x in BARREL[s])
                    b = np.array([-math.sin(side) * math.cos(down), -math.sin(down), math.cos(side) * math.cos(down)])
                    hand = turn[9] @ plain
                    axis, ang = P.axis_angle(P.rotation_between(-hand[:, 0], b))
                    turn[10] = P.rot_axis(axis, min(ang, most)) @ hand
                for q in (7, 8, 9, 10, 13, 14, 15, 16):
                    loc[q] = turn[par[q]].T @ turn[q]
                out.append((loc, hip))
            out = A.tidy_rows(model, out)
            out[-1] = out[0]
            order = list(range(17))
            data = fcv.serialise(RT.build_motion([({q: r[0].get(q, np.eye(3)) for q in order}, r[1]) for r in out], order,
                                                 a.tolerance, fixed_pos=fixed))
            bent = max(math.degrees(math.acos(max(-1.0, min(1.0, float(np.trace(o[0][10]) - 1) / 2)))) for o in out)
            print("0x71/%d over 0x%02x: %d frames, %d bytes, the right hand turned %.0f deg at most" % (s * 4 + k, code, n,
                                                                                                  len(data), bent))
            new.append((s * 4 + k, data, n))
    keep = [i for i, r in enumerate(rows) if r[0] != CODE]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for sub, data, n in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", CODE, sub, len(ents) - 1, n, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(Path(a.out), rows, ents, steps)
    print(a.out, Path(a.out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
