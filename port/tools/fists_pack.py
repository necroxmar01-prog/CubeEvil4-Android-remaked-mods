#!/usr/bin/env python3
"""Leon's melee with his fists and feet (wish of DevJunior, 02.12.2026: "mejorar el sistema melee para ya no usar el
cuchillo/hacha, diría que podemos hacerlo una opción", with the Resident Evil 6 animations ported to GTA San
Andreas): a mod pack's melee/fists.dat for runtime/fists.cpp, a library of strikes that CubeEvil4 Studio puts in
order and tunes (melee/fists.cfg, runtime/fists_cfg.h).

    fists_pack.py OUT/melee/fists.dat --leon pl00.drs --dff PED.dff --ped ped.ifp [--more DIR ...] [--tolerance T]

--ped: the pack's "Ped Animation/ped.ifp" (its FightA_1, _2, _3: the fist combo of RE6 the porter put on GTA's
melee, FightA_G: the stomp on a foe on the ground). --more: folders of single .ifp files (the pack's
"pl0000AcA/Normal": Leon's own kicks and punches of RE6), every animation in them goes into the library too.
--re6 / --re6-model (03.12.2026): Leon's own actions straight from Resident Evil 6 (DevJunior's copy: PlayerBase.arc,
its pl0000AcA.lmt; the skeleton from uPl00LeonUsa.arc and the hands' arcs; port/tools/re6_lmt.py, the knees bent to
the toes' keys as RE6 does), named re6_AcA_NNN after the upper half's motion (the numbers the GTA port used;
--re6-numbers others); they take the place of the GTA port's copies of the same actions.
--dff: a GTA SA ped's .dff for the skeleton (any ped rigged on GTA's own: the bones' offsets, which an .ifp does not
hold; port/tools/gta_ifp.py). Each animation is fitted to Leon's skeleton (re9_finisher_pack.Fit, map "gta": 30 game
frames a second, his fingers following GTA's finger chain), its root motion kept.

The archive (big-endian, a DAT of the game's form): entry 0 "FST1", u32 n, then n rows of 48 bytes: u8 its default
place in the combo (0..3, 0xFF the library's only), u8 the striking part (10 / 16 the right / left hand, 20 / 24 the
right / left foot: the fastest of them), u16 its entry, u16 its last frame, u16 the hit frame (where that part moves
fastest), u16 the frame from which another key may cut it short, u16 its travel forward in mm, 32 bytes its name;
entries 1.. the motions ("FCV").

Game files never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import math
import re
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import gta_ifp as G  # noqa: E402
import re6_lmt as L6  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

COMBO = ["FightA_1", "FightA_2", "FightA_3", "pl0000AcA_017"]  # the defaults: two punches, the hook, a kick
# the actions of pl0000AcA.lmt the GTA port took (its odd numbers: the upper half of each pair)
RE6_NUMBERS = list(range(1, 30, 2)) + list(range(55, 90, 2)) + list(range(107, 122, 2))
PED = [("FightA_1", "fist_1"), ("FightA_2", "fist_2"), ("FightA_3", "fist_3"), ("FightA_G", "stomp")]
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
        sp[:SKIP_START] = 0.0  # the clip's first frames: the GTA port's blend from its own stance, no blow
        i = int(np.argmax(sp))
        if best is None or sp[i] > best[1]:
            best = (part, float(sp[i]), i + 1)
    track = fit.track(fit.scale)
    return best[0], best[2], float(track[-1][2])


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out")
    ap.add_argument("--leon", required=True, help="Leon's archive (em/pl00.drs[:0])")
    ap.add_argument("--dff", required=False, help="a GTA SA ped .dff (the skeleton)")
    ap.add_argument("--ped", required=False, help="the pack's ped.ifp (FightA_*)")
    ap.add_argument("--more", action="append", default=[], help="a folder of single .ifp animations for the library")
    ap.add_argument("--re6", help="Resident Evil 6's PlayerBase.arc (Leon's motions)")
    ap.add_argument("--re6-model", nargs="*", default=[], help="uPl00LeonUsa.arc and the hands' arcs (the skeleton)")
    ap.add_argument("--re6-numbers", help="comma separated upper-half motion numbers (default: the GTA port's)")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args(argv)

    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    frames = G.read_dff_frames(Path(a.dff).read_bytes()) if a.dff else None
    todo = []
    ped = {an.name: an for an in G.read_ifp(Path(a.ped).read_bytes())} if a.ped else {}
    for key, label in PED:
        if key in ped and frames is not None:
            todo.append((label, key, ped[key]))
        elif a.ped:
            print("fists: %s is not in %s, left out" % (key, a.ped))
    for folder in a.more:
        for f in sorted(Path(folder).glob("*.ifp")):
            for an in G.read_ifp(f.read_bytes()):
                todo.append((re.sub(r"[^A-Za-z0-9_]+", "_", f.stem).strip("_")[:31], f.stem, an))
    if a.re6:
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
                print("fists: RE6 motion %d is not in pl0000AcA, left out" % n)
                continue
            taken.add(lo)
            up = lo + 1 if lo + 1 in motions else None
            label = "re6_AcA_%03d" % n
            todo.append((label, label, L6.motion_of(motions, skeleton, lo, up, name=label)))
    entries, rows, names = [b""], [], []
    slot_of = {}
    combo = list(COMBO)
    if any(label == "re6_AcA_017" for label, _k, _a in todo):
        combo[3] = "re6_AcA_017"  # the kick straight from RE6 (its knees as RE6 bends them)
    for k, name in enumerate(combo):
        slot_of[name] = k
    for label, key, an in todo:
        if label.startswith("re6_"):  # RE6's own skeleton and names, 30 frames a second
            m = an
            fit = P.Fit(m, model, "leon", 1.0, a.tolerance, m.frames)
        else:
            m = G.to_motion(an, frames)
            fit = P.Fit(m, model, "gta", 2.0, a.tolerance, m.frames)
        data = fcv.serialise(fit.motion(fit.scale))
        mean, worst = fit.check(data)
        part, hit, travel = strike_of(fit)
        last = len(fit.frames) - 1
        cancel = min(last, hit + CANCEL_AFTER)
        entries.append(data)
        slot = slot_of.get(key, slot_of.get(label, 0xFF))
        rows.append(struct.pack(">BBHHHHH", slot, part, len(entries) - 1, last, hit, cancel,
                                max(0, min(65535, int(round(travel))))) + b"\0" * 4)
        names.append(label.encode()[:31].ljust(32, b"\0"))
        print("fists %-14s %-5s part %2d, %3d frames, hit %3d, cancel %3d, %5.0f mm forward, %6d bytes; check "
              "%.1f/%.1f deg" % (label, "slot %d" % slot if slot != 0xFF else "lib", part, last + 1, hit, cancel,
                                 travel, len(data), mean, worst))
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
