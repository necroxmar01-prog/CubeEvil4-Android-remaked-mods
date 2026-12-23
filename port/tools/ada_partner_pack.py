#!/usr/bin/env python3
"""Ada's gunplay for an armed Ashley (DevJunior, 23.12.2026: "que Ashley pueda tener animaciones de Ada Wong correctamente para usar
sus armas y con la inteligencia de Luis para combate"): the "RE6 Movement" mod's clips of its Ada, fitted to Ashley's own skeleton
(em/pl11.drs entry 0; numbered as Leon's, 0.97 of the disc's Ada), as a pack's melee/partner.dat for runtime/ashley_fight.cpp.

    ada_partner_pack.py OUT/melee/partner.dat --re6 .../re6_combat --ashley pl11.drs --general cha0_general.motlist.663

  pt_in pt_out          the gun up, down again             pt_rl          the reload
  pt_mid pt_hi pt_lo    aiming level, up, down             pf_*           the shot in each
  pw_f pw_b pw_l pw_r   steps under the aim                pt_id          standing with the gun, nobody near
  pt_tl pt_tr           a quarter turn under the aim    pt_dn          ducking under a blow

The table: "PRT1", the count, then per clip its name (12 bytes), u16 entry, u16 last frame. The runtime turns the chest by the few
degrees her barrel is off the target.
Mod and game files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re6_movement_pack as M  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import evalhost, fcv, modelbin  # noqa: E402

CLIPS = [("pt_in", "aim_begin", None), ("pt_out", "aim_end", None), ("pt_rl", "reload_bha212", "aim_hold"),
         ("pt_mid", "aim_hold", None), ("pt_hi", "aim_hold_high", None), ("pt_lo", "aim_hold_low", None),
         ("pf_mid", "aim_fire", None), ("pf_hi", "aim_fire_high", None), ("pf_lo", "aim_fire_low", None),
         ("pw_f", "aim_walk_forward", "aim_hold"), ("pw_b", "aim_walk_back", "aim_hold"),
         ("pw_l", "aim_walk_left", "aim_hold"), ("pw_r", "aim_walk_right", "aim_hold"),
         ("pt_tl", "aim_turn_l", "aim_hold"), ("pt_tr", "aim_turn_r", "aim_hold"),
         ("pt_id", "idle", None), ("pt_dn", "duck", None)]


def barrel(model, data, f):
    """Where the pistol in her right hand points (the hand's own bone in the bind pose) and its up (the thumb's side)."""
    fr = evalhost.Player(model, fcv.parse(data), ik=False).frame(f)
    m = np.array(fr.mat).reshape(-1, 3, 4)[10][:, :3]
    m = m / np.linalg.norm(m, axis=0)
    return m @ [-1.0, 0, 0], m @ [0, 0, 1.0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    for x in ("--re6", "--ashley", "--general"):
        ap.add_argument(x, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.ashley).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    lib = M.Library(Path(a.re6) / "ada", next(m for m in gen if m.name.endswith("0160_stand_loop")))
    rows, ents = [], []
    for name, clip, under in CLIPS:
        m = lib.motion(clip, under=under)
        loop = bool(lib.clips[clip]["loop"])
        fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True, frames=M.frames_of(m), loop=loop)
        data = fcv.serialise(fit.motion(fit.scale))
        data = A.tidy_motion(model, data, a.tolerance)[0] or data
        last = fcv.parse(data).max_frame
        rows.append(name.encode().ljust(12, b"\0") + struct.pack(">HH", len(ents) + 1, last))
        ents.append(data)
        d, up = barrel(model, data, last // 2)
        print("%-7s %-17s %3d frames, %6d bytes, the barrel %4.0f degrees to the left, %4.0f up; its top %.2f" % (
            name, clip, last, len(data), math.degrees(math.atan2(d[0], d[2])), math.degrees(math.asin(d[1])), up[1]))
    body = U.build_body([b"PRT1" + struct.pack(">I", len(rows)) + b"".join(rows)] + ents,
                        [b"PRT\x00"] + [b"FCV\x00"] * len(ents))
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(body)
    print("%s: %d bytes, %d clips" % (a.out, len(body), len(rows)))


if __name__ == "__main__":
    main()
