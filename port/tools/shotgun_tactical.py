#!/usr/bin/env python3
"""The shotgun of a mod handled the way RE9 handles its semi-automatic one (DevJunior, 22.12.2026, his video): the shot
kicks the barrel up and it settles without a pump; the reload hangs the gun on the left hand, the stock over the right
shoulder and the barrel down, while the right hand fetches the shells and feeds them.

usage: shotgun_tactical.py IN.drs OUT.drs --leon pl00.drs[:entry]

Hand-keyed after the video: no motion of that game is read. IN is a mod's finished wep07.drs (shotgun_full_body.py,
support_elbow.py); its aims are kept and every motion here starts from them and ends in them.
- Leon's shots 0x1A / 0x1D / 0x1F and reloads 0x26 / 0x28 / 0x2A, of the lengths they have in IN.
- The gun hangs on Leon's right hand in the game. While that hand feeds, the gun's own reload motions 0x27 / 0x29 / 0x2B
  key its part 0 against the hand, so that it stays in the left one. The gun's idle and shots key the same part to zero:
  a reload broken off leaves nothing behind.
- The gun's shots 0x2C / 0x2E keep the pump still and are one frame shorter than the disc's 45: by that patch 1001 knows
  a semi-automatic and throws the shell out with the shot, without the pump's sound.
Game and mod files never go into the repository; this tool only reads and writes the paths given."""
import argparse
import math
import sys
from pathlib import Path

import numpy as np
from scipy.interpolate import PchipInterpolator

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent.parent))
import long_weapon_reloads as L  # noqa: E402
import re9_finisher_pack as P  # noqa: E402
import re_motion_retarget as RT  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from shotgun_full_body import elbow_dir, slerp  # noqa: E402
from tools.motion import evalhost, fcv, modelbin  # noqa: E402

SHOTS = [(0x16, 0x1A, 1.0), (0x1C, 0x1D, 0.6), (0x1E, 0x1F, 1.0)]  # aim, shot (level, up, down), the kick's share
RELOADS = [(0x26, 0x27, 73, 3), (0x28, 0x29, 64, 3), (0x2A, 0x2B, 44, 2)]  # Leon, gun, the aim takes over, shells
IDLE, GUN_SHOTS = 0x2D, (0x2C, 0x2E)
SEMI = 44  # frames of a semi-automatic's shot (patch 1001)
RIGHT = np.array([1.0, 0.0, 0.0])  # turning about it by a negative angle lifts what points ahead

# the kick: frame -> degrees the barrel is up, mm the gun is back, degrees the trunk gives way (the video, 30 a second)
KICK = [(0, 0, 0, 0), (1, 7, 16, 0.8), (2, 18, 26, 2.2), (3, 23, 28, 3.4), (5, 21, 22, 4.0), (8, 15.5, 13, 3.0),
        (11, 4, 5, 1.4), (13, -2.0, 1, 0.4), (15, -2.4, 0, 0), (18, -0.8, 0, 0), (22, 0, 0, 0)]

# the reload: gun poses in Leon's heading (left, up, ahead): the barrel's way, the gun's top, the fore-end from the chest
HANG = ((0.70, -0.60, 0.40), (0.50, 0.75, 0.35), (170, -150, 390))   # taken over by the left hand
FEED = ((0.36, -0.76, 0.54), (0.65, 0.45, 0.60), (65, -215, 430))   # the port towards the right hand
RISE = ((0.62, -0.02, 0.78), (0.0, 1.0, 0.0), (190, 60, 450))        # level again, before the shoulder
PORT = np.array([-225.0, -10.0, -34.0])  # the right hand's fingers at the loading port, in the gun's axes
OUT = np.array([45.0, 20.0, -75.0])     # and away from it between two shells
BELT = np.array([-20.0, -345.0, 235.0])  # from the chest
FINGERS = 95.0  # from the wrist to what they hold


def gun_turn(way, top):
    """The gun's axes in the world: the barrel is its -x, the top its +z."""
    x = -np.array(way, float)
    x /= np.linalg.norm(x)
    z = np.array(top, float)
    z -= (z @ x) * x
    z /= np.linalg.norm(z)
    return np.stack([x, np.cross(z, x), z], 1)


