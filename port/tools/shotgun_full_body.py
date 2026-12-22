#!/usr/bin/env python3
"""The shotgun drawn, aimed, fired and lowered as in the 2023 game (DevJunior, 21.12.2026, picture 129949: "quiero que
sean muy similares ... la escopeta no la toma bien": the stock lay above the shoulder, at the neck).

The try of 23.11.2026 replaced the aim alone and turned the remake's body until the game's arms fitted; its shots
were still the game's. Here all of it comes together: the remake's whole body (cha0_wp4100H 0160_hold_loop; the
recoil 0500_shoot + 0510_shoot_after), the middle of the gun's butt plate in the hollow of the right shoulder where the
remake has it, the barrel on the line of the game's three poses (level, up, down: the laser and the shots stay right), and
both arms bent onto the gun in every frame, their elbows where the remake's are. The left hand slides on the gun as in
the game's shot, so the pump moves under it. The elbows and the forearms' own parts as the skeleton means
them: tidy_arms.py.

    shotgun_full_body.py PACK_MOVE.dat OUT_MOVE.dat --leon pl00.drs --general cha0_general.motlist.663
                         --weapons FOLDER (cha0_wp4100H.motlist.663) --wep07 wep07.drs
                         [--gun MOD_WEP07.drs OUT_WEP07.drs [--raise MM] [--fore X,Y,Z]]

move.dat (runtime/locomotion.cpp re4_move_aim, patches 0950 and 0998): 0x94..0x96 aim level / up / down, 0x9C..0x9E the
shots, 0x97 the draw, 0x9F the lowering, 0x90..0x92 the game's reloads out of and back into the aim.
--gun: a modded shotgun with another stock gets motions of its own, made for its mesh, into its own archive; they are one
frame off the disc's lengths, by which the runtime knows them and leaves them in place of move.dat's.
Game and mod files never go into the repository; this tool only reads and writes the paths given."""
import argparse
import math
import struct
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import long_weapon_reloads as L  # noqa: E402
import pistol_full_body as B  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import re_motlist as R  # noqa: E402
import skin_graft as G  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from tools.motion import evalhost, fcv, modelbin  # noqa: E402

AIM = [(0x94, 0x16), (0x95, 0x1C), (0x96, 0x1E)]    # move.dat code, the archive's entry (level, up, down)
FIRE = [(0x9C, 0x1A), (0x9D, 0x1D), (0x9E, 0x1F)]
DRAW, DOWN = (0x97, 0x14), (0x9F, 0x1B)
RELOAD = [(0x90, 0x26), (0x91, 0x28), (0x92, 0x2A)]
BODY_TURN = {1: 0.25, 2: 0.30}  # waist, chest: the share of the aim's turn up / down (the arms the rest)
HEAD_TURN = 0.55
ARM = {10: (7, 8), 16: (13, 14)}  # shoulder, elbow


def slerp(a, b, w):
    axis, ang = P.axis_angle(a.T @ b)
    return a @ (P.rot_axis(axis, ang * w) if ang > 1e-6 else np.eye(3))


def butt_of(blob):
    """The middle of the butt plate in the right hand's frame (the gun along -x, its top +z)."""
    v = G.positions(blob)
    end = v[v[:, 0] > v[:, 0].max() - 14.0]
    return np.array([v[:, 0].max(), (end[:, 1].min() + end[:, 1].max()) / 2, (end[:, 2].min() + end[:, 2].max()) / 2])


