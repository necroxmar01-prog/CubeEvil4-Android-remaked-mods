#!/usr/bin/env python3
"""More of the "RE6 Movement" mod's clips (re6_movement_pack.py) in the mods' archives (DevJunior, 22.12.2026: his list of
the dives in four directions, getting up also on the move, the tackle, the attack from behind, the grabs with their
escapes, two finishers and the knife's counter and finisher).

    re6_moves_pack.py --re6 .../re6_combat --leon pl00.drs --ganado em10.drs:440 --general cha0_general.motlist.663
                      [--fists IN OUT] [--ground IN OUT] [--finish IN OUT]

--fists: clips Leon plays alone, rows of fists.dat by name (the combo never draws them: no place, slot 0xFF):
  dv_f dv_b dv_l dv_r        the dives (runtime/dodge.cpp), with `_ar` for a long gun; hit: unhurt until, cancel: he lies
  gu_up                      up again on the spot
  gu_f gu_l gu_r gu_bl gu_br up on the move, ahead, to a side, turning back over the left / the right; `_ar` as well
  id_b id_c id_d             standing with empty hands he looks about (runtime/locomotion.cpp)
  la_aim                     --ground: on his back, the gun over his feet (runtime/lying.cpp), `_ar` for a long gun
  la_f la_b la_l la_r        ... pushing himself along the floor under it; `_ar` as well
  gr_l gr_r gr_b             rolling over the floor to a side, back; the sides with `_ar`
  mv_tackle, mv_back         runtime/fists.cpp: the tackle out of the run, the blow on one behind him
--finish: pairs in finish.dat (runtime/finisher.cpp); the bodies stand as the mod puts them (clips.json pair_yaw,
  pair_offset), the grabs' two bodies share one root there: the Ganado's is moved under his hips.
  r6-throw (0)   a standing Ganado worn down: grabbed and thrown          r6-counter (0)  RE6's knife counter
  r6-stab-dn/-up (2, 3) the knife's pursuit blow on one lying: the Ganado's side is that of ground-c / ground-e
  r6-back (4)    from behind: the knee in his back, down with him; in place of the remake's long stealth kills
  r6-hold-g / r6-esc-g (12, 13)  one on the floor pulls Leon down by the leg, Leon throws him off (patch 1003)
  r6-esc-f / -b (5, 6), r6-hold-f / -b (7, 11), r6-fail-f (10)  the grabs, their escapes, the front one's bad end
Mod and game files never go into the repository."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import re6_movement_pack as M  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import tidy_arms as A  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402


class Joined(M.Library):
    """Clips one after the other ("a>b"): b goes on from where a's root stands, blended over 8 frames."""

    def raw(self, name):
        if ">" not in name:
            return super().raw(name)
        first, _, then = name.rpartition(">")
        (ra, ha, qa), (rb, hb, qb) = self.raw(first), super().raw(then)
        end, y0 = ra[-1], ra[-1, 3]
        root = [[*(end[:3] + RT.rot_y(y0) @ (r[:3] - rb[0, :3])), y0 + r[3] - rb[0, 3]] for r in rb[1:]]
        ease = [min(1.0, i / 8.0) for i in range(1, len(rb))]
        rot = {}
        for k in qa:
            if k not in qb:
                continue
            rows = [qa[k]]
            for i, w in zip(range(1, len(rb)), ease):
                b = qb[k][i] * (1 if np.dot(qb[k][i], qa[k][-1]) >= 0 else -1)
                q = qa[k][-1] + (b - qa[k][-1]) * w
                rows.append((q / np.linalg.norm(q))[None])
            rot[k] = np.vstack(rows)
        hip = np.vstack([ha] + [(ha[-1] + (hb[i] - ha[-1]) * w)[None] for i, w in zip(range(1, len(rb)), ease)])
        return np.vstack([ra, root]), hip, rot


def solo(lib, model, clip, tol, under=None):
    m = lib.motion(clip, under=under)
    fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True)
    data = fcv.serialise(fit.motion(fit.scale))
    return fit, A.tidy_motion(model, data, tol)[0] or data


