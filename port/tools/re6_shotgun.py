#!/usr/bin/env python3
"""The shotgun as in Resident Evil 6 from the "RE6 Movement" mod (DevJunior, 31.12.2026: "también utiliza la de la escopeta y
sniper del mod, tiene que quedar bien"): its long guns' hold with the butt in the shoulder, the pump gun's shot
(aim_fire_sp) and its reload shell by shell (reload_sp).

    re6_shotgun.py IN/move.dat OUT/move.dat --re6 .../re6_combat/leon --leon pl00.drs --general LIST --wep07 wep07.drs

Replaced: the aims 0x9C..0x9E and 0x94..0x96, 0x42 / 0x48 / 0x4A (level, up, down), the shots 0x46 / 0x49 / 0x4B, the reloads
0x52 / 0x54 / 0x56 with the gun's own 0x53 / 0x55 / 0x57 and 0x58..0x5A; the draws 0x97, 0x40 and the lowerings 0x9F, 0x47 lead
into the new aim and out of it. The barrel keeps the game's line at each level.
RE6's clips fit the game's frames as they are: it pumps from frame 18 to 28 of 45 like the disc's gun (patch 1001 has the
sound at 20), and one shell takes 17 frames, the first is in at 28, the next at 45 (runtime/shells.cpp kLevel), the pump at the
end at 66. The gun stays in the right hand; the disc gun's shell (part 2) shows between the left hand's fingers.
Looking down RE6 bends his back until his chest lies flat (76 degrees; its camera is close): "aguas que se parte". Here the trunk
goes MOST far, the arms do the rest.
Mod and game files never go into the repository; this tool only reads and writes the paths given."""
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
import re6_movement_pack as M  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motlist as R  # noqa: E402
import shotgun_tactical as S  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import tmp_remake_moves as TM  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from re6_stand_walk import lift_head, mix  # noqa: E402
from shotgun_full_body import butt_of  # noqa: E402
from tools.motion import fcv, modelbin  # noqa: E402

MOST = 40.0  # degrees the chest leans forward at most
# level: the clip's tail, the aims' rows, the shot's
LEVELS = (("", (0x9C, 0x94, 0x42), 0x46), ("_high", (0x9D, 0x95, 0x48), 0x49), ("_low", (0x9E, 0x96, 0x4A), 0x4B))
# Leon's reload, the gun's; the game's frames for the clip's (60 a second): out of the aim, a shell in, the next one, the end
RELOADS = ((0x52, 0x53, (28, 45, 73)), (0x54, 0x55, (23, 39, 64)), (0x56, 0x57, (15, 26, 44)))
SOURCE = (50.0, 84.0, 152.0, 210.0)
PUMP_WAY = 118.7  # mm the disc gun's pump goes
FINGERS = np.array([112.0, -30.0, 22.0])  # from the left wrist to what thumb and finger hold, in the hand's axes


def pitch(v):
    return math.degrees(math.atan2(v[2], v[1]))


def lean(model, loc, level, hip, most=MOST):
    """The trunk of a clip that bends too far, taken between the level pose's and its own so that the chest leans `most`."""
    def at(w):
        t = dict(loc)
        for q in (1, 2):
            t[q] = mix(level[q], loc[q], w)
        return t
    if pitch(P.fk(model, (loc, hip))[0][2][:, 1]) <= most:
        return loc
    a, b = 0.0, 1.0
    for _i in range(24):
        c = (a + b) / 2
        if pitch(P.fk(model, (at(c), hip))[0][2][:, 1]) > most:
            b = c
        else:
            a = c
    return at(a)


