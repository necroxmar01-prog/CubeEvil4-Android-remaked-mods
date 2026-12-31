#!/usr/bin/env python3
"""Leon standing for long with a handgun as in Resident Evil 6 (DevJunior, 31.12.2026: "si, pero que no sea brusco el
cambio"): he shifts his weight and looks about, the gun low in both hands.

    re6_long_idle.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general LIST

move.dat rows 0x35 id_pb (long_idle_pistol_b, 8.5 s) and 0x36 id_p1 + 0x37 id_p2 (long_idle_pistol, 16 s, two halves: a sequence takes 255
frames). The first IN frames lead out of the pack's own stand with a handgun (move.dat 0x7B under 0x7C) and the last OUT back
into it, so nothing jumps; RE6's head, bent for its camera, looks UP higher. runtime/locomotion.cpp glance() plays them.
Game and mod files never go into the repository."""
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
from re6_stand_walk import mix  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

IN, OUT, UP = 14, 22, math.radians(12.0)
CODE = {"id_pb": 0x35, "id_p1": 0x36, "id_p2": 0x37}
IDLES = [("long_idle_pistol_b", ("id_pb",)), ("long_idle_pistol", ("id_p1", "id_p2"))]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for a in ("--re6", "--leon", "--general"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    par = [p.parent for p in model.parts]
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    mrows, ments, steps = L.read_move(Path(a.pack))
    have = {r[0]: ments[struct.unpack_from(">H", r, 2)[0]] for r in mrows}
    legs, hip0 = T.locals_of(model, have[0x7B], 0, False)
    top, _h = T.locals_of(model, have[0x7C], 0, False)
    # the layer's trunk stands on the legs' hips
    stand = {**legs, **{q: top[q] for q in range(1, 17)}}
    new = []
    for clip, names in IDLES:
        m = lib.motion(clip)
        src = m.frames
        total = min(int(round(src * 2.0)), 254 * len(names))  # 15 frames a second in the mod: two game frames each
        fit = P.Fit(m, model, "leon", 2.0, a.tolerance, src, True, frames=list(np.linspace(0.0, src, total + 1)), loop=False)
        out, step = [], 0.0
        for f, (loc, hip, *_r) in enumerate(fit.rows):
            loc = dict(loc)
            rot = P.fk(model, (loc, hip))[0]
            side = rot[4][:, 0]
            n3, n4 = P.rot_axis(side, -UP * 0.4) @ rot[3], P.rot_axis(side, -UP) @ rot[4]
            if n4[1, 2] < rot[4][1, 2]:
                raise SystemExit("the head's turn goes down")
            loc[3], loc[4] = rot[par[3]].T @ n3, n3.T @ n4 if par[4] == 3 else rot[par[4]].T @ n4
            w = min(T.smooth(f / IN), T.smooth((total - f) / OUT))
            mixed = {q: mix(stand[q], loc[q], w) if q in stand else loc[q] for q in loc}
            out.append((mixed, np.asarray(hip0) + (np.asarray(hip) - np.asarray(hip0)) * w))
        out = P.unwind(out, model)
        pos = [P.fk(model, r)[1] for r in out]
        for q in (4, 10, 20, 24):
            step = max(np.linalg.norm(u[q] - v[q]) for u, v in zip(pos[1:], pos))
            print("  %s: part %d at most %.1f mm a frame, %.0f mm in all" % (
                clip, q, step, np.linalg.norm(np.ptp([p[q] for p in pos], axis=0))))
        cut = total // len(names)
        for i, name in enumerate(names):
            part = out[i * cut:(i + 1) * cut + 1] if i + 1 < len(names) else out[i * cut:]
            order = sorted(q for q in part[0][0])
            fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
            data = fcv.serialise(RT.build_motion(part, order, a.tolerance, fixed_pos=fixed))
            last = len(part) - 1
            new.append((CODE[name], data, last))
            print("%s: %d frames, %d bytes" % (name, last, len(data)))
    codes = set(CODE.values())
    keep = [i for i, r in enumerate(mrows) if r[0] not in codes]
    mrows, steps = [mrows[i] for i in keep], [steps[i] for i in keep]
    for code, data, last in new:
        ments.append(data)
        mrows.append(struct.pack(">BBHHHHH", code, 0, len(ments) - 1, last, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(Path(a.out), mrows, ments, steps)
    print("%s: %d bytes (at most 2097152)" % (a.out, Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
