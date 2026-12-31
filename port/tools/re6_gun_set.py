#!/usr/bin/env python3
"""The guns' aim, shot and reload of Resident Evil 6 from the "RE6 Movement" mod 0.6.2 (DevJunior, 30.12.2026: "podemos usar
las de recarga que trae el mod y aparte apuntado para la tmp y las demás"). Until 0.3.1 the mod had the pistol's reload only;
now each kind of gun has its own (profile.json reload.guns): pc its submachine gun with a stock, here the TMP's, rs the semi-automatic rifle, ma the magnum.

    re6_gun_set.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general cha0_general.motlist.663
                   --wep11 wep11.drs --wep10 wep10.drs

Replaced in move.dat (runtime/locomotion.cpp): the TMP's aim 0xDC..0xDE with the draw 0xDF and the lowering 0xDB, its shots
0xFD..0xFF, its reload 0xD0..0xD2; the semi-automatic rifle's reload 0xD8..0xDA; the magnums' shots 0xC4..0xC6 (over the
pack's own aim 0xC0..0xC2). The barrel keeps the game's line, the reloads the game's length at each level and the game's keys
for the magazine. Not here: the pistol's (his wish of 28.12.: the ones before), the shotgun's (shell by shell, shells.cpp) and
the bolt-action rifle's (the game's: the gun floated, 18.12.).
Mod and game files never go into the repository; this tool only reads and writes the paths given."""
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
import re6_movement_pack as M  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import tmp_remake_moves as TM  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from re6_shotgun import lean  # noqa: E402
from re6_stand_walk import lift_head  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

LEVEL = (("", 0xDC, 0x1B), ("_high", 0xDD, 0x1F), ("_low", 0xDE, 0x21))
STOCK, POCKET, CHEEK = 235.0, np.array([45.0, 5.0, 62.0]), math.radians(8.0)  # mm (the chest's left, up, ahead)
CLIPS = {"tmp": ("reload_pc", "aim_hold_ar"), "rifle": ("reload_rs", "aim_hold_ar")}


def shouldered(model, row, level, want):
    """The trunk leaning no further than re6_shotgun.py MOST (his back broke looking down), the barrel along `want`, the gun with its butt (STOCK mm behind the right hand) in the hollow of the right shoulder, the left hand carried along."""
    loc, hip = lean(model, dict(row[0]), level, row[1]), row[1]
    rot, pos = P.fk(model, (loc, hip))
    turn = P.rotation_between(rot[10] @ T.BARREL, want)
    hold = rot[10].T @ (pos[16] - pos[10]), rot[10].T @ rot[16]
    chest, bar, gun = rot[2], want, turn @ rot[10]
    hand = pos[7] + chest @ POCKET + bar * STOCK
    T.bend(model, loc, (hip,), 10, hand, chest @ T.POLES[10], gun)
    T.bend(model, loc, (hip,), 16, hand + gun @ hold[0], chest @ T.POLES[16], gun @ hold[1])
    return (loc, hip) + tuple(row[2:])


def tmp_shots(lib, model, tol, aims, held):
    """aim_fire_ar over the TMP's aims at its own pace: into his shoulder and back in place by the third game frame, where a
    held trigger starts the next shot: no jump in a burst. What follows (the gun settling forward) only a single shot shows."""
    return shots(lib, model, tol, "aim_fire_ar", ((0xFD, 0xDC), (0xFE, 0xDD), (0xFF, 0xDE)), aims, held, 12, True)


def tmp_aims(lib, model, tol, wep11):
    """The mod's submachine gun with a stock (its LE 5: the long guns' aim_hold_ar, aim_fire_ar and a reload of its own,
    reload_pc; DevJunior, 31.12.2026: "quiero que sean las animaciones de la tmp que tiene culata del mod, para que se vea más
    táctico"), the game's TMP laid in its hands, the butt in his shoulder, the cheek at it, the barrel turned onto the game's
    line. Without a stock (aim_hold_pa) the mod has it before the belly."""
    warc = U.Archive(Path(wep11).read_bytes(), ">")
    out = []
    g = warc.entry(0x1B - 4)
    gf = range(0, fcv.parse(g).max_frame + 1, 4)
    grip, left = P.grip_frame(model, g, gf), L.game_left_hand(model, g, gf)
    level = None
    for tail, code, wep in LEVEL:
        clip = lib.motion("aim_hold_ar" + tail)
        n = fcv.parse(warc.entry(wep - 4)).max_frame
        fit = P.Fit(clip, model, "leon", 2.0, tol, clip.frames, True,
                    frames=list(np.linspace(0.0, clip.frames, n + 1)), loop=True)
        rows, miss = L.left_to_game(P.grip_fix(fit.rows, model, grip), model, left)
        print("0x%02x: the left hand %.0f mm off the fore grip at most" % (code, miss))
        level = level or dict(rows[0][0])
        want = T.game_barrel(model, warc.entry(wep - 4), range(0, n + 1, 4))
        rows = [shouldered(model, q, level, want / np.linalg.norm(want)) for q in rows]
        aim = P.fk(model, rows[0][:2])[0][10] @ T.BARREL  # he looks along the gun, not down at it
        rows = lift_head(rows, model, 0.65 * math.asin(max(-1.0, min(1.0, float(aim[1])))) - math.radians(8.0), CHEEK)
        r0, p0 = P.fk(model, rows[0][:2])
        print("      the right hand %.0f high (the shoulder %.0f)" % (p0[10][1], p0[7][1]))
        T.finish(model, tol, warc, code, wep, P.unwind(rows, model), fit.order, out)
    return out


