"""The remake branch's clips (DevJunior, 20.12.2026; port/docs/remake-leon-plan.md, step RL3): Leon's clips of the 2023
game taken as they are, no retargeting, for runtime/remake_leon.cpp, which plays them on the remake model's own
skeleton (leon/remake.dat). Every skin of the remake branch uses the same clips.

    remake_clips.py OUT/leon/clips.dat --general cha0_general.motlist.663

leon/clips.dat, little-endian:
    0   "RLC1", u32 version 1, u32 bones, u32 clips, u32 offset of the bones, u32 offset of the clips (32-aligned)
    bones (92 bytes each): char name[60], s32 parent, f32 rest translation[3], f32 rest rotation[4] (x, y, z, w)
    clips (64 bytes each): char name[44], u32 frames (30 a second), u32 loop (1), f32 speed (metres a second the root
        travels), u32 offset of its feet (0 none), u32 offset of its frames
    a clip's feet (DevJunior 20.12.2026: "los sonidos de los pasos no van al ritmo de los pies"): per frame f32, the left
        foot ahead of the right along the clip's forward, as a share of its largest (-1..1); runtime/remake_leon.cpp
        keeps the clip in step with the game's Leon's feet (his footsteps' sounds come from his own motion)
    a clip's frames: per frame per bone s16 rotation[4] (x, y, z, w times 32767), f32 translation[3] (metres, the
        bone's local, the root's as the clip has it: the runtime takes the travel out)
"""

import argparse
import math
import struct
import sys
from pathlib import Path

sys.path[:0] = [str(Path(__file__).resolve().parent)]
import re_motlist as R  # noqa: E402

# (the game's state, the clip, frames of 60 kept (0: all), loop)
CLIPS = [
    ("stand", "cha0_general_0160_stand_loop", 0, 1),  # whole (DevJunior 20.12.2026: cut at 600 it jumped)
    ("walk", "cha0_general_0403_walk_F_loop", 0, 1),
    ("jog", "cha0_general_0520_jog_loop_VerA", 0, 1),
    ("dash", "cha0_general_0720_dash_loop", 0, 1),
]


def clip_frames(m, keep, loop, at=None):
    names = [b.name for b in m.bones]
    by = {}
    for key, tr in m.tracks.items():
        by[R.bone_name(m, key)] = tr
    last = int(m.frames) if not keep else min(int(m.frames), keep)
    out = []
    # 60 -> 30 a second; a loop without its last frame (the same as its first: it stood twice at the wrap)
    for f in (at if at is not None else range(0, last if loop else last + 1, 2)):
        row = []
        for i, b in enumerate(m.bones):
            tr = by.get(b.name, {})
            q = tr[R.ROTATION].sample(f) if R.ROTATION in tr else b.quat
            t = tr[R.TRANSLATION].sample(f) if R.TRANSLATION in tr else b.trans
            n = math.sqrt(sum(c * c for c in q)) or 1.0
            row.append((tuple(c / n for c in q), tuple(t)))
        out.append(row)
    # the root's travel: metres a second
    r0 = out[0][0][1]
    r1 = out[-1][0][1]
    secs = max(1e-3, (len(out) - 1) / 30.0)  # the root's travel to the last frame kept
    speed = math.hypot(r1[0] - r0[0], r1[2] - r0[2]) / secs
    return names, out, speed


def feet(m, frames):
    """per frame: (L_Foot - R_Foot).z in the clip's root space, divided by its largest"""
    names = [b.name for b in m.bones]
    par = [b.parent for b in m.bones]
    li, ri = names.index("L_Foot"), names.index("R_Foot")

    def rot(q, v):
        x, y, z, w = q
        # v + 2 w (q x v) + 2 q x (q x v)
        cx = y * v[2] - z * v[1]
        cy = z * v[0] - x * v[2]
        cz = x * v[1] - y * v[0]
        cx2 = y * cz - z * cy
        cy2 = z * cx - x * cz
        cz2 = x * cy - y * cx
        return (v[0] + 2 * (w * cx + cx2), v[1] + 2 * (w * cy + cy2), v[2] + 2 * (w * cz + cz2))

    def qmul(a, b):
        ax, ay, az, aw = a
        bx, by, bz, bw = b
        return (aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
                aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz)

    out = []
    for row in frames:
        wq, wp = [None] * len(row), [None] * len(row)
        for i, (q, t) in enumerate(row):
            if par[i] < 0 or i == 0:
                wq[i], wp[i] = (0.0, 0.0, 0.0, 1.0), (0.0, 0.0, 0.0)  # the root left out, as the runtime does
            else:
                pq, pp = wq[par[i]], wp[par[i]]
                r = rot(pq, t)
                wq[i], wp[i] = qmul(pq, q), (pp[0] + r[0], pp[1] + r[1], pp[2] + r[2])
        out.append(wp[li][2] - wp[ri][2])
    top = max(abs(x) for x in out) or 1.0
    return [x / top for x in out], top


