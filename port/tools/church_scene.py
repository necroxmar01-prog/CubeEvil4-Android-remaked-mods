#!/usr/bin/env python3
"""The church's two cutscenes (room r117) with truer motions: Leon finds Ashley (r117s00.evd), Saddler (r117s10.evd). What was
false on the disc and what it is now stands beside each cut (DevJunior, 26.12.2026); the tools: scene_polish.py.

usage: church_scene.py DIR OUT_DIR    (DIR: r117s00.evd, r117s10.evd and pl000a.bin, entry 0 of em/pl00.drs, Leon's bones)
Disc files never go into the repository."""
import sys
from pathlib import Path

import numpy as np
from scipy.interpolate import PchipInterpolator

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from scene_polish import Actor, Scene, axis, ease, edit_curve, modelbin, share, smooth, window  # noqa: E402

LEON, ASHLEY = "pl0000", "pl0100"
LEFT_FINGERS = range(49, 64)


def fingers(actor, side, pose, weight):
    """The hand's fingers towards `pose` ({part: turn}, of the left hand; mirrored for the right)."""
    for p, r in pose.items():
        q, t = (p, r) if side == "L" else (p - 15, np.diag([-1.0, 1, 1]) @ r @ np.diag([-1.0, 1, 1]))
        for f in range(actor.n):
            if weight[f] > 0:
                m = actor.L[f, q]
                actor.L[f, q] = m @ share(m.T @ t, weight[f])
    actor.solve()


def grip(actor, side, a, b, elbow):
    """Where the hand (its wrist, its turn) is that holds the arm between a and b, come from `elbow`: the palm on the arm,
    the fingers round it, the thumb towards a."""
    u = (b - a) / np.linalg.norm(b - a)
    c = a + (b - a) * 0.62
    e = c - elbow
    e -= u * (e @ u)
    e /= np.linalg.norm(e)
    z = -u if side == "L" else u
    t = np.cross(z, e)
    x, y = (e + t) / 2 ** 0.5, (t - e) / 2 ** 0.5
    return c - x * 72.0 + y * 46.0, np.column_stack([x, y, z] if side == "L" else [-x, y, -z])


def flat_hand(side, way):
    """A hand flat on the floor, the fingers along `way`."""
    x = np.array([way[0], 0.0, way[2]])
    x /= np.linalg.norm(x)
    x = x if side == "L" else -x
    return np.column_stack([x, [0.0, 1, 0], np.cross(x, [0.0, 1, 0])])


def finds_her(src, out):
    s = Scene(src / "r117s00.evd")
    leon, ashley = s.model("em/pl00/pl000a.bin") if "em/pl00/pl000a.bin" in s.files else None, s.model(
        "event/model/ev0100/ev0100.bin")
    if leon is None:  # his body is not in the file: the event takes the one of his archive, the same bones
        leon = LEON_BODY
    A = {(c, m): Actor(s, c, m, leon if m == LEON else ashley) for c, m in s.mot if m in (LEON, ASHLEY)}

    # cut 4, she falls back: she hung in a squat over nothing for most of a second, then sank. Now she drops, lands, the
    # upper body goes on and comes back; one hand catches her on the floor, the other keeps him off and shakes
    a = A[4, ASHLEY]
    was = a.X[:, 4].copy()
    f = np.arange(a.n, dtype=float)
    when = PchipInterpolator([0, 20, 27, 33, 39, 46, 54, 87], [0, 20, 27.5, 40, 58, 71, 76, 87])(f)
    a.time(np.maximum.accumulate(smooth(when[:, None], 1.5)[:, 0]))
    land = 45.0
    d = f - land
    hit = smooth(np.where(d > 0, np.exp(-np.maximum(d, 0) / 8.0) * np.sin(np.maximum(d, 0) / 8.0 * 2.0), 0.0)[:, None], 2)[:, 0]
    drop = 22.0 * ease((f - 26) / 22.0)  # her seat hung 2 cm over the floor
    for i in range(a.n):
        a.hip[i, 1] -= drop[i]
    a.solve()
    feet = {k: (a.X[:, p].copy() + np.c_[0 * drop, drop, 0 * drop], a.R[:, p].copy()) for k, p in (("R", 20), ("L", 24))}
    for i in range(a.n):
        for k in "RL":
            a.foot(i, k, feet[k][0][i], feet[k][1][i])
        r = a.R[i, 2][:, 0].copy()
        a.turn(i, 2, axis(r, 0.16 * hit[i]))
        a.turn(i, 4, axis(r, 0.20 * hit[max(0, i - 2)]))
        a.chain(i, 2)
    a.plant(floor=4229.0)
    floor = 4222.0
    # her right hand: beside and a little behind her, before she sits, and it stays there
    sh, way = a.X[60, 7].copy(), a.X[60, 10] - a.X[60, 7]
    way[1] = 0
    way /= np.linalg.norm(way)
    spot = sh + way * 262.0
    spot[1] = floor
    w = window(a.n, 25, 46, 200, 201)
    a.reach("R", np.repeat(spot[None], a.n, 0), np.repeat(flat_hand("R", way)[None], a.n, 0), w)
    a.breathe(0.95, 1.9, 4, weight=ease((f - 46) / 14.0), head=1.2)
    k = ease((f - 48) / 10.0)
    shake = np.c_[np.sin(f * 2.1), np.sin(f * 2.63 + 1), np.sin(f * 1.87 + 2)] * 3.2 * k[:, None]
    a.reach("L", a.X[:, 16] + shake, None, (k > 0) * 1.0, 0.0)
    # the camera goes down with her
    lower = smooth(a.X[:, 4] - was, 4)
    lower[:, [0, 2]] *= 0.5
    cam = edit_curve(s.get(s.cam[4]), 1, lower * 0.85, 1.0)
    up = np.zeros((a.n, 3))   # and looks over her knee, which hid her mouth
    up[:, 1] = 130.0 * ease((f - 30) / 18.0)
    s.new[s.cam[4]] = edit_curve(cam, 0, up, 1.0)

    # cut 7, he helps her up: his left hand hung in the air beside her arm. Now it takes the arm, holds it until she
    # stands and lets go; the hold is the one of the last cut of the second scene
    l, a = A[7, LEON], A[7, ASHLEY]
    a.plant(floor=4227.0)
    l.plant(floor=4221.0)
    w = window(l.n, 60, 76, 112, 124)
    at, rot = np.zeros((l.n, 3)), np.zeros((l.n, 3, 3))
    for i in range(l.n):
        at[i], rot[i] = grip(l, "L", a.X[i, 7], a.X[i, 8], l.X[i, 14])
    lean = np.maximum(np.linalg.norm(at - l.X[:, 13], axis=1) - 0.97 * reach_of(l), 0) * w
    for i in range(l.n):
        if lean[i] > 0:
            to = at[i] - l.X[i, 13]
            r = np.cross(l.X[i, 13] - l.X[i, 0], to)
            l.turn(i, 1, axis(r, min(lean[i] / 420.0, 0.30)))
            l.chain(i, 1)
    l.reach("L", at, rot, w, 0.35)
    fingers(l, "L", GRIP, w)
    l.breathe(3.1, 0.8, 7, head=1.0, sway=0.0)
    a.breathe(1.5, 1.4, 8, head=1.0, hold=("R", "L"))
    follow(l, a, w)

    for (c, m), k in A.items():
        if (c, m) in ((4, ASHLEY), (7, LEON), (7, ASHLEY)):
            continue
        k.plant(floor={LEON: 4221.0, ASHLEY: 4227.0}[m])
        if c in (1, 2, 3):   # quick ones: only the feet
            continue
        if c in (5, 6) and m == ASHLEY:   # frightened, on the floor
            k.breathe(1.15, 1.6, c, head=1.0)
        elif m == LEON:
            k.breathe(3.0 if c else 2.4, 1.0, c, head=1.2)
        else:
            k.breathe(0.95, 1.3, c)
    for k in A.values():
        k.save()
    return s, A


