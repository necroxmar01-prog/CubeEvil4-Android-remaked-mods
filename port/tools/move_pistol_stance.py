#!/usr/bin/env python3
"""The handguns' classic stance on the walk and the jog only (move.dat 0xC9 / 0xCA; runtime/locomotion.cpp
gPistolCarry, pistolStance) spliced into an existing move.dat, the rest kept (DevJunior, 10.12.2026: "con las pistolas
quisiera que volviera la postura de las manos hacia arriba ... y solo al caminar y trotar").

  move_pistol_stance.py IN/move.dat OUT/move.dat cha0_general.motlist.663 WEAPONS_DIR wep01.drs pl00.drs

WEAPONS_DIR holds cha0_wp4000M.motlist.663 (re9_finisher_pack.py WEP_CARRY_PISTOL: its "0000_arm_1" held at frame 60,
PISTOL_STANCE; HOLD=frame overrides); wep01.drs (the disc's handgun) gives the right hand's grip (its level aim idle).
The walk and the jog are fitted again as in re9_finisher_pack.py moves() so the stance has the movement's frames (the
runtime plays it only when they match). Game files never go into the repository; this tool only reads and writes the
paths given.
"""
import os
import struct
import sys
from pathlib import Path
import numpy as np
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import re9_finisher_pack as P
R, U, fcv, Fit = P.R, P.U, P.fcv, P.Fit
src, out, general, weapons, wep01, leon = sys.argv[1:7]
model = P.modelbin.parse(U.Archive(Path(leon).read_bytes(), ">").entry(0)); model.check_tree()
_v, mots = R.read_motlist(Path(general))
_v, parms = R.read_motlist(P.motlist_in(weapons, P.WEP_CARRY_PISTOL))
arm = next(x for x in parms if x.name.endswith(P.PISTOL_STANCE[0]))
HOLD = float(os.environ.get("HOLD", P.PISTOL_STANCE[1]))
warc1 = U.Archive(Path(wep01).read_bytes(), ">")
g1 = warc1.entry(0x27 - 4)
gf1 = range(0, fcv.parse(g1).max_frame + 1, 4)
grip = P.grip_frame(model, g1, gf1)
raw = Path(src).read_bytes()
cnt = struct.unpack(">I", raw[:4])[0]
offs = [struct.unpack(">I", raw[16 + i * 4:20 + i * 4])[0] for i in range(cnt)] + [len(raw)]
entries = [raw[offs[i]:offs[i + 1]] for i in range(cnt)]
tab = entries[0]
n = struct.unpack(">I", tab[4:8])[0]
rows = [tab[8 + i * 12: 20 + i * 12] for i in range(n)]
stk = tab[8 + n * 12:]
assert stk[:4] == b"STK1"
steps, o = [], 4
for i in range(n):
    k = stk[o]; steps.append(stk[o:o + 1 + 2 * k]); o += 1 + 2 * k
new = []
for idx in (1, 2):  # MOVES: the walk, the jog
    slot, name, lengths, flags = P.MOVES[idx]
    m = next(x for x in mots if x.name.endswith(name))
    first, length = P.find_loop(m, lengths)
    fit = Fit(m, model, "leon", 2.0, 0.004, m.frames, True, frames=list(np.arange(first, first + length + 1e-6, 2.0)),
              loop=True)
    mine = fcv.serialise(fit.motion(fit.scale))
    row = next(r for r in rows if r[0] == slot)
    ent, last = struct.unpack(">H", row[2:4])[0], struct.unpack(">H", row[4:6])[0]
    print("movement %s: pack's %d frames, ours %d, same bytes %s" % (name, last, len(fit.frames) - 1,
                                                                     entries[ent][:len(mine)] == mine))
    pf = Fit(P.frozen(m, arm, HOLD), model, "leon", 2.0, 0.004, m.frames, True, frames=fit.frames,
             loop=True)
    pf.rows = P.grip_fix(pf.rows, model, grip)
    new.append((0xC8 + idx, fcv.serialise(pf.motion(pf.scale)), len(pf.frames) - 1))
for code, data, last in new:
    rows = [r for r in rows if r[0] != code]
for code, data, last in new:
    entries.append(data)
    rows.append(struct.pack(">BBHHHHH", code, 0, len(entries) - 1, last, 0xFFFF, 0xFFFF, 0))
    steps.append(b"\x00")
    print("handgun stance 0x%x: %d game frames, %d bytes" % (code, last + 1, len(data)))
# steps must follow the rows' order: old rows kept their order, new appended
entries[0] = b"MOV1" + struct.pack(">I", len(rows)) + b"".join(rows) + b"STK1" + b"".join(steps)
tags = [b"MOV\x00"] + [b"FCV\x00"] * (len(entries) - 1)
body = U.build_body(entries, tags)
assert len(body) <= 0x300000
Path(out).write_bytes(body)
print(out, len(body), "bytes,", len(rows), "rows")