def close_loop(frames):
    """As re_motion_retarget.close_loop does for move.dat's loops (DevJunior, video 129842, 21.12.2026: "al caminar
    tiene como un mini corte"): over the last third every bone's turn and place ease into the first frame's, so the
    clip's last frame is its first, as the game's Leon's"""
    import numpy as np
    from scipy.spatial.transform import Rotation
    n = len(frames)
    window = max(2, n // 3)
    first, last = frames[0], frames[-1]
    diff = [(Rotation.from_quat(a[0]) * Rotation.from_quat(b[0]).inv()).as_rotvec() for a, b in zip(first, last)]
    dpos = [np.array(a[1]) - np.array(b[1]) for a, b in zip(first, last)]
    out = []
    for i, row in enumerate(frames):
        t = (i - (n - 1 - window)) / float(window)
        if t <= 0.0:
            out.append(row)
            continue
        w = t * t * (3.0 - 2.0 * t)
        out.append([(tuple((Rotation.from_rotvec(diff[k] * w) * Rotation.from_quat(q)).as_quat()),
                     tuple(np.array(tr) + dpos[k] * w)) for k, (q, tr) in enumerate(row)])
    return out


# the game's Leon goes on from these transitions into that movement at its frame 0 (runtime/locomotion.cpp: the run
# turns 0x84/0x85 start from the run and go back to it; reports
# of 21.12.2026: "0x80 -> 0x02 at its frame 0.0")
NEXT = {0x80: 0x02, 0x81: 0x00, 0x82: 0x06, 0x83: 0x00, 0x84: 0x06, 0x85: 0x06, 0x86: 0x00, 0x87: 0x00,
        0x89: 0x88, 0x8A: 0x00, 0x8B: 0x88}


def ease_into(frames, target, share=0.4):
    """A transition's last share eased into the movement after it (DevJunior, 21.12.2026: "el corte se ve en un brazo y
    la cabeza, como si se ajustaran al poco tiempo de caminar": the walk start ends with the left upper arm 13-18
    degrees off the walk's at every frame): every bone's turn and place (the root's left alone) blend over the last
    share into the next movement's first frame, smoothstep"""
    import numpy as np
    from scipy.spatial.transform import Rotation
    n = len(frames)
    window = max(2, int(n * share))
    last = frames[-1]
    diff = [None] + [(Rotation.from_quat(a[0]) * Rotation.from_quat(b[0]).inv()).as_rotvec()
                     for a, b in zip(target[1:], last[1:])]
    dpos = [None] + [np.array(a[1]) - np.array(b[1]) for a, b in zip(target[1:], last[1:])]
    out = []
    for i, row in enumerate(frames):
        t = (i - (n - 1 - window)) / float(window)
        if t <= 0.0:
            out.append(row)
            continue
        w = t * t * (3.0 - 2.0 * t)
        out.append([row[0]] + [(tuple((Rotation.from_rotvec(diff[k] * w) * Rotation.from_quat(q)).as_quat()),
                                tuple(np.array(tr) + dpos[k] * w)) for k, (q, tr) in enumerate(row) if k > 0])
    return out


def mirror_clips(by):
    """The game's Leon's own movements of move.dat (re9_finisher_pack.py --move: MOVES and CLIPS), the same frames,
    named "mv" + their code in hex ("mv02" the walk, "mv80" its start): the Remake's Leon plays the one the game's Leon
    plays, at his frame (runtime/locomotion.cpp re4_move_now). Not loops: the game's frame wraps."""
    import numpy as np
    import re9_finisher_pack as P
    out = []
    for slot, name, lengths, _flags in P.MOVES:
        m = next(x for x in by.values() if x.name.endswith(name))
        first, length = P.find_loop(m, lengths)
        out.append(("mv%02x" % slot, m, list(np.arange(first, first + length + 1e-6, 2.0)), True))
    for code, name in P.CLIPS:
        m = next(x for x in by.values() if x.name.endswith(name))
        out.append(("mv%02x" % code, m, list(np.arange(0.0, m.frames + 1e-6, 2.0)), code in P.CLIP_LOOPS))
    return out


def add_grip(clips, skel, grip):
    """The fingers round a handgun (`grip`: cha0_wp4000h.motlist.663, its 0160_hold_loop, one pose) as the clip "grip"."""
    _v, gs = R.read_motlist(Path(grip))
    m = next(x for x in gs if x.name.endswith("0160_hold_loop"))
    names, frames, _speed = clip_frames(m, 0, 0, [0.0, 0.0])
    rows = []
    for row in frames:
        of = dict(zip(names, row))
        rows.append([of.get(b.name, (b.quat, b.trans)) for b in skel])
    missing = [b.name for b in skel if b.name[2:7] in ("Thumb", "Index", "Middl", "RingF", "Pinky") and b.name not in names]
    clips.append(("grip", 2, 0, 0.0, rows, [0.0, 0.0]))
    print("clip grip   %-36s fingers missing: %s" % (m.name, missing or "none"))


def write(path, skel, clips):
    out = bytearray(b"RLC1")
    out += struct.pack("<5I", 1, len(skel), len(clips), 0, 0)

    def align():
        while len(out) & 31:
            out.append(0)

    align()
    struct.pack_into("<I", out, 16, len(out))
    for b in skel:
        out += b.name.encode()[:59].ljust(60, b"\0")
        out += struct.pack("<i3f4f", b.parent, *b.trans, *b.quat)
    align()
    struct.pack_into("<I", out, 20, len(out))
    table = len(out)
    out += bytes(64 * len(clips))
    for k, (state, n, loop, speed, frames, sep) in enumerate(clips):
        align()
        at = len(out)
        for row in frames:
            for q, t in row:
                out += struct.pack("<4h3f", *[max(-32767, min(32767, int(round(c * 32767)))) for c in q], *t)
        align()
        fat = len(out)
        out += struct.pack("<%df" % n, *sep)
        struct.pack_into("<44sIIfII", out, table + 64 * k, state.encode(), n, loop, speed, fat, at)
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(bytes(out))
    print("%s: %d bones, %d clips, %d bytes" % (path, len(skel), len(clips), len(out)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--general", required=True)
    ap.add_argument("--grip", help="cha0_wp4000h.motlist.663: the fingers round a handgun (its 0160_hold_loop, one pose) "
                                   "as the clip \"grip\", which runtime/remake_leon.cpp lays on the hands at the gun")
    a = ap.parse_args()
    _v, ms = R.read_motlist(Path(a.general))
    by = {m.name: m for m in ms}
    skel = None
    clips = []
    for state, name, keep, loop in CLIPS:
        m = by.get(name)
        if m is None:
            raise SystemExit("%s: no clip %s" % (a.general, name))
        if skel is None:
            skel = m.bones
        if [b.name for b in m.bones] != [b.name for b in skel]:
            raise SystemExit("%s: another skeleton" % name)
        names, frames, speed = clip_frames(m, keep, loop)
        sep, top = feet(m, frames)
        clips.append((state, len(frames), loop, speed, frames, sep))
        print("clip %-6s %-36s %4d frames, %.2f m/s, stride %.2f m" % (state, name, len(frames), speed, top))
    mirrored = []
    for state, m, at, closed in mirror_clips(by):
        names, frames, speed = clip_frames(m, 0, 0, at)
        if closed:
            frames = close_loop(frames)
        mirrored.append((state, m, at, frames, speed))
    first = {int(st[2:], 16): fr[0] for st, _m, _at, fr, _sp in mirrored}
    for state, m, at, frames, speed in mirrored:
        nxt = NEXT.get(int(state[2:], 16))
        if nxt is not None and nxt in first:
            frames = ease_into(frames, first[nxt])
        sep, top = feet(m, frames)
        clips.append((state, len(frames), 0, speed, frames, sep))
        print("clip %-6s %-36s %4d frames from %.0f (the game's Leon's own)" % (state, m.name, len(frames), at[0]))
    if a.grip:
        add_grip(clips, skel, a.grip)
    write(a.out, skel, clips)


if __name__ == "__main__":
    main()
