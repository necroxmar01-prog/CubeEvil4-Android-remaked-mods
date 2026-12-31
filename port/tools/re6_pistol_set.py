#!/usr/bin/env python3
"""The handguns' and magnums' aim, shot and reload as Resident Evil 6 has them, out of the "RE6 Movement" mod 0.6.2 (DevJunior,
31.12.2026: "Puedes modificar también el apuntado por el del mod y la recarga también?").

    re6_pistol_set.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general cha0_general.motlist.663
                      --wep01 wep01.drs

Since 22.12. the body was the mod's already, but pistol_full_body.py bent its level aim up and down, turned the wrists as the
game's (the shot threw the barrel up 43 degrees, the mod's 13) and laid the reload evenly over the game's length, the magazine on
the game's own way past his hand. Now, in move.dat (runtime/locomotion.cpp):
  0xB8..0xBA, 0xC0..0xC2  the aims from aim_hold, _high and _low, the barrel on the pack's line, the trunk no further down than
                          re6_shotgun.py MOST (aim_down_hips.py afterwards bends the hips)
  0xBC..0xBE, 0xC4..0xC6  the shots from aim_fire and aim_fire_ma, each height its own
  0xBB/0xBF, 0xC3/0xC7    the draw into the new aim and the lowering out of it
  0xB0..0xB2, 0xB4..0xB6  the reload: the new magazine in on the frame of the game's click
  0xB3, 0xB7              the magazine's way (runtime/mag_hand.cpp): the old one drops out of the grip, the new one comes in
                          his left hand and goes in along the grip
Mod and game files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parent.parent)]
import long_weapon_reloads as L  # noqa: E402
import re6_gun_set as S  # noqa: E402
import re6_movement_pack as M  # noqa: E402
import re6_stand_walk as W  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import skin_graft as G  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import tmp_remake_moves as TM  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from re6_shotgun import lean  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

UP = np.array([0.0, 0.0, 1.0])  # the gun's top in the right hand (its barrel: T.BARREL)
SETS = [(0xB8, 0xBC, 0xB0, 0xB3, "aim_fire", (30, 26, 16)), (0xC0, 0xC4, 0xB4, 0xB7, "aim_fire_ma", (43, 36, 21))]
TAILS = ("", "_high", "_low")
OUT, SEEN, IN, END = 10.0, 25.0, 48.0, 70.0  # of reload_bha212: the old magazine leaves, the new one is in the hand, is in, the end


def turned(model, loc, hip, turn_to):
    """The arms and the gun turned as one about the middle of the shoulders so that the gun points and stands as `turn_to`."""
    rot, pos = P.fk(model, (loc, hip))
    mid = (pos[7] + pos[13]) / 2.0
    by = turn_to @ rot[10].T
    hands = {q: (mid + by @ (pos[q] - mid), by @ rot[q]) for q in (10, 16)}
    for q, (at, turn) in hands.items():
        T.bend(model, loc, (hip,), q, at, rot[2] @ T.POLES[q], turn)


def line(barrel):
    """The gun's turn with its barrel along `barrel`, its sights up."""
    x = -barrel / np.linalg.norm(barrel)
    side = np.cross(np.array([0.0, 1.0, 0.0]), x)
    side /= np.linalg.norm(side)
    top = np.cross(x, side)
    a = np.stack([T.BARREL, UP, np.cross(T.BARREL, UP)], 1)
    b = np.stack([-x, top, np.cross(-x, top)], 1)
    return b @ a.T