class Gun:
    def __init__(self, model, lib, tol, have, butt):
        self.model, self.lib, self.tol, self.have, self.butt = model, lib, tol, have, butt
        old = have[0x9C]
        loc, hip = T.locals_of(model, old, 0, False)
        rot, pos = P.fk(model, (loc, hip))
        self.left = rot[10].T @ (pos[16] - pos[10]), rot[10].T @ rot[16]  # the left hand on the pump
        self.pocket = rot[2].T @ (pos[10] + rot[10] @ butt - pos[7])      # the butt from the shoulder's joint
        self.order = sorted({j.parts_no for j in fcv.parse(old).joints if j.parts_no not in L.HELD})
        self.hold = {t: self.fit("aim_hold_ar" + t, [0.0])[0] for t in ("", "_high", "_low")}

    def fit(self, name, frames):
        m = self.lib.motion(name)
        f = P.Fit(m, self.model, "leon", 2.0, self.tol, m.frames, True, frames=[min(m.frames, x) for x in frames])
        return [(dict(r[0]), np.asarray(r[1], float)) for r in f.rows]

    def seat(self, loc, hip, gun):
        """Both arms at the gun (its turn `gun`) with the butt in the shoulder."""
        rot, pos = P.fk(self.model, (loc, hip))
        hand = pos[7] + rot[2] @ self.pocket - gun @ self.butt
        self.arms(loc, hip, gun, hand, hand + gun @ self.left[0], gun @ self.left[1])

    def arms(self, loc, hip, gun, hand, other, turn):
        rot, _p = P.fk(self.model, (loc, hip))
        T.bend(self.model, loc, (hip,), 10, hand, rot[2] @ T.POLES[10], turn=gun)
        T.bend(self.model, loc, (hip,), 16, other, rot[2] @ T.POLES[16], turn=turn)

    def aim(self, tail, code):
        """The aim's rows: the pack's legs and barrel, RE6's body."""
        old = self.have[code]
        n = fcv.parse(old).max_frame
        rows = []
        body = self.hold[tail][0]
        for f in (0, n):
            legs, hip = T.locals_of(self.model, old, f, False)
            gun = P.fk(self.model, (legs, hip))[0][10] if f == 0 else gun
            loc = dict(legs)
            for q in range(1, 17):
                if q in body:
                    loc[q] = body[q]
            level = self.hold[""][0]
            loc = lean(self.model, loc, level, hip)
            if tail == "_low":  # neck as in the level aim: the head is turned below
                loc[3], loc[4] = level[3], level[4]
            rows.append((loc, hip))
        look = 0.65 * math.asin(max(-1.0, min(1.0, float((gun @ T.BARREL)[1])))) - math.radians(8.0)
        rows = lift_head(rows, self.model, look, math.radians(10.0))
        for loc, hip in rows:
            self.seat(loc, hip, gun)
        a, b = rows
        out = []
        for f in range(n + 1):  # he breathes: the pack's own sway of the hips' place, the rest still
            _l, hip = T.locals_of(self.model, old, f, False)
            out.append((dict(a[0]), hip))
        return out, gun

    def write(self, rows, held):
        return TM.build(self.model, self.tol, P.unwind(A.tidy_rows(self.model, rows), self.model), self.order, fcv.parse(held))

    def shot(self, tail, aim, gun):
        """RE6's shot against its own first frame, over the aim."""
        n = 45
        src = self.fit("aim_fire_sp", [2.0 * f for f in range(n + 1)])
        f0 = src[0]
        r0, p0 = P.fk(self.model, f0)
        base, _hip = aim[0]
        b0, q0 = P.fk(self.model, aim[0])
        share = {"": 1.0, "_high": 0.45, "_low": 1.0}[tail]
        l0 = r0[10].T @ (p0[16] - p0[10])
        way = [(r0[10].T @ np.zeros(3))]
        rows, back, up = [], [], []
        low = min((P.fk(self.model, r)[0][10].T @ (P.fk(self.model, r)[1][16] - P.fk(self.model, r)[1][10]) - l0)[0] * -1 for r in src)
        for f, (loc, hip) in enumerate(src):
            w = min(1.0, T.smooth((n - f) / 5.0)) * share
            r, p = P.fk(self.model, (loc, hip))
            now = dict(base)
            for q in (1, 2, 3, 4):
                now[q] = base[q] @ mix(np.eye(3), f0[0][q].T @ loc[q], w)
            hp = aim[min(f, len(aim) - 1)][1]
            c, at = P.fk(self.model, (now, hp))
            # the gun's turn and way against the chest
            d = (r[2].T @ r[10]) @ (r0[2].T @ r0[10]).T
            g = c[2] @ mix(np.eye(3), d, w) @ b0[2].T @ gun
            dw = r[2].T @ (p[10] - p[7]) - r0[2].T @ (p0[10] - p0[7])
            hand = at[7] + c[2] @ (b0[2].T @ (q0[10] - q0[7]) + dw * w)
            slide = r[10].T @ (p[16] - p[10]) - l0
            along = max(0.0, slide[0]) / max(1.0, -low) * PUMP_WAY if 17 <= f <= 29 else 0.0
            back.append(along)
            self.arms(now, hp, g, hand, hand + g @ (self.left[0] + np.array([along, 0.0, 0.0])), g @ self.left[1])
            up.append(math.degrees(math.asin(max(-1.0, min(1.0, (g @ T.BARREL)[1])))))
            rows.append((now, hp))
        print("  the shot%s: the barrel %.0f, at most %.0f; the pump's way %s" % (tail, up[0], max(up), np.round(back[17:30]).astype(int).tolist()))
        return rows, back

    def reload(self, code, gun_code, marks, aim, gun):
        a, b, c = marks
        n = fcv.parse(self.have[code]).max_frame
        at = []
        for f in range(n + 1):  # (the clip's loop ends in the pose the end begins with: 84 = 50 = 152)
            at.append(f / a * SOURCE[0] if f <= a else SOURCE[0] + (f - a) / (b - a) * (SOURCE[1] - SOURCE[0]) if f <= b
                      else min(SOURCE[3], SOURCE[2] + (f - b) / (c - b) * (SOURCE[3] - SOURCE[2])))
        src = self.fit("reload_sp", at)
        hold = self.hold[""]
        rh, ph = P.fk(self.model, hold)
        base = aim[0]
        ra, pa = P.fk(self.model, base)
        turn = rh[10].T @ gun                    # the game's gun in RE6's hand
        shift = ra[2].T @ (pa[10] - pa[7]) - rh[2].T @ (ph[10] - ph[7])
        k = c / 73.0
        ins = [a, b]
        # the fingers at the gun's port as a shell goes in
        def tip_of(r, p):
            return p[16] + r[16] @ FINGERS
        r, p = P.fk(self.model, src[a])
        g = r[10] @ turn
        port = S.PORT * np.array([1.0, 1.0, 1.0])
        miss = port - g.T @ (tip_of(r, p) - p[10])
        rows, tips, pump = [], [], []
        l_hold = None
        for f, (loc, hip) in enumerate(src):
            w = min(T.smooth(f / (7.0 * k)), T.smooth((c - f) / (8.0 * k))) if f < c else 0.0
            legs = aim[min(f, len(aim) - 1)]
            now = dict(base[0])
            for q in range(1, 5):
                now[q] = mix(base[0][q], loc[q], w)
            hp = legs[1]
            r, p = P.fk(self.model, (loc, hip))
            o, pos = P.fk(self.model, (now, hp))
            g_re6 = o[2] @ r[2].T @ r[10] @ turn
            g = mix(o[2] @ ra[2].T @ gun, g_re6, w)
            if w == 0.0:
                g = gun
            hand = pos[7] + o[2] @ (mix_v(ra[2].T @ (pa[10] - pa[7]), r[2].T @ (p[10] - p[7]) + shift * 0.35, w))
            g0 = r[10] @ turn
            rel = g0.T @ (p[16] - p[10])
            tip = g0.T @ (tip_of(r, p) - p[10])
            near = 1.0 - T.smooth((np.linalg.norm(tip - (port - miss)) - 40.0) / 260.0)
            rel = rel + miss * near
            # its two strokes of the pump at the end, on the game's gun
            e = (at[f] - 180.0)
            slide = 0.0
            on = T.smooth((at[f] - 168.0) / 12.0) if at[f] >= SOURCE[2] and f > b else 0.0
            if on > 0.0:
                slide = PUMP_WAY * T.smooth(e / 14.0) * (1.0 - T.smooth((e - 17.0) / 9.0)) if e > 0 else 0.0
                rel = rel * (1 - on) + (self.left[0] + np.array([slide, 0.0, 0.0])) * on
            lturn = g0.T @ r[16]
            lturn = mix(lturn, self.left[1], on)
            pump.append(slide)
            rel = self.left[0] * (1 - w) + rel * w if on < 1.0 else rel
            lturn = mix(self.left[1], lturn, w) if on < 1.0 else self.left[1]
            self.arms(now, hp, g, hand, hand + g @ rel, g @ lturn)
            rows.append((now, hp))
            rr, pp = P.fk(self.model, (now, hp))
            tips.append(rr[10].T @ (tip_of(rr, pp) - pp[10]))
        d = [np.linalg.norm(tips[i] - port) for i in ins]
        gap = max(np.linalg.norm(P.fk(self.model, u)[1][q] - P.fk(self.model, v)[1][q]) for u, v in zip(rows[1:], rows) for q in (10, 16))
        same = max(np.linalg.norm(P.fk(self.model, rows[a])[1][q] - P.fk(self.model, rows[b])[1][q]) for q in (4, 10, 16))
        print("  the reload 0x%02x: %d frames, the fingers %.0f / %.0f mm from the port as a shell goes in, the two poses %.0f mm "
              "apart, a hand at most %.0f mm a frame" % (code, n, d[0], d[1], same, gap))
        # the shell shows from the belt until it is in
        show = [a - 12 * k <= f <= a + 1 or a + 7 * k <= f <= b + 1 for f in range(n + 1)]
        return rows, np.array(tips), show, pump


