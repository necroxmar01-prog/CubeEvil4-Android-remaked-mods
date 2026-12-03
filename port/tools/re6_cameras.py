#!/usr/bin/env python3
"""Leon's own action cameras of Resident Evil 6 for his fists and feet (wish of DevJunior, 03.12.2026: "las cámaras
dramáticas que no sean de Resident Evil 4 o 6 quitarlas, tenemos que usar esas para que queden bien algunas acciones")
as a pack's melee/fincam.dat, the format runtime/finisher_cam.cpp plays (finisher_cameras.py writes the same).

    re6_cameras.py OUT/melee/fincam.dat --re6 PlayerBase.arc --re6-model uPl00LeonUsa.arc \
        uPl00HandRightLeonUsa.arc uPl00HandLeftLeonUsa.arc --leon pl00.drs --fists OUT/melee/fists.dat

RE6 keeps a camera per action of Leon's in PlayerBase.arc (data/chara/pl/pl0000/cam/pl0000AcA<NNN>_00/pl0000AcA<NNN>_00, type
0x39C52040, "LCM"): the action's lower half's number NNN (even; the strike re6_AcA_<NNN+1> of fists_pack.py), one
frame per frame of the motion (30 a second). Its layout (decoded 03.12.2026): "LCM\\0", u16 4, u16 0x100, u32 the
motion's offset o; at o + 0x10 u32 frames, at o + 0x18 f32 the picture's aspect (16:9), at o + 0x1C three tracks
of the LMT's form (36 bytes each, re6_lmt.Track: the eye's place, the place it looks at, both in cm, and its turn, a
quaternion whose -z is the way it looks and y its up, with roll), then the field of view: u32 4, u32 the keys'
bytes, f32 range, f32 minimum, u32 offset; keys u16 q, u16 frames, degrees = minimum + range q / 65535 (vertical).

The places are already in the frame of Leon's root on that frame (his place and heading: the cameras follow his
travel and his turns; tested 03.12.2026 against the 26 action cameras whose motions are in pl0000AcA: so Leon stays
near the picture's middle, in the start's frame he leaves it by up to 96 degrees), the frame finisher_cam.cpp puts a
track in (Leon's place and heading each game frame); only scaled as the strike is (re9_finisher_pack.Fit, map
"re6", about 10.3 game units a cm). The camera plays up to the strike's end (its cancel frame and
fists_cfg.h kSettle; runtime/fists.cpp says the end the pack's fists.cfg gives).

"FCM1", count; per camera 24 bytes: the name (16), frames n, the last frame it plays, the data's offset; data: n times
10 big-endian floats (place 3 in mm, look 3, up 3, the vertical field of view in degrees).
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
from tools.motion import modelbin  # noqa: E402

TYPE_LCM = 0x39C52040
CAM_DIR = "data/chara/pl/pl0000/cam/"
SETTLE = 14       # runtime/fists_cfg.h kSettle
MAX_CAMS = 32     # runtime/finisher_cam.cpp kMaxCams
MAX_BYTES = 0x40000


def _qmat(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _frames(keys, n):
    """One value a frame of an LMT track's keys (duration, value): linear between keys"""
    out = []
    for i, (d, v) in enumerate(keys):
        nxt = keys[i + 1][1] if i + 1 < len(keys) else v
        d = max(int(d), 1)
        for s in range(d):
            t = s / d
            out.append(tuple(a + (b - a) * t for a, b in zip(v, nxt)))
    while len(out) < n:
        out.append(out[-1])
    return out[:n]


