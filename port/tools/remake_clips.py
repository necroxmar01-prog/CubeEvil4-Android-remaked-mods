"""The remake branch's clips (DevJunior, 20.12.2026; port/docs/remake-leon-plan.md, step RL3): Leon's clips of the 2023
game taken as they are, no retargeting, for runtime/remake_leon.cpp, which plays them on the remake model's own
skeleton (leon/remake.dat). Every skin of the remake branch uses the same clips.

    remake_clips.py OUT/leon/clips.dat --general cha0_general.motlist.663

leon/clips.dat, little-endian:
    0   "RLC1", u32 version 1, u32 bones, u32 clips, u32 offset of the bones, u32 offset of the clips (32-aligned)
    bones (92 bytes each): char name[60], s32 parent, f32 rest translation[3], f32 rest rotation[4] (x, y, z, w)
    clips (64 bytes each): char name[44], u32 frames (30 a second), u32 loop (1), f32 speed (metres a second the root
        travels), u32 flags (0), u32 offset of its frames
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


def clip_frames(m, keep, loop):
    names = [b.name for b in m.bones]
    by = {}
    for key, tr in m.tracks.items():
        by[R.bone_name(m, key)] = tr
    last = int(m.frames) if not keep else min(int(m.frames), keep)
    out = []
    # 60 -> 30 a second; a loop without its last frame (the same as its first: it stood twice at the wrap)
    for f in range(0, last if loop else last + 1, 2):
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


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--general", required=True)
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
        clips.append((state, len(frames), loop, speed, frames))
        print("clip %-6s %-36s %4d frames, %.2f m/s" % (state, name, len(frames), speed))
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
    for k, (state, n, loop, speed, frames) in enumerate(clips):
        align()
        at = len(out)
        for row in frames:
            for q, t in row:
                out += struct.pack("<4h3f", *[max(-32767, min(32767, int(round(c * 32767)))) for c in q], *t)
        struct.pack_into("<44sIIfII", out, table + 64 * k, state.encode(), n, loop, speed, 0, at)
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(bytes(out))
    print("%s: %d bones, %d clips, %d bytes" % (a.out, len(skel), len(clips), len(out)))


if __name__ == "__main__":
    main()
