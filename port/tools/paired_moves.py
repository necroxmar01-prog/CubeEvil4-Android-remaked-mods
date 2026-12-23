#!/usr/bin/env python3
"""Finishers put together here, for which no game's pair is at hand (DevJunior, 22.12.2026): the stunned Ganado's own tool torn
out of his hand and swung at his head (tool-h, one-handed across) or down on it (tool-v, both hands), and the running takedown
that swings once round his neck (fly). Added to a finish.dat (runtime/finisher.cpp).

    paired_moves.py IN.dat OUT.dat --melee MELEE.dat --re6 DIR --leon pl00.drs --ganado em10.drs:440 --general LIST

What moves them is captured motion wherever there is any: the grab and the pull are RE6's throw (finisher_throw) mirrored, so
that it takes the right arm, where the Ganados hold their tools; the swing across is the first of the hatchet's combo
(MELEE.dat 18), the blow with both hands RE6's melee_pursuit_both_h; the falls are those of finishers in IN.dat; the takedown
begins and ends as RE6's finisher_down. Made here: the steps between them (feet planted and lifted one after the other), the
hands on the haft, the blow put on the head, and the turn round the neck."""
import argparse
import math
import struct
from pathlib import Path

import numpy as np

import re6_movement_pack as M
import re6_moves_pack as K
import re9_finisher_pack as P
import re_motion_retarget as RT
import re_motlist as R
import uhd_skin_convert as U
from paired_pose import ARM, LEG, Body, Take, mix, smooth, turn
from tools.motion import fcv, modelbin

HEAD = np.array([-430.0, -21.0, 175.0])   # the axe's head and its haft's end, in the hand that holds it (em10WeaponSet)
HAFT = np.array([68.0, -21.0, -96.0])
FREE = (1, 17)
SWAP = {**{a: a + 6 for a in range(5, 11)}, **{a: a - 6 for a in range(11, 17)}, **{a: a + 4 for a in range(18, 22)},
        **{a: a - 4 for a in range(22, 26)}}
S = np.diag([-1.0, 1.0, 1.0])
UP = np.array([0.0, 1.0, 0.0])


def mirrored(pose):
    n = len(pose["loc"]) + 1
    loc = {}
    for p in range(1, n):
        q = SWAP.get(p, p)
        loc[p] = S @ pose["loc"][q if q in pose["loc"] else p] @ S
    return {"hip": S @ pose["hip"], "loc": loc}


def yaw_of(R3):
    return math.atan2(R3[0, 2], R3[2, 2])


def lerp(a, b, t):
    return a + (b - a) * t


def ramp(f, a, b):
    return smooth((f - a) / float(b - a))


def bump(f, a, top, b):
    return ramp(f, a, top) if f <= top else 1.0 - ramp(f, top, b)


class Studio:
    def __init__(self, a):
        raw = Path(a.src).read_bytes()
        n = struct.unpack_from(">I", raw)[0]
        at = list(struct.unpack_from(">%dI" % n, raw, 16)) + [len(raw)]
        self.ents = [raw[at[i]:at[i + 1]] for i in range(n)]
        self.tags = [raw[16 + 4 * n + 4 * i:20 + 4 * n + 4 * i].rstrip(b"\0").decode() for i in range(n)]
        self.rows = [self.ents[0][8 + 72 * i:80 + 72 * i] for i in range(struct.unpack_from(">I", self.ents[0], 4)[0])]
        self.name = lambda r: r[44:60].rstrip(b"\0").decode()
        mel = Path(a.melee).read_bytes()
        n = struct.unpack_from(">I", mel)[0]
        at = list(struct.unpack_from(">%dI" % n, mel, 16)) + [len(mel)]
        self.slash = fcv.parse(mel[at[18]:at[19]])

        def model_of(spec):
            path, _, ent = spec.partition(":")
            return modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
        self.lm, self.gm = model_of(a.leon), model_of(a.ganado)
        self.L, self.G = Body(self.lm), Body(self.gm)
        _v, gen = R.read_motlist(Path(a.general))
        lib = K.Joined(Path(a.re6) / "leon", gen[0])
        foe = M.Library(Path(a.re6) / "enemies/ch1c0z0", gen[0])
        self.smash = fcv.parse(K.solo(lib, self.lm, "melee_pursuit_both_h", 0.004)[1])
        fit = P.Fit(foe.motion("stun_body"), self.gm, "ganado", 2.0, 0.004, 240, True)
        self.stun = fit.motion(fit.scale)

    def pair(self, name):
        """The two motions of a finisher of IN.dat and where its Ganado starts."""
        r = next(r for r in self.rows if self.name(r) == name)
        li, ei, _s = struct.unpack_from(">3H", r, 8)
        x, z, _a, h = struct.unpack_from(">4f", r, 28)
        return fcv.parse(self.ents[li]), fcv.parse(self.ents[ei]), np.array([x, 0, z]), h


