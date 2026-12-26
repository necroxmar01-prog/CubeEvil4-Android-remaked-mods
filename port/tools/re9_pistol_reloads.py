#!/usr/bin/env python3
"""Leon's handgun reloads of Resident Evil Requiem for move.dat (DevJunior, 26.12.2026: the reloads of the "Older Leon" mod
for the 2023 game, "Si por favor"): one from an empty magazine (the slide released at the end), one with rounds left (the
magazine changed in the hand, the old one kept).

    re9_pistol_reloads.py IN/move.dat OUT/move.dat --mod .../cha0/motlist --leon pl00.drs --general cha0_general.motlist.663
        --guns .../animation/wp --hold cha0_wp4000h.motlist.663 --weapons FOLDER_WITH_wepNN.drs

Rows (runtime/locomotion.cpp): 0xB0 + level and 0xB4 + level (as before, the lengths of wep01/02/04 and of wep06): from an
empty magazine; 0xB3 and 0xB7 (an app without patch 1044 passes over them): flags = level: with rounds left; flags 16 + 4 *
kind (0 empty, 1 rounds left) + level: the magazine beside it (runtime/mag_hand.cpp): u16 the motion's last frame, u8 1, u8 0,
then per frame a big-endian f32 3 x 4 matrix, the magazine's place against its seat in the gun's space (all 0: not seen).

The magazine comes from the mod's own gun motion (wpNNNNrq_general: _04 the new one, _14 the old one): as the left hand holds
it on the way, as the gun has it from the grip's foot on. The clip is laid over the game's length so that the magazine goes in on the game's frame (its click, the rounds): the arms
and the trunk out of the level aim within 5 frames and back into it over the last 7, the legs the aim's. The game's gun lies
in the hand as the mod's (grip_offset over the remake's hold). Mod and game files never go into the repository."""
import argparse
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

# per set: the game's archive, its reload motions, (motlist, clip) empty / rounds left, the gun's motlist, the frame the game's
# magazine is in by level, the codes
SETS = [("wep02.drs", (0x2D, 0x2E, 0x2F), ("cha0_wp4000rqh", "0810_reload"), ("cha0_wp4000rqh", "0910_reload_tac"),
         "wp4000rq_general", (30, 26, 16), 0xB0, 0xB3),
        ("wep06.drs", (0x2D, 0x2E, 0x2F), ("cha0_wp4000rqh", "0810_reload"), ("cha0_wp4004rqh", "0910_reload_tac"),
         "wp4004rq_general", (43, 36, 21), 0xB4, 0xB7)]
GUN_EMPTY = "wp4000rq_general"  # the Matilda's list has no reload from an empty magazine
# the clips' own frames (60 a second): in the gun, the end; until when the old magazine is seen, from when the new one, until
# when the hand carries it
EMPTY, TACTICAL = (100.0, 212.0, 36.0, 48.0, 84.0), (112.0, 200.0, 75.0, 75.0, 98.0)
# the 2023 gun's axes (forward z, up y) in the game's (forward -x, up z)
AXES = np.array([[0.0, 0.0, -1.0], [-1.0, 0.0, 0.0], [0.0, 1.0, 0.0]])


def clip(folder, spec, ref):
    _v, mots = R.read_motlist(next(p for p in Path(folder).iterdir() if p.name.startswith(spec[0] + ".")))
    m = next(x for x in mots if x.name.endswith(spec[1]))
    P.rest_from(m, ref)
    return m


def gun_track(folder, motlist, name, part):
    """The part's way against its seat (its rest) in the game's gun space, mm: frame -> (turn, place)."""
    m = next(x for x in R.read_motlist(next(Path(folder).rglob(motlist + ".motlist*")))[1] if x.name.endswith(name))
    t = m.tracks[next(k for k in m.tracks if R.bone_name(m, k) == part)]
    rest = np.array(next(b for b in m.bones if b.name == part).trans[:3])
    v, q = np.array(t[1].values)[:, :3], np.array(t[2].values)

    def at(f):
        i, k = min(int(f), len(v) - 1), min(int(f) + 1, len(v) - 1)
        w = f - int(f)
        qa, qb = q[i], q[k] * (1.0 if np.dot(q[i], q[k]) >= 0 else -1.0)
        c = qa * (1 - w) + qb * w
        return AXES @ RT.qmat(c / np.linalg.norm(c)) @ AXES.T, AXES @ ((v[i] * (1 - w) + v[k] * w - rest) * 1000.0)
    return at


