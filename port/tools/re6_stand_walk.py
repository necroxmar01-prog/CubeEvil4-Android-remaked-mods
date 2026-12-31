#!/usr/bin/env python3
"""Leon standing and walking as in Resident Evil 6, with empty hands and with a handgun (DevJunior, 31.12.2026: "falta
modificar las animaciones de nuevo con las nuevas, las de caminar e idle tanto sin arma como con las pistolas").

    re6_stand_walk.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general LIST

move.dat: 0x7B his stand (idle), 0x78 the walk, 0x79 / 0x7A its start and stop, 0x72 the back step; 0x7C + k RE6's low hold
of a handgun in both hands over the stand, the walk, the pack's jog 0x06 and the back step, each as many frames as the
movement under it; the way from there to the aim and back (0xBB / 0xBF, the magnums' 0xC3 / 0xC7: aim_begin, aim_end_hg).
The hurt walk (0x71) is laid over the new movements.
The aim itself, the shots and the reloads stay the pack's. RE6 bends the head after the camera; without that he looked at the
ground (up to 30 degrees): the head is brought to LOOK, a share SWAY of its own nodding left.
runtime/locomotion.cpp plays 0x72 and 0x7B..0x7F since 31.12.2026. Game and mod files never go into the repository."""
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
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

BODY = {0x00: 0x7B, 0x02: 0x78, 0x80: 0x79, 0x81: 0x7A, 0x08: 0x72}
LAYER = [(0x7C, "idle_hg", 1.0), (0x7D, "walk_hg", M.WALK), (0x7E, "jog_hg", M.JOG), (0x7F, "walk_back_hg", 1.0)]
LOOK, SWAY = math.radians(-7.0), 0.5
ENDS = [(0xBB, "aim_begin", 0xB8), (0xBF, "aim_end_hg", 0xB8), (0xC3, "aim_begin", 0xC0), (0xC7, "aim_end_hg", 0xC0)]


def lift_head(rows, model, down=LOOK, tilt=0.0):
    """The neck and the head turned (two fifths and three) so that he looks ahead, his nodding kept in part;
    tilt: laid towards his right shoulder."""
    par = [p.parent for p in model.parts]
    look = []
    for loc, hip, *_ in rows:
        z = P.fk(model, (loc, hip))[0][4][:, 2]
        look.append((math.asin(z[1]), math.atan2(z[0], z[2])))
    look = np.array(look)
    mean = look.mean(axis=0)
    out = []
    for (loc, hip, *rest), (p, y) in zip(rows, look):
        loc = dict(loc)
        up, side = down + SWAY * (p - mean[0]) - p, SWAY * (y - mean[1]) - y
        rot = P.fk(model, (loc, hip))[0]
        ax = np.cross(np.array([math.sin(y), 0, math.cos(y)]), [0, 1, 0])
        want = {}
        for q, w in ((3, 0.4), (4, 1.0)):
            want[q] = RT.rot_y(side * w) @ P.rot_axis(ax / np.linalg.norm(ax), up * w) @ rot[q]
        want[4] = P.rot_axis(want[4][:, 2], tilt) @ want[4]
        loc[3] = rot[par[3]].T @ want[3]
        loc[4] = want[3].T @ want[4] if par[4] == 3 else rot[par[4]].T @ want[4]
        out.append((loc, hip, *rest))
    return out


def fit_rows(lib, model, tol, name, pace, frames, loop):
    m = lib.motion(name, pace)
    return P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=list(np.linspace(0.0, m.frames, frames + 1)), loop=loop)


def mix(a, b, w):
    axis, ang = P.axis_angle(a.T @ b)
    return a @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))


def ends(lib, model, tol, have, carry, aims=None):
    """The handguns' draw out of the low hold `carry` into the aim and the lowering back (ENDS). `aims`: new aims by code,
    where the draw ends and the lowering begins; without them where the pack's own did."""
    new = []
    for code, name, aim in ENDS:
        if code not in have:
            continue
        g = fcv.parse(have[code])
        n = g.max_frame
        draw = code & 7 == 3
        reach = min(n, 9) if draw else min(n, 14)  # as quick as before: on the target by the fifth frame
        m = lib.motion(name)
        fr = [min(m.frames, f * m.frames / reach) for f in range(n + 1)]
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=fr)
        held = T.locals_of(model, have[code], n if draw else 0, False)
        if aims:
            held = T.locals_of(model, aims[aim], 0, False)
        order = sorted({j.parts_no for j in g.joints if j.parts_no not in L.HELD})
        out = []
        for f, (loc, hip, *_) in enumerate(fit.rows):
            legs = T.locals_of(model, have[code], f, False)
            rot, _p = P.fk(model, (loc, hip))
            l0 = dict(legs[0])
            r0 = P.fk(model, legs)[0][0]
            hr = P.fk(model, held)[0]
            cr = P.fk(model, carry)[0]
            # to the aim (its place is the game's line) and to the low hold at the other end
            toaim = T.smooth((f - 2) / 5.0) if draw else 1.0 - T.smooth(f / 5.0)
            tolow = 1.0 - T.smooth(f / 3.0) if draw else T.smooth((f - reach + 6) / 6.0)
            l0[1] = r0.T @ mix(mix(rot[1], cr[1], tolow), hr[1], toaim)
            for q in range(2, 17):
                if q in loc and q in held[0]:
                    l0[q] = mix(mix(loc[q], carry[0][q], tolow), held[0][q], toaim)
            out.append((l0, legs[1]))
        fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
        mot = RT.build_motion(P.unwind(out, model), order, tol, root=None, fixed_pos=fixed)
        mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + [j for j in g.joints if j.parts_no in L.HELD]
        mot.layout = list(range(len(mot.joints)))
        data = fcv.serialise(mot)
        bar = [math.degrees(math.asin(max(-1, min(1, (P.fk(model, r)[0][10] @ T.BARREL)[1])))) for r in out]
        gap = [np.linalg.norm(np.subtract(*[P.fk(model, r)[1][q] for q in (10, 16)])) for r in out]
        print("0x%02x %s: %d frames, %d bytes, the barrel's height %s deg, the hands %.0f..%.0f mm" % (
            code, name, n, len(data), " ".join("%.0f" % x for x in bar), min(gap), max(gap)))
        new.append((code, 0, n, [0xFFFF, 0xFFFF], data, []))
    return new


