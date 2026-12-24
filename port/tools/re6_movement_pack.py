#!/usr/bin/env python3
"""Leon's movements of Resident Evil 6 from the "RE6 Movement" mod for the 2023 game (DevJunior, 21.12.2026: "ocupamos
la caminata, los movimientos con armas, el melee con armas y recargas"): its clips lie on the 2023 Leon's own skeleton
already (data/re6_combat/leon: clips.json, clips/*.bin), so they go through the same converters as the remake's.

    re6_movement_pack.py IN/move.dat OUT/move.dat OUT/clips.dat --re6 .../re6_combat/leon --leon pl00.drs
        --general cha0_general.motlist.663 --grip cha0_wp4000h.motlist.663 --weapons FOLDER_WITH_wepNN.drs

Replaced in move.dat (runtime/locomotion.cpp): the stand 0x00, the walk 0x02, the jog 0x06, the back step 0x08, their
starts, stops and running turns 0x80..0x85, the sprint 0x88..0x8B; the arms on the move: the handgun 0xC9 / 0xCA (the
walk and the jog), the shotgun 0x98.., the TMP and the rifles 0xE0.. (RE6's long gun arms, both hands laid on each of
the game's guns as the game's aim holds it); the handguns' reload 0xB0.. (RE6's, over the game's length at each level).
Every other row stays. clips.dat holds the same movements for the remake's Leon (runtime/remake_leon.cpp).

A clip (.bin, little-endian): "R6CL", u16 version 1, frames, joints, flags (1 hips' place, 2 root); per frame f32: the
root (x, y, z, heading), the hips (3), a quaternion a joint (clips.json's list). 60 frames a second.
Mod and game files never go into the repository; this tool only reads and writes the paths given."""
import argparse
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import remake_clips as RC  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

# (move.dat code, RE6 clip, pace: source frames taken per 1/60 s, loop, base movement of its arms with a weapon).
# RE6 walks at 1.15 m/s, the game's Leon at 1.7: 1.4 times as quick, the rest by the runtime's step scale
WALK, JOG, DASH = 1.4, 0.92, 1.12
ROWS = [(0x00, "idle", 1.0, True), (0x02, "walk", WALK, True), (0x06, "jog", JOG, True),
        (0x08, "walk_back", 1.0, True), (0x80, "walk_start", WALK, False), (0x81, "walk_stop", WALK, False),
        (0x82, "jog_start", JOG, False), (0x83, "jog_stop", JOG, False), (0x84, "jog_turn180_l+jog@18", 0.76, False),
        (0x85, "jog_turn180_r+jog@18", 0.76, False), (0x88, "jog_f", DASH, True), (0x89, "jog_start", DASH, False),
        (0x8A, "jog_stop", DASH, False), (0x8B, "jog_f", DASH, False)]
MOVES = [0x00, 0x02, 0x06, 0x08]
PLAIN = {0x00: "stand", 0x02: "walk", 0x06: "jog", 0x88: "dash"}


class Keys:
    def __init__(self, values, pace):
        self.v, self.pace = values, pace

    def sample(self, frame):
        n = len(self.v)
        f = min(max(frame * self.pace, 0.0), n - 1.0)
        i = min(int(f), n - 2) if n > 1 else 0
        if n == 1:
            return tuple(self.v[0])
        a, b, t = self.v[i], self.v[i + 1], f - i
        if len(a) == 4:
            if np.dot(a, b) < 0:
                b = -b
            q = a + (b - a) * t
            return tuple(q / np.linalg.norm(q))
        return tuple(a + (b - a) * t)