def read_lcm(b):
    """An LCM: dict(frames, aspect, eye, target, turn, fov) with one value a frame"""
    if b[:4] != b"LCM\0":
        raise ValueError("not an LCM")
    o = struct.unpack_from("<I", b, 8)[0]
    frames = struct.unpack_from("<I", b, o + 0x10)[0]
    aspect = struct.unpack_from("<f", b, o + 0x18)[0]
    tracks = []
    for k in range(3):
        r = b[o + 0x1C + 36 * k: o + 0x1C + 36 * (k + 1)]
        t = L6.Track()
        t.type, t.usage, t.joint, t.bone = r[0], r[1], r[2], r[3]
        t.weight, t.size, t.offset = struct.unpack("<fII", r[4:16])
        t.ref = struct.unpack("<4f", r[16:32])
        t.extremes = struct.unpack("<I", r[32:36])[0]
        t.keys = L6.keys(t, b)
        if not t.keys:
            t.keys = [(1, tuple(t.ref))]
        tracks.append(t)
    kind, size, rng, low, at = struct.unpack_from("<IIffI", b, o + 0x1C + 108)
    if kind != 4 or at + size > len(b):
        raise ValueError("an LCM's field of view of another form (%d, %d bytes at %d)" % (kind, size, at))
    fov_keys = [(d, (low + rng * q / 65535.0,)) for q, d in
                (struct.unpack_from("<HH", b, at + 4 * i) for i in range(size // 4))]
    return dict(frames=frames, aspect=aspect, eye=_frames(tracks[0].keys, frames),
                target=_frames(tracks[1].keys, frames), turn=_frames(tracks[2].keys, frames),
                fov=[v[0] for v in _frames(fov_keys, frames)])


def strikes_of(fists):
    """{name: (last, hit, cancel)} of a fists.dat (fists_pack.py's FST1)"""
    count = struct.unpack_from(">I", fists, 0)[0]
    at = struct.unpack_from(">I", fists, 16)[0]
    end = struct.unpack_from(">I", fists, 20)[0] if count > 1 else len(fists)
    head = fists[at:end]
    if head[:4] != b"FST1":
        raise SystemExit("fists.dat: no FST1 table")
    n = struct.unpack_from(">I", head, 4)[0]
    out = {}
    for i in range(n):
        r = head[8 + 48 * i: 8 + 48 * (i + 1)]
        _slot, _part, _entry, last, hit, cancel, _travel = struct.unpack(">BBHHHHH", r[:12])
        out[r[16:48].split(b"\0")[0].decode()] = (last, hit, cancel)
    return out


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out")
    ap.add_argument("--re6", required=True, help="Resident Evil 6's PlayerBase.arc (Leon's motions and cameras)")
    ap.add_argument("--re6-model", nargs="*", default=[], help="uPl00LeonUsa.arc and the hands' arcs (the skeleton)")
    ap.add_argument("--leon", required=True, help="Leon's archive (em/pl00.drs[:0]), for the strikes' scale")
    ap.add_argument("--fists", required=True, help="the pack's melee/fists.dat: the strikes that get a camera")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args(argv)

    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    arc = L6.read_arc(Path(a.re6).read_bytes())
    motions = L6.read_lmt(L6.arc_file(arc, "soft/chara/pl/pl0000/motsoft/pl0000AcA", L6.TYPE_LMT))
    mods = []
    for p in a.re6_model:
        m_arc = L6.read_arc(Path(p).read_bytes())
        mods += [raw for _n, items in sorted(m_arc.items()) for th, raw in items if th == L6.TYPE_MOD]
    skeleton = L6.Skeleton(*mods)
    strikes = strikes_of(Path(a.fists).read_bytes())

    recs = []
    for name, (last, _hit, cancel) in sorted(strikes.items()):
        if not name.startswith("re6_AcA_"):
            continue
        n = int(name[8:])
        lo = n - 1 if n % 2 else n
        try:
            cam = read_lcm(L6.arc_file(arc, CAM_DIR + "pl0000AcA%03d_00/pl0000AcA%03d_00" % (lo, lo), TYPE_LCM))
        except KeyError:
            continue
        up = lo + 1 if lo + 1 in motions else None
        m = L6.motion_of(motions, skeleton, lo, up, name=name)
        fit = P.Fit(m, model, "re6", 1.0, a.tolerance, m.frames)
        frames = min(cam["frames"], len(fit.frames))
        end = min(frames - 1, cancel + SETTLE, last)
        data = []
        for f in range(frames):
            # already in the frame of Leon's root on this frame: only the strike's scale
            eye = np.array(cam["eye"][f][:3]) * fit.scale
            target = np.array(cam["target"][f][:3]) * fit.scale
            r = _qmat(cam["turn"][f][:4])
            look = target - eye
            look /= max(np.linalg.norm(look), 1e-6)
            data += [*eye, *look, *r[:, 1], cam["fov"][f]]
        recs.append((name, frames, end, struct.pack(">%df" % len(data), *data)))
        print("%-12s camera pl0000AcA%03d_00: %d frames (to %d), first %.0f mm from Leon (%.0f, %.0f, %.0f), "
              "field of view %.1f..%.1f deg" % (name, lo, frames, end, np.linalg.norm(data[0:3]), data[0], data[1],
                                               data[2], min(cam["fov"]), max(cam["fov"])))
    if not recs:
        raise SystemExit("no strike of fists.dat has an RE6 camera")
    if len(recs) > MAX_CAMS:
        raise SystemExit("%d cameras: the game takes %d" % (len(recs), MAX_CAMS))
    out = bytearray(b"FCM1" + struct.pack(">I", len(recs)))
    at = 8 + 24 * len(recs)
    for name, n, last, blob in recs:
        out += name.encode()[:16].ljust(16, b"\0") + struct.pack(">HHI", n, last, at)
        at += len(blob)
    for rec in recs:
        out += rec[3]
    if len(out) > MAX_BYTES:
        raise SystemExit("%d bytes: the game reads %d" % (len(out), MAX_BYTES))
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(bytes(out))
    print("%s: %d cameras, %d bytes" % (a.out, len(recs), len(out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
