#!/usr/bin/env python3
"""The shotgun of a mod handled the way RE9 handles its semi-automatic one (DevJunior, 22.12.2026, his video): the shot
kicks the barrel up and it settles without a pump; the reload lays the stock over the shoulder, the left hand lowers the
barrel and lays the gun over, while the right hand fetches the shells and feeds them.

usage: shotgun_tactical.py IN.drs OUT.drs --leon pl00.drs[:entry] [--shell DISC/wep07.drs]

Hand-keyed after the video: no motion of that game is read. IN is a mod's finished wep07.drs (shotgun_full_body.py,
support_elbow.py); its aims are kept and every motion here starts from them and ends in them.
- Leon's shots 0x1A / 0x1D / 0x1F and reloads 0x26 / 0x28 / 0x2A, of the lengths they have in IN.
- The gun hangs on Leon's right hand in the game. While that hand feeds, the gun's own reload motions 0x27 / 0x29 / 0x2B
  key its part 0 against the hand, so that it stays in the left one. The gun's idle and shots key the same part to zero:
  a reload broken off leaves nothing behind.
- The gun's shots 0x2C / 0x2E keep the pump still and are one frame shorter than the disc's 45: by that patch 1001 knows
  a semi-automatic and throws the shell out with the shot, without the pump's sound.
- --shell: the disc's shotgun has the shell its reload feeds as a part of its own (2); a mod's gun without one gets that
  mesh and its picture. It shows only between Leon's fingers.
Game and mod files never go into the repository; this tool only reads and writes the paths given."""
import argparse
import math
import struct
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
import skin_graft as G  # noqa: E402
import tidy_arms as A  # noqa: E402
import tmp_aim_rows as T  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
from shotgun_full_body import elbow_dir, slerp  # noqa: E402
from tools.motion import evalhost, fcv, modelbin  # noqa: E402

SHOTS = [(0x16, 0x1A, 1.0), (0x1C, 0x1D, 0.6), (0x1E, 0x1F, 1.0)]  # aim, shot (level, up, down), the kick's share
# Leon, gun, the aim takes over, the frames at which the disc's reload has its shells in: its sounds are one recording
RELOADS = [(0x26, 0x27, 73, (28, 45)), (0x28, 0x29, 64, (23, 39)), (0x2A, 0x2B, 44, (15, 26))]
IDLE, GUN_SHOTS = 0x2D, (0x2C, 0x2E)
SHELL = 2  # the gun's part of the shell
SEMI = 44  # frames of a semi-automatic's shot (patch 1001)
RIGHT = np.array([1.0, 0.0, 0.0])  # turning about it by a negative angle lifts what points ahead

# the kick: frame -> degrees the barrel is up, mm the gun is back, degrees the trunk gives way (the video, 30 a second)
KICK = [(0, 0, 0, 0), (1, 7, 16, 0.8), (2, 18, 26, 2.2), (3, 23, 28, 3.4), (5, 21, 22, 4.0), (8, 15.5, 13, 3.0),
        (11, 4, 5, 1.4), (13, -2.0, 1, 0.4), (15, -2.4, 0, 0), (18, -0.8, 0, 0), (22, 0, 0, 0)]