def leg(model, loc, hip, parts, want, turn):
    """One leg (thigh, shin, foot) bent so that its foot stands at `want` turned `turn`; the knee keeps its side."""
    th, sh, ft = parts
    par = [p.parent for p in model.parts]
    rot, pos = P.fk(model, (loc, hip))
    s0, k0, f0 = pos[th], pos[sh], pos[ft]
    a, b = np.linalg.norm(k0 - s0), np.linalg.norm(f0 - k0)
    t = want - s0
    d = min(np.linalg.norm(t), a + b - 1.0)
    t = t / np.linalg.norm(t)
    pole = k0 - s0
    pole = pole - np.dot(pole, t) * t + rot[0][:, 2] * 40.0  # ahead, for a leg nearly straight
    pole = pole - np.dot(pole, t) * t
    pole /= np.linalg.norm(pole)
    ca = max(-1.0, min(1.0, (a * a + d * d - b * b) / (2.0 * a * d)))
    knee = s0 + t * a * ca + pole * a * math.sqrt(1.0 - ca * ca)
    w = rot[par[th]]
    loc[th] = w.T @ P.rotation_between(k0 - s0, knee - s0) @ w @ loc.get(th, np.eye(3))
    rot, pos = P.fk(model, (loc, hip))
    w = rot[par[sh]]
    loc[sh] = w.T @ P.rotation_between(pos[ft] - pos[sh], want - pos[sh]) @ w @ loc.get(sh, np.eye(3))
    rot, _pos = P.fk(model, (loc, hip))
    loc[ft] = rot[par[ft]].T @ turn


HEAD_TACTICAL = (13.0, 15.0)              # degrees: bowed, leant to the right
POCKET_TACTICAL = (37.0, -58.0, 48.0)      # the butt from the shoulder's joint (chest: left, up, ahead)
SHOULDER_TACTICAL = 14.0                   # degrees the firing shoulder comes ahead to meet the butt


def tactical(model, row, lean, drop):
    """The body set behind the gun (DevJunior, 22.12.2026, picture 130163: "no se ve táctica, se ve muy erguida"): the hips
    `drop` mm lower and a little back over planted feet, the trunk `lean` degrees ahead, the cheek down to the stock."""
    loc, hip = dict(row[0]), np.array(row[1], float)
    par = [p.parent for p in model.parts]
    r0, p0 = P.fk(model, (loc, hip))
    hip = hip + [0.0, -drop, -0.45 * drop]
    x, z = np.array([1.0, 0, 0]), np.array([0, 0, 1.0])
    for q, deg in ((1, lean * 0.45), (2, lean)):
        rot, _p = P.fk(model, (loc, hip))
        loc[q] = rot[par[q]].T @ P.rot_axis(x, math.radians(deg)) @ r0[q]
    # the head looks along the barrel (ahead), bowed and leant to the stock on his right; the neck half of the way
    look = P.rot_axis(z, math.radians(HEAD_TACTICAL[1])) @ P.rot_axis(x, math.radians(HEAD_TACTICAL[0]))
    rot, _p = P.fk(model, (loc, hip))
    loc[3] = rot[par[3]].T @ slerp(rot[3], look, 0.5)
    rot, _p = P.fk(model, (loc, hip))
    loc[4] = rot[par[4]].T @ look
    loc[5] = rot[par[5]].T @ RT.rot_y(math.radians(SHOULDER_TACTICAL)) @ rot[5]
    for parts in ((18, 19, 20), (22, 23, 24)):
        leg(model, loc, hip, parts, p0[parts[2]], r0[parts[2]])
    return loc, hip


def elbow_dir(rot, pos, hand):
    """Where the elbow points, in the chest's frame."""
    sh, el = ARM[hand]
    t = pos[hand] - pos[sh]
    t = t / np.linalg.norm(t)
    e = pos[el] - pos[sh]
    e = e - np.dot(e, t) * t
    return rot[2].T @ (e / np.linalg.norm(e))


def hold(model, local, hip, gun, hand, left, left_turn, poles):
    """Both arms on the gun: the right hand at `hand` turned `gun`, the left one at `left` / `left_turn` in its frame."""
    loc = dict(local)
    rot, _pos = P.fk(model, (loc, hip))
    chest = rot[2]
    T.bend(model, loc, (hip,), 10, hand, chest @ poles[10], turn=gun)
    T.bend(model, loc, (hip,), 16, hand + gun @ left, chest @ poles[16], turn=gun @ left_turn)
    return loc