class Library:
    def __init__(self, folder, stand):
        self.dir = Path(folder)
        j = json.loads((self.dir / "clips.json").read_text())
        self.joints, self.clips, self.stand = j["joints"], j["clips"], stand
        self.by = {b.name: i for i, b in enumerate(stand.bones)}

    def raw(self, name):
        if "+" in name:
            # one clip going on into a loop from its frame N ("turn+jog@N", profile.json turn_loop_frame): the game
            # leaves a running turn at half its clip (locomotion.cpp kTurnLeave), RE6's turn ends with its clip
            first, _, then = name.partition("+")
            loop, _, at = then.partition("@")
            (ra, ha, qa), (rb, hb, qb) = self.raw(first), self.raw(loop)
            n = len(rb) - 1
            idx = [(int(at) + i) % n for i in range(1, len(ra))]
            laps = [(int(at) + i) // n for i in range(1, len(ra))]
            root, p0, y0 = [], rb[int(at)], ra[-1, 3]
            for i, lap in zip(idx, laps):
                d = rb[i, :3] - p0[:3] + lap * (rb[n, :3] - rb[0, :3])
                root.append([*(ra[-1, :3] + RT.rot_y(y0) @ d), y0])
            keep = {k: v for k, v in qa.items() if k in qb}
            ease = [min(1.0, i / 8.0) for i in range(1, len(ra))]
            rot = {}
            for k, v in keep.items():
                rows = [v]
                for i, w in zip(idx, ease):
                    b = qb[k][i] * (1 if np.dot(qb[k][i], v[-1]) >= 0 else -1)
                    q = v[-1] + (b - v[-1]) * w
                    rows.append((q / np.linalg.norm(q))[None])
                rot[k] = np.vstack(rows)
            hip = np.vstack([ha] + [(ha[-1] + (hb[i] - ha[-1]) * w)[None] for i, w in zip(idx, ease)])
            return np.vstack([ra, root]), hip, rot
        c = self.clips[name]
        b = (self.dir / c["file"]).read_bytes()
        ver, frames, joints, flags = struct.unpack_from("<4H", b, 4)
        if b[:4] != b"R6CL" or ver != 1 or joints != len(c["joints"]):
            raise SystemExit("%s: not a clip of version 1" % name)
        head = (4 if flags & 2 else 0) + (3 if flags & 1 else 0)
        a = np.frombuffer(b, "<f4", frames * (head + 4 * joints), 12).reshape(frames, -1).astype(np.float64)
        o = 4 if flags & 2 else 0
        return (a[:, :4] if flags & 2 else None, a[:, o:o + 3] if flags & 1 else None,
                {self.joints[k]: a[:, head + 4 * i:head + 4 * i + 4] for i, k in enumerate(c["joints"])})

    def motion(self, name, pace=1.0, under=None):
        """The clip as a motion of the 2023 Leon's skeleton (60 a second), `pace` times as quick; what it does not
        turn (fingers, weapon bones) as in `under` (a clip) or the remake's stand."""
        tracks = {}
        for key, per in self.stand.tracks.items():
            n = R.bone_name(self.stand, key)
            if self.by[n] != 0 and R.ROTATION in per:
                tracks[n] = {R.ROTATION: Keys([np.array(per[R.ROTATION].sample(0.0))], 1.0)}
        frames = None
        for clip in ([under] if under else []) + [name]:
            root, hip, rot = self.raw(clip)
            frames = len(next(iter(rot.values())))
            for n, v in rot.items():
                tracks[n] = {R.ROTATION: Keys(v, pace)}
            if hip is not None:
                tracks["Hip"][R.TRANSLATION] = Keys(hip, pace)
            if root is not None:
                yaw = np.unwrap(root[:, 3])
                q = np.column_stack([0 * yaw, np.sin(yaw / 2), 0 * yaw, np.cos(yaw / 2)])
                tracks["root"] = {R.TRANSLATION: Keys(root[:, :3], pace), R.ROTATION: Keys(q, pace)}
        bones = self.stand.bones
        return R.Motion("re6_" + name, (frames - 1) / pace, 60, bones,
                        {(self.by[n], bones[self.by[n]].hash): v for n, v in tracks.items() if n in self.by})


def frames_of(m):
    """Every second frame, both ends met exactly."""
    n = max(4, int(round(m.frames / 2.0)))
    return list(np.linspace(0.0, m.frames, n + 1))


def build(lib, model, tol, wepdir, only=None):
    out, motions, fits = [], {}, {}
    for code, name, pace, loop in ROWS:
        if only and code not in only:
            continue
        m = lib.motion(name, pace)
        fr = frames_of(m)
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=fr, loop=loop)
        data = fcv.serialise(fit.motion(fit.scale))
        chk = fit.check(data)
        moves = code in (0x02, 0x06, 0x08, 0x88)
        ev = (lib.clips.get(name) or {}).get("events") or {}
        if code == 0:
            st = []
        elif ev.get("contact_l") or ev.get("contact_r"):  # RE6's own: the first of each stride's (toe, then heel)
            st = []
            for f, key in ((0, "contact_r"), (1, "contact_l")):
                was = -99.0
                for e in ev.get(key) or []:
                    if e - was > 14 and (loop or e > 0):
                        st.append((min(int(round(e / pace / 2.0)), len(fr) - (2 if loop else 1)), f))
                    was = e
            st.sort()
        else:
            st = [(i, f) for i, f in P.contacts(m, fr) if not loop or i < len(fr) - 1]
        feet = [0xFFFF, 0xFFFF]
        if code in (0x02, 0x06, 0x08):
            for foot in (0, 1):
                hit = [i for i, f in st if f == foot]
                feet[foot] = hit[0] if hit else 0xFFFF
        end = fit.track(fit.scale)[-1]
        print("0x%02x %-20s %3d game frames, %6d bytes, %5.0f mm ahead (%.0f a frame), turned %4.0f deg, steps %s; "
              "check %.1f/%.1f deg" % (code, name, len(fr) - 1, len(data), end[2], end[2] / (len(fr) - 1),
                                       math.degrees(end[3]), st, chk[0], chk[1]))
        out.append((code, 1 if moves else 0, len(fr) - 1, feet, data, st))
        motions[code], fits[code] = (m, fr, loop), fit
    if only:
        return out, None

    def arch(name):
        p = Path(wepdir) / (name + ".drs")
        return U.Archive(p.read_bytes(), ">") if p.is_file() else None

    # the arms on the move
    w1 = arch("wep01")
    for code, name, pace in ((0x02, "walk_hg", WALK), (0x06, "jog_hg", JOG)):
        m = lib.motion(name, pace)
        f = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=motions[code][1], loop=True)
        k = MOVES.index(code)
        r, _p = P.fk(model, f.rows[0])
        print("handgun %s: the barrel (-x of the hand) towards %s" % (name, np.round(r[10] @ [-1.0, 0, 0], 2)))
        out.append((0xC8 + k, 0, len(motions[code][1]) - 1, [0xFFFF, 0xFFFF], fcv.serialise(f.motion(f.scale)), []))
    guns = [("shotgun", 0x98, "wep07", P.SHOTGUN_AIMS[0][1])] + [(g, c, w, aim - 4) for g, c, w, aim in L.CARRY_SETS]
    for code, name, pace in ((0x00, "idle_ar", 1.0), (0x02, "walk_ar", WALK), (0x06, "jog_ar", JOG),
                             (0x08, "walk_back_ar", 1.0)):
        m = lib.motion(name, pace)
        f = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=motions[code][1], loop=True)
        base = f.rows
        for gun, first, w, entry in guns:
            a = arch(w)
            if a is None:
                print("%s: no %s, its arms stay the pack's" % (gun, w))
                continue
            g = a.entry(entry)
            gf = range(0, fcv.parse(g).max_frame + 1, 4)
            rows = L.level_gun(P.grip_fix(base, model, P.grip_frame(model, g, gf)), model)
            rows, miss = L.left_to_game(rows, model, L.game_left_hand(model, g, gf))
            f.rows = P.unwind(rows, model)
            data = fcv.serialise(f.motion(f.scale))
            bar = [P.fk(model, r)[0][10] @ [-1.0, 0, 0] for r in f.rows]
            print("%-20s %-12s 0x%02x: %d bytes, the left hand %.0f mm off at most, the barrel %s" % (
                gun, name, first + MOVES.index(code), len(data), miss, np.round(np.mean(bar, axis=0), 2)))
            out.append((first + MOVES.index(code), 0, len(motions[code][1]) - 1, [0xFFFF, 0xFFFF], data, []))
    return out, motions