def aims(lib, model, tol, have, base):
    level, out = None, {}
    for k, tail in enumerate(TAILS):
        old = have[base + k]
        n = fcv.parse(old).max_frame
        m = lib.motion("aim_hold" + tail)
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=list(np.linspace(0.0, m.frames, n + 1)), loop=True)
        level = level or dict(fit.rows[0][0])
        want = line(P.fk(model, T.locals_of(model, old, 0, False))[0][10] @ T.BARREL)
        hold = None
        rows = []
        for f, r in enumerate(fit.rows):
            legs, hip = T.locals_of(model, old, f, False)
            loc = {**legs, **{q: r[0][q] for q in range(1, 17) if q in r[0]}}
            loc = lean(model, loc, level, hip)
            if tail == "_low":
                loc[3], loc[4] = level[3], level[4]
            rows.append((loc, hip))
        look = math.asin(max(-1.0, min(1.0, float((want @ T.BARREL)[1]))))
        rows = W.lift_head(rows, model, 0.65 * look - math.radians(3.0))
        for loc, hip in rows:  # (the gun still on the line, the body breathing under it)
            turned(model, loc, hip, want)
        rows[-1] = (dict(rows[0][0]), rows[-1][1])
        order = sorted({j.parts_no for j in fcv.parse(old).joints if j.parts_no not in L.HELD})
        data = TM.build(model, tol, P.unwind(A.tidy_rows(model, rows), model), order, fcv.parse(old))
        (r0, p0), (r1, p1) = (P.fk(model, T.locals_of(model, d, 0, False)) for d in (old, data))
        a, b = (r[10] @ T.BARREL for r in (r0, r1))
        hold = [np.linalg.norm((p[16] - p[10])) for p in (p0, p1)]
        print("0x%02x aim_hold%s: %d frames, %d bytes, the barrel %.1f deg off the line, its sights %.0f deg off upright (%.0f before), "
              "the right hand %.0f mm from the old place, the hands %.0f mm apart (%.0f before)" % (
                  base + k, tail, n, len(data), math.degrees(math.acos(min(1.0, float(a @ b)))),
                  math.degrees(math.acos(min(1.0, float((r1[10] @ UP) @ (want @ UP))))),
                  math.degrees(math.acos(min(1.0, float((r0[10] @ UP) @ (want @ UP))))), np.linalg.norm(p1[10] - p0[10]), hold[1], hold[0]))
        out[base + k] = data
    return out


def grip_axis(gun):
    """The magazine's own long way, down and out of the grip, in the gun's space."""
    at = np.array(modelbin.parse(gun).parts[2].pos, float)
    V = np.array([p for p, w in zip(G.positions(gun), G_weights(gun)) if w and w[0][0] == 2])
    v = np.linalg.svd(V - V.mean(0), full_matrices=False)[2][0]
    return at, v if v[2] < 0 else -v


def G_weights(blob):
    table, vo, n = G.model_weights(blob), struct.unpack_from(">I", blob, 0x30)[0], struct.unpack_from(">H", blob, 0x38)[0]
    return [table[struct.unpack_from(">H", blob, vo + i * 8 + 6)[0]] for i in range(n)]