def game_hands(model, data):
    """A game motion's right hand's turn and the left hand (place, turn) in its frame, each frame."""
    pl = evalhost.Player(model, fcv.parse(data), ik=True)
    out = []
    for f in range(fcv.parse(data).max_frame + 1):
        g = pl.frame(f)
        m = {}
        for q in (10, 16):
            h = np.array(g.mat[q]).reshape(3, 4)[:, :3]
            m[q] = h / np.linalg.norm(h, axis=0)
        out.append((m[10], m[10].T @ (np.array(g.world[16]) - np.array(g.world[10])), m[10].T @ m[16]))
    return out


class Maker:
    def __init__(self, model, tol, warc, holdm, shoot, after, butt, raise_, fore, stand, carry, own, lean=0.0, drop=0.0):
        self.model, self.tol, self.warc, self.own = model, tol, warc, own
        self.fore = np.array(fore, float)
        self.disc = {e: warc.entry(e) for _c, e in AIM + FIRE + [DRAW, DOWN] + RELOAD}
        n = fcv.parse(self.disc[0x16]).max_frame
        first, length = (0.0, holdm.frames) if holdm.name.startswith("re6_") else P.find_loop(holdm, (2 * n, 2 * n))
        self.n = n + own
        fit = P.Fit(holdm, model, "leon", 2.0, tol, holdm.frames, True,
                    frames=list(np.linspace(first, first + length, self.n + 1)), loop=True)
        self.order = sorted(set(fit.order) | {9, 15})
        self.body = [(dict(r[0]), np.array(r[1], float)) for r in fit.rows]
        # the remake's own gun line (its right hand to its left): the whole body turned until it points ahead
        _r, p = P.fk(model, self.body[0])
        d = p[16] - p[10]
        yaw = math.atan2(d[0], d[2]) - math.atan2(*(self.game_line(0x16)[[0, 2]]))
        turn = RT.rot_y(-yaw)
        self.turn = turn
        tops = [q for q in self.order if q == 0 or (model.parts[q].parent not in self.order)]
        print("the body turned %.1f deg at the parts %s" % (math.degrees(-yaw), tops))
        self.body = [({**loc, **{q: turn @ loc.get(q, np.eye(3)) for q in tops}}, turn @ (hip * [1, 0, 1]) + hip * [0, 1, 0])
                     for loc, hip in self.body]
        # the hips over the game's place
        g0 = np.array(evalhost.Player(model, fcv.parse(self.disc[0x16]), ik=True).frame(0).world[0])
        mean = np.mean([h for _l, h in self.body], axis=0)
        shift = (g0 - mean) * [1, 0, 1]
        self.body = [(loc, hip + shift) for loc, hip in self.body]
        rot, pos = P.fk(model, self.body[0])
        self.poles = {h: elbow_dir(rot, pos, h) for h in ARM}
        self.level = game_hands(model, self.disc[0x16])[0]
        gun = self.level[0]
        # the butt of the disc's shotgun in the remake's hands, against the shoulder: the hollow this gun's butt goes to
        disc_butt = butt_of(warc.entry(1))
        at = [P.fk(model, b)[1][10] for b in self.body]
        self.pocket = rot[2].T @ (at[0] + gun @ disc_butt - pos[7]) + [0.0, raise_, 0.0]
        self.butt = butt
        print("the butt: the disc's %s, this gun's %s; its place from the shoulder %s (chest: left, up, ahead)" % (
            np.round(disc_butt).tolist(), np.round(butt).tolist(), np.round(self.pocket).tolist()))
        if lean:
            self.body = [tactical(model, r, lean, drop) for r in self.body]
            self.pocket = np.array(POCKET_TACTICAL) + [0.0, raise_, 0.0]
            # the firing elbow out to the side, the other one under the gun
            self.poles = {10: np.array([-0.88, -0.48, -0.05]), 16: np.array([0.30, -0.95, 0.0])}
        sfit = P.Fit(shoot, model, "leon", 2.0, tol, shoot.frames, True, frames=list(np.arange(0, shoot.frames, 1.0)))
        afit = P.Fit(after, model, "leon", 2.0, tol, after.frames, True, frames=list(np.arange(0, after.frames + 0.5, 1.0)))
        self.shot = [(r[0], np.array(r[1], float)) for r in list(sfit.rows) + list(afit.rows)]
        self.stand, self.carry = stand, carry

    def game_line(self, entry):
        g = evalhost.Player(self.model, fcv.parse(self.disc[entry]), ik=True).frame(0)
        return np.array(g.world[16]) - np.array(g.world[10])

    def tilted(self, loc, ang):
        """The body turned up / down by `ang` about the aim's cross axis: the waist, the chest, the head."""
        ax = np.array([1.0, 0.0, 0.0])
        rot0, _p = P.fk(self.model, (loc, np.zeros(3)))
        out = dict(loc)
        done = 0.0
        par = [p.parent for p in self.model.parts]
        for q, share in BODY_TURN.items():
            done += share
            rot, _p = P.fk(self.model, (out, np.zeros(3)))
            out[q] = rot[par[q]].T @ P.rot_axis(ax, ang * done) @ rot0[q]
        for q, share in ((3, (done + HEAD_TURN) / 2), (4, HEAD_TURN)):
            rot, _p = P.fk(self.model, (out, np.zeros(3)))
            out[q] = rot[par[q]].T @ P.rot_axis(ax, ang * share) @ rot0[q]
        return out

    def seat(self, loc, hip, gun):
        rot, pos = P.fk(self.model, (loc, hip))
        return pos[7] + rot[2] @ self.pocket - gun @ self.butt

    def build(self, rows, entry, neck=True):
        rows = B.neck_carries(rows) if neck else rows
        rows = A.tidy_rows(self.model, rows)  # the elbows' hinge, the forearms' share of the hands' turn
        fixed = {q: self.model.parts[q].pos for q in (10, 16, 20, 24) if q in self.order}
        full = [({q: r[0].get(q, np.eye(3)) for q in self.order}, r[1]) for r in rows]
        mot = RT.build_motion(full, self.order, self.tol, root=None, fixed_pos=fixed)
        game = fcv.parse(self.disc[entry])
        mot.joints = [j for j in mot.joints if j.parts_no not in L.HELD] + \
                     [j for j in game.joints if j.parts_no in L.HELD]
        for j in mot.joints:  # the game's keys past the end of a motion shorter than its own
            for ax in j.axes:
                n = max(1, sum(t <= mot.max_frame for t in ax.frames))
                end = []
                if n < len(ax.frames) and ax.frames[n - 1] < mot.max_frame:
                    # a curve has to have a key on the last frame: without one the game reads past it (0x9F, not a number)
                    a, b = ax.keys[n - 1], ax.keys[n]
                    t = (mot.max_frame - ax.frames[n - 1]) / (ax.frames[n] - ax.frames[n - 1])
                    end = [(type(b[0])(a[0] + (b[0] - a[0]) * t),) + tuple(b[1:])]
                ax.frames = ax.frames[:n] + [mot.max_frame] * len(end)
                ax.keys = ax.keys[:n] + end
        mot.layout = list(range(len(mot.joints)))
        return fcv.serialise(mot)

    def aims(self):
        out = []
        self.first = {}
        for k, (code, entry) in enumerate(AIM):
            gun, left, lturn = game_hands(self.model, self.disc[entry])[0]
            bar, ref = gun @ [-1.0, 0, 0], self.level[0] @ [-1.0, 0, 0]
            ang = math.asin(ref[1]) - math.atan2(bar[1], bar[2]) if k else 0.0
            rows = []
            for loc, hip in self.body:
                loc = self.tilted(loc, ang) if k else loc
                rows.append((hold(self.model, loc, hip, gun, self.seat(loc, hip, gun), self.level[1] + self.fore,
                                  self.level[2], self.poles), hip))
            self.first[k] = (rows[0], gun)
            data = self.build(rows, entry)
            self.say(code, entry, data, gun)
            out.append((code, entry, data))
        return out

    def say(self, code, entry, data, gun):
        rot, pos = P.fk(self.model, T.locals_of(self.model, data, 0, False))
        off = math.degrees(P.axis_angle(P.rotation_between(rot[10] @ [-1.0, 0, 0], gun @ [-1.0, 0, 0]))[1])
        print("0x%02x (entry 0x%02x): %d frames, %d bytes, the barrel %.2f deg off the game's, the butt %.0f mm off its "
              "place, the left hand %.0f mm off the gun" % (
                  code, entry, fcv.parse(data).max_frame, len(data), off,
                  np.linalg.norm(rot[2].T @ (pos[10] + rot[10] @ self.butt - pos[7]) - self.pocket),
                  np.linalg.norm(rot[10].T @ (pos[16] - pos[10]) - self.level[1] - self.fore)))

    def fires(self):
        """The recoil: each part's turn and the gun's way against the shot's first frame, laid on this aim; the left
        hand's slide the game's (the pump's). 40 game frames shown of the game's 45."""
        out = []
        s0, h0 = self.shot[0]
        r0, p0 = P.fk(self.model, (s0, h0))
        for k, (code, entry) in enumerate(FIRE):
            game = game_hands(self.model, self.disc[entry])
            (aim, hip), gun = self.first[k]
            _r, pa = P.fk(self.model, (aim, hip))
            n = len(game) - 1 - self.own
            rows = []
            for f in range(n + 1):
                x = SHOT_TIME(f) * (len(self.shot) - 1)
                i = min(int(x), len(self.shot) - 2)
                (la, ha), (lb, hb), w = self.shot[i], self.shot[i + 1], x - int(x)
                w = min(1.0, w) if x < len(self.shot) - 1 else 1.0
                sl = {q: slerp(la[q], lb[q], w) for q in la}
                sh = ha + (hb - ha) * w
                back = 1.0 - T.smooth((f - 34) / 6.0)  # home into the aim by frame 40
                loc = dict(aim)
                for q, m in sl.items():
                    if q in s0 and q in loc and q not in P.RELOAD_STILL and q not in (0, 5, 6, 7, 8, 9, 10, 11, 12, 13,
                                                                                        14, 15, 16):
                        loc[q] = slerp(loc[q], loc[q] @ (s0[q].T @ m), back)
                for q in (5, 11):
                    loc[q] = slerp(loc[q], loc[q] @ (s0[q].T @ sl[q]), back)
                rs, ps = P.fk(self.model, (sl, sh))
                # the gun against the chest in the remake's shot: how far it moved and turned since the first frame
                move = (rs[2].T @ (ps[10] - ps[2])) - (r0[2].T @ (p0[10] - p0[2]))
                kick = rs[10] @ r0[10].T
                kick = self.turn @ kick @ self.turn.T
                axis, ang = P.axis_angle(kick)
                tilt = P.rot_axis(axis, ang * back) if ang > 1e-6 else np.eye(3)
                if k:  # about the cross axis the same, the rest with the barrel's line
                    lift = P.rotation_between(self.level[0] @ [-1.0, 0, 0], gun @ [-1.0, 0, 0])
                    tilt = lift @ tilt @ lift.T
                g = tilt @ gun
                rot, pos = P.fk(self.model, (loc, hip))
                base = rot[2] @ (P.fk(self.model, (aim, hip))[0][2].T @ (pa[10] - pa[2])) + pos[2]
                hand = base + rot[2] @ (move * SHOT_WAY) * back
                # the butt never into the chest nor behind the shoulder's hollow
                b = rot[2].T @ (hand + g @ self.butt - pos[7])
                hand = hand + rot[2] @ np.array([min(0.0, self.pocket[0] + 12.0 - b[0]), 0.0,
                                                 max(0.0, self.pocket[2] - 5.0 - b[2])])
                left = game[min(f, len(game) - 1)][1] - game[0][1] + self.level[1] + self.fore
                rows.append((hold(self.model, loc, hip, g, hand, left, self.level[2], self.poles), hip))
            data = self.build(rows, entry)
            up = [math.degrees(math.asin(max(-1, min(1, (P.fk(self.model, r)[0][10] @ [-1.0, 0, 0])[1])))) for r in rows]
            print("0x%02x (entry 0x%02x): the shot, %d frames, %d bytes, the barrel %.0f..%.0f deg up" % (
                code, entry, n, len(data), min(up), max(up)))
            out.append((code, entry, data))
        return out

    def between(self, entry, n, a, b, weight):
        """From pose a to pose b ((locals, hips)): the body part by part, the gun against the chest, both hands on it."""
        ra, pa = P.fk(self.model, a)
        rb, pb = P.fk(self.model, b)
        ga, gb = ra[2].T @ ra[10], rb[2].T @ rb[10]
        ha, hb = ra[2].T @ (pa[10] - pa[2]), rb[2].T @ (pb[10] - pb[2])
        la, lb = ra[10].T @ (pa[16] - pa[10]), rb[10].T @ (pb[16] - pb[10])
        ta, tb = ra[10].T @ ra[16], rb[10].T @ rb[16]
        ea, eb = ({h: elbow_dir(r, p, h) for h in ARM} for r, p in ((ra, pa), (rb, pb)))
        rows = []
        for f in range(n + 1):
            w = weight(f)
            loc = {q: slerp(a[0].get(q, np.eye(3)), b[0].get(q, np.eye(3)), w) for q in self.order}
            hip = a[1] + (b[1] - a[1]) * w
            rot, pos = P.fk(self.model, (loc, hip))
            pol = {h: ea[h] + (eb[h] - ea[h]) * w for h in ARM}
            rows.append((hold(self.model, loc, hip, rot[2] @ slerp(ga, gb, w),
                              pos[2] + rot[2] @ (ha + (hb - ha) * w), la + (lb - la) * w, slerp(ta, tb, w), pol), hip))
        return self.build(rows, entry)

    def draw_down(self):
        body, hip = T.locals_of(self.model, self.stand, 0, False)
        arms, _h = T.locals_of(self.model, self.carry, 0, False)
        rest = ({q: (arms if 5 <= q <= 16 else body)[q] for q in self.order}, hip)
        aim = self.first[0][0]
        d = self.between(DRAW[1], fcv.parse(self.disc[DRAW[1]]).max_frame + self.own, rest, aim,
                         lambda f: T.smooth(f / 8.0))
        u = self.between(DOWN[1], 13 + self.own, aim, rest, lambda f: T.smooth(f / 12.0))
        print("the draw %d frames, %d bytes; the lowering %d frames, %d bytes" % (
            fcv.parse(d).max_frame, len(d), fcv.parse(u).max_frame, len(u)))
        return [DRAW + (d,), DOWN + (u,)]

    def reloads(self, level):
        """The game's reloads (their frames are the shells', the gun's and the sounds') out of the aim and back into it."""
        out = []
        for code, entry in RELOAD:
            n = fcv.parse(self.disc[entry]).max_frame
            a_loc, a_hip = T.locals_of(self.model, level, 0, False)
            rows = []
            for f in range(n + self.own + 1):
                g_loc, g_hip = T.locals_of(self.model, self.disc[entry], min(f, n), True)
                w = max(1.0 - T.smooth(f / 7.0), T.smooth((f - (n - 9)) / 8.0))
                rows.append(({q: slerp(g_loc[q], a_loc[q], w) for q in self.order}, g_hip + (a_hip - g_hip) * w))
            data = self.build(rows, entry, neck=False)
            print("0x%02x (entry 0x%02x): the reload, %d frames, %d bytes" % (code, entry, n + self.own, len(data)))
            out.append((code, entry, data))
        return out


