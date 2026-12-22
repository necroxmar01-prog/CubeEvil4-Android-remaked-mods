#!/usr/bin/env python3
"""Adds the 2023 game's crash of a thrown Ganado against a wall to a pack's melee/react.dat (DevJunior, 22.12.2026: "si
hay un muro el zombie choque ... y caiga y quede algo aturdido"; runtime/react.cpp re4_wall_crash, patch 1004):

    wall_back   chc0_damage_0th_com 1411_burst_hit_wall_B_start_to_kneeldown: his back against it, sliding to his knees
    wall_face   1410_burst_hit_wall_F_start_to_kneeldown: his face against it, back onto his knees

    wall_crash_pack.py PACK/melee/react.dat OUT/melee/react.dat --damage chc0_damage_0th_com.motlist.663 \\
        --ganado em10.drs:440

Library rows (flag 1: never drawn as a flinch), two of the remake's frames a game frame, cut KEEP game frames in (the
rest is his breathing on his knees). The remake's files never go into the repository."""
import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

CLIPS = [("wall_back", "1411_burst_hit_wall_B_start_to_kneeldown_verA"),
         ("wall_face", "1410_burst_hit_wall_F_start_to_kneeldown_verA")]
KEEP = 62


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--damage", required=True)
    ap.add_argument("--ganado", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.ganado.partition(":")
    arc = U.Archive(Path(path).read_bytes(), ">")
    model = modelbin.parse(arc.entry(int(ent or 0)))
    wrists = P.game_stand(model, arc.entry(P.REACT_WRISTS))
    _v, mots = R.read_motlist(a.damage)
    b = Path(a.pack).read_bytes()
    n = struct.unpack_from(">I", b)[0]
    at = list(struct.unpack_from(">%dI" % n, b, 16)) + [len(b)]
    ents = [b[at[i]:at[i + 1]] for i in range(n)]
    if ents[0][:4] != b"RCT1":
        raise SystemExit("%s: no RCT1 table" % a.pack)
    count = struct.unpack_from(">I", ents[0], 4)[0]
    rows = [ents[0][8 + 8 * i:16 + 8 * i] for i in range(count)]
    q = 8 + 8 * count
    if ents[0][q:q + 4] != b"RCN1":
        raise SystemExit("%s: a library without names" % a.pack)
    names = [ents[0][q + 4 + 32 * i:q + 36 + 32 * i] for i in range(count)]
    for name, clip in CLIPS:
        m = next(x for x in mots if x.name.endswith(clip))
        fit = P.Fit(m, model, "ganado", 2.0, a.tolerance, min(m.frames, KEEP * 2.0), game_like=True)
        fit.natural_hands(wrists)
        data = fcv.serialise(fit.motion(fit.scale))
        key = name.encode().ljust(32, b"\0")
        if key in names:
            i = names.index(key)
            ents[struct.unpack_from(">H", rows[i], 2)[0]] = data
            rows[i] = struct.pack(">BBHHH", 0, 1, struct.unpack_from(">H", rows[i], 2)[0], len(fit.frames) - 1, 0)
        else:
            ents.append(data)
            rows.append(struct.pack(">BBHHH", 0, 1, len(ents) - 1, len(fit.frames) - 1, 0))
            names.append(key)
        print("%s: %d game frames, %d bytes" % (name, len(fit.frames), len(data)))
    if len(rows) > 96:
        raise SystemExit("%d reactions: runtime/react.cpp takes 96" % len(rows))
    ents[0] = b"RCT1" + struct.pack(">I", len(rows)) + b"".join(rows) + b"RCN1" + b"".join(names)
    body = U.build_body(ents, [b"RCT\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    if len(body) > 0x300000:
        raise SystemExit("react.dat: %d bytes, the game takes 3 MB" % len(body))
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(body)
    print("%s: %d bytes, %d reactions" % (a.out, len(body), len(rows)))


if __name__ == "__main__":
    main()