def carry_rows(lib, model, tol, wepdir, rows, steps):
    """RE6's long gun arms over the pack's own movements (the remake's stand, walk, jog and back step): the shotgun's
    0x98.. and the semi-automatic rifle's 0xE8.., as many frames as each movement, the same foot forward."""
    out = []
    have = {r[0]: (struct.unpack(">BBHHHHH", r), s) for r, s in zip(rows, steps)}
    guns = [("shotgun", 0x98, "wep07", P.SHOTGUN_AIMS[0][1])] + \
           [(g, c, w, aim - 4) for g, c, w, aim in L.CARRY_SETS if c == 0xE8]
    for code, name in ((0x00, "idle_ar"), (0x02, "walk_ar"), (0x06, "jog_ar"), (0x08, "walk_back_ar")):
        last, sk = have[code][0][3], have[code][1]
        st = [struct.unpack(">H", sk[1 + 2 * i:3 + 2 * i])[0] for i in range(sk[0])]
        right = [v & 0x3FFF for v in st if not v & 0x4000]
        m = lib.motion(name)
        laps, off = max(1, len(right)), 0.0
        if code:
            fr = frames_of(m)
            own = [i for i, f in P.contacts(m, fr) if f == 0 and i < len(fr) - 1]
            ev = ((lib.clips.get(name) or {}).get("events") or {}).get("contact_r")
            at = ev[0] / m.frames if ev else own[0] / (len(fr) - 1.0) if own else 0.0
            # (the mean of the steps' phases round the circle)
            z = sum(np.exp(2j * np.pi * v * laps / last) for v in right) if right else 1.0
            off = at - np.angle(z) / (2 * np.pi)
        frames = [((k / last * laps + off) % 1.0) * m.frames for k in range(last)]
        frames.append(frames[0])
        f = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=frames, loop=True)
        base = f.rows
        for gun, first, w, entry in guns:
            p = Path(wepdir) / (w + ".drs")
            g = U.Archive(p.read_bytes(), ">").entry(entry)
            gf = range(0, fcv.parse(g).max_frame + 1, 4)
            r = L.level_gun(P.grip_fix(base, model, P.grip_frame(model, g, gf)), model)
            r, miss = L.left_to_game(r, model, L.game_left_hand(model, g, gf))
            f.rows = P.unwind(r, model)
            data = fcv.serialise(f.motion(f.scale))
            hands = [P.fk(model, q)[1][10] for q in f.rows]
            jump = max(np.linalg.norm(a - b) for a, b in zip(hands[1:], hands))
            print("%-20s %-12s 0x%02x: %d frames, %d strides, phase %.2f, %d bytes, left hand %.0f mm off, the right "
                  "hand at most %.0f mm a frame" % (gun, name, first + MOVES.index(code), last, laps, off, len(data),
                                                    miss, jump))
            out.append((first + MOVES.index(code), 0, last, [0xFFFF, 0xFFFF], data, []))
    return out