def steps(body, poses, a, b, first="l", lift=70.0):
    """Frames a..b: the ankles go from where they stand on frame a to where they are on b, one after the other."""
    start, end = body.fk(poses[a])[1], body.fk(poses[b])[1]
    rs, re = body.fk(poses[a])[0], body.fk(poses[b])[0]
    mid = (a + b) / 2.0
    for f in range(a + 1, b):
        for side in "lr":
            u, m, e = LEG[side]
            t = ramp(f, a, mid + 1) if side == first else ramp(f, mid - 1, b)
            go = lerp(start[e], end[e], t) + UP * lift * math.sin(math.pi * t)
            poses[f] = body.reach(poses[f], LEG[side], go)
            rot = body.fk(poses[f])[0]
            poses[f]["loc"][e] = rot[m].T @ mix(rs[e], re[e], t)


def ease(body, poses, a, b):
    """Frames between a and b filled in from the two poses there."""
    for f in range(a + 1, b):
        poses[f] = body.blend(poses[a], poses[b], smooth((f - a) / float(b - a)))


def join(body, before, after, at, over):
    """The pose of `after` with what `before` leaves at `at` fading out over `over` frames."""
    def g(f):
        w = 1.0 - smooth((f - at) / float(over))
        return body.blend(after(f), before(f), w)
    return g


def tool_grab(st, last):
    """RE6's throw mirrored up to the pull (frames 0..last): Leon has the Ganado's right arm."""
    lt, et, o, h = st.pair("r6-throw")
    lp = [mirrored(st.L.sample(lt, f)) for f in range(last + 1)]
    gp = [mirrored(st.G.sample(et, f, o, h)) for f in range(last + 1)]
    return lp, gp


