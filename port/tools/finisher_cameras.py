#!/usr/bin/env python3
"""The finishers' cameras of the PC mod "RE9 Melee - Hatchet - Finishers for Leon" (wish of DevJunior, 29.11.2026:
"can we have the finishers' cameras?", "yes, with the ones we have") as a pack's melee/fincam.dat.

The mod drives the 2023 game's camera with a track per pair (reframework/data/re9_melee/cam/<clip>.json, its
re9_pair_camera.lua): per frame of the pair at 60 fps the camera's place p (metres), its turn q (x, y, z, w) and its
field of view, in the frame of Leon's root on the pair's first frame (his place, his heading only), up to the track's
endFrame (or the pair's cancel frame, if earlier), 10 frames blended in and out of the game's camera. Eleven tracks,
for the mod's own pairs (finish.dat names): h4 (ch4000g1000), c2 (ch4000g1110), c3c-wp4101 / wp4100 / wp4102 /
wp4200 / wp4202 (1300 / 1320 / 1340 / 1400 / 1420), c4b2-wp4400 / wp4401 (1500 / 1520), c5b-wp4500 / wp4501 (1600).
The 2023 game's own finishers (the knife on a kneeling Ganado, on the floor, the stealth kills) take their cameras from
its chc0_cam_0th_com.mcamlist, which the mod does not carry: none for them.

Per game frame g (the pair's frame 2 g, as re9_finisher_pack builds the motions) the camera is written in the frame of
Leon's root on that frame (the root motion the game plays: Fit.track), so runtime/finisher_cam.cpp puts it at Leon's
place and heading each frame: the place in mm (the pair's world scale), the way it looks and its up (unit vectors) and
the vertical field of view in degrees (the track's is the horizontal one of a 16:9 picture: 65.8 is about 40 high, as
close as the game's own over-the-shoulder view).

    finisher_cameras.py MOD_DIR OUT/melee/fincam.dat --leon pl00.drs --ganado em10.drs:440

"FCM1", count; per camera 24 bytes: the finisher's name (16), game frames n, the last game frame the camera plays
(min(endFrame, cancel) / 2), the data's offset; data: n times 10 big-endian floats (place 3, look 3, up 3, fov).
The mod's files and the game's never go into the repository."""
import argparse
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import modelbin  # noqa: E402

# finish.dat name (or its group before "-") -> the mod's camera clip
CLIPS = {"h4": "ch4000g1000", "c2": "ch4000g1110",
         "c3c-wp4101": "ch4000g1300", "c3c-wp4100": "ch4000g1320", "c3c-wp4102": "ch4000g1340",
         "c3c-wp4200": "ch4000g1400", "c3c-wp4202": "ch4000g1420",
         "c4b2-wp4400": "ch4000g1500", "c4b2-wp4401": "ch4000g1520",
         "c5b-wp4500": "ch4000g1600", "c5b-wp4501": "ch4000g1600"}


def qrot(v, q):
    x, y, z, w = q
    vx, vy, vz = v
    tx, ty, tz = 2 * (y * vz - z * vy), 2 * (z * vx - x * vz), 2 * (x * vy - y * vx)
    return np.array([vx + w * tx + y * tz - z * ty, vy + w * ty + z * tx - x * tz, vz + w * tz + x * ty - y * tx])


def slerp(a, b, s):
    a, b = np.array(a, float), np.array(b, float)
    d = float(a @ b)
    if d < 0:
        b, d = -b, -d
    if d > 0.9995:
        r = a + (b - a) * s
    else:
        th = math.acos(d)
        r = (math.sin((1 - s) * th) * a + math.sin(s * th) * b) / math.sin(th)
    return r / np.linalg.norm(r)


