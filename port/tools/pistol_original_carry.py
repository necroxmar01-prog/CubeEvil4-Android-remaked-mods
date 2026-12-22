#!/usr/bin/env python3
"""The handguns carried as in the original game, on today's movements (DevJunior, 22.12.2026: "me faltó la animación de
moverme con la pistola, que sea algo similar a la del 4 original pero con mejoras"): both hands on the gun, held up by
the right shoulder, the trunk a little side on, standing, walking, jogging and stepping back.

    pistol_original_carry.py IN/move.dat OUT/move.dat --leon pl00.drs --wep wep02.drs

move.dat 0xC8 + k (0 stand, 1 walk, 2 jog, 3 back step), as many frames as the movement each lies over: the movement's
own body, its trunk turned by TURN of the disc's, the arms the disc handgun's own against the chest (its stand, walk,
run and back step, wep02 entries 0x07, 0x0D, 0x11, 0x0F, in step with the movement's right foot), and what the disc's
stiff arms lack: the gun's weight sinks a little on every footfall and the arms breathe while he stands.
runtime/locomotion.cpp plays them from the waist up when 0xC8 is there. Game files never go into the repository."""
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
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

MOVES = [(0x00, 0x07, 0.9), (0x02, 0x0D, 2.4), (0x06, 0x11, 4.5), (0x08, 0x0F, 2.0)]  # movement, wep02 entry, degrees
TURN = 0.7      # of the disc's turn of the trunk
ARMS = range(5, 17)


def strikes(model, data, ik):
    """The frames at which the right foot is furthest ahead of the hips: one a stride."""
    n = fcv.parse(data).max_frame
    z = []
    for f in range(n):
        loc, hip = T.locals_of(model, data, f, ik)
        _r, p = P.fk(model, (loc, hip))
        z.append(p[20][2] - p[0][2])
    z = np.array(z)
    top = [f for f in range(n) if z[f] == max(z[(f + d) % n] for d in range(-5, 6)) and z[f] > 0.5 * z.max()]
    return top or [0], n


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--wep", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    par = [p.parent for p in model.parts]
    warc = U.Archive(Path(a.wep).read_bytes(), ">")
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">BBH", r)[2]] for r in rows}
    fixed = {q: model.parts[q].pos for q in (10, 16)}
    new = []
    for k, (code, entry, weight) in enumerate(MOVES):
        base, disc = have[code], warc.entry(entry)
        n, dn = fcv.parse(base).max_frame, fcv.parse(disc).max_frame
        if code:
            (mine, _n), (its, _d) = strikes(model, base, False), strikes(model, disc, True)
            at = np.array(mine + [mine[0] + n], float)
        out = []
        for f in range(n + 1):
            if code:
                g = f if f >= at[0] else f + n
                i = min(int(np.searchsorted(at, g, "right")) - 1, len(at) - 2)
                phase = (g - at[i]) / (at[i + 1] - at[i])
                d = (its[0] + phase * dn) % dn
                sink = weight * (0.5 - 0.5 * math.cos(4 * math.pi * phase))  # twice a stride: each foot
            else:
                phase = f / n
                d = phase * dn
                sink = weight * math.sin(2 * math.pi * phase)
            loc, hip = T.locals_of(model, base, f, False)
            d0 = int(d) % max(dn, 1)
            (la, ha), (lb, _hb), w = T.locals_of(model, disc, d0, True), T.locals_of(model, disc, min(d0 + 1, dn), True), d - int(d)
            loc = dict(loc)
            rot, _p = P.fk(model, (loc, hip))
            drot, _p = P.fk(model, (la, ha))
            turn = TURN * math.remainder(RT.yaw_of(drot[2]) - RT.yaw_of(rot[2]), 2 * math.pi)
            head = [rot[3], rot[4]]
            loc[1] = rot[par[1]].T @ RT.rot_y(turn * 0.5) @ rot[1]
            r2, _p = P.fk(model, (loc, hip))
            loc[2] = r2[par[2]].T @ RT.rot_y(turn) @ rot[2]
            r2, _p = P.fk(model, (loc, hip))
            loc[3] = r2[par[3]].T @ RT.rot_y(turn * 0.35) @ head[0]
            r2, _p = P.fk(model, (loc, hip))
            loc[4] = r2[par[4]].T @ head[1]  # he looks where he goes
            for q in ARMS:
                axis, ang = P.axis_angle(la[q].T @ lb[q])
                loc[q] = la[q] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
            r2, _p = P.fk(model, (loc, hip))
            side = r2[2][:, 0]
            for q in (7, 13):  # both arms sink together: the hands keep their hold
                loc[q] = r2[par[q]].T @ P.rot_axis(side, math.radians(sink)) @ r2[q]
            out.append((loc, hip))
        out = A.tidy_rows(model, out)
        out[-1] = out[0]
        order = [q for q in range(17)]
        data = fcv.serialise(RT.build_motion([({q: r[0].get(q, np.eye(3)) for q in order}, r[1]) for r in out], order,
                                             a.tolerance, fixed_pos=fixed))
        _r, p = P.fk(model, out[0])
        r = _r
        print("0x%02x over 0x%02x: %d frames, %d bytes; the right hand from its shoulder %s (chest: left, up, ahead), the hands "
              "%.0f mm apart" % (0xC8 + k, code, n, len(data), np.round(r[2].T @ (p[10] - p[7])).tolist(),
                                 np.linalg.norm(p[10] - p[16])))
        new.append((0xC8 + k, data, n))
    keep = [i for i, r in enumerate(rows) if not 0xC8 <= r[0] <= 0xCB]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, data, n in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, n, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(Path(a.out), rows, ents, steps)
    print(a.out, Path(a.out).stat().st_size, "bytes")


if __name__ == "__main__":
    main()
