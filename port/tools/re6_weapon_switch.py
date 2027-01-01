#!/usr/bin/env python3
"""The weapon switch of Resident Evil 6 from the "RE6 Movement" mod in a pack's melee/fists.dat (DevJunior, 31.12.2026: "que la
animación de cambio de armas sea la de re6"), in place of the 2023 game's (weapon_switch_pack.py); runtime/quick_slots.cpp plays it on
the upper body when the D-pad changes the weapon.

    re6_weapon_switch.py IN/fists.dat OUT/fists.dat --re6 .../re6_combat/leon --leon pl00.drs --general cha0_general.motlist.663

RE6 only draws (16 frames of 60 a second): a handgun from behind the hip (switch_aim_pa), a long gun from over the right shoulder
(switch_aim_ar). The same way back, a little quicker, puts the one in his hand away; the gun is hidden and comes back at the holster.
RE6's Leon stands turned to the side as he aims; here he stands or walks straight on, so the trunk's turn runs out at TURN degrees as
in weapon_switch_body.py. A long gun's strap goes over his head in RE6, the left hand with it: there is no strap here, the hand waits
before him until the weapon's carry takes it to the gun. Mod and game files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import paired_pose as B  # noqa: E402
import re6_movement_pack as M  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
import weapon_switch_body as W  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# clip, the frame of it (of 8) the hand is at the holster or the shoulder, away: its name and frames; drawn: its name, frames, the
# frames the end is held (quick_slots.cpp leaves a handgun's 7 before its end, a long gun's 7 after it shows), the frame it shows
SETS = [("switch_aim_pa", 0.0, "sw_hg_off", 10, "sw_hg_on", 12, 7, 1),
        ("switch_aim_ar", 1.0, "sw_lg_off", 10, "sw_lg_on", 13, 4, 3)]
LEFT = (11, 12, 13, 14, 15, 16)  # the left arm of a long gun: from frame LEFT_FROM of the clip on it waits before him
LEFT_FROM = 3.0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack", type=Path)
    ap.add_argument("out", type=Path)
    for a in ("--re6", "--leon", "--general"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    body = B.Body(model)
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    raw = a.pack.read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(n)]
    count = struct.unpack_from(">I", ents[0], 4)[0]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(count)]
    where = {r[16:].rstrip(b"\0").decode(): i for i, r in enumerate(rows)}

    def put(name, poses, hit):
        rws = A.tidy_rows(model, [(q["loc"], q["hip"]) for q in poses])
        order = sorted(rws[0][0])
        places = {p: model.parts[p].pos for p in (10, 16, 20, 24) if p in order}
        data = fcv.serialise(RT.build_motion([({p: r[0][p] for p in order}, r[1]) for r in rws], order, a.tolerance, fixed_pos=places))
        i, last = where[name], len(poses) - 1
        e = struct.unpack_from(">H", rows[i], 2)[0]
        ents[e] = data
        rows[i] = struct.pack(">BBHHHHH", 0xFF, 10, e, last, hit, 0, 0) + rows[i][12:]
        print("%s: %d frames, the gun on %d, %d bytes" % (name, last, hit, len(data)))

    for clip, first, off, away, on, drawn, held, hit in SETS:
        m = lib.motion(clip)
        end = m.frames / 2.0
        fine = 32  # the clip in fine steps; a pose between two is the nearer one's neighbour blended
        fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True, frames=list(np.linspace(0.0, m.frames, fine + 1)), loop=False)
        poses = []
        for loc, hip, *_r in fit.rows:
            q = {"loc": dict(loc), "hip": hip}
            rot, _pos = body.fk(q)
            over = math.degrees(math.remainder(W.yaw_of(rot[2]), 2 * math.pi))
            back = math.radians(W.soft(over, W.TURN) - over)
            q = body.spin(q, 1, RT.rot_y(back * 0.5))
            poses.append(body.spin(q, 2, RT.rot_y(back * 0.5)))
        if clip.endswith("_ar"):
            k = int(round(LEFT_FROM / end * fine))
            for i in range(k + 1, fine + 1):
                for p in (p for p in LEFT if p in poses[k]["loc"]):
                    poses[i]["loc"][p] = poses[k]["loc"][p]

        def pose(f):
            """The pose at the clip's frame f (0..end)."""
            x = min(max(f / end * fine, 0.0), fine)
            i = min(int(x), fine - 1)
            return {"hip": poses[i]["hip"], "loc": {p: B.mix(poses[i]["loc"][p], poses[i + 1]["loc"][p], x - i) for p in poses[i]["loc"]}}

        put(off, [pose(first + (end - first) * (1.0 - f / away)) for f in range(away + 1)], away - 1)
        put(on, [pose(first + (end - first) * min(f / drawn, 1.0)) for f in range(drawn + held + 1)], hit)
        for f in (0, drawn // 2, drawn):
            _rot, pos = body.fk(pose(first + (end - first) * f / drawn))
            print("  %2d: right hand %s left %s from the chest" % (f, (pos[10] - pos[2]).round().astype(int).tolist(), (pos[16] - pos[2]).round().astype(int).tolist()))
    ents[0] = b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)
    out = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_bytes(out)
    print("%s: %d bytes" % (a.out, len(out)))


if __name__ == "__main__":
    main()