def sample(frames, f):
    """The track at the pair's frame f (as the mod's sample: linear place and field of view, slerp of the turn)."""
    n = len(frames)
    x = max(0.0, min(n - 1.0, f))
    i = int(math.floor(x))
    s = x - i
    a, b = frames[i], frames[min(i + 1, n - 1)]
    p = np.array(a["p"]) + (np.array(b["p"]) - np.array(a["p"])) * s
    return p, slerp(a["q"], b["q"], s), a["fov"] + (b["fov"] - a["fov"]) * s


def scale_of(motion, model):
    src = RT.Source(motion)
    _r, bpos = src.pose(None)
    return model.parts[0].pos[1] / bpos[src.by_name["Hip"]][1]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("mod", help="the PC mod's folder (its natives and reframework)")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--ganado", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    mod = Path(a.mod)
    cams = mod / "reframework" / "data" / "re9_melee" / "cam"
    root = mod / "natives" / "stm"

    def model_of(spec):
        path, _, ent = spec.partition(":")
        return modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))

    leon, ganado = model_of(a.leon), model_of(a.ganado)
    recs, blobs = [], []
    fits = {}
    for f in P.finishers():
        clip = CLIPS.get(f["name"])
        if not clip:
            continue
        path = cams / (clip + ".json")
        if not path.is_file():
            print("%s: no camera %s in the mod" % (f["name"], path))
            continue
        track = json.loads(path.read_text())
        frames = track["frames"]
        if int(track.get("fps", 60)) != 60 or float(track.get("frameScale", 1)) != 1.0:
            raise SystemExit("%s: a track of %s fps, scale %s: not as the mod's 0.2.0" % (
                path, track.get("fps"), track.get("frameScale")))
        d = root / (f["dir"] if f["dir"].startswith("_") else "_re9_melee_proto/" + f["dir"])
        key = (str(d), f["leon"], f.get("leon_motion"), f["enemy"], f.get("enemy_motion"))
        if key not in fits:
            lm = P.find_motion(d / (f["leon"] + ".motlist.663"), f.get("leon_motion"))
            em = P.find_motion(d / (f["enemy"] + ".motlist.663"), f.get("enemy_motion"))
            lf = P.Fit(lm, leon, "leon", 2.0, a.tolerance, lm.frames, True)
            world = (lf.scale + scale_of(em, ganado)) / 2.0
            fits[key] = (lf.track(world), world)
        root_track, world = fits[key]
        end_pair = min(float(track.get("endFrame", len(frames) - 1)), float(f["frames"]["cancel"]))
        last = int(end_pair // 2)
        n = min(last + 1, len(root_track))
        data = []
        for g in range(n):
            p, q, fov = sample(frames, 2.0 * g)
            x, _y, z, turn = root_track[g]
            back = RT.rot_y(turn).T
            place = back @ (p * world - np.array([x, 0.0, z]))
            look = back @ qrot((0.0, 0.0, -1.0), q)
            up = back @ qrot((0.0, 1.0, 0.0), q)
            vfov = 2.0 * math.degrees(math.atan(math.tan(math.radians(fov) / 2.0) * 9.0 / 16.0))
            data += [*place, *look, *up, vfov]
        blob = struct.pack(">%df" % len(data), *data)
        recs.append((f["name"], n, min(last, n - 1), blob))
        p0 = np.array(data[0:3])
        print("%-12s %s: %d game frames (to %d), the camera on the first %.0f mm from Leon (%.0f, %.0f, %.0f), "
              "field of view %.1f deg high; world %.0f mm a metre" % (
                  f["name"], clip, n, min(last, n - 1), np.linalg.norm(p0), p0[0], p0[1], p0[2], data[9], world))
    if not recs:
        raise SystemExit("no camera")
    head = 8 + 24 * len(recs)
    out = bytearray(b"FCM1" + struct.pack(">I", len(recs)))
    at = head
    for name, n, last, blob in recs:
        out += name.encode()[:16].ljust(16, b"\0") + struct.pack(">HHI", n, last, at)
        at += len(blob)
    for rec in recs:
        out += rec[3]
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(bytes(out))
    print("%s: %d cameras, %d bytes" % (a.out, len(recs), len(out)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
