#!/usr/bin/env python3
"""Two repairs of a combat pack's archives (DevJunior, 22.12.2026, video 130309).

    rest_parts.py finish IN/finish.dat OUT/finish.dat     the Ganados' legs in the finishers and holds
    rest_parts.py melee IN/melee.dat OUT/melee.dat        the slash that is no kick

finish: the Ganados' halves made from the 2023 game and RE6 key no pelvis (part 17) and no twist bones (9, 15): a part without
keys keeps the turn the motion before left it (motion.cpp MotionMoveCore). Out of a motion of the game's own that has him lying
his legs hung off a pelvis turned a quarter round, the knees up at his shoulders. Every part of the body without keys gets its
rest turn, the hands and ankles their place on the bone.
melee: an entry left empty (at the next one's place) had become a copy of the next in repacking: the boxes' slash (entry 16) stood
in for nine more kicks on a stunned or kneeling Ganado, Leon with the gun in his hand slapping at him. They are empty again."""
import struct
import sys
from pathlib import Path

import numpy as np

import re9_finisher_pack as P
import re_motion_retarget as RT
from tools.motion import fcv

BODY = range(1, 26)
PLACE = {10: (-114, 0, 0), 16: (114, 0, 0), 20: (0, -440, 0), 24: (0, -440, 0)}


def entries(raw):
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    return [raw[at[i]:at[i + 1]] for i in range(n)], [
        raw[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i].rstrip(b"\0").decode() for i in range(n)]


def rested(data):
    m = fcv.parse(data)
    turned = {j.parts_no for j in m.joints if j.kind & 0x32 and j.kind not in (0x40,)}
    placed = {j.parts_no for j in m.joints if j.kind == 4}
    n = m.max_frame + 1
    new = []
    for p in BODY:
        if p not in turned:
            j = fcv.Joint(kind=2, channel=0, fcc_type=0, parts_no=p)
            j.axes = [RT.axis_keys(np.zeros(n), 0.01) for _ in range(3)]
            new.append(j)
    for p, at in PLACE.items():
        if p not in placed:
            j = fcv.Joint(kind=4, channel=0, fcc_type=0, parts_no=p)
            j.axes = [RT.axis_keys_pos(np.full(n, float(v)), 1.0) for v in at]
            new.append(j)
    if not new:
        return data, []
    root = [j for j in m.joints if j.kind in (1, 0x40)]
    m.joints = [j for j in m.joints if j.kind not in (1, 0x40)] + new + root
    m.layout = list(range(len(m.joints)))
    return fcv.serialise(m), [(j.kind, j.parts_no) for j in new]


def main():
    if len(sys.argv) != 4 or sys.argv[1] not in ("finish", "melee"):
        raise SystemExit(__doc__)
    raw = Path(sys.argv[2]).read_bytes()
    ents, tags = entries(raw)
    if sys.argv[1] == "melee":
        gone = [i for i in range(16) if ents[i] and ents[i] == ents[i + 1]]
        for i in gone:
            ents[i] = b""
        print("empty again: %s" % gone)
    else:
        done, what = set(), {}
        for i in range(struct.unpack_from(">I", ents[0], 4)[0]):
            r = ents[0][8 + 72 * i:80 + 72 * i]
            e = struct.unpack_from(">H", r, 10)[0]
            if e not in done:
                done.add(e)
                ents[e], new = rested(ents[e])
                what.setdefault(tuple(new), []).append(r[44:60].rstrip(b"\0").decode())
        for new, names in what.items():
            print("%s: %s" % (" ".join("%d/%d" % k for k in new) or "nothing", " ".join(names)))
    data = P.dat(list(zip(tags, ents)))
    Path(sys.argv[3]).write_bytes(data)
    print("%s: %d bytes (%d before)" % (sys.argv[3], len(data), len(raw)))


if __name__ == "__main__":
    main()