# (row, clip, unhurt until / hit, cancel: source frames at 60 a second)
DIVES = [("dv_f", "dive_forward", 40, 48), ("dv_b", "dive_back", 40, 46), ("dv_l", "dive_left", 40, 46),
         ("dv_r", "dive_right", 40, 46)]
UPS = [("gu_f", "get_up_move", 0, 44), ("gu_l", "get_up_move_left", 0, 44), ("gu_r", "get_up_move_right", 0, 44),
       ("gu_bl", "get_up_move_back_left", 0, 48), ("gu_br", "get_up_move_back_right", 0, 48)]
BLOWS = [("gu_up", "get_up", 0, 36), ("mv_tackle", "melee_tackle", 28, 54), ("mv_back", "melee_male_back_atk", 32, 62),
         ("id_b", "idle_b", 0, 180), ("id_c", "idle_c", 0, 180), ("id_d", "idle_d", 0, 180)]


# --quick: the quick shot (runtime/quick_shot.cpp; DevJunior, 28.12.2026: "la mecánica de disparo rápido del 6"): ahead and turning
# to the left, the right and behind him; "hit" is the frame of the shot (profile.json actions)
QUICK = [("qs_f", "quick_shot", None, 8, 30), ("qs_l", "quick_shot_left", None, 10, 40), ("qs_r", "quick_shot_right", None, 9, 40),
         ("qs_b", "quick_shot_back", None, 14, 45)]
# their places: moves with a weapon in RE6 that no combo of the pack uses
QUICK_FOR = ("re6_AcA_001", "re6_AcA_005", "re6_AcA_011", "re6_AcA_013", "re6_AcA_017")


# --ground: (row, clip, the clip its upper body comes from, unhurt until, cancel)
GROUND = [("la_aim", "lying_aim", None, 0, 0), ("la_aim_ar", "lying_aim_ar", None, 0, 0)] + \
         [("la_%s%s" % (k, s), "lying_move_" + c, "lying_aim" + s, 0, 0) for s in ("", "_ar")
          for k, c in (("f", "forward"), ("b", "back"), ("l", "left"), ("r", "right"))] + \
         [("gr_l", "ground_roll_l", None, 60, 80), ("gr_l_ar", "ground_roll_l_ar", None, 60, 80),
          ("gr_r", "ground_roll_r", None, 60, 80), ("gr_r_ar", "ground_roll_r_ar", None, 60, 80),
          ("gr_b", "ground_roll_b", None, 36, 50)]


def fists(lib, model, tol, src, dst, ground=False, quick=False):
    raw = Path(src).read_bytes()
    cnt = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    n = struct.unpack_from(">I", ents[0], 4)[0]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(n)]
    if quick:
        rows = [r for r in rows if r[16:].rstrip(b"\0").decode() not in QUICK_FOR]
    where = {r[16:].rstrip(b"\0").decode(): i for i, r in enumerate(rows)}
    jobs = [(a + s, c + s, None, h, k) for a, c, h, k in DIVES + UPS for s in ("", "_ar")] + \
        [(a, c, None, h, k) for a, c, h, k in BLOWS]
    for name, clip, under, hit, cancel in QUICK if quick else GROUND if ground else jobs:
        fit, data = solo(lib, model, clip, tol, under)
        last = len(fit.rows) - 1
        h, c = min(hit // 2, last), min(cancel // 2, last)
        part = 10
        if name == "mv_back":  # the limb that reaches furthest to where he strikes: behind his start, at the hit
            pos = P.fk(model, fit.rows[h])[1]
            x, _y, z, yaw = fit.track(fit.scale)[h]
            part = min((10, 16, 20, 24), key=lambda q: (np.array([x, 0, z]) + RT.rot_y(yaw) @ pos[q])[2]
                       if pos[q][1] > 300 else 9e9)
        if name in where:
            i = where[name]
            ents[struct.unpack_from(">H", rows[i], 2)[0]] = data
            e = struct.unpack_from(">H", rows[i], 2)[0]
        else:
            i, e = len(rows), len(ents)
            ents.append(data)
            rows.append(b"")
        way = np.array(fit.track(fit.scale)[-1])
        rows[i] = struct.pack(">BBHHHHH", 0xFF, part, e, last, h, c, 0) + bytes([4]) + b"\0" * 3 + \
            name.encode().ljust(32, b"\0")
        print("%-10s %-26s part %d, %d frames, hit %d, cancel %d, %d bytes, the way (%.0f, %.0f) turned %.0f" % (
            name, clip, part, last, h, c, len(data), way[0], way[2], math.degrees(way[3])))
    if len(rows) > 96:
        raise SystemExit("%d rows: runtime/fists.cpp takes 96" % len(rows))
    if quick:  # only what a row plays
        used = sorted({struct.unpack_from(">H", r, 2)[0] for r in rows})
        ents = [ents[0]] + [ents[k] for k in used]
        rows = [r[:2] + struct.pack(">H", 1 + used.index(struct.unpack_from(">H", r, 2)[0])) + r[4:] for r in rows]
    ents[0] = b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)
    body = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    Path(dst).write_bytes(body)
    print("%s: %d bytes, %d rows" % (dst, len(body), len(rows)))