def mix_v(a, b, w):
    return a * (1 - w) + b * w


def gun_motion(old, pump=None, tips=None, show=None, frames=None):
    """The gun's own: its part 0 at rest in the hand, the pump `pump` mm back, the shell at `tips`."""
    m = fcv.parse(old)
    n = frames or m.max_frame
    m.max_frame = n
    seat = [j for j in m.joints if j.parts_no == 1 and j.kind == 4]
    m.joints = [j for j in m.joints if j.parts_no not in (0, 1, S.SHELL)]
    for j in m.joints:
        for ax in j.axes:
            S.hold(ax, n)
    import re_motion_retarget as RT
    pumpj = fcv.Joint(kind=4, channel=0, fcc_type=0, parts_no=1)
    first = np.array([ax.keys[0][0] for ax in seat[0].axes], float) if seat else np.array([-484.9, -21.4, 32.3])
    way = np.array([first + [x, 0, 0] for x in (pump if pump is not None else [0.0] * (n + 1))])
    pumpj.axes = [RT.axis_keys_pos(way[:, i], 1.0) for i in range(3)]
    m.joints = S.part0([np.eye(3)] * (n + 1), np.zeros((n + 1, 3))) + [pumpj] + m.joints
    m.joints += S.shell_joints(tips if tips is not None else np.zeros((n + 1, 3)), show or [False] * (n + 1))
    m.layout = list(range(len(m.joints)))
    return fcv.serialise(m)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    for a in ("--re6", "--leon", "--general", "--wep07"):
        ap.add_argument(a, required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    model = modelbin.parse(U.Archive(Path(a.leon).read_bytes(), ">").entry(0))
    model.check_tree()
    _v, ms = R.read_motlist(Path(a.general))
    lib = M.Library(a.re6, next(m for m in ms if m.name.endswith("0160_stand_loop")))
    rows, ents, steps = L.read_move(Path(a.pack))
    have = {r[0]: ents[struct.unpack_from(">H", r, 2)[0]] for r in rows}
    disc = U.Archive(Path(a.wep07).read_bytes(), ">")
    gun = Gun(model, lib, a.tolerance, have, butt_of(disc.entry(1)))
    new = {}
    level = None
    for tail, codes, shot in LEVELS:
        for code in codes:
            if code not in have:
                continue
            aim, turn = gun.aim(tail, code)
            new[code] = gun.write(aim, have[code])
            if code == codes[-1]:
                r, _p = P.fk(model, aim[0])
                print("aim%s: the chest leans %.0f, the barrel %s" % (tail, pitch(r[2][:, 1]), np.round(turn @ T.BARREL, 2)))
                rs, back = gun.shot(tail, aim, turn)
                new[shot] = gun.write(rs, have[shot])
                if not tail:
                    level = aim, turn
                    pump = back
    for code, own, marks in RELOADS:
        rs, tips, show, slide = gun.reload(code, own, marks, *level)
        new[code] = gun.write(rs, have[code])
        n = fcv.parse(have[own]).max_frame
        pad = lambda v: list(v[:n + 1]) + [v[-1]] * (n + 1 - len(v[:n + 1]))
        new[own] = gun_motion(have[own], pad(slide), np.array(pad(tips)), pad(show))
    new[0x58] = gun_motion(have[0x58], pump, frames=45)
    new[0x5A] = gun_motion(have[0x5A], pump, frames=45)
    new[0x59] = gun_motion(have[0x59])
    end = level[0][0][0]
    for code in (0x97, 0x40, 0x9F, 0x47):  # into the aim and out of it
        if code not in have:
            continue
        n = fcv.parse(have[code]).max_frame
        rs = []
        for f in range(n + 1):
            loc, hip = T.locals_of(model, have[code], f, False)
            w = T.smooth(f / (n * 0.8)) if code in (0x97, 0x40) else 1.0 - T.smooth(f / (n * 0.8))
            rs.append(({q: mix(loc[q], end[q], w) if 1 <= q <= 16 and q in end else loc[q] for q in loc}, hip))
        new[code] = gun.write(rs, have[code])
    for i, r in enumerate(rows):
        if r[0] in new:
            e = struct.unpack_from(">H", r, 2)[0]
            data = new[r[0]]
            last = fcv.parse(data).max_frame
            ents.append(data + bytes(-len(data) % 32))
            rows[i] = r[:2] + struct.pack(">HH", len(ents) - 1, last) + r[6:]
    L.write_move(Path(a.out), rows, ents, steps)
    print("%s: %d rows, %d bytes" % (a.out, len(rows), Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