def runs(lib, model, tol, rows, ents, steps):
    """All of Leon's running without a long gun RE6's (DevJunior, 23.12.2026: "al correr desarmado o con la pistola tenga la
    animación de Resident Evil 6"): the jog 0x06 too (L3), its start, stop and turns, the pistol's arms over it (jog_hg); the
    other weapons' arms (the TMP's) keep their own, one stride of them fitted to the new jog's length and feet."""
    import paired_pose as B
    codes = (0x06, 0x82, 0x83, 0x84, 0x85, 0x88, 0x89, 0x8A, 0x8B)
    new, _ = build(lib, model, tol, None, codes)
    jog = next(n for n in new if n[0] == 0x06)
    last = jog[2]
    f = P.Fit(lib.motion("jog_hg", JOG), model, "leon", 2.0, tol, 1e9, True, frames=frames_of(lib.motion("jog", JOG)), loop=True)
    new.append((0xCA, 0, last, [0xFFFF, 0xFFFF], fcv.serialise(f.motion(f.scale)), []))
    have = {r[0]: (struct.unpack(">BBHHHHH", r), k) for r, k in zip(rows, steps)}
    sk = have[0x06][1]
    old = [v & 0x3FFF for v in (struct.unpack(">H", sk[1 + 2 * i:3 + 2 * i])[0] for i in range(sk[0])) if not v & 0x4000]
    right = next(i for i, foot in jog[5] if foot == 0)
    body = B.Body(model)
    for code in (0x9A, 0xE2, 0xE6, 0xEA):
        if code not in have:
            continue
        m = fcv.parse(ents[have[code][0][2]])
        a, b = old[1], old[2]  # one stride of the old jog, from a right step to the next
        poses = [body.sample(m, a + ((i - right) / last % 1.0) * (b - a)) for i in range(last)]
        poses.append(poses[0])
        for q in poses:
            q["hip"] = q["hip"] * [0, 1, 0]
        data = B.Take(body, poses, [0.0] * len(poses), tol).data()
        hand = [body.fk(q)[1][10] for q in poses]
        print("0x%02x: arms of frames %d..%d in %d, the hand at most %.0f mm a frame, %d bytes" % (
            code, a, b, last, max(np.linalg.norm(x - y) for x, y in zip(hand[1:], hand)), len(data)))
        new.append((code, 0, last, [0xFFFF, 0xFFFF], data, []))
    return new