# name, kind, flags (1 the knife), Leon's clips, the Ganado's clip, source frames: kill, down (9999 on his feet), cancel,
# the Ganado's last (0 his clip's), the grab's hold cut to
PAIRS = [("r6-throw", 0, 0, "finisher_throw", "finisher_throw", 116, 136, 150, 0),
         ("r6-counter", 0, 1, "knife_counter", "knife_counter", 51, 340, 150, 0),
         ("r6-back", 4, 0, "finisher_down", "finisher_down", 52, 66, 118, 0),
         ("r6-esc-f", 5, 1, "grab_front_escape>get_up", "grab_front_escape", 44, 70, 170, 130),
         ("r6-esc-b", 6, 1, "grab_rear_escape", "grab_rear_escape", 60, 9999, 130, 250),
         ("r6-hold-f", 7, 0, "grab_front_held", "grab_front_held", 60, 9999, 90, 92),
         ("r6-hold-b", 11, 0, "grab_rear_held", "grab_rear_held", 60, 9999, 90, 110),
         ("r6-hold-g", 12, 0, "grab_struggle_held", "grab_struggle_held", 60, 9999, 90, 180),
         ("r6-esc-g", 13, 0, "grab_struggle_fail>get_up", "grab_struggle_fail", 100, 124, 200, 0),
         ("r6-fail-f", 10, 0, "grab_front_fail>get_up", "grab_front_fail", 74, 90, 230, 150)]
# --more: the finishers of the mod's other characters for Leon (DevJunior, 31.12.2026: "no quiero que se repitan siempre los
# mismos"; Ada's two are a scissor around the neck: his "la tijera no se ve nada bien", 25.12.), added to what the pack has: name, kind, whose, clip, the Ganado's clip, kill, cancel (profile.json hit, rest)
MORE = [("r6-throw-l", 0, "luis", "finisher_throw", "finisher_throw_luis", 100, 126),
        ("r6-throw-w", 0, "wesker", "finisher_throw", "finisher_throw_wesker", 82, 150),
        ("r6-back-l", 4, "luis", "finisher_down", "finisher_down_luis", 114, 180),
        ("r6-back-k", 4, "krauser", "finisher_down", "finisher_down_krauser", 73, 150),
        ("r6-back-w", 4, "wesker", "finisher_down", "finisher_down_wesker", 108, 200)]
SHARED = ("grab_",)  # both bodies on one root in the mod
# the 2023 game's that these take the place of; stealth-a, its knife from behind, stays (DevJunior, 22.12.2026: only the
# long ones in which Leon turns round go; b, c and d turn 480 to 560 degrees)
GONE = ("stealth-b", "stealth-c", "stealth-d", "escape-", "grab-")
MOST = 48  # runtime/finisher.cpp kMax


def under_hips(fit):
    """The root moved under the hips of the first frame (the grabs' Ganado stands off the shared root)."""
    c = np.array(fit.rows[0][1], float) * [1, 0, 1]
    fit.root = [(np.array(p) + RT.rot_y(y) @ c / fit.scale, y) for p, y in fit.root]
    fit.rows = [(r[0], np.array(r[1]) - c) + tuple(r[2:]) for r in fit.rows]


def joint(m, kind):
    return next((j for j in m.joints if j.kind == kind), None)