class Path3:
    """Keyed poses (frame, turn, place): eased turns, places through a shape-keeping curve."""

    def __init__(self, keys):
        self.t = [k[0] for k in keys]
        self.r = [k[1] for k in keys]
        self.p = PchipInterpolator(self.t, np.array([k[2] for k in keys], float))

    def at(self, f):
        f = min(max(f, self.t[0]), self.t[-1])
        i = min(int(np.searchsorted(self.t, f, "right")) - 1, len(self.t) - 2)
        w = (f - self.t[i]) / (self.t[i + 1] - self.t[i])
        return slerp(self.r[i], self.r[i + 1], T.smooth(w)), self.p(f)


def curve(keys, f):
    t = [k[0] for k in keys]
    return PchipInterpolator(t, np.array([k[1:] for k in keys], float))(min(max(f, t[0]), t[-1]))


class Tactical:
    def __init__(self, model, arc, tol):
        self.model, self.arc, self.tol = model, arc, tol
        self.par = [p.parent for p in model.parts]
        aim = fcv.parse(arc.entry(0x16))
        self.order = sorted({j.parts_no for j in aim.joints if j.kind == 2 and j.parts_no not in L.HELD})

    def turned(self, loc, hip, turns):
        """`loc` with parts turned in the world: {part: world turn}; the parts between keep their own way of standing."""
        loc = dict(loc)
        base, _p = P.fk(self.model, (loc, hip))
        for q in sorted(turns):
            rot, _p = P.fk(self.model, (loc, hip))
            loc[q] = rot[self.par[q]].T @ turns[q] @ base[q]
        return loc

    def write(self, rows, entry):
        """Leon's motion of the rows, its hand-held parts the game's."""
        rows = A.tidy_rows(self.model, rows)
        fixed = {q: self.model.parts[q].pos for q in (10, 16, 20, 24)}
        mot = RT.build_motion([({q: r[0].get(q, np.eye(3)) for q in self.order}, r[1]) for r in rows], self.order,
                              self.tol, fixed_pos=fixed)
        old = fcv.parse(self.arc.entry(entry))
        assert mot.max_frame == old.max_frame
        mot.joints += [j for j in old.joints if j.parts_no in L.HELD]
        mot.layout = list(range(len(mot.joints)))
        return fcv.serialise(mot)

    def hands(self, data):
        pl = evalhost.Player(self.model, fcv.parse(data), ik=False)
        out = []
        for f in range(fcv.parse(data).max_frame + 1):
            g = pl.frame(f)
            h = np.array(g.mat[10]).reshape(3, 4)[:, :3]
            out.append((h / np.linalg.norm(h, axis=0), np.array(g.world[10], float)))
        return out

    def aim(self, entry):
        loc, hip = T.locals_of(self.model, self.arc.entry(entry), 0, False)
        rot, pos = P.fk(self.model, (loc, hip))
        gun = rot[10]
        return (loc, hip, rot, pos, gun, gun.T @ (pos[16] - pos[10]), gun.T @ rot[16],
                {h: elbow_dir(rot, pos, h) for h in (10, 16)})

    def shot(self, aim_entry, entry, butt, share):
        loc0, hip, rot0, pos0, gun0, left, lturn, poles = self.aim(aim_entry)
        n = fcv.parse(self.arc.entry(entry)).max_frame
        way = gun0 @ [-1.0, 0, 0]
        side = np.cross([0.0, 1.0, 0.0], way)
        side /= np.linalg.norm(side)
        seat = rot0[2].T @ (pos0[10] + gun0 @ butt - pos0[7])
        rows = []
        for f in range(n + 1):
            up, back, give = curve(KICK, f)
            up *= share
            lean = P.rot_axis(side, -math.radians(give))
            half = P.rot_axis(side, -math.radians(give / 2))
            nod = P.rot_axis(side, -math.radians(give * 1.3))  # the head goes with the stock, a little further
            loc = self.turned(loc0, hip, {1: half, 2: lean, 3: lean, 4: nod})
            rot, pos = P.fk(self.model, (loc, hip))
            gun = P.rot_axis(side, -math.radians(up)) @ gun0
            hand = pos[7] + rot[2] @ seat - way * back - gun @ butt
            T.bend(self.model, loc, (hip,), 10, hand, rot[2] @ poles[10], turn=gun)
            T.bend(self.model, loc, (hip,), 16, hand + gun @ left, rot[2] @ poles[16], turn=gun @ lturn)
            rows.append((loc, hip))
        data = self.write(rows, entry)
        ups = [math.degrees(math.asin(-h[0][1, 0])) for h in self.hands(data)]
        print("0x%02x: the shot, %d frames, %d bytes, the barrel %.0f..%.0f deg up" % (
            entry, n, len(data), min(ups), max(ups)))
        return data

    def reload(self, entry, gun_entry, end, shells):
        loc0, hip, rot0, pos0, gun0, left, lturn, poles = self.aim(0x16)
        n = fcv.parse(self.arc.entry(entry)).max_frame
        k = end / 73.0
        first, last = 30 * k, 46 * k
        step = (last - first) / (shells - 1)
        chest0 = pos0[2]

        def pose(way, top, fore):
            r = gun_turn(way, top)
            return r, np.array(fore, float) - r @ left

        seat = (gun0, pos0[10] - chest0)
        gun = Path3([(0,) + seat, (10 * k,) + pose(*HANG), (18 * k,) + pose(*HANG), (27 * k,) + pose(*FEED),
                     (49 * k,) + pose(*FEED), (60 * k,) + pose(*RISE), (71 * k,) + seat, (n,) + seat])
        # the trunk squares up out of the aim, the head looks down at the port
        c = rot0[2][:, 0]
        yaw = math.atan2(c[2], c[0])  # how far the chest is turned to the right
        # the right hand: on the grip / off it, in the gun's axes or at the belt
        reach = [(6 * k, "grip"), (11 * k, "off"), (18 * k, "belt"), (21 * k, "belt")]
        for i in range(shells):
            at = first + step * i
            reach += [(at - 0.42 * step, "out"), (at, "port"), (at + 1.2 * k, "port")]
        reach += [(last + 9 * k, "grip")]
        rows, guns, ease = [], [], []
        for f in range(n + 1):
            w = min(T.smooth(f / (12 * k)), 1.0 - T.smooth((f - 56 * k) / (14 * k)))
            sq = RT.rot_y(yaw * 0.62 * w)
            dip = P.rot_axis(RIGHT, math.radians(4 * w))
            look = P.rot_axis(RIGHT, math.radians(20 * w)) @ RT.rot_y(yaw * 0.10 * w + math.radians(10 * w))
            loc = self.turned(loc0, hip, {1: RT.rot_y(yaw * 0.32 * w), 2: dip @ sq,
                                          3: P.rot_axis(RIGHT, math.radians(9 * w)) @ RT.rot_y(yaw * 0.3 * w), 4: look})
            rot, pos = P.fk(self.model, (loc, hip))
            g, p = gun.at(f)
            p = p + pos[2]
            guns.append((g, p))
            # the right hand
            spots = {"grip": p, "off": p + g @ np.array([-20.0, 40.0, -80.0]), "belt": pos[2] + BELT,
                     "port": p + g @ PORT, "out": p + g @ (PORT + OUT)}
            if f <= reach[0][0] or f >= reach[-1][0]:
                hand, free = p, 0.0
            else:
                i = max(j for j in range(len(reach) - 1) if reach[j][0] <= f)
                (ta, a), (tb, b) = reach[i], reach[i + 1]
                u = T.smooth((f - ta) / (tb - ta))
                hand = spots[a] * (1 - u) + spots[b] * u
                free = (a != "grip") * (1 - u) + (b != "grip") * u
            ease.append(free)
            pr = rot[2] @ poles[10] * (1 - free) + np.array([-0.80, -0.60, -0.10]) * free
            pl = rot[2] @ poles[16] * (1 - w) + np.array([0.75, -0.65, 0.0]) * w
            tip, fingers = hand, FINGERS * min(1.0, free) if free > 0 else 0.0
            for _i in range(4 if free > 0 else 1):  # the wrist behind the fingers, along the forearm
                arm = dict(loc)
                T.bend(self.model, arm, (hip,), 10, hand, pr, turn=g)
                _r, p2 = P.fk(self.model, (arm, hip))
                line = p2[10] - p2[8]
                hand = tip - line / np.linalg.norm(line) * fingers
            T.bend(self.model, loc, (hip,), 10, hand, pr, turn=g)
            if free > 0:  # off the gun the hand lies on in the forearm's line, its thumb up
                r2, p2 = P.fk(self.model, (loc, hip))
                open_ = gun_turn(p2[10] - p2[8], np.array([0.35, 0.9, 0.1]))
                loc[10] = r2[self.par[10]].T @ slerp(g, open_, free)
            T.bend(self.model, loc, (hip,), 16, p + g @ left, pl, turn=g @ lturn)
            rows.append((loc, hip))
        data = self.write(rows, entry)
        # the gun against the hand it hangs on
        own = fcv.parse(self.arc.entry(gun_entry))
        hands = self.hands(data)
        loc, off = [], []
        for f in range(own.max_frame + 1):
            (h, at), (g, p) = hands[f], guns[f]
            free = ease[f] > 0
            loc.append(h.T @ g if free else np.eye(3))
            off.append(h.T @ (p - at) if free else np.zeros(3))
        own.joints = [j for j in own.joints if j.parts_no != 0]
        for j in own.joints:  # the port's lid and the pump rest: the shells go in by hand
            for ax in j.axes:
                hold(ax, own.max_frame)
        own.joints = part0(loc, off) + own.joints
        own.layout = list(range(len(own.joints)))
        gdata = fcv.serialise(own)
        lf = [np.linalg.norm(q) for q in off]
        print("0x%02x / 0x%02x: the reload, %d frames, %d + %d bytes, the gun up to %.0f mm from the right hand, back in it "
              "at frame %d" % (entry, gun_entry, n, len(data), len(gdata), max(lf), max(i for i, v in enumerate(ease) if v) + 1))
        return data, gdata