def reload_rows(lib, model, tol, level, warc, game_entries, base):
    """RE6's handgun reload (arms and trunk) over the game's at each level: out of the pack's level aim by frame 6,
    back into it over the last 8; the legs and hips the game's, the gun's parts the game's keys."""
    out = []
    m = lib.motion("reload_bha212", 1.0, under="aim_hold")
    for lv, e in enumerate(game_entries):
        g = warc.entry(e - 4)
        n = fcv.parse(g).max_frame
        fr = [f * m.frames / n for f in range(n + 1)]
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True, frames=fr)
        order = fit.order
        a_loc, a_hip = T.locals_of(model, level, 0, False)
        # the trunk faces as the aim does: RE6's own turn against its first frame laid on the aim's
        r0 = fit.rows[0][0]
        rows = []
        for f, r in enumerate(fit.rows):
            w = min(T.smooth(f / 6.0), T.smooth((n - f) / 8.0))
            loc = {}
            for q in order:
                if q in P.RELOAD_STILL or q == 0:
                    loc[q] = a_loc[q]
                    continue
                want = a_loc[q] @ (r0[q].T @ r[0][q]) if q in (1, 2, 3, 4) else r[0][q]
                axis, ang = P.axis_angle(a_loc[q].T @ want)
                loc[q] = a_loc[q] @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))
            rows.append((loc, a_hip))
        fixed = {q: model.parts[q].pos for q in (10, 16, 20, 24) if q in order}
        mot = RT.build_motion(rows, order, tol, root=None, fixed_pos=fixed)
        game = fcv.parse(g)
        mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + \
                     [j for j in game.joints if j.parts_no in L.HELD]
        mot.layout = list(range(len(mot.joints)))
        data = fcv.serialise(mot)
        gap = [np.linalg.norm(P.fk(model, r)[1][16] - P.fk(model, r)[1][10]) for r in rows]
        print("handgun reload level %d: %d game frames, %d bytes, the hands %.0f..%.0f mm apart" % (
            lv, n, len(data), min(gap), max(gap)))
        out.append((base + lv, 0, n, [0xFFFF, 0xFFFF], data, []))
    return out