def tool_pair(st, two):
    L, G = st.L, st.G
    grab, wind = 24, 31                       # his hand comes off the haft; Leon's step into the swing is over
    lp, gp = tool_grab(st, 34)
    # the pull slackens after the hand is off: the Ganado reels on into his stun
    gr, gq = G.fk(gp[grab + 4])
    clip = st.smash if two else st.slash
    hit_src = 20.2 if two else 9.8
    # source frame of the swing per frame: a weighty wind-up, the blow at the clip's own speed
    if two:
        keys = [(0, 4), (6, 9), (11, 16), (16, 20.2), (20, 21.2), (27, 23), (34, 40), (46, 60), (58, 74)]
    else:
        keys = [(0, 2.5), (6, 5), (10, 9.8), (13, 12.5), (22, 20), (30, 23)]
    src = lambda f: float(np.interp(f - wind, [k[0] for k in keys], [k[1] for k in keys]))
    hit = wind + next(k[0] for k in keys if k[1] == hit_src)
    total = wind + keys[-1][0] + (0 if two else 12)
    # the Ganado until the hit
    stun_at = 60
    gh = yaw_of(gr[1])
    base = G.sample(st.stun, stun_at)
    bh = yaw_of(G.fk(base)[0][1])
    foot = (gq[20] + gq[24]) / 2 * [1, 0, 1]

    def reel(f):
        q = G.sample(st.stun, stun_at + (f - grab) * 1.0, (0, 0, 0), 0.0)
        p = G.fk(q)[1]
        c = (p[20] + p[24]) / 2 * [1, 0, 1]
        Y = RT.rot_y(gh - bh)
        return G.moved(q, Y, c, foot - c)
    gs = {f: gp[f] for f in range(grab + 5)}
    for f in range(grab + 5, hit + 1):
        w = ramp(f, grab + 4, hit - 1)
        q = G.blend(gp[min(f, 34)] if f <= 34 else gp[34], reel(f), w)
        gs[f] = q
    steps(G, gs, grab + 4, hit, first="r", lift=45.0)
    head = G.fk(gs[hit])
    goal = head[1][4] + head[0][4] @ np.array([0, 90.0, 20.0])
    # Leon's swing, put where the axe's head meets his
    hip = lp[grab][("hip")]
    face = math.atan2(goal[0] - hip[0], goal[2] - hip[2])

    def swing(s, f, origin, heading):
        """The clip's pose; with both hands the haft led by the wrist: back over him, level at the blow, then down."""
        q = L.sample(clip, s, origin, heading)
        if two:
            tilt = float(np.interp(f - hit, [-12, -5, -2, 0, 5, 12, 24], [135, 130, 75, 8, -22, -38, -20]))
            w = ramp(f, wind - 4, wind + 3) * (1 - ramp(f, hit + 16, hit + 30))
            H = RT.rot_y(heading)
            rot = L.fk(q)[0][10]
            d = H @ np.array([0, math.sin(math.radians(tilt)), math.cos(math.radians(tilt))])
            now = rot @ (HEAD - HAFT)
            q = L.spin(q, 10, mix(np.eye(3), P.rotation_between(now, d * np.linalg.norm(now)), w))
        return q

    def reach_at(heading):
        rot, pos = L.fk(swing(hit_src, hit, (0, 0, 0), heading))
        return pos[10] + rot[10] @ HEAD
    away = reach_at(0.0)
    heading = face - math.atan2(away[0], away[2])
    if two:
        heading = face
    org = (goal - reach_at(heading)) * [1, 0, 1]
    ls = {f: lp[f] for f in range(grab + 1)}
    for f in range(wind, total + 1):
        ls[f] = swing(src(f), f, org, heading)
    ease(L, ls, grab, wind)
    steps(L, ls, grab, wind, first="l")
    off = np.linalg.norm((ls[wind]["hip"] - ls[grab]["hip"])[[0, 2]])
    # the blow's height: the hand led so that the axe's head meets his
    rot, pos = L.fk(ls[hit])
    miss = goal - (pos[10] + rot[10] @ HEAD)
    print("the head at %s, the tool led there by %s mm" % (goal.round(), miss.round()))
    for f in range(wind, total + 1):
        w = bump(f, hit - 5, hit, hit + 7)
        if w > 0:
            p = L.fk(ls[f])[1]
            ls[f] = L.reach(ls[f], ARM["r"], p[10] + miss * w)
        if two:  # the left hand under the right one on the haft, let go once he straightens
            w = ramp(f, wind - 1, wind + 4) * (1 - ramp(f, hit + 14, hit + 26))
            rot, p = L.fk(ls[f])
            hold = p[10] + rot[10] @ np.array([85.0, -10.0, -105.0])
            ls[f] = L.reach(ls[f], ARM["l"], hold, w=w)
    # the Ganado from the hit on
    if two:
        _l, et, _o, _h = st.pair("r6-counter")
        fs, fe, pace, spin = 98, 136, 1.4, math.radians(12)
    else:
        _l, et, _o, _h = st.pair("c3c-wp4100")
        fs, fe, pace, spin = 30, 78, 1.0, 0.0
    q0 = G.sample(et, fs)
    r0, p0 = G.fk(q0)
    r1, p1 = G.fk(gs[hit])
    turn0 = yaw_of(r1[1]) - yaw_of(r0[1])
    if not two:  # the blow whirls him round (the way it pushes) onto his back, away from Leon
        spin = math.remainder(heading + math.pi + math.radians(-20) - yaw_of(r1[1]), 2 * math.pi)
        spin -= 2 * math.pi if spin > 0 else 0
        print("whirled by %.0f degrees" % math.degrees(spin))
    c = (p0[20] + p0[24]) / 2 * [1, 0, 1]
    to = (p1[20] + p1[24]) / 2 * [1, 0, 1]
    end = max(total, hit + int(math.ceil((fe - fs) / pace)))
    for f in range(hit + 1, end + 1):
        q = G.sample(et, min(fe, fs + (f - hit) * pace))
        q = G.moved(q, RT.rot_y(turn0 + spin * (ramp(f, hit, hit + 14) if two else math.sin(math.pi / 2 * min(1.0, (f - hit) / 15.0)))), c, to - c)
        k = bump(f, hit - 1, hit + 3, hit + 14)
        q = G.blend(q, gs[hit], 1 - ramp(f, hit, hit + 4))
        if two:
            q = G.spin(q, 3, turn(G.fk(q)[0][2][:, 0], 42 * k))
            q = G.spin(q, 2, turn(G.fk(q)[0][2][:, 0], 16 * k))
        else:
            q = G.spin(q, 3, turn(UP, 48 * k))
            q = G.spin(q, 2, turn(UP, 22 * k))
        gs[f] = q
    down = hit + (int(36 / pace) if two else 20)
    lp = [ls[f] for f in range(total + 1)]
    gp = [gs[f] for f in range(end + 1)]
    return lp, gp, dict(hit=hit, down=down, cancel=min(total - 2, hit + 20), take=22, step=off)