def reach_of(l):
    return sum(np.linalg.norm(l.l_pos[p]) for p in (14, 15, 16))


def follow(l, a, w):
    """After both breathe: his hand again on her arm."""
    at, rot = np.zeros((l.n, 3)), np.zeros((l.n, 3, 3))
    for i in range(l.n):
        at[i], rot[i] = grip(l, "L", a.X[i, 7], a.X[i, 8], l.X[i, 14])
    l.reach("L", at, rot, w, 0.0)


def saddler(src, out):
    s = Scene(src / "r117s10.evd")
    ashley = s.model("event/model/ev0100/ev0100.bin")
    A = {(c, m): Actor(s, c, m, LEON_BODY if m == LEON else ashley) for c, m in s.mot if m in (LEON, ASHLEY)}
    quick = {0, 24, 25, 26, 28, 30, 31, 32, 33}   # running, jumping, rolling: as they are, only feet that slide
    stand = {1, 3, 5, 7, 11, 12, 14, 16, 18, 20, 21}
    for (c, m), k in A.items():
        if c in quick:
            if c in (0, 25, 26, 30):
                k.plant(speed=16.0, height=25.0, soft=3)
            continue
        if c in (8, 10):    # she sleeps on the table: only the breath
            k.breathe(4.2, 0.9, 3)
        elif c in stand:    # nearly statues for whole sentences: weight from foot to foot, breath, the head alive
            tight = m == ASHLEY
            k.breathe(1.9 if tight else 3.2, 1.7 if tight else 1.25, c * 2 + tight, sway=13.0 if tight else 16.0,
                      head=3.0 if tight else 2.4)
        else:               # after the fall: out of breath
            k.plant()
            k.breathe(1.25 if m == ASHLEY else 1.6, 2.0 if m == ASHLEY else 1.7, c * 2, head=1.4)
    for k in A.values():
        k.save()
    return s, A


GRIP, LEON_BODY = None, None


def main():
    global GRIP, LEON_BODY
    src, out = Path(sys.argv[1]), Path(sys.argv[2])
    second = Scene(src / "r117s10.evd")
    body = src / "pl000a.bin"
    LEON_BODY = modelbin.parse(body.read_bytes())
    last = Actor(second, 36, LEON, LEON_BODY)
    GRIP = {p: last.L[150, p].copy() for p in LEFT_FINGERS}
    out.mkdir(parents=True, exist_ok=True)
    for name, make in (("r117s00", finds_her), ("r117s10", saddler)):
        s, _a = make(src, out)
        n = s.write(out / (name + ".evd"))
        print("%s: %d bytes (%d on the disc)" % (name, n, len(s.d)))


if __name__ == "__main__":
    main()
