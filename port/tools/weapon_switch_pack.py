#!/usr/bin/env python3
"""The 2023 game's putting away and drawing of a weapon, added to a pack's melee/fists.dat (DevJunior, 22.12.2026: "las
animaciones de cambios de arma"); runtime/quick_slots.cpp plays them on the upper body when the D-pad changes the weapon:

    sw_hg_off / sw_hg_on   a handgun, a magnum, a grenade: the hip   (cha0_wp4000H 0551_put_away / 0541_put_out)
    sw_lg_off / sw_lg_on   a long gun, the TMP: over the shoulder    (cha0_wp4101H 0551_put_away / 0541_put_out)

The row's hit frame is the one where the weapon goes / comes, its cancel frame the one the clip starts at.

    weapon_switch_pack.py PACK/melee/fists.dat OUT/melee/fists.dat --leon pl00.drs --weapons MOTLIST_DIR \\
        --general cha0_general.motlist.663

The remake's files are read, never put into the repository."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# name, motlist, clip, the frame the weapon goes / comes (seen in the pictures), the frame it starts at (before it he
# only reaches for a holster he has just put another gun into)
CLIPS = [("sw_hg_off", "cha0_wp4000H.motlist.663", "0551_put_away", 8, 0),
         ("sw_hg_on", "cha0_wp4000H.motlist.663", "0541_put_out", 12, 7),
         ("sw_lg_off", "cha0_wp4101H.motlist.663", "0551_put_away", 10, 0),
         ("sw_lg_on", "cha0_wp4101H.motlist.663", "0541_put_out", 11, 5)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--weapons", required=True)
    ap.add_argument("--general", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent or 0)))
    _v, gen = R.read_motlist(Path(a.general))
    raw = Path(a.pack).read_bytes()
    cnt = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    n = struct.unpack_from(">I", ents[0], 4)[0]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(n)]
    where = {r[16:].rstrip(b"\0").decode(): i for i, r in enumerate(rows)}
    for name, motlist, clip, hit, start in CLIPS:
        m = L.clip_of(a.weapons, motlist, clip, gen[0])
        fit = P.Fit(m, model, "leon", 2.0, a.tolerance, m.frames, True)
        data = fcv.serialise(fit.motion(fit.scale))
        data = A.tidy_motion(model, data, a.tolerance)[0] or data
        last = len(fit.rows) - 1
        hand = np.array([P.fk(model, r)[1][10] - P.fk(model, r)[1][2] for r in fit.rows])
        if name in where:
            i = where[name]
            e = struct.unpack_from(">H", rows[i], 2)[0]
            ents[e] = data
        else:
            i, e = len(rows), len(ents)
            ents.append(data)
            rows.append(b"")
        rows[i] = struct.pack(">BBHHHHH", 0xFF, 10, e, last, hit, start, 0) + bytes([4]) + b"\0" * 3 + \
            name.encode().ljust(32, b"\0")
        print("%-10s %d frames, the hand there on %d, %d bytes; hand (chest's frame) %s" % (
            name, last, hit, len(data), " ".join("%.0f,%.0f,%.0f" % tuple(h) for h in hand[::3])))
    if len(rows) > 96:
        raise SystemExit("%d rows: runtime/fists.cpp takes 96" % len(rows))
    ents[0] = b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)
    body = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(body)
    print("%s: %d bytes, %d rows" % (a.out, len(body), len(rows)))


if __name__ == "__main__":
    main()
