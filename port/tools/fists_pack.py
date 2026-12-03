#!/usr/bin/env python3
"""Leon's melee with his fists and feet (wish of DevJunior, 02.12.2026: "mejorar el sistema melee para ya no usar el
cuchillo/hacha, diría que podemos hacerlo una opción"; 03.12.2026: straight from Resident Evil 6, "quita lo de GTA"):
a mod pack's melee/fists.dat for runtime/fists.cpp, a library of strikes that CubeEvil4 Studio puts in order and
tunes (melee/fists.cfg, runtime/fists_cfg.h).

    fists_pack.py OUT/melee/fists.dat --leon pl00.drs --re6 PlayerBase.arc --re6-model uPl00LeonUsa.arc \
        uPl00HandRightLeonUsa.arc uPl00HandLeftLeonUsa.arc [--re6-numbers 107,115,...] [--tolerance T]

The strikes: Leon's own actions of Resident Evil 6 (DevJunior's copy: PlayerBase.arc, its pl0000AcA.lmt; the
skeleton from uPl00LeonUsa.arc and the hands' arcs; port/tools/re6_lmt.py, the knees bent to the toes' keys as RE6
does), named re6_AcA_NNN after the upper half's motion; each fitted to Leon's skeleton (re9_finisher_pack.Fit, map
"re6": his own fingers as the game keeps them, 30 frames a second), its root motion kept.

The archive (big-endian, a DAT of the game's form): entry 0 "FST1", u32 n, then n rows of 48 bytes: u8 its default
place in the combo (0..3, 0xFF the library's only), u8 the striking part (10 / 16 the right / left hand, 20 / 24 the
right / left foot: the fastest of them), u16 its entry, u16 its last frame, u16 the hit frame (where that part moves
fastest), u16 the frame from which another key may cut it short, u16 its travel forward in mm, u8 its hands (HANDS),
3 bytes 0, 32 bytes its name; entries 1.. the motions ("FCV").

The hands (DevJunior, 03.12.2026: "necesito elegir las animaciones correctas para que no haga animaciones que llevan
armas"): RE6's Leon fights with his gun in the right hand; an action's own finger keys say which hands are fists (the
right hand's fingers keyed: a right fist; none: the gun's grip there, the game's weapon layer holds it). Bit 0 a right
fist, bit 1 a left fist, bit 2 the gun in the right hand (a blow of the right hand then strikes with the gun).
CubeEvil4 Studio shows them and offers only the blows without a gun unless asked.

Game files never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re6_lmt as L6  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# the defaults of the combo: since 03.12.2026 (DevJunior: "que no haga animaciones que llevan armas") only blows with
# bare fists: a right, a left, a right, a kick (the Studio changes them); before 117, 013, 107, 017 (the gun's)
COMBO = ["re6_AcA_069", "re6_AcA_067", "re6_AcA_063", "re6_AcA_065"]
# the actions of pl0000AcA.lmt taken (the upper half's odd numbers; the melee ones of that file)
STAND = 54  # pl00.drs: Leon standing, hands down at the thighs
# Leon's empty-handed blows (DevJunior, 03.12.2026: "si vas a poner las animaciones Melee de Resident Evil 6 para
# Melee normal sean las que no lleven armas"; "se agacha cuando no debe"): out are 3 and 9 (low, crouched), 7, 15 and
# 55 (both hands together the whole blow: a long gun's), 59 and 61 (a leap down onto one lying)
NOT_EMPTY_HANDED = {3, 7, 9, 15, 55, 59, 61}
RE6_NUMBERS = [n for n in list(range(1, 30, 2)) + list(range(55, 90, 2)) + [93] + list(range(107, 122, 2))
               if n not in NOT_EMPTY_HANDED]
# the hands (HANDS): bit 0 a right fist, bit 1 a left fist, bit 2 the gun in the right hand
RIGHT_FIST, LEFT_FIST, GUN_RIGHT = 1, 2, 4
RIGHT_FINGERS, LEFT_FINGERS = (27, 30, 34, 37), (43, 46, 50, 53)  # re6_lmt.NAMES: the index, middle, ring, little
STRIKERS = (10, 16, 20, 24)
CANCEL_AFTER = 6   # game frames after the hit from which another key may cut a strike short
SKIP_START = 3     # frames at the start never taken for the hit
MAX_BYTES = 0x200000  # runtime/fists.cpp kMaxBytes


def strike_of(fit):
    """The striking part (the fastest hand or foot against the root), its fastest frame, the root's travel forward"""
    best = None
    rows = fit.rows
    for part in STRIKERS:
        pts = [r[2].get(part) for r in rows]
        if any(p is None for p in pts):
            continue
        pts = np.array(pts)
        sp = np.linalg.norm(np.diff(pts, axis=0), axis=1)
        sp[:SKIP_START] = 0.0  # the clip's first frames: the blend from the stance before, no blow
        i = int(np.argmax(sp))
        if best is None or sp[i] > best[1]:
            best = (part, float(sp[i]), i + 1)
    track = fit.track(fit.scale)
    return best[0], best[2], float(track[-1][2])