# the reload (DevJunior, 22.12.2026: "la culata tiene que ir más arriba para que el soporte con el gatillo estén cerca"): the
# stock lies over the shoulder, so the grip and the port come close to the chest. Poses in Leon's heading (left, up, ahead):
# the barrel's way, the gun's top (laid over to his left: the port looks at the right hand), the butt from the shoulder's
# joint. LIFT: out of the pocket and round the shoulder's front, both ways
LIFT = ((0.22, -0.22, 0.95), (0.30, 0.95, 0.0), (-24, 78, 120))
HANG = ((0.36, -0.62, 0.70), (0.62, 0.75, 0.22), (-34, 148, 8))
FEED = ((0.30, -0.70, 0.65), (0.84, 0.50, 0.15), (-34, 156, 0))
PORT = np.array([-225.0, -10.0, -34.0])  # the right hand's fingers at the loading port, in the gun's axes
OUT = np.array([45.0, 20.0, -75.0])     # and away from it between two shells
BELT = np.array([-20.0, -345.0, 235.0])  # from the chest
FINGERS = 125.0  # from the wrist to what they hold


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
    def __init__(self, model, arc, tol, shell=False):
        self.model, self.arc, self.tol, self.shell = model, arc, tol, shell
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

    def reload(self, entry, gun_entry, end, shells, butt):
        loc0, hip, rot0, pos0, gun0, left, lturn, poles = self.aim(0x16)
        n = fcv.parse(self.arc.entry(entry)).max_frame
        k = end / 73.0
        first, last = shells[0], shells[-1]

        def pose(way, top, at):
            return gun_turn(way, top), np.array(at, float)

        seat = (gun0, pos0[10] + gun0 @ butt - pos0[7])
        gun = Path3([(0,) + seat, (5 * k,) + pose(*LIFT), (11 * k,) + pose(*HANG), (17 * k,) + pose(*HANG),
                     (first - 2 * k,) + pose(*FEED), (last + 3 * k,) + pose(*FEED), (62 * k,) + pose(*LIFT),
                     (71 * k,) + seat, (n,) + seat])
        # the trunk squares up out of the aim, the head looks down at the port
        c = rot0[2][:, 0]
        yaw = math.atan2(c[2], c[0])  # how far the chest is turned to the right
        # the right hand: on the grip / off it, in the gun's axes or at the belt
        reach = [(6 * k, "grip"), (11 * k, "off"), (16 * k, "belt"), (19 * k, "belt")]
        for i, at in enumerate(shells):
            if i:
                reach += [(shells[i - 1] + 6 * k, "out")]
            reach += [(at - 4.5 * k, "out"), (at, "port"), (at + 1.2 * k, "port")]
        reach += [(last + 9 * k, "grip")]
        rows, guns, ease, tips = [], [], [], []
        # when the shell shows: out of the belt until it is in, then the next one of the hand
        seen = [(18 * k, first + 1.5 * k)] + [(a + 5 * k, b + 1.5 * k) for a, b in zip(shells, shells[1:])]
        for f in range(n + 1):
            w = min(T.smooth(f / (12 * k)), 1.0 - T.smooth((f - 56 * k) / (14 * k)))
            sq = RT.rot_y(yaw * 0.62 * w)
            dip = P.rot_axis(RIGHT, math.radians(4 * w))
            look = P.rot_axis(RIGHT, math.radians(20 * w)) @ RT.rot_y(yaw * 0.10 * w + math.radians(10 * w))
            loc = self.turned(loc0, hip, {1: RT.rot_y(yaw * 0.32 * w), 2: dip @ sq,
                                          3: P.rot_axis(RIGHT, math.radians(9 * w)) @ RT.rot_y(yaw * 0.3 * w), 4: look})
            rot, pos = P.fk(self.model, (loc, hip))
            g, p = gun.at(f)
            p = pos[7] + p - g @ butt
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
            into = max([T.smooth((f - at + 1.5 * k) / (3 * k)) for at in shells if abs(f - at) <= 1.5 * k] or [0.0])
            tips.append(g.T @ (hand - p) + np.array([-18.0, 0.0, 40.0]) * into)  # the thumb pushes it into the port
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
        own.joints = [j for j in own.joints if j.parts_no != 0 and (j.parts_no != SHELL or not self.shell)]
        for j in own.joints:  # the port's lid and the pump rest: the shells go in by hand
            for ax in j.axes:
                hold(ax, own.max_frame)
        own.joints = part0(loc, off) + own.joints
        if self.shell:
            show = [any(a <= f <= b for a, b in seen) for f in range(own.max_frame + 1)]
            own.joints += shell_joints(np.array(tips)[:own.max_frame + 1], show)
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