def at_frame(m, f):
    """A motion's root (place, heading) at a frame."""
    p, r = joint(m, 1), joint(m, 0x40)
    v = [float(np.interp(f, ax.frames, [k[0] for k in ax.keys])) for ax in p.axes] if p else [0, 0, 0]
    y = 0.0
    if r:
        ax = r.axes[1]
        y = float(np.interp(f, ax.frames, [k[0] for k in ax.keys])) * (1.0 if isinstance(ax.keys[0][0], float) else 1e-4)
    return np.array(v), y


def hand_at(model, data, f, part=10):
    from tools.motion import evalhost
    m = fcv.parse(data)
    pose = evalhost.Player(model, m, ik=False).frame(f)
    p, y = at_frame(m, f)
    return p + RT.rot_y(y) @ np.array(pose.world[part])


def later(data, by):
    """A motion begun `by` frames later, its first pose held until then."""
    m = fcv.parse(data)
    m.max_frame += by
    for j in m.joints:
        for ax in j.axes:
            k0 = ax.keys[0]
            ax.keys = [(k0[0],) + tuple(type(v)(0) for v in k0[1:])] + ax.keys
            ax.frames = [0] + [t + by for t in ax.frames]
    return fcv.serialise(m)


def lies_from(fit, scale):
    """The frame from which the Ganado's hips stay near the floor."""
    low = [np.array(r[1])[1] for r in fit.rows]
    floor = low[-1] + 120.0
    return next(i for i in range(len(low)) if max(low[i:]) < floor)