# the blows with a weapon (runtime/fists.cpp kArmClips): (name, RE6 clip, both hands on a long gun, the striking part,
# hit and cancel in seconds: the mod's profile.json, the cancel shortly after the hit so that the combo runs on)
BLOWS = [("wp_long_1", "melee_stock_hit", True, None, 0.5, 0.8), ("wp_long_2", "melee_stock_hit2", True, None, 0.7, 1.0),
         ("wp_kick_1", "melee_side_kick", False, (20, 24), 0.4, 0.7),
         ("wp_kick_2", "melee_side_kick2", False, (20, 24), 0.27, 0.6),
         ("wp_kick_3", "melee_turn_kick", False, (20, 24), 0.45, 0.85),
         ("wp_long_ground", "melee_pursuit_both_h", True, None, 0.77, 1.5),
         ("wp_tmp_1", "melee_stock_hit", "tmp", None, 0.5, 0.8), ("wp_tmp_2", "melee_stock_hit2", "tmp", None, 0.7, 1.0),
         ("wp_tmp_ground", "melee_pursuit_both_h", "tmp", None, 0.77, 1.5)]


def blows(lib, model, tol, src, dst, warc, tmp):
    """fists.dat with RE6's blows with a weapon added (or replaced); the others as they are."""
    raw = Path(src).read_bytes()
    cnt = struct.unpack(">I", raw[:4])[0]
    at = list(struct.unpack_from(">%dI" % cnt, raw, 16)) + [len(raw)]
    ents = [raw[at[i]:at[i + 1]] for i in range(cnt)]
    n = struct.unpack(">I", ents[0][4:8])[0]
    names = [b[0] for b in BLOWS]
    rows = [ents[0][8 + 48 * i:56 + 48 * i] for i in range(n)]
    rows = [r for r in rows if r[16:].rstrip(b"\0").decode() not in names]
    held = {}
    for kind, arc, entry in ((True, warc, P.SHOTGUN_AIMS[0][1]),
                             ("tmp", tmp, next(aim - 4 for _g, c, _w, aim in L.CARRY_SETS if c == 0xE0))):
        g = arc.entry(entry)
        gf = range(0, fcv.parse(g).max_frame + 1, 4)
        held[kind] = P.grip_frame(model, g, gf), L.game_left_hand(model, g, gf)
    for name, clip, both, parts, hit, cancel in BLOWS:
        m = lib.motion(clip)
        fit = P.Fit(m, model, "leon", 2.0, tol, m.frames, True)
        if both:
            grip, left = held[both]
            f, _miss = L.left_to_game(P.grip_fix(fit.rows, model, grip), model, left)
            fit.rows = P.unwind(f, model)
        data = fcv.serialise(fit.motion(fit.scale))
        last, h = len(fit.rows) - 1, int(round(hit * 30))
        _r, pos = P.fk(model, fit.rows[h])
        part = max(parts or (10, 16), key=lambda q: pos[q][2] if not parts else pos[q][1])
        travel = max(0, min(65535, int(round(float(fit.track(fit.scale)[-1][2])))))
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", 0xFF, part, len(ents) - 1, last, h, min(last, int(round(cancel * 30))),
                                travel) + bytes([4]) + b"\0" * 3 + name.encode().ljust(32, b"\0"))
        print("blow %-15s %-22s part %d at %s, %d frames, hit %d, %d mm forward, %d bytes" % (
            name, clip, part, np.round(pos[part]).astype(int), last, h, travel, len(data)))
    ents[0] = b"FST1" + struct.pack(">I", len(rows)) + b"".join(rows)
    if len(rows) > 64 or len(ents) > 128:
        raise SystemExit("fists.dat: %d strikes, the game takes 64" % len(rows))
    body = U.build_body(ents, [b"FST\x00"] + [b"FCV\x00"] * (len(ents) - 1))
    Path(dst).write_bytes(body)
    print("%s: %d bytes, %d strikes" % (dst, len(body), len(rows)))


