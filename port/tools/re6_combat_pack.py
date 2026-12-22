#!/usr/bin/env python3
"""Leon's blows of Resident Evil 6 in the mods' melee.dat (DevJunior, 22.12.2026: "utiliza las animaciones de re6 para
reemplazar las animaciones de combate"): the kicks on a stunned Ganado (entries 0..15, runtime/melee.cpp) and the knife's
three slashes by taps (18..20), from the "RE6 Movement" mod's clips (re6_movement_pack.py). The boxes' blows, the parries
and the chainsaw's clash stay.

    re6_combat_pack.py IN/melee.dat OUT/melee.dat --re6 .../re6_combat/leon --leon pl00.drs --general cha0_general.motlist.663

A kick's furthest reach, a slash's fastest frame lies on the game's hit frame. Mod and game files never go into the
repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re6_movement_pack as M  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

STANDING = ["melee_side_kick", "melee_side_kick2", "melee_turn_kick", "melee_piers_turn_kick"]
KNEELING = ["melee_lo_kick", "melee_piers_kick_atk"]
KNIFE = ["knife_slash", "knife_side_left", "knife_quick"]
KICK_WAY = 700.0    # mm: the furthest a kick may carry Leon (the hit is a sweep round him)
KNIFE_WAY = 600.0


def shortened(m, last, most):
    """The motion with its root's way cut to `most` mm over the frames used."""
    key = next(k for k in m.tracks if m.bones[k[0]].name == "root")
    tr = m.tracks[key][R.TRANSLATION]
    way = 1000.0 * np.linalg.norm((tr.v[min(int(last), len(tr.v) - 1)] - tr.v[0])[[0, 2]])
    if way > most:
        tr.v = tr.v[0] + (tr.v - tr.v[0]) * (most / way)
    return way


def reach(m):
    """The source frame, near the foot's fastest, where a foot is furthest ahead of the hips (Leon's way: +z)."""
    src, best, at = RT.Source(m), -9.0, 0
    peak = P.fastest_foot(m)
    for f in range(max(0, peak - 8), min(int(m.frames), peak + 9)):
        _r, pos = src.pose(f)
        hip = pos[src.by_name["Hip"]]
        for n in ("R_Foot", "L_Foot"):
            q = pos[src.by_name[n]]
            if q[2] - hip[2] > best and q[1] > 0.5:
                best, at = q[2] - hip[2], f
    return at


def blow(lib, model, name, tol, contact, hit, last, most):
    m = lib.motion(name)
    way = shortened(m, last, most)
    fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=P.kick_frames(last, contact, hit))
    data = fcv.serialise(fit.motion(fit.scale))
    data = A.tidy_motion(model, data, tol)[0] or data
    c = fit.check(data)
    print("%-24s contact on source frame %d: %d game frames, %d bytes, %.0f mm ahead (%.0f in RE6); check %.1f/%.1f deg" % (
        name, contact, fcv.parse(data).max_frame, len(data), min(way, most), way, c[0], c[1]))
    return data


# the blows on a Ganado lying on the floor (runtime/fists.cpp kGroundClips): (name, clip, the striking part, source frame
# of the contact and of the cancel at 60 a second)
GROUND = [("gd_stomp", "melee_pursuit_one_h", 20, 38, 74), ("gd_kick", "melee_box_break_lower", 20, 30, 56),
          ("gd_punch", "melee_dog_punch", 10, 58, 90)]


def ground(lib, model, tol, src, dst):
    """fists.dat with GROUND's blows added or replaced."""
    raw = Path(src).read_bytes()
    cnt = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    n = struct.unpack_from(">I", ents[0], 4)[0]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(n)]
    where = {r[16:].rstrip(b"\0").decode(): i for i, r in enumerate(rows)}
    for name, clip, part, hit, cancel in GROUND:
        m = lib.motion(clip)
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True)
        data = fcv.serialise(fit.motion(fit.scale))
        data = A.tidy_motion(model, data, tol)[0] or data
        last, h, c = len(fit.rows) - 1, hit // 2, cancel // 2
        limb = P.fk(model, fit.rows[h])[1]
        limbs = {q: np.round(limb[q] - limb[0] * [1, 0, 1]).astype(int).tolist() for q in (10, 16, 20, 24)}
        if name in where:
            i = where[name]
            e = struct.unpack_from(">H", rows[i], 2)[0]
            ents[e] = data
        else:
            i, e = len(rows), len(ents)
            ents.append(data)
            rows.append(b"")
        rows[i] = struct.pack(">BBHHHHH", 0xFF, part, e, last, h, min(last, c), 0) + bytes([4]) + b"\0" * 3 + \
            name.encode().ljust(32, b"\0")
        print("%-9s %-22s part %d, %d frames, hit %d, cancel %d, %d bytes; the limbs from the hips %s" % (
            name, clip, part, last, h, c, len(data), limbs))
    ents[0] = b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)
    body = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    Path(dst).write_bytes(body)
    print("%s: %d bytes, %d strikes" % (dst, len(body), len(rows)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for x in ("--re6", "--leon", "--general"):
        ap.add_argument(x, required=True)
    ap.add_argument("--fists", nargs=2, metavar=("IN", "OUT"), help="the pack's fists.dat: RE6's blows on one lying added")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, gen[0])
    if a.fists:
        ground(lib, model, a.tolerance, *a.fists)
    raw = Path(a.pack).read_bytes()
    cnt = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    tags = [raw[16 + 4 * cnt + 4 * i:20 + 4 * cnt + 4 * i] for i in range(cnt)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    if cnt < 21:
        raise SystemExit("%s: no knife combo (entries 18..20)" % a.pack)
    for i in range(8):
        for kind, names in ((0, STANDING), (1, KNEELING)):
            data = b""
            if i < len(names):
                m = lib.motion(names[i])
                peak = reach(m)
                data = blow(lib, model, names[i], a.tolerance, peak, P.KICK_HIT, m.frames, KICK_WAY)
            ents[2 * i + kind] = data
            tags[2 * i + kind] = tags[0]
    for i, name in enumerate(KNIFE):
        m = lib.motion(name)
        peak = P.fastest_hand(m)
        ents[18 + i] = blow(lib, model, name, a.tolerance, peak, P.KNIFE_HIT, min(m.frames, peak + P.KNIFE_TAIL), KNIFE_WAY)
    body = U.build_body(ents, tags)
    Path(a.out).write_bytes(body)
    print("%s: %d bytes" % (a.out, len(body)))


if __name__ == "__main__":
    main()