def more(re6, gen, enemy, lm, gm, wrists, tol, src, dst, only=None):
    """MORE behind the pack's own rows, which stay byte for byte."""
    raw = Path(src).read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    entries = [(raw[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i].rstrip(b"\0").decode(), raw[at[i]:at[i + 1]]) for i in range(n)]
    count = struct.unpack_from(">I", entries[0][1], 4)[0]
    rows = [entries[0][1][8 + 72 * i:80 + 72 * i] for i in range(count)]
    if any(r[44:60].rstrip(b"\0").decode() == m[0] for r in rows for m in MORE):
        raise SystemExit("%s has them already" % src)
    for name, kind, whose, lc, ec, kill, cancel in MORE:
        if only and name not in only:
            continue
        a, b = Joined(Path(re6) / whose, gen).motion(lc), enemy.motion(ec)
        lf = P.Fit(a, lm, "leon", 2.0, tol, a.frames, True)
        ef = P.Fit(b, gm, "ganado", 2.0, tol, b.frames)
        if wrists:
            ef.natural_hands(wrists)
        meta = enemy.clips[ec]
        off, heading = meta["pair_offset"], math.remainder(meta["pair_yaw"], 2 * math.pi)
        world = (lf.scale + ef.scale) / 2.0
        o = np.array([-off["right"], 0.0, off["forward"]]) * world
        down = lies_from(ef, world)
        ef.feet_down(min(down, len(ef.rows) - 1))
        k = kill // 2 if kill else down
        ldata, edata = fcv.serialise(lf.motion(world)), fcv.serialise(ef.motion(world))
        ldata = A.tidy_motion(lm, ldata, tol)[0] or ldata
        ne, nl = len(ef.frames), len(lf.frames)
        hip, neck = ef.world(edata, world, 0, 0), ef.world(edata, world, 0, 4)
        first = len(entries)
        entries.extend([("FCV", ldata), ("FCV", edata), ("SEQ", P.sequence(ne, min(k, ne - 1), min(down, ne - 1)))])
        nums = (nl - 1, ne - 1, 0, k, down, min(cancel // 2, nl - 1))
        rows.append(struct.pack(">BB6sHHHH6H4f16s3f", kind, 0, bytes(6), first, first + 1, first + 2, 0, *nums, float(o[0]),
                                float(o[2]), -math.atan2(o[0], o[2]), heading, name.encode()[:15], float(hip[0]), float(hip[2]),
                                math.atan2(neck[0] - hip[0], neck[2] - hip[2])))
        print("%-11s kind %d: Leon %d frames (%d bytes), the Ganado %d (%d bytes) at (%.0f, %.0f), heading %.0f; kill %d, down %d, "
              "cancel %d" % (name, kind, nums[0], len(ldata), nums[1], len(edata), o[0], o[2], math.degrees(heading), *nums[3:]))
    if len(rows) > MOST:
        raise SystemExit("%d finishers: runtime/finisher.cpp takes %d" % (len(rows), MOST))
    entries[0] = ("FIN", b"FIN2" + struct.pack(">I", len(rows)) + b"".join(rows))
    data = P.dat(entries)
    Path(dst).write_bytes(data)
    print("%s: %d bytes, %d finishers" % (dst, len(data), len(rows)))


def finish(leon, enemy, lm, gm, wrists, tol, src, dst):
    raw = Path(src).read_bytes()
    n = struct.unpack_from(">I", raw)[0]
    at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
    old = [raw[at[i]:at[i + 1]] for i in range(n)]
    tags = [raw[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i].rstrip(b"\0").decode() for i in range(n)]
    fin = [old[0][8 + 72 * i:80 + 72 * i] for i in range(struct.unpack_from(">I", old[0], 4)[0])]
    name_of = lambda r: r[44:60].rstrip(b"\0").decode()  # noqa: E731
    rows, entries, moved = [], [("FIN", b"")], {}
    was = {name_of(r): r for r in fin}

    def keep(e):
        if e not in moved:
            entries.append((tags[e], old[e]))
            moved[e] = len(entries) - 1
        return moved[e]

    for r in fin:
        if name_of(r).startswith(GONE) or name_of(r).startswith("r6-"):
            continue
        idx = [keep(e) for e in struct.unpack_from(">3H", r, 8)]
        rows.append(r[:8] + struct.pack(">3H", *idx) + r[14:])

    def add(name, kind, flags, ldata, edata, seq, nums, o, heading, hip, line):
        first = len(entries)
        entries.extend([("FCV", ldata), ("FCV", edata), ("SEQ", seq)])
        rows.append(struct.pack(">BB6sHHHH6H4f16s3f", kind, flags, bytes(6), first, first + 1, first + 2, 0, *nums,
                                float(o[0]), float(o[2]), -math.atan2(o[0], o[2]), heading, name.encode()[:15],
                                float(hip[0]), float(hip[2]), line))
        print("%-11s kind %d: Leon %d frames (%d bytes), the Ganado %d (%d bytes) at (%.0f, %.0f), heading %.0f; kill %d, "
              "down %d" % (name, kind, nums[0], len(ldata), nums[1], len(edata), o[0], o[2], math.degrees(heading),
                           nums[3], nums[4]))

    for name, kind, flags, lc, ec, kill, down, cancel, elast in PAIRS:
        a, b = leon.motion(lc), enemy.motion(ec)
        hold = {"r6-hold-f": 92, "r6-hold-b": 110, "r6-hold-g": 180}.get(name, 0)
        lf = P.Fit(a, lm, "leon", 2.0, tol, min(a.frames, hold or a.frames), True)
        ef = P.Fit(b, gm, "ganado", 2.0, tol, min(b.frames, elast or b.frames),
                   frames=(list(np.arange(0, 180, 2.0)) + list(np.arange(180, b.frames + 0.5, 4.0)))
                   if name == "r6-counter" else None)
        if wrists:
            ef.natural_hands(wrists)
        meta = enemy.clips[ec]
        off = meta.get("pair_offset") or {"right": 0.0, "forward": 0.0}
        heading = math.remainder(meta["pair_yaw"], 2 * math.pi)
        g = [int(round(v / 2.0)) for v in (kill, down, cancel)]
        if name == "r6-counter":
            g[1] = 90 + (down - 180) // 4
        world = (lf.scale + ef.scale) / 2.0
        (p0, y0), (q0, _yq) = lf.root[0], (np.array(ef.root[0][0]), 0)
        o = np.array([-off["right"], 0.0, off["forward"]]) * world
        if ec.startswith(SHARED):
            under_hips(ef)
            o = o + RT.rot_y(heading) @ (np.array(ef.root[0][0]) - q0) * world
        if down < 9999:
            ef.feet_down(min(g[1], len(ef.rows) - 1))
        ldata, edata = fcv.serialise(lf.motion(world)), fcv.serialise(ef.motion(world))
        ldata = A.tidy_motion(lm, ldata, tol)[0] or ldata
        ne, nl = len(ef.frames), len(lf.frames)
        hip, neck = ef.world(edata, world, 0, 0), ef.world(edata, world, 0, 4)
        add(name, kind, flags, ldata, edata, P.sequence(ne, min(g[0], ne - 1), min(g[1], ne - 1) if down < 9999 else 9999),
            (nl - 1, ne - 1, 0, g[0], g[1], min(g[2], nl - 1)), o, heading, hip,
            math.atan2(neck[0] - hip[0], neck[2] - hip[2]))
    # the knife's pursuit blow on one lying
    m = leon.motion("knife_pursuit")
    lf = P.Fit(m, lm, "leon", 2.0, tol, 140, True)
    ldata = fcv.serialise(lf.motion(lf.scale))
    ldata = A.tidy_motion(lm, ldata, tol)[0] or ldata
    kill = 36
    for name, kind, like in (("r6-stab-dn", 2, "ground-c"), ("r6-stab-up", 3, "ground-e")):
        r = was[like]
        li, ei, _si = struct.unpack_from(">3H", r, 8)
        f = struct.unpack_from(">6H", r, 16)
        ox, oz, _ang, heading = struct.unpack_from(">4f", r, 28)
        hx, hz, line = struct.unpack_from(">3f", r, 60)
        by = kill - f[3]
        edata = later(old[ei], by)
        ne = fcv.parse(edata).max_frame + 1
        o = np.array([ox, 0, oz]) + (hand_at(lm, ldata, kill) - hand_at(lm, old[li], f[3])) * [1, 0, 1]
        add(name, kind, 1, ldata, edata, P.sequence(ne, kill, 0), (len(lf.frames) - 1, ne - 1, 0, kill, 0, 58), o, heading,
            (hx, 0, hz), line)
    if len(rows) > MOST:
        raise SystemExit("%d finishers: runtime/finisher.cpp takes %d" % (len(rows), MOST))
    entries[0] = ("FIN", b"FIN2" + struct.pack(">I", len(rows)) + b"".join(rows))
    data = P.dat(entries)
    Path(dst).write_bytes(data)
    print("%s: %d bytes, %d finishers (%s)" % (dst, len(data), len(rows), " ".join(name_of(r) for r in rows)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    for x in ("--re6", "--leon", "--ganado", "--general"):
        ap.add_argument(x, required=True)
    ap.add_argument("--fists", nargs=2, metavar=("IN", "OUT"))
    ap.add_argument("--ground", nargs=2, metavar=("IN", "OUT"))
    ap.add_argument("--quick", nargs=2, metavar=("IN", "OUT"))
    ap.add_argument("--finish", nargs=2, metavar=("IN", "OUT"))
    ap.add_argument("--more", nargs=2, metavar=("IN", "OUT"), help="the other characters' finishers for Leon, added")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()

    def model_of(spec):
        path, _, ent = spec.partition(":")
        arc = U.Archive(Path(path).read_bytes(), ">")
        m = modelbin.parse(arc.entry(int(ent) if ent else 0))
        m.check_tree()
        return m, arc

    lm, _arc = model_of(a.leon)
    _v, gen = R.read_motlist(Path(a.general))
    leon = Joined(Path(a.re6) / "leon", gen[0])
    if a.fists:
        fists(leon, lm, a.tolerance, *a.fists)
    if a.ground:
        fists(leon, lm, a.tolerance, *a.ground, ground=True)
    if a.quick:
        fists(leon, lm, a.tolerance, *a.quick, quick=True)
    if a.more:
        gm, garc = model_of(a.ganado)
        more(a.re6, gen[0], M.Library(Path(a.re6) / "enemies/ch1c0z0", gen[0]), lm, gm,
             P.game_stand(gm, garc.entry(P.REACT_WRISTS)), a.tolerance, *a.more)
    if a.finish:
        gm, garc = model_of(a.ganado)
        finish(leon, M.Library(Path(a.re6) / "enemies/ch1c0z0", gen[0]), lm, gm,
               P.game_stand(gm, garc.entry(P.REACT_WRISTS)), a.tolerance, *a.finish)


if __name__ == "__main__":
    main()
