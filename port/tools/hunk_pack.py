#!/usr/bin/env python3
"""HUNK's own moves for the mods' melee pack (DevJunior, 25.12.2026: "repartir las mecánicas a otros personajes",
"puedes continuar primero con hunk"), from the "RE6 Movement" mod for the 2023 game (data/re6_combat/hunk).

    hunk_pack.py IN/melee OUT/melee --re6 .../re6_combat/hunk --leon pl00.drs --general cha0_general.motlist.663

Of the 329 clips the mod's HUNK and Leon share 299 are the same to the last bit, and the disc's HUNK has Leon's skeleton
and motion table (pl06.cpp), so Leon's rows serve both. His own are added beside them:
- move.dat 0x74 + k (0 stand, 1 walk, 2 jog, 3 back step): a handgun held low at his side, the other arm free (RE6's
  *_bh), over the pack's movement of the same place and as long, its right step on that one's. runtime/locomotion.cpp
  gHunkCarry.
- fists.dat hk_kick_1 / hk_blow_2: the first two blows of his combo (Piers' front kick and his right arm brought down with a long step, the gun in it; the
  third, the roundhouse, is the one Leon has). runtime/fists.cpp gHunkRow.
Mod and game files never go into the repository."""
import argparse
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
import re_motlist as R  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from pistol_original_carry import strikes  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

FIRST = 0x74
CARRY = [(0x00, "idle_bh", "idle"), (0x02, "walk_bh", "walk"), (0x06, "jog_bh", "jog"), (0x08, "walk_back_bh", "walk_back")]
BLOWS = [("hk_kick_1", "melee_piers_kick_atk", (20, 24), 0.317, 0.60),
         ("hk_blow_2", "melee_piers_kick_atk2", (10,), 0.567, 0.90)]


def carry(lib, model, tol, rows, ents):
    have = {r[0]: ents[struct.unpack_from(">BBH", r)[2]] for r in rows}
    out = []
    for k, (code, arms, under) in enumerate(CARRY):
        n = fcv.parse(have[code]).max_frame
        m = lib.motion(arms, 1.0, under=under)
        if code:
            at = strikes(model, have[code], False)[0]
            at = np.array(at + [at[0] + n], float)
            probe = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=M.frames_of(m), loop=True)
            pr = probe.rows
            z = np.array([P.fk(model, r)[1][20][2] - P.fk(model, r)[1][0][2] for r in pr[:-1]])
            zero = float(np.argmax(z)) / len(z)
            fr = []
            for f in range(n + 1):
                g = f if f >= at[0] else f + n
                i = min(int(np.searchsorted(at, g, "right")) - 1, len(at) - 2)
                fr.append((zero + (g - at[i]) / (at[i + 1] - at[i])) % 1.0 * m.frames)
        else:
            fr = list(np.linspace(0.0, m.frames, n + 1))
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=fr, loop=True)
        data = fcv.serialise(fit.motion(fit.scale))
        rot, pos = P.fk(model, fit.rows[0])
        hands = [P.fk(model, r)[1][10] for r in fit.rows]
        print("0x%02x over 0x%02x (%s): %d frames, %d bytes, the right hand %s from the chest, the barrel towards %s, "
              "at most %.0f mm a frame" % (
                  FIRST + k, code, arms, n, len(data), np.round(rot[2].T @ (pos[10] - pos[2])).astype(int),
                  np.round(rot[10] @ [-1.0, 0, 0], 2),
                  max(np.linalg.norm(a - b) for a, b in zip(hands[1:], hands))))
        out.append((FIRST + k, n, data))
    return out


def blows(lib, model, tol, raw):
    cnt = struct.unpack(">I", raw[:4])[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    n = struct.unpack(">I", ents[0][4:8])[0]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(n)]
    if any(r[16:].startswith(b"hk_") for r in rows):
        raise SystemExit("fists.dat: HUNK's blows are in it already")
    for name, clip, parts, hit, cancel in BLOWS:
        m = lib.motion(clip)
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True)
        data = fcv.serialise(fit.motion(fit.scale))
        last, h = len(fit.rows) - 1, int(round(hit * 30))
        _r, pos = P.fk(model, fit.rows[h])
        part = max(parts, key=lambda q: pos[q][2])
        travel = max(0, min(65535, int(round(float(fit.track(fit.scale)[-1][2])))))
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", 0xFF, part, len(ents) - 1, last, h, min(last, int(round(cancel * 30))), travel)
                    + bytes([4]) + b"\0" * 3 + name.encode().ljust(32, b"\0"))
        print("blow %-10s %-22s part %d at %s, %d frames, hit %d, %d mm forward, %d bytes" % (
            name, clip, part, np.round(pos[part]).astype(int), last, h, travel, len(data)))
    if len(rows) > 96 or len(ents) > 128:
        raise SystemExit("fists.dat: %d strikes, the game takes 96" % len(rows))
    ents[0] = b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)
    return U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))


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
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    src, dst = Path(a.pack), Path(a.out)
    rows, ents, steps = L.read_move(src / "move.dat")
    keep = [i for i, r in enumerate(rows) if not FIRST <= r[0] < FIRST + 4]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, n, data in carry(lib, model, a.tolerance, rows, ents):
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, n, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    dst.mkdir(parents=True, exist_ok=True)
    L.write_move(dst / "move.dat", rows, ents, steps)
    body = blows(lib, model, a.tolerance, (src / "fists.dat").read_bytes())
    (dst / "fists.dat").write_bytes(body)
    print("move.dat %d bytes, %d rows; fists.dat %d bytes" % ((dst / "move.dat").stat().st_size, len(rows), len(body)))


if __name__ == "__main__":
    main()
