#!/usr/bin/env python3
"""The hybrid rig of the Remake movement framework, step E1 (DevJunior, 19.12.2026: "quiero el sistema de movimiento
del remake"; his choices: a hybrid rig, Leon only, walking first): Leon's GameCube skeleton with the rest pose of the
2023 Resident Evil 4's animation skeleton (cha0, 59 bones, read from a motlist by re_motlist.py).

    remake_rig.py MOTLIST GC_ARCHIVE.drs [--json OUT.json] [--png OUT.png]

Every GameCube part keeps its number and parent (the game's code names parts by number: hands 10/16, head 4 ...);
only its rest position changes:
  - the parts the Remake has (MAP): the Remake bone's bind position (metres -> mm, the same axes: y up, +z forward,
    the character's right -x; both rest in a T pose);
  - part 0 stays where it is on the disc (the game's motions key its height: the hips of every GameCube motion are
    there); its children hang from it at the Remake's places, so the Remake's hip bone is part 17 (the pelvis);
  - the GameCube's helpers between two mapped parts (6/113 shoulder, 117 elbow, 9 forearm twist, 110 neck) on the
    same line at their old share of it (110 on the Remake's Neck_1);
  - every other part (face, hair and coat strands, pads) moves with its nearest mapped ancestor.
The Remake's Spine_1 has no part: Spine_2 hangs from Spine_0 (its turn is folded into theirs when a motion is made).
Game files never go into the repository; this tool only reads the paths given.
"""
import argparse
import json
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re_motlist as R  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import modelbin  # noqa: E402

FINGERS = ["Thumb", "IndexF", "MiddleF", "RingF", "PinkyF"]
MAP = {17: "Hip", 1: "Spine_0", 2: "Spine_2", 3: "Neck_0", 4: "Head", 110: "Neck_1",
       5: "R_Shoulder", 7: "R_UpperArm", 8: "R_Forearm", 10: "R_Hand",
       11: "L_Shoulder", 13: "L_UpperArm", 14: "L_Forearm", 16: "L_Hand",
       18: "R_Thigh", 19: "R_Shin", 20: "R_Foot", 21: "R_Toe",
       22: "L_Thigh", 23: "L_Shin", 24: "L_Foot", 25: "L_Toe"}
for side, base in (("R_", 34), ("L_", 49)):
    for f, name in enumerate(FINGERS):
        for k in range(3):
            MAP[base + 3 * f + k] = "%s%s%d" % (side, name, k + 1)
# helpers on the line between two mapped parts: part -> (from, to)
BETWEEN = {6: (5, 7), 113: (7, 7), 117: (8, 8), 9: (8, 10), 12: (11, 13), 114: (13, 13), 118: (14, 14), 15: (14, 16)}


def remake_bind(motlist):
    _v, mots = R.read_motlist(motlist)
    bones = mots[0].bones
    rot, pos = [None] * len(bones), [None] * len(bones)
    for i, b in enumerate(bones):
        q = b.quat
        x, y, z, w = q[0], q[1], q[2], q[3]
        lr = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                       [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                       [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
        lt = np.array(b.trans[:3], dtype=np.float64)
        if b.parent < 0:
            rot[i], pos[i] = lr, lt
        else:
            rot[i], pos[i] = rot[b.parent] @ lr, pos[b.parent] + rot[b.parent] @ lt
    return {b.name: pos[i] * 1000.0 for i, b in enumerate(bones)}


def rig(model, bind):
    old = {}
    for p in model.parts:
        old[p.no] = np.array(p.pos) + (old[p.parent] if p.parent >= 0 else 0)
    new = {0: old[0].copy()}
    for p, name in MAP.items():
        if p < model.n_parts and name in bind:
            new[p] = bind[name].copy()
    for p, (a, b) in BETWEEN.items():
        if p >= model.n_parts or a not in new or b not in new:
            continue
        if a == b:  # at the joint itself (the elbow and shoulder blends)
            new[p] = new[a].copy()
            continue
        la, lb = old[a], old[b]
        t = float(np.dot(old[p] - la, lb - la) / max(1e-9, np.dot(lb - la, lb - la)))
        new[p] = new[a] + (new[b] - new[a]) * t
    for p in model.parts:  # the rest with their nearest placed ancestor (parents come first)
        if p.no in new:
            continue
        a = p.parent
        while a >= 0 and a not in new:
            a = model.parts[a].parent
        new[p.no] = old[p.no] + (new[a] - old[a] if a >= 0 else 0)
    rel = {p.no: new[p.no] - (new[p.parent] if p.parent >= 0 else 0) for p in model.parts}
    return old, new, rel


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("motlist")
    ap.add_argument("archive")
    ap.add_argument("--entry", type=int, default=0)
    ap.add_argument("--json")
    ap.add_argument("--png")
    a = ap.parse_args()
    bind = remake_bind(a.motlist)
    model = modelbin.parse(U.Archive(Path(a.archive).read_bytes(), ">").entry(a.entry))
    model.check_tree()
    old, new, rel = rig(model, bind)
    moved = sorted(((float(np.linalg.norm(new[p] - old[p])), p) for p in new), reverse=True)
    print("parts %d, mapped %d; most moved: %s" % (model.n_parts, sum(1 for p in MAP if p < model.n_parts),
          ", ".join("%d %.0f mm" % (p, d) for d, p in moved[:8])))
    for p in (0, 17, 1, 2, 3, 4, 7, 8, 10, 18, 19, 20, 21):
        print("  %3d %-12s disc %s  rig %s" % (p, MAP.get(p, "(stays)"), np.round(old[p]).astype(int).tolist(),
              np.round(new[p]).astype(int).tolist()))
    if a.json:
        Path(a.json).write_text(json.dumps({"parts": {str(p): [round(float(x), 3) for x in rel[p]] for p in rel}}))
    if a.png:
        from PIL import Image, ImageDraw
        im = Image.new("RGB", (900, 600), (30, 30, 40))
        g = ImageDraw.Draw(im)
        for off, ax in ((0, 0), (450, 2)):  # front (x, y) and side (z, y)
            for pts, col in ((old, (120, 120, 120)), (new, (80, 220, 120))):
                for p in model.parts:
                    if p.parent < 0 or p.no > 63 and p.no not in (110, 113, 114, 117, 118):
                        continue
                    s = 0.3
                    A, B = pts[p.parent], pts[p.no]
                    g.line([(off + 225 + A[ax] * s * (1 if ax == 0 else 1), 580 - A[1] * s),
                            (off + 225 + B[ax] * s, 580 - B[1] * s)], fill=col, width=2)
        g.text((10, 10), "grey: disc   green: hybrid rig (Remake rest)   left: front, right: side", fill=(255, 255, 255))
        im.save(a.png)


if __name__ == "__main__":
    main()