def hurt_rows(model, tol, rows, ents, have, bodies):
    """The hurt upper bodies of re6_hurt_walk.py (0x71, bare hands 0..3 and a handgun 4..7) laid over the new movements:
    the same place of the step (the right foot), as many frames, the trunk as it was in the world."""
    from pistol_original_carry import strikes
    out = []
    hurt = {r[1]: ents[struct.unpack_from(">H", r, 2)[0]] for r in rows if r[0] == 0x71}
    for sub in sorted(q for q in hurt if q < 8 and q % 4 != 2):
        k = sub % 4
        was = have[(0x00, 0x78 if sub < 4 and 0x78 in have else 0x02, 0, 0x08)[k]]
        now, up = bodies[(0x7B, 0x78, 0, 0x72)[k]], hurt[sub]
        n, o = fcv.parse(now).max_frame, fcv.parse(up).max_frame
        if fcv.parse(was).max_frame != o:
            raise SystemExit("0x71/%d: %d frames over %d" % (sub, o, fcv.parse(was).max_frame))
        off = strikes(model, was, False)[0][0] / o - strikes(model, now, False)[0][0] / n if k else 0.0
        rs = []
        for f in range(n):
            at = ((f / n + off) % 1.0) * o
            i, w = int(at), at - int(at)
            (a, ha), (b, _h) = T.locals_of(model, up, i, False), T.locals_of(model, up, i + 1, False)
            loc = {q: mix(a[q], b[q], w) for q in range(17)}
            legs, hip = T.locals_of(model, now, f, False)
            loc[1] = P.fk(model, (legs, hip))[0][0].T @ P.fk(model, (loc, ha))[0][1]
            loc[0] = legs[0]
            rs.append((loc, hip))
        rs.append(rs[0])
        order = list(range(17))
        data = fcv.serialise(RT.build_motion(P.unwind(rs, model), order, tol, fixed_pos={q: model.parts[q].pos for q in (10, 16)}))
        print("0x71/%d: %d frames to %d, its step %.2f on, %d bytes" % (sub, o, n, off, len(data)))
        out.append((0x71, sub, n, [0xFFFF, 0xFFFF], data, []))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for a in ("--re6", "--leon", "--general"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    tol = a.tolerance
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">H", r, 2)[0]] for r in rows}
    # the whole body, its head lifted before it is written
    motion, serial = P.Fit.motion, []

    def lifted(self, scale, *rest):
        if serial:
            self.rows = P.unwind(lift_head(self.rows, model), model)
        return motion(self, scale, *rest)

    P.Fit.motion = lifted
    serial.append(1)
    body, _m = M.build(lib, model, tol, None, tuple(BODY))
    serial.clear()
    new = [(BODY[c], fl, last, feet, data, st) for c, fl, last, feet, data, st in body]
    size = {c: last for c, _f, last, _ft, _d, _s in new}
    under = [size[0x7B], size[0x78], fcv.parse(have[0x06]).max_frame, size[0x72]]
    low = {}
    for (code, name, pace), n in zip(LAYER, under):
        f = fit_rows(lib, model, tol, name, pace, n, True)
        f.rows = P.unwind(lift_head(f.rows, model), model)
        data = fcv.serialise(f.motion(f.scale))
        low[code] = f.rows
        r, p = P.fk(model, f.rows[0][:2])
        print("0x%02x %-13s %3d frames, %5d bytes, the barrel %s, the hands %.0f mm apart" % (
            code, name, n, len(data), np.round(r[10] @ T.BARREL, 2), np.linalg.norm(p[10] - p[16])))
        new.append((code, 0, n, [0xFFFF, 0xFFFF], data, []))
    new += ends(lib, model, tol, have, low[0x7C][0][:2])
    new += hurt_rows(model, tol, rows, ents, have, {n[0]: n[4] for n in new})
    codes = {(n[0], n[1] if n[0] == 0x71 else 0) for n in new}
    keep = [i for i, r in enumerate(rows) if (r[0], r[1] if r[0] == 0x71 else 0) not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, flags, last, feet, data, st in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, flags, len(ents) - 1, last, feet[0], feet[1], 0))
        steps.append(struct.pack(">B", len(st[:24])) +
                     b"".join(struct.pack(">H", i | (0x4000 if f else 0)) for i, f in st[:24]))
    L.write_move(Path(a.out), rows, ents, steps)
    print("%s: %d rows, %d bytes" % (a.out, len(rows), Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
