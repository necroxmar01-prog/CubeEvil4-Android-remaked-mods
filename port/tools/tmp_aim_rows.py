#!/usr/bin/env python3
"""Puts the TMP's aim before the chest into a mods pack's move.dat (DevJunior, 13.12.2026: "que cuando tenga la tmp
siempre apunte como en la imagen y no desde la cadera ... dentro del paquete de animaciones porque yo voy a meter más
modelos de tmp").

The game aims the TMP from the hip (wep11.drs WEP entries 0x1B / 0x1F / 0x21 down / level / up, fired from 0x1C / 0x20 /
0x22; wep/pl_machine.cpp). With patch 0983, Leon takes move.dat codes 0xDC + k in their place for aiming and firing
(runtime/locomotion.cpp re4_move_tmp_aim), whatever TMP model the packs hold. This tool writes those three rows from a
handgun archive's two-handed aim (WEP 0x26 / 0x28 / 0x27 of the disc's wep02.drs, the game's own motions of Leon, matched to
the TMP's slots by where they point the gun), the gun raised before the face with both hands; rows 0xDC..0xDE already
there are replaced.

    python3 port/tools/tmp_aim_rows.py --pack "RE9 Finishers/melee/move.dat" --handgun wep02.drs --out move.dat

The disc's file is read, never put into the repository.
"""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import long_weapon_reloads as L  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

# the TMP's mot3 slots (pl_machine.cpp: base 0x1B, blend 0x1F, blend 0x21) and the handgun's pose that points the gun the
# same way. (13.12.2026, device video 125755: "así quedó mal e injugable", the TMP held straight up) the two weapons
# order their three poses differently: with the Studio's pose the TMP's 0x1B / 0x1F / 0x21 hold the gun one end of the
# sweep / level / the other end, the handgun's 0x26 / 0x27 / 0x28 one end / the other end / level (both guns lie along
# -X in the hand, the grip along Z); the first version put the handgun's 0x27 in the TMP's level slot
CODES = (0xDC, 0xDD, 0xDE)
HANDGUN_AIM = (0x26, 0x28, 0x27)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--pack", required=True, help="the pack's melee/move.dat")
    ap.add_argument("--handgun", required=True, help="the disc's em/wep02.drs (or another handgun's archive)")
    ap.add_argument("--out", required=True, help="the move.dat to write")
    a = ap.parse_args()
    arc = U.Archive(Path(a.handgun).read_bytes(), ">")
    rows, ents, steps = L.read_move(a.pack)
    keep = [i for i, r in enumerate(rows) if r[0] not in CODES]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, src in zip(CODES, HANDGUN_AIM):
        if arc.kind(src) != "FCV":
            sys.exit("%s: entry 0x%x is %s, not a motion: not a handgun's archive" % (a.handgun, src, arc.kind(src)))
        data = arc.entry(src)
        last = struct.unpack_from(">H", data, 0)[0]
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, last, 0, 0, 0))
        steps.append(b"\x00")
        print("0x%02x: the handgun's aim 0x%x, %d frames" % (code, src, last & 0x3FFF))
    L.write_move(a.out, rows, ents, steps)
    print("written:", a.out)


if __name__ == "__main__":
    main()