def write_clips(path, lib, motions, general, grip):
    """clips.dat (remake_clips.py's form): the loops by speed, the movements by code, the fingers' grip."""
    clips = []
    skel = lib.stand.bones
    _v, ms = R.read_motlist(Path(general))
    for code, state in PLAIN.items():
        m, fr, _loop = motions[code]
        _n, frames, _s = RC.clip_frames(m, 0, 0, fr)
        d = np.linalg.norm(np.array(m.tracks[(0, skel[0].hash)][R.TRANSLATION].sample(m.frames))) if code else 0.0
        sep, _top = RC.feet(m, frames[:-1])
        clips.append((state, len(frames) - 1, 1, float(d) / (len(frames) - 1) * 30.0, frames[:-1], sep))
    made = {}
    for code, (m, fr, loop) in motions.items():
        _n, frames, _s = RC.clip_frames(m, 0, 0, fr)
        made[code] = (m, RC.close_loop(frames) if loop else frames)
    for code, name in P.CLIPS:  # the standing turns stay the remake's
        if code not in made:
            m = next(x for x in ms if x.name.endswith(name))
            _n, frames, _s = RC.clip_frames(m, 0, 0, list(np.arange(0.0, m.frames + 1e-6, 2.0)))
            made[code] = (m, frames)
    for code in sorted(made):
        m, frames = made[code]
        if RC.NEXT.get(code) in made:
            frames = RC.ease_into(frames, made[RC.NEXT[code]][1][0])
        sep, _top = RC.feet(m, frames)
        clips.append(("mv%02x" % code, len(frames), 0, 0.0, frames, sep))
    RC.add_grip(clips, skel, grip)
    RC.write(path, skel, clips)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("clips")
    for a in ("--re6", "--leon", "--general", "--grip", "--weapons"):
        ap.add_argument(a, required=True)
    ap.add_argument("--fists", nargs=2, metavar=("IN", "OUT"), help="the pack's fists.dat, the blows with a weapon added")
    ap.add_argument("--long-guns-only", action="store_true", help="the pack's movements stay (the remake's); only "
                    "RE6's long gun arms over them, and the blows")
    ap.add_argument("--sprint-only", action="store_true", help="only the run key's run 0x88..0x8B (DevJunior, 23.12.2026: "
                    "\"cambia la animación de correr con pistola y sin arma por la de re6\")")
    ap.add_argument("--runs", action="store_true", help="every run without a long gun: --sprint-only's and the jog (runs)")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, ms = R.read_motlist(Path(a.general))
    lib = Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    rows, ents, steps = L.read_move(Path(a.pack))
    if a.runs:
        new, motions = runs(lib, model, a.tolerance, rows, ents, steps), None
    elif a.sprint_only:
        new, motions = build(lib, model, a.tolerance, a.weapons, (0x88, 0x89, 0x8A, 0x8B))
    elif a.long_guns_only:
        new, motions = carry_rows(lib, model, a.tolerance, a.weapons, rows, steps), None
    else:
        new, motions = build(lib, model, a.tolerance, a.weapons)
    have = {r[0]: struct.unpack(">BBHHHHH", r) for r in rows}
    w1 = Path(a.weapons) / "wep01.drs"
    if motions and w1.is_file() and 0xB8 in have:
        new += reload_rows(lib, model, a.tolerance, ents[have[0xB8][2]], U.Archive(w1.read_bytes(), ">"),
                           (0x2D, 0x2E, 0x2F), 0xB0)
    for code, flags, last, feet, data, st in new:
        row = lambda e: struct.pack(">BBHHHHH", code, flags, e, last, feet[0], feet[1], 0)  # noqa: E731
        sk = struct.pack(">B", len(st[:24])) + b"".join(struct.pack(">H", i | (0x4000 if f else 0)) for i, f in st[:24])
        if code in have:
            k = next(i for i, r in enumerate(rows) if r[0] == code)
            ents[have[code][2]] = data
            rows[k], steps[k] = row(have[code][2]), sk
        else:
            ents.append(data)
            rows.append(row(len(ents) - 1))
            steps.append(sk)
    L.write_move(Path(a.out), rows, ents, steps)
    if a.fists:
        blows(lib, model, a.tolerance, a.fists[0], a.fists[1],
              U.Archive((Path(a.weapons) / "wep07.drs").read_bytes(), ">"),
              U.Archive((Path(a.weapons) / "wep11.drs").read_bytes(), ">"))
    if motions:
        write_clips(Path(a.clips), lib, motions, a.general, a.grip)


if __name__ == "__main__":
    main()