def part0(turns, places):
    """The joints of a model's part 0 out of its turn and place each frame."""
    ang = np.unwrap(np.array([RT.euler(t) for t in turns]), axis=0)
    a = fcv.Joint(kind=2, channel=0, fcc_type=0, parts_no=0)
    a.axes = [RT.axis_keys(ang[:, i], 0.003) for i in range(3)]
    b = fcv.Joint(kind=4, channel=0, fcc_type=0, parts_no=0)
    b.axes = [RT.axis_keys_pos(np.array(places, float)[:, i], 1.0) for i in range(3)]
    return [a, b]


def hold(ax, last):
    """A curve held at its first key."""
    ax.frames, ax.keys = [0, last], [(ax.keys[0][0],) + tuple(type(v)(0) for v in ax.keys[0][1:])] * 2


def rest(data, frames=None, still=()):
    """A gun's motion with its part 0 at rest, cut to `frames`, the parts `still` held at their first key."""
    m = fcv.parse(data)
    old, m.max_frame = m.max_frame, frames or m.max_frame
    m.joints = [j for j in m.joints if j.parts_no != 0]
    for j in m.joints:
        for ax in j.axes:
            if j.parts_no in still:
                hold(ax, m.max_frame)
            elif m.max_frame != old:
                keep = [i for i, t in enumerate(ax.frames) if t < m.max_frame]
                ax.frames, ax.keys = [ax.frames[i] for i in keep] + [m.max_frame], [ax.keys[i] for i in keep] + [ax.keys[-1]]
    n = m.max_frame + 1
    m.joints = part0([np.eye(3)] * n, np.zeros((n, 3))) + m.joints
    m.layout = list(range(len(m.joints)))
    return fcv.serialise(m)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inp")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    arc = U.Archive(Path(a.inp).read_bytes(), ">")
    from shotgun_full_body import butt_of
    butt = butt_of(arc.entry(1))
    t = Tactical(model, arc, a.tolerance)
    new = {}
    for aim, entry, share in SHOTS:
        new[entry] = t.shot(aim, entry, butt, share)
    for entry, gun_entry, end, shells in RELOADS:
        new[entry], new[gun_entry] = t.reload(entry, gun_entry, end, shells)
    new[IDLE] = rest(arc.entry(IDLE))
    for e in GUN_SHOTS:
        new[e] = rest(arc.entry(e), SEMI, still=(1, 2, 4))
    body = U.build_body([new.get(i, arc.entry(i)) for i in range(len(arc.offsets))], arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("%s: %d bytes, its data %d (the game's place for a mod's weapon: %d)" % (
        a.out, Path(a.out).stat().st_size, len(body), 0x100000 - 0x1000))


if __name__ == "__main__":
    main()