def hands_of(motions, lo, up):
    """HANDS of the action (its lower and upper halves' finger keys)"""
    keyed = set()
    for i in (lo, up):
        if i is not None:
            keyed |= {t.bone for t in motions[i]["tracks"] if t.usage == 0}
    out = (RIGHT_FIST if keyed & set(RIGHT_FINGERS) else 0) | (LEFT_FIST if keyed & set(LEFT_FINGERS) else 0)
    return out if out & RIGHT_FIST else out | GUN_RIGHT


def straight_stand(model, stand):
    """`stand` with both wrists unbent: each hand turned the least way that puts the forearm where the bind pose has it
    in the hand's own frame (Leon's fingers point along the forearm there), the palm otherwise as in `stand`"""
    par = [p.parent for p in model.parts]
    brot, bpos = P.fk(model, ({}, np.zeros(3)))
    srot, spos = P.fk(model, (stand, np.zeros(3)))
    out = dict(stand)
    for hand, fore in ((10, 8), (16, 14)):
        vb = brot[hand].T @ (bpos[hand] - bpos[fore])
        ds = spos[hand] - spos[fore]
        h = P.rotation_between(srot[hand] @ (vb / np.linalg.norm(vb)), ds / np.linalg.norm(ds)) @ srot[hand]
        out[hand] = srot[par[hand]].T @ h
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (em/pl00.drs[:0])")
    ap.add_argument("--re6", required=True, help="Resident Evil 6's PlayerBase.arc (Leon's motions)")
    ap.add_argument("--re6-model", nargs="*", default=[], help="uPl00LeonUsa.arc and the hands' arcs (the skeleton)")
    ap.add_argument("--re6-numbers", help="comma separated upper-half motion numbers (default: RE6_NUMBERS)")
    ap.add_argument("--stand", type=int, default=STAND,
                    help="the motion of Leon's archive whose first frame gives the hands' way (Fit.natural_hands)")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args(argv)

    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    stand = straight_stand(model, P.game_stand(model, U.Archive(Path(path).read_bytes(), ">").entry(a.stand)))
    todo = []
    arc = L6.read_arc(Path(a.re6).read_bytes())
    motions = L6.read_lmt(L6.arc_file(arc, "soft/chara/pl/pl0000/motsoft/pl0000AcA", L6.TYPE_LMT))
    mods = []
    for p in a.re6_model:
        m_arc = L6.read_arc(Path(p).read_bytes())
        mods += [raw for _n, items in sorted(m_arc.items()) for th, raw in items if th == L6.TYPE_MOD]
    skeleton = L6.Skeleton(*mods)
    numbers = [int(x) for x in a.re6_numbers.split(",")] if a.re6_numbers else RE6_NUMBERS
    taken = set()
    for n in numbers:
        lo = n - 1 if n % 2 else n
        if lo not in motions or lo in taken:
            if a.re6_numbers:
                print("fists: RE6 motion %d is not in pl0000AcA, left out" % n)
            continue
        taken.add(lo)
        up = lo + 1 if lo + 1 in motions else None
        label = "re6_AcA_%03d" % n
        todo.append((label, label, L6.motion_of(motions, skeleton, lo, up, name=label), hands_of(motions, lo, up)))
    entries, rows, names = [b""], [], []
    slot_of = {}
    combo = list(COMBO)
    for k, name in enumerate(combo):
        slot_of[name] = k
    for label, key, an, hands in todo:
        m = an  # RE6's own skeleton with the RE names, 30 frames a second
        fit = P.Fit(m, model, "re6", 1.0, a.tolerance, m.frames)
        # (DevJunior, 03.12.2026: "the hands are a bit crooked and shapeless") Leon keeps his own fingers (map "re6")
        # and his hands stay in line with the forearms, the palms as in the game's stand
        fit.natural_hands(stand)
        data = fcv.serialise(fit.motion(fit.scale))
        mean, worst = fit.check(data)
        part, hit, travel = strike_of(fit)
        last = len(fit.frames) - 1
        cancel = min(last, hit + CANCEL_AFTER)
        entries.append(data)
        slot = slot_of.get(key, slot_of.get(label, 0xFF))
        rows.append(struct.pack(">BBHHHHH", slot, part, len(entries) - 1, last, hit, cancel,
                                max(0, min(65535, int(round(travel))))) + bytes([hands]) + b"\0" * 3)
        names.append(label.encode()[:31].ljust(32, b"\0"))
        print("fists %-14s %-5s part %2d, %3d frames, hit %3d, cancel %3d, %5.0f mm forward, %6d bytes; check "
              "%.1f/%.1f deg; %s" % (label, "slot %d" % slot if slot != 0xFF else "lib", part, last + 1, hit, cancel,
                                     travel, len(data), mean, worst,
                                     "the gun in the right hand" if hands & GUN_RIGHT else
                                     "both fists" if hands & LEFT_FIST else "a right fist"))
    table = b"FST1" + struct.pack(">I", len(rows)) + b"".join(r + n for r, n in zip(rows, names))
    entries[0] = table
    body = U.build_body(entries, [b"FST\x00"] + [b"FCV\x00"] * (len(entries) - 1))
    if len(rows) > 64:
        raise SystemExit("fists.dat: %d strikes, the game takes 64" % len(rows))
    if len(body) > MAX_BYTES:
        raise SystemExit("fists.dat: %d bytes, the game takes %d" % (len(body), MAX_BYTES))
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(body)
    print("%s: %d bytes, %d strikes" % (out, len(body), len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