def shots(lib, model, tol, clip, pairs, aims, held, frames, hands, share=None):
    """`clip`'s own recoil (its turns against its first frame) over each aim, so that the bullet keeps the aim's line. With
    `hands` the left one stays on the gun as the aim has it; `share` of the recoil for an aim (the magnum's upwards would lay the gun behind his head)."""
    m = lib.motion(clip)
    out = []
    for code, src in pairs:
        aim = aims[src]
        g = fcv.parse(aim)
        order = sorted({j.parts_no for j in g.joints if j.parts_no not in L.HELD})
        base, hip = T.locals_of(model, aim, 0, False)
        rot0, pos0 = P.fk(model, (base, hip))
        rel = rot0[10].T @ (pos0[16] - pos0[10]), rot0[10].T @ rot0[16]
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=[min(m.frames, 2.0 * f) for f in range(frames + 1)])
        first = fit.rows[0][0]
        rows, rise, back = [], [], []
        bar = rot0[10] @ T.BARREL
        for f, r in enumerate(fit.rows):
            w = 1.0 - T.smooth((f - (frames - 4)) / 4.0)  # its last frames into the aim again
            loc = {q: base[q] for q in base}
            for q in order:
                if q in TM.LEGS or q == 0 or q not in r[0]:
                    continue
                loc[q] = TM.mix(base[q], base[q] @ (first[q].T @ r[0][q]), w * (share or {}).get(src, 1.0))
            if hands:
                rot, pos = P.fk(model, (loc, hip))
                T.bend(model, loc, (hip,), 16, pos[10] + rot[10] @ rel[0], rot[2] @ T.POLES[16], rot[10] @ rel[1])
            rot, pos = P.fk(model, (loc, hip))
            b = rot[10] @ T.BARREL
            rise.append(math.degrees(math.asin(max(-1, min(1, b[1]))) - math.asin(max(-1, min(1, bar[1])))))
            back.append(float((pos0[10] - pos[10]) @ bar))
            rows.append((loc, hip))
        data = TM.build(model, tol, rows, order, fcv.parse(held[code]) if code in held else g)
        print("0x%02x %s: %d frames, %d bytes; the barrel %s deg up, the gun %s mm back" % (
            code, clip, frames, len(data), " ".join("%.1f" % x for x in rise[:9]), " ".join("%.0f" % x for x in back[:9])))
        out.append((code, data, frames))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for a in ("--re6", "--leon", "--general", "--wep11", "--wep10"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    tol = a.tolerance
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">H", r, 2)[0]] for r in rows}
    T.CARRY_STAND = have.get(0xE0)  # the lowering ends in the pack's carried TMP
    new = [(t[0], t[1], fcv.parse(t[1]).max_frame) for t in tmp_aims(lib, model, tol, a.wep11)]
    aims = {**have, **{c: d for c, d, _n in new}}
    new += tmp_shots(lib, model, tol, aims, have)
    new += shots(lib, model, tol, "aim_fire_ma", ((0xC4, 0xC0), (0xC5, 0xC1), (0xC6, 0xC2)), aims, have, 23, True, {0xC1: 0.45})
    # the reloads through the ones of the 2023 game's clips (long_weapon_reloads.py), RE6's in their place
    kind = {}
    L.clip_of = lambda _dir, _list, name, _ref: lib.motion(CLIPS[kind["now"]][0 if "reload" in name else 1],
                                                          under=CLIPS[kind["now"]][1] if "reload" in name else None)
    kind["now"] = "tmp"
    new += TM.reloads(model, tol, None, None, a.wep11, aims[0xDC])
    kind["now"] = "rifle"
    new += L.reloads(model, tol, None, None, {"wep10": a.wep10})
    codes = {c for c, _d, _n in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data, last in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(Path(a.out), rows, ents, steps)
    print("%s: %d rows, %d bytes" % (a.out, len(rows), Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