def magazine(rows, model, seat, old, new, src, spec):
    """Per game frame the magazine's place against its seat `seat` (the gun's space) as 12 numbers, 0 where it is not seen."""
    put, _end, gone, seen, carried = spec
    rel = []
    for r in rows:
        rot, pos = P.fk(model, r)
        rel.append((rot[10].T @ rot[16], rot[10].T @ (pos[16] - pos[10])))
    # the hand's hold on it: at the last frame it carries it, both as the gun's space has them
    i = max(k for k, f in enumerate(src) if f <= carried)
    dr, dp = new(src[i])
    hold_r, hold_p = rel[i][0].T @ dr, rel[i][0].T @ (dp + seat - rel[i][1])
    out = []
    for k, f in enumerate(src):
        if f < gone:
            r, p = old(f)
        elif f < seen:
            r, p = np.zeros((3, 3)), np.zeros(3)
        elif k <= i:
            r, p = rel[k][0] @ hold_r, rel[k][0] @ hold_p + rel[k][1] - seat
        elif f < put:
            r, p = new(f)
        else:
            r, p = np.eye(3), np.zeros(3)
        out.append(np.c_[r, p].reshape(-1))
    return np.array(out)


def rows_of(m, model, tol, level, off, n, warp):
    fr = [float(np.interp(f, warp[0], warp[1])) for f in range(n + 1)]
    fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=fr)
    a_loc, a_hip = T.locals_of(model, level, 0, False)
    r0 = fit.rows[0][0]
    rows = []
    for f, r in enumerate(fit.rows):
        w = min(T.smooth(f / 5.0), T.smooth((n - f) / 7.0))
        loc = {}
        for q in fit.order:
            if q in P.RELOAD_STILL or q == 0:
                loc[q] = a_loc[q]
                continue
            own = r[0][q] @ off if q == 10 else r[0][q]
            want = a_loc[q] @ (r0[q].T @ own) if q in (1, 2, 3, 4) else own
            axis, ang = P.axis_angle(a_loc[q].T @ want)
            loc[q] = a_loc[q] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
        rows.append((loc, a_hip))
    return rows, fit.order


def motion(rows, order, model, tol, game):
    fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
    mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
    mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + [j for j in game.joints if j.parts_no in L.HELD]
    mot.layout = list(range(len(mot.joints)))
    return fcv.serialise(mot)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for k in ("mod", "guns", "leon", "general", "hold", "weapons"):
        ap.add_argument("--" + k, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    ref = R.read_motlist(Path(a.general))[1][0]
    rows, ents, steps = L.read_move(a.pack)
    level = ents[next(struct.unpack_from(">BBH", r)[2] for r in rows if r[0] == 0xB8)]
    hold = next(x for x in R.read_motlist(Path(a.hold))[1] if x.name.endswith("0160_hold_loop"))
    P.rest_from(hold, ref)
    new = []
    for arc, entries, empty, tactical, gun, mag_in, code, extra in SETS:
        w = U.Archive((Path(a.weapons) / arc).read_bytes(), ">")
        off = L.grip_offset(model, a.tolerance, hold, level)
        seat = np.array(modelbin.parse(w.entry(2)).parts[2].pos, dtype=np.float64)
        for kind, (spec, times, gname, glist) in enumerate(((empty, EMPTY, "0810_Reload", GUN_EMPTY),
                                                            (tactical, TACTICAL, "0910_Reload_tac", gun))):
            m = clip(a.mod, spec, ref)
            old, fresh = (gun_track(a.guns, glist, gname, q) for q in ("_14", "_04"))
            for lv, e in enumerate(entries):
                game = fcv.parse(w.entry(e - 4))
                n, s = game.max_frame, mag_in[lv]
                warp = ([0, s, n], [0.0, times[0], times[1]])
                rr, order = rows_of(m, model, a.tolerance, level, off, n, warp)
                data = motion(rr, order, model, a.tolerance, game)
                src = [float(np.interp(f, warp[0], warp[1])) for f in range(n + 1)]
                mag = magazine(rr, model, seat, old, fresh, src, times)
                new.append((code + lv if kind == 0 else extra, 0 if kind == 0 else lv, data, n))
                new.append((extra, 16 + 4 * kind + lv, struct.pack(">HBB", n, 1, 0) + mag.astype(">f4").tobytes(), n))
                far = np.linalg.norm(mag[:, [3, 7, 11]], axis=1).round().astype(int)
                print("%s %s level %d: %d frames, magazine in at %d, %d bytes; its way %s" % (
                    arc, "rounds left" if kind else "empty", lv, n, s, len(data), far.tolist()))
    codes = {c for c, *_ in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, flags, data, last in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, flags, len(ents) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(a.out, rows, ents, steps)
    print(a.out, Path(a.out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
