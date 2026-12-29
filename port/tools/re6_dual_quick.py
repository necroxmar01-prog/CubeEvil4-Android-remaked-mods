#!/usr/bin/env python3
"""Leon's quick shot with a pistol in each hand, as in Resident Evil 6 (DevJunior, 28.12.2026: "Leon tiene animación dinámica con
esa modalidad usando una pistola en cada mano conforme dispara", "1 disparo con la derecha, luego la izquierda, y último derecha").

    re6_dual_quick.py IN/fists.dat OUT/fists.dat --leon pl00.drs --lmt pl0000TgB.lmt --re6-model uPl00LeonUsa.arc ...

RE6 has the three shots as full bodies (pl0000TgB, lower half n - 1, 60 frames a second): the right hand 217 ahead, 219 left, 221
right, 223 behind; the left hand after it 225, 227, 229, 231; the right hand again 237. They become qs_f/l/r/b (in place of the
shot with one pistol), qt_f/l/r/b and qu_f. Which hand fires on which frame: where the arm is longest before the barrel jumps up.
About that frame the barrel is brought level and onto its direction by the wrist. runtime/quick_shot.cpp plays them. Three
mirrored blows no combo of the pack uses make room (runtime/fists.cpp takes 96). Game files never go into the repository."""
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
import re6_lmt as L6  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# (row, clip, hand, frame of the shot, may go on from, where the shot goes against the start: degrees to the left)
SHOTS = [("qs_f", 217, 10, 8, 30, 0), ("qs_l", 219, 10, 10, 40, 90), ("qs_r", 221, 10, 9, 40, -90), ("qs_b", 223, 10, 13, 45, 180),
         ("qt_f", 225, 16, 8, 34, 0), ("qt_l", 227, 16, 14, 42, 75), ("qt_r", 229, 16, 15, 44, -105), ("qt_b", 231, 16, 14, 42, 165),
         ("qu_f", 237, 10, 6, 40, 0)]
DROP = ("re6_AcA_063m", "re6_AcA_065m", "re6_AcA_093m")


def barrel(rot, hand):
    return (-1.0 if hand == 10 else 1.0) * rot[hand][:, 0]


def level(fit, model, hand, hit, aim):
    """The wrist turned so that the barrel points along `aim` on the frame `hit`, less and less before and after it."""
    par = model.parts[hand].parent
    track = fit.track(fit.scale)
    rot, _p = P.fk(model, fit.rows[hit])
    want = RT.rot_y(track[hit][3]).T @ np.array([math.sin(aim), 0.0, math.cos(aim)])
    turn = rot[hand].T @ P.rotation_between(barrel(rot, hand), want) @ rot[hand]
    axis, ang = P.axis_angle(turn)
    rows = []
    for f, row in enumerate(fit.rows):
        d = f - hit
        w = 1.0 if d in (0, 1) else max(0.0, 1.0 - (-d / 4.0 if d < 0 else (d - 1) / 5.0))
        w = w * w * (3.0 - 2.0 * w)
        local = dict(row[0])
        if w > 0.0:
            local[hand] = local[hand] @ P.rot_axis(axis, ang * w)
        rows.append((local,) + tuple(row[1:]))
    fit.rows = rows
    return math.degrees(ang), par


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--lmt", required=True)
    ap.add_argument("--re6-model", nargs="+", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    arc = U.Archive(Path(a.leon).read_bytes(), ">")
    model = modelbin.parse(arc.entry(0))
    model.check_tree()
    stand = F.straight_stand(model, P.game_stand(model, arc.entry(F.STAND)))
    mods = []
    for p in a.re6_model:
        mods += [raw for _n, it in sorted(L6.read_arc(Path(p).read_bytes()).items()) for th, raw in it if th == L6.TYPE_MOD]
    skeleton = L6.Skeleton(*mods)
    lmt = L6.read_lmt(Path(a.lmt).read_bytes())
    raw = Path(a.pack).read_bytes()
    cnt = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    n = struct.unpack_from(">I", ents[0], 4)[0]
    name = lambda r: r[16:].rstrip(b"\0").decode()
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(n)]
    ours = {s[0] for s in SHOTS}
    rows = [r for r in rows if name(r) not in DROP and name(r) not in ours]
    for row, clip, hand, hit, cancel, aim in SHOTS:
        m = L6.motion_of(lmt, skeleton, clip - 1, clip, name=row)
        fit = P.Fit(m, model, "re6", 2.0, a.tolerance, m.frames)
        fit.natural_hands(stand)
        last = len(fit.rows) - 1
        h, c = (hit + 1) // 2, cancel // 2
        bent, _p = level(fit, model, hand, h, math.radians(aim))
        data = fcv.serialise(fit.motion(fit.scale))
        data = A.tidy_motion(model, data, a.tolerance)[0] or data
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", 0xFF, hand, len(ents) - 1, last, h, c, 0) + bytes([4]) + b"\0" * 3 +
                    row.encode().ljust(32, b"\0"))
        way = fit.track(fit.scale)[-1]
        print("%-5s %d: %d frames, shot %d with the %s, on from %d, %d bytes, turned %.0f, went (%.0f, %.0f); the wrist %.0f deg" % (
            row, clip, last, h, "right" if hand == 10 else "left", c, len(data), math.degrees(way[3]), way[0], way[2], bent))
    if len(rows) > 96:
        raise SystemExit("%d rows: runtime/fists.cpp takes 96" % len(rows))
    used = sorted({struct.unpack_from(">H", r, 2)[0] for r in rows})
    rows = [r[:2] + struct.pack(">H", 1 + used.index(struct.unpack_from(">H", r, 2)[0])) + r[4:] for r in rows]
    ents = [b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)] + [ents[k] for k in used]
    body = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    if len(body) > 0x200000:
        raise SystemExit("%d bytes: runtime/fists.cpp takes 2 MB" % len(body))
    Path(a.out).write_bytes(body)
    print("%s: %d bytes, %d rows" % (a.out, len(body), len(rows)))


if __name__ == "__main__":
    main()