def shell_joints(places, show):
    """The shell's joints: its place in the gun's axes, its size (next to nothing while it does not show)."""
    n = len(show)
    turn = fcv.Joint(kind=2, channel=0, fcc_type=0, parts_no=SHELL)
    turn.axes = [RT.axis_keys(np.zeros(n), 0.003) for _i in range(3)]
    at = fcv.Joint(kind=4, channel=0, fcc_type=0, parts_no=SHELL)
    at.axes = [RT.axis_keys_pos(np.array(places, float)[:, i], 1.0) for i in range(3)]
    size = fcv.Joint(kind=8, channel=0, fcc_type=0, parts_no=SHELL)
    keep = [f for f in range(n) if f in (0, n - 1) or show[f] != show[f - 1] or show[f] != show[f + 1]]
    size.axes = [fcv.Axis(frames=list(keep), keys=[(1.0 if show[f] else 0.01, 0.0, 0.0) for f in keep]) for _i in range(3)]
    return [turn, at, size]


def graft_shell(blob, tpl, disc, disc_tpl):
    """The disc's shell (the mesh of its part SHELL, with its picture) put into a mod's gun that has none."""
    u = lambda b, o: struct.unpack_from(">I", b, o)[0]
    assert u(blob, 0x20) == u(disc, 0x20) and blob[0x28] == disc[0x28]  # the same kinds of numbers
    w_disc, w_own = G.model_weights(disc), G.model_weights(blob)
    vo, no, to = u(disc, 0x30), u(disc, 0x34), u(disc, 0x10)
    for p in G.parts(disc):
        size, s, prims, used = u(disc, p + 0x18), p + 0x20, [], set()
        while s < p + 0x20 + size and disc[s] != 0:
            cnt = struct.unpack_from(">H", disc, s + 1)[0]
            idx = [struct.unpack_from(">4H", disc, s + 3 + i * 8) for i in range(cnt)]
            prims.append((disc[s], idx))
            used |= {q for v in idx for q, _r in w_disc[struct.unpack_from(">H", disc, vo + v[0] * 8 + 6)[0]]}
            s += 3 + cnt * 8
        if used == {SHELL}:
            break
    else:
        raise SystemExit("the disc's gun has no shell of its own")
    # the sections one after the other, each with its own bytes to add
    names = {0x30: "vtx", 0x34: "nrm", 0x0C: "clr", 0x10: "tex", 0x14: "wgt", 0x1C: "parts", 0x40: "blend", 0x44: "flip",
             0x2C: "shape", 0x00: "head"}
    at = sorted((u(blob, o), o) for o in names if u(blob, o))
    sec = {o: bytearray(blob[a:(at[i + 1][0] if i + 1 < len(at) else len(blob))]) for i, (a, o) in enumerate(at)}
    nv, nn = struct.unpack_from(">HH", blob, 0x38)
    del sec[0x30][nv * 8:], sec[0x34][nn * 4:], sec[0x14][len(w_own) * 8:]
    sec[0x14] += struct.pack(">4B4B", SHELL, 0, 0, 1, 100, 0, 0, 0)
    new = {0: {}, 1: {}, 3: {}}
    stream = bytearray()
    for op, idx in prims:
        stream += struct.pack(">BH", op, len(idx))
        for v in idx:
            out = []
            for k, (o, base, src, size) in ((0, (0x30, nv, vo, 8)), (1, (0x34, nn, no, 4)), (3, (0x10, 0, to, 4))):
                if v[k] not in new[k]:
                    data = bytearray(disc[src + v[k] * size:src + v[k] * size + size])
                    if k == 0:
                        data[6:8] = struct.pack(">H", len(w_own))
                    if k == 1:
                        data[3] = len(w_own)
                    new[k][v[k]] = len(sec[o]) // size
                    sec[o] += data
                out.append(new[k][v[k]])
            stream += struct.pack(">4H", out[0], out[1], 0, out[2])
    stream += bytes(U.align(len(stream)) - len(stream))
    images = G.tpl_images(tpl)
    raw = bytearray(disc[p:p + 0x18])
    images.append(G.tpl_images(disc_tpl)[raw[0xC]])
    raw[0xC] = len(images) - 1
    sec[0x1C] += raw + struct.pack(">I", len(stream)) + disc[p + 0x1C:p + 0x20] + stream
    out = bytearray(blob[:at[0][0]])
    for _a, o in at:
        out += bytes(U.align(len(out)) - len(out))
        struct.pack_into(">I", out, o, len(out))
        out += sec[o]
    out += bytes(U.align(len(out)) - len(out))
    struct.pack_into(">HH", out, 0x38, len(sec[0x30]) // 8, len(sec[0x34]) // 4)
    struct.pack_into(">H", out, 0x1A, struct.unpack_from(">H", blob, 0x1A)[0] + 1)
    struct.pack_into(">H", out, 0x2A, len(w_own) + 1)
    out[0x18] = len(w_own) + 1
    struct.pack_into(">I", out, 0x24, len(images))
    print("the disc's shell: %d corners, its picture %d" % (sum(len(i) for _o, i in prims), len(images) - 1))
    return bytes(out), G.build_tpl(images)


def hold(ax, last):
    """A curve held at its first key."""
    ax.frames, ax.keys = [0, last], [(ax.keys[0][0],) + tuple(type(v)(0) for v in ax.keys[0][1:])] * 2


def rest(data, frames=None, still=(), shell=False):
    """A gun's motion with its part 0 at rest, cut to `frames`, the parts `still` held at their first key."""
    m = fcv.parse(data)
    old, m.max_frame = m.max_frame, frames or m.max_frame
    m.joints = [j for j in m.joints if j.parts_no != 0 and (j.parts_no != SHELL or not shell)]
    for j in m.joints:
        for ax in j.axes:
            if j.parts_no in still:
                hold(ax, m.max_frame)
            elif m.max_frame != old:
                keep = [i for i, t in enumerate(ax.frames) if t < m.max_frame]
                ax.frames, ax.keys = [ax.frames[i] for i in keep] + [m.max_frame], [ax.keys[i] for i in keep] + [ax.keys[-1]]
    n = m.max_frame + 1
    m.joints = part0([np.eye(3)] * n, np.zeros((n, 3))) + m.joints
    if shell:
        m.joints += shell_joints(np.zeros((n, 3)), [False] * n)
    m.layout = list(range(len(m.joints)))
    return fcv.serialise(m)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inp")
    ap.add_argument("out")
    ap.add_argument("--leon", required=True)
    ap.add_argument("--shell", help="the disc's (or the PC pack's) wep07.drs: its shell for a gun without one")
    ap.add_argument("--tolerance", type=float, default=0.004)
    a = ap.parse_args()
    path, _, ent = a.leon.partition(":")
    model = modelbin.parse(U.Archive(Path(path).read_bytes(), ">").entry(int(ent) if ent else 0))
    model.check_tree()
    arc = U.Archive(Path(a.inp).read_bytes(), ">")
    from shotgun_full_body import butt_of
    butt = butt_of(arc.entry(1))
    t = Tactical(model, arc, a.tolerance, bool(a.shell))
    new = {}
    if a.shell:
        disc = U.Archive(Path(a.shell).read_bytes(), ">")
        new[1], new[2] = graft_shell(arc.entry(1), arc.entry(2), disc.entry(1), disc.entry(2))
    for aim, entry, share in SHOTS:
        new[entry] = t.shot(aim, entry, butt, share)
    for entry, gun_entry, end, shells in RELOADS:
        new[entry], new[gun_entry] = t.reload(entry, gun_entry, end, shells, butt)
    new[IDLE] = rest(arc.entry(IDLE), shell=t.shell)
    for e in GUN_SHOTS:
        new[e] = rest(arc.entry(e), SEMI, still=(1, 2, 4), shell=t.shell)
    body = U.build_body([new.get(i, arc.entry(i)) for i in range(len(arc.offsets))], arc.types)
    Path(a.out).write_bytes(U.build_archive(arc, body))
    print("%s: %d bytes, its data %d (the game's place for a mod's weapon: %d)" % (
        a.out, Path(a.out).stat().st_size, len(body), 0x100000 - 0x1000))


if __name__ == "__main__":
    main()