def fly_pair(st):
    """Out of the run a leap at the neck, once round it with the legs swung out, and down with him in the headlock."""
    L, G = st.L, st.G
    lt, et, o, h = st.pair("r6-back")
    # the capture's world: the Ganado at o faces +z, Leon comes from behind him. Here he comes from the front: his run-up is
    # turned round the Ganado, and the swing brings him to where the capture has him
    jump, fall = 8, 30
    cut = 16                                   # the capture's frame the swing ends on
    shift = fall - cut
    gsrc = lambda f: float(np.interp(f, [0, jump, fall], [0, 5, cut])) if f <= fall else f - shift
    total, gend = lt.max_frame + shift, et.max_frame + shift
    neck_of = lambda q: G.fk(q)[1][3]
    gs = {}
    for f in range(gend + 1):
        gs[f] = G.sample(et, gsrc(f), o, h)
    foot = G.fk(gs[0])[1]
    mid = (foot[20] + foot[24]) / 2 * [1, 0, 1]
    turnback = turn(UP, 180)
    ls = {}
    for f in range(jump + 1):
        q = L.sample(lt, f * 7.0 / jump)
        ls[f] = L.moved(q, turnback, neck_of(gs[f]) * [1, 0, 1], (0, 0, 0))
    a, b = ls[jump], L.sample(lt, cut)
    na, nb = neck_of(gs[jump]), neck_of(gs[fall])
    ra, rb = L.fk(a)[0][1], L.fk(b)[0][1]
    # both ends as the swing's angle 0: the body's place off the neck and its turn, the way between them once round
    ha, hb = a["hip"] - na, b["hip"] - nb
    ang = lambda v: math.atan2(v[0], v[2])
    aa, ab = ang(ha), ang(hb)
    sweep = math.remainder(ab - aa, 2 * math.pi)
    while sweep > -math.radians(270):  # all the way round him
        sweep -= 2 * math.pi
    print("fly: from %.0f degrees, swinging through %.0f" % (math.degrees(aa), math.degrees(sweep)))
    rada, radb = np.hypot(ha[0], ha[2]), np.hypot(hb[0], hb[2])
    fa, fb = RT.rot_y(aa).T, RT.rot_y(ab).T    # the bodies seen from the neck's side they are on
    for f in range(jump + 1, fall):
        t = (f - jump) / float(fall - jump)
        w = smooth(t) * 0.75 + t * 0.25
        th = aa + sweep * w
        Y = RT.rot_y(th)
        q = L.blend({"hip": a["hip"], "loc": {**a["loc"], 1: fa @ a["loc"][1], 17: fa @ a["loc"][17]}},
                    {"hip": b["hip"], "loc": {**b["loc"], 1: fb @ b["loc"][1], 17: fb @ b["loc"][17]}}, smooth(t))
        out = min(1.0, 1.25 * math.sin(math.pi * t) ** 2)
        rad = lerp(lerp(rada, radb, t), 430, out)
        y = lerp(lerp(ha[1], hb[1], t), -250, out)
        neck = neck_of(gs[f])
        # laid out: the trunk leans away from the neck, the legs thrown out behind it
        q["loc"][1] = Y @ q["loc"][1]
        q["loc"][17] = Y @ q["loc"][17]
        rad_dir = Y @ np.array([0, 0, 1.0])
        q["hip"] = neck + rad_dir * rad + UP * y
        side = Y @ np.array([1.0, 0, 0])
        rot, pos = L.fk(q)
        # the hips' down axis turned out from the neck, so the legs sweep round at the height of his waist
        want = rad_dir * 0.93 - UP * 0.30 + side * 0.22
        legs = -rot[17][:, 1]
        Rl = mix(np.eye(3), P.rotation_between(legs, want), out)
        q["loc"][17] = Rl @ q["loc"][17]
        trunk = rot[1][:, 1]
        up = (neck + UP * 60) - q["hip"]
        Rt = mix(np.eye(3), P.rotation_between(trunk, up), out)
        q["loc"][1] = Rt @ q["loc"][1]
        for s_, spread, bend in (("r", 24, 22), ("l", -30, 48)):  # scissored: one leg long, the other drawn up
            u, m, _e = LEG[s_]
            rot, _p = L.fk(q)
            q = L.spin(q, u, turn(UP, spread * out))
            rot, _p = L.fk(q)
            q["loc"][m] = mix(q["loc"][m], turn([1, 0, 0], bend), out)
        ls[f] = q
    for f in range(fall, total + 1):
        ls[f] = L.sample(lt, f - shift)
    for _pass in range(4):  # his run goes over into the swing, no stop at the neck
        was = {f: ls[f]["hip"] for f in range(jump - 4, jump + 6)}
        for f in range(jump - 3, jump + 5):
            ls[f] = dict(ls[f], hip=(was[f - 1] + 2 * was[f] + was[f + 1]) / 4)
    # his arms round the neck while he swings: the right one round it, the left hand to his own wrist
    for f in range(jump - 3, fall + 3):
        w = min(ramp(f, jump - 4, jump + 1), 1 - ramp(f, fall - 3, fall + 3))
        rot, pos = G.fk(gs[f])
        n = lerp(pos[3], pos[4], 0.4)
        _r, lpos = L.fk(ls[f])
        toward = (lpos[0] - n) * [1, 0, 1]
        toward = toward / max(1.0, np.linalg.norm(toward))
        across = np.cross(UP, toward)
        ls[f] = L.reach(ls[f], ARM["r"], n - toward * 95 + across * 60, pole=across * -1 + UP * 0.5, w=w)
        ls[f] = L.reach(ls[f], ARM["l"], n - toward * 60 - across * 95, pole=across - UP * 0.2, w=w)
    # the Ganado pulled about by the weight on his neck: he leans after it, turns a little with it, his arms fly out
    for f in range(jump - 1, fall + 1):
        t = min(1.0, max(0.0, (f - jump) / float(fall - jump)))
        w = bump(f, jump - 2, (jump + fall) // 2, fall)
        d = (ls[f]["hip"] - neck_of(gs[f])) * [1, 0, 1]
        d /= max(1.0, np.linalg.norm(d))
        q = G.spin(gs[f], 1, turn(np.cross(UP, d), 17 * w))
        q = G.spin(q, 2, turn(UP, 16 * math.sin(2 * math.pi * t) * -1))
        for s_, sg in (("r", -1), ("l", 1)):
            u = ARM[s_][0]
            side = G.fk(q)[0][2] @ np.array([sg, 0.25, 0.1])
            arm = G.fk(q)[1]
            now = arm[ARM[s_][1]] - arm[u]
            q = G.spin(q, u, mix(np.eye(3), P.rotation_between(now, side), 0.55 * w))
        moved = neck_of(q) - neck_of(gs[f])
        gs[f] = q
        ls[f] = dict(ls[f], hip=ls[f]["hip"] + moved * (1 if f > jump else ramp(f, jump - 3, jump + 1)))
    # into Leon's frame: he starts at 0 facing +z
    lp, gp = [ls[f] for f in range(total + 1)], [gs[f] for f in range(gend + 1)]
    return lp, gp, dict(hit=26 + shift, down=33 + shift, cancel=total - 4, take=0, step=0.0)


def ground(body, poses, slack=12.0):
    """No joint under the floor: the body lifted by what is missing."""
    worst = 0.0
    for i, q in enumerate(poses):
        d = body.low(q)
        if d < -slack:
            worst = min(worst, d)
    return worst


def turned(poses, body, yaw, org):
    H = RT.rot_y(-yaw)
    return [body.moved(q, H, org, -np.array(org)) for q in poses]


def unwrap_yaw(body, poses):
    """The heading of a body per frame: its trunk's, kept from flipping while it lies or flies."""
    return np.unwrap([yaw_of(body.fk(q)[0][17]) for q in poses])


def finished(st, name, kind, flags, lp, gp, at):
    L, G = st.L, st.G
    # Leon's own heading: his start's, his end's; between them straight over the frames he is on (the rest is his body's)
    ly = unwrap_yaw(L, lp)
    y0 = float(yaw_of(L.fk(lp[0])[0][17]))
    org = lp[0]["hip"] * [1, 0, 1]
    lp, gp = turned(lp, L, y0, org), turned(gp, G, y0, org)
    end = math.remainder(ly[-1] - ly[0], 2 * math.pi)
    n = len(lp) - 1
    a, b = at.get("turn", (int(n * 0.55), n - 6))
    lt = Take(L, lp, [end * ramp(f, a, b) for f in range(n + 1)])
    gy = yaw_of(G.fk(gp[0])[0][17])
    gt = Take(G, gp, [gy] * len(gp))
    o = gt.start - lt.start
    ne = len(gp)
    seq = P.sequence(ne, at["hit"], at["down"])
    hip, neck = [RT.rot_y(-gy) @ (G.fk(gp[0])[1][k] - gt.start) for k in (0, 4)]
    ldata, gdata = lt.data(), gt.data()
    first = len(st.ents)
    st.ents += [ldata, gdata, seq]
    st.tags += ["FCV", "FCV", "SEQ"]
    st.rows.append(struct.pack(">BB6sHHHH6H4f16s3f", kind, flags, bytes(6), first, first + 1, first + 2, at["take"], n, ne - 1, 0,
                               at["hit"], at["down"], at["cancel"], o[0], o[2], -math.atan2(o[0], o[2]), gy, name.encode(),
                               hip[0], hip[2], math.atan2(neck[0] - hip[0], neck[2] - hip[2])))
    print("%-7s Leon %d frames (%d bytes), the Ganado %d (%d bytes) at (%.0f, %.0f) heading %.0f; hit %d, down %d; Leon's step "
          "%.0f mm; under the floor %.0f / %.0f mm" % (name, n, len(ldata), ne - 1, len(gdata), o[0], o[2], math.degrees(gy),
                                                       at["hit"], at["down"], at["step"], ground(L, lp), ground(G, gp)))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("src")
    ap.add_argument("dst")
    for x in ("--melee", "--re6", "--leon", "--ganado", "--general"):
        ap.add_argument(x, required=True)
    a = ap.parse_args()
    st = Studio(a)
    st.rows = [r for r in st.rows if st.name(r) not in ("tool-h", "tool-v", "fly")]
    finished(st, "tool-h", 14, 0, *tool_pair(st, False))
    finished(st, "tool-v", 14, 0, *tool_pair(st, True))
    finished(st, "fly", 15, 0, *fly_pair(st))
    st.ents[0] = b"FIN2" + struct.pack(">I", len(st.rows)) + b"".join(st.rows)
    data = P.dat(list(zip(st.tags, st.ents)))
    Path(a.dst).write_bytes(data)
    print("%s: %d bytes, %d finishers" % (a.dst, len(data), len(st.rows)))


if __name__ == "__main__":
    main()