def SHOT_TIME(f):
    """The remake's shot and pump (0..1) at the game's frame: the kick quicker, the pump with the game's (16..30)."""
    return float(np.interp(f, [0, 3, 14, 30, 40], SHOT_KEYS))


# (the remake turns the shoulder away for the pump further than this body does: all of its way put the stock into the chest)
SHOT_WAY = np.array([0.35, 0.75, 0.35])
SHOT_KEYS = [0.0, 0.05, 0.42, 0.80, 1.0]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for x in ("--leon", "--general", "--weapons", "--wep07"):
        ap.add_argument(x, required=True)
    ap.add_argument("--re6", help="the RE6 Movement mod's re6_combat/leon: its aim's body instead of the remake's")
    ap.add_argument("--gun", nargs=2, metavar=("IN", "OUT"))
    ap.add_argument("--raise", dest="raise_", type=float, default=0.0, help="mm the modded gun's butt sits higher")
    ap.add_argument("--fore", default="0,0,0", help="the left hand's place on the modded gun against the disc's (mm)")
    ap.add_argument("--lean", type=float, default=0.0, help="degrees the trunk leans into the gun (tactical())")
    ap.add_argument("--drop", type=float, default=0.0, help="mm the hips go down with it")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    _v, gen = R.read_motlist(Path(a.general))
    clip = [L.clip_of(a.weapons, "cha0_wp4100H.motlist.663", x, gen[0])
            for x in ("0160_hold_loop", "0500_shoot", "0510_shoot_after")]
    if a.re6:  # DevJunior, 22.12.2026: RE6's stand with a long gun; the shot and the pump stay the remake's (RE6's long
        # gun shot here is a rifle's), as turns laid on it
        import re6_movement_pack as M
        clip[0] = M.Library(a.re6, gen[0]).motion("aim_hold_ar")
    warc = U.Archive(Path(a.wep07).read_bytes(), ">")
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">BBH", r)[2]] for r in rows}

    def make(butt, raise_, fore, own):
        m = Maker(model, a.tolerance, warc, *clip, butt, raise_, fore, have[0x00], have[0x98], own, a.lean, a.drop)
        aims = m.aims()
        return aims + m.fires() + m.draw_down() + m.reloads(aims[0][2])

    new = make(butt_of(warc.entry(1)), 0.0, (0, 0, 0), 0)
    codes = {c for c, _e, _d in new}
    keep = [i for i, r in enumerate(rows) if r[0] not in codes]
    rows, steps = [rows[i] for i in keep], [steps[i] for i in keep]
    for code, _e, data in new:
        ents.append(data)
        rows.append(struct.pack(">BBHHHHH", code, 0, len(ents) - 1, fcv.parse(data).max_frame, 0xFFFF, 0xFFFF, 0))
        steps.append(b"\x00")
    L.write_move(Path(a.out), rows, ents, steps)
    if a.gun:
        raw = Path(a.gun[0]).read_bytes()
        garc = U.Archive(raw, ">")
        own = {e: d for _c, e, d in make(butt_of(garc.entry(1)), a.raise_, [float(x) for x in a.fore.split(",")], 1)}
        body = U.build_body([own.get(i, garc.entry(i)) for i in range(len(garc.offsets))], garc.types)
        Path(a.gun[1]).write_bytes(U.build_archive(garc, body))
        print("%s: %d bytes, its data %d (the game's place for a mod's weapon: %d)" % (
            a.gun[1], Path(a.gun[1]).stat().st_size, len(body), 0x100000 - 0x1000))


if __name__ == "__main__":
    main()