def reload(lib, model, tol, aim, old, click, seat, axis):
    """Its rows and the magazine's place per frame."""
    m = lib.motion("reload_bha212", 1.0, under="aim_hold")
    game = fcv.parse(old)
    n = game.max_frame
    src = [float(np.interp(f, [0, click, n], [0.0, IN, END])) for f in range(n + 1)]
    fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=src)
    a_loc, a_hip = T.locals_of(model, aim, 0, False)
    hold = lib.motion("aim_hold")
    h0 = P.Fit(hold, model, "leon", 2.0, tol, hold.frames, True, frames=[0.0]).rows[0]
    hr, ar = P.fk(model, h0[:2])[0], P.fk(model, (a_loc, a_hip))[0]
    off = (hr[2].T @ hr[10]).T @ (ar[2].T @ ar[10])  # the game's gun in RE6's hand, as in the aim
    r0 = fit.rows[0][0]
    rows = []
    for f, r in enumerate(fit.rows):
        w = min(T.smooth(f / 5.0), T.smooth((n - f) / 7.0))
        loc = dict(a_loc)
        rot, pos = P.fk(model, r[:2])
        for q in range(1, 17):
            if q in r[0]:
                want = a_loc[q] @ (r0[q].T @ r[0][q]) if q in (1, 2, 3, 4) else r[0][q]
                loc[q] = W.mix(a_loc[q], want, w)
        # both hands where the clip has them against the chest, the left one against the gun
        rel = off.T @ rot[10].T @ (pos[16] - pos[10])
        lturn = off.T @ rot[10].T @ rot[16]
        o, at = P.fk(model, (loc, a_hip))
        ag = ar[10].T @ (P.fk(model, (a_loc, a_hip))[1][16] - P.fk(model, (a_loc, a_hip))[1][10])
        gun = o[2] @ W.mix(ar[2].T @ ar[10], rot[2].T @ rot[10] @ off, w)
        T.bend(model, loc, (a_hip,), 10, at[10], o[2] @ T.POLES[10], gun)
        T.bend(model, loc, (a_hip,), 16, at[10] + gun @ (ag * (1 - w) + rel * w), o[2] @ T.POLES[16],
               gun @ W.mix(ar[10].T @ ar[16], lturn, w))
        rows.append((loc, a_hip))
    # the magazine: as the left hand holds it when it is in
    frames = [P.fk(model, r) for r in rows]
    held = [(r[10].T @ r[16], r[10].T @ (p[16] - p[10]), r[10]) for r, p in frames]
    hr_, hp = held[click][0].T, held[click][0].T @ (seat - held[click][1])
    out = next(f for f in range(n + 1) if src[f] >= OUT)
    mag = []
    for f in range(n + 1):
        turn, place = np.eye(3), np.zeros(3)
        if out <= f < click and src[f] < SEEN:
            t = (f - out + 1) / 30.0
            place = axis * min(75.0, 1300.0 * t) + held[f][2].T @ np.array([0.0, -4900.0 * max(0.0, t - 0.05) ** 2, 0.0])
        elif f < click and src[f] >= SEEN:
            turn, place = held[f][0] @ hr_, held[f][0] @ hp + held[f][1] - seat
            far = float(place @ axis)
            on = T.smooth(1.0 - (far - 25.0) / 85.0) if np.linalg.norm(place - axis * far) < 90.0 else 0.0
            turn, place = W.mix(turn, np.eye(3), on), place * (1 - on) + axis * max(0.0, far) * on
        mag.append(np.c_[turn, place].reshape(-1))
    order = sorted({j.parts_no for j in game.joints if j.parts_no not in L.HELD})
    data = TM.build(model, tol, P.unwind(A.tidy_rows(model, rows), model), order, game)
    step = max(np.linalg.norm(u[1][q] - v[1][q]) for u, v in zip(frames[1:], frames) for q in (10, 16))
    mag = np.array(mag)
    print("  %d frames, the old one out at %d, the new one in at %d, %d bytes, a hand at most %.0f mm a frame; the magazine %s" % (
        n, out, click, len(data), step, np.linalg.norm(mag[:, [3, 7, 11]], axis=1).round().astype(int).tolist()))
    return data, struct.pack(">HBB", n, 1, 0) + mag.astype(">f4").tobytes(), n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for a in ("--re6", "--leon", "--general", "--wep01"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    tol = a.tolerance
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    lib = M.Library(a.re6, next(m for m in R.read_motlist(Path(a.general))[1] if m.name.endswith("0160_stand_loop")))
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">H", r, 2)[0]] for r in rows if r[0] != 0x71}
    seat, axis = grip_axis(U.Archive(Path(a.wep01).read_bytes(), ">").entry(2))
    print("the magazine at %s, out of the grip along %s" % (seat.round(), axis.round(2)))
    new = []  # code, flags, data, last frame
    made = {}
    for aim, fire, load, way, clip, clicks in SETS:
        made.update(aims(lib, model, tol, have, aim))
        for k, tail in enumerate(TAILS):
            n = fcv.parse(have[fire + k]).max_frame
            new += [(c, 0, d, last) for c, d, last in
                    S.shots(lib, model, tol, clip + tail, ((fire + k, aim + k),), made, have, n, True,
                            {aim + 1: 0.45} if clip.endswith("_ma") else None)]
        for lv in range(3):
            data, table, n = reload(lib, model, tol, made[aim], have[load + lv], clicks[lv], seat, axis)
            new += [(load + lv, 0, data, n), (way, 16 + lv, table, n)]
    new += [(c, 0, d, fcv.parse(d).max_frame) for c, d in made.items()]
    new += [(c, 0, d, n) for c, _f, n, _feet, d, _s in
            W.ends(lib, model, tol, have, T.locals_of(model, have[0x7C], 0, False), made)]
    codes = {c for c, *_ in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    where = {}
    for code, flags, data, last in new:
        if id(data) not in where:
            where[id(data)] = len(ents)
            ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, flags, where[id(data)], last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(Path(a.out), rows, ents, steps)
    print("%s: %d rows, %d bytes" % (a.out, len(rows), Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
