#!/usr/bin/env python3
"""r100 as a forest at night: leaves on its bare trees, more trees beside the way, and moonbeams with their light on
the ground. Works on a room room_look.py (and room_prop.py) made; data only, no program change.

    python3 port/tools/room_forest.py ROOM.das --leaves COLOUR.png MASK.png --blocks r100_00.dat ... --out OUT.das

- Leaves: hanging twigs (cut-out cards) on the outer branches of the common tree models, so every tree of the room
  has them. COLOUR / MASK: a picture with two twigs side by side and its cut-out mask (not part of the repository).
- Trees: further places of the room's own tree models outside the walkable floor, close enough to hang over it.
- Beams: a slanted card per beam, blended by adding (the material colour's last byte = 1, trans.cpp's table `bl`),
  drawn after the figures (order type 1), its light falling on a piece of ground cut to the terrain."""
import argparse
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..")]
import room_look as L  # noqa: E402
import room_prop as R  # noqa: E402
import room_solid as S  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_head_fbx as HF  # noqa: E402
import skin_slim as SL  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
import yz2_pack as Y  # noqa: E402

# common tree models of r100: number -> (twigs, their size in mm)
TREES = {0: (22, 1050), 1: (26, 1050), 4: (64, 1250), 5: (34, 1100), 6: (46, 1150), 7: (20, 1050), 8: (34, 1250),
         9: (84, 1500), 10: (54, 1250)}
CLEAR = 3000.0  # mm above the tree's foot that stay free of leaves (the camera, the view of enemies)
GROUND = (25, 26, 29, 30, 31)
MOON_UP = 4200.0  # mm up the beam from its foot to the lamp in it
BUILT = (3, 7, 20, 38, 40, 41, 45, 46, 57, 61, 67)
BEAM, NUMBER = 1, 34


class Smd:
    """A scenery list taken apart: head, placements, models, the rest (palettes, motions)."""

    def __init__(self, d):
        self.n, at, b, t, m = R.tables(d)
        self.head, self.works = bytearray(d[:at]), [bytearray(d[at + R.WORK * i:at + R.WORK * (i + 1)]) for i in
                                                    range(self.n)]
        first = struct.unpack_from(">I", d, b)[0]
        ofs = [o for o in struct.unpack_from(">%dI" % (first // 4), d, b) if o]
        ends = sorted(set(ofs)) + [t - b]
        self.bins = [d[b + o:b + ends[ends.index(o) + 1]] for o in ofs]
        assert m == len(d) or m == 0, "this scenery list has motions"
        self.rest, self.motion = d[t:], bool(m)

    def build(self):
        out = bytearray(self.head) + b"".join(self.works)
        struct.pack_into(">H", out, 2, len(self.works))
        out += bytes(-len(out) % 32)
        b = len(out)
        table = bytearray((4 * len(self.bins) + 4 + 31) // 32 * 32)
        body = bytearray()
        for i, x in enumerate(self.bins):
            struct.pack_into(">I", table, 4 * i, len(table) + len(body))
            body += x + bytes(-len(x) % 32)
        t = b + len(table) + len(body)
        rest = self.rest + bytes(-len(self.rest) % 32)
        struct.pack_into(">III", out, 4, b, t, t + len(rest) if self.motion else 0)
        return bytes(out + table + body) + rest

    def place(self, model, at, angle=(0, 0, 0), scale=(1, 1, 1), number=254, flags=8):
        self.works.append(bytearray(struct.pack(">9f4B", *at, *angle, *scale, model, 0, 255, number) +
                                    bytes(R.WORK - 0x2C) + struct.pack(">I", flags)))


def turn(a):
    x, y, z = a
    c, s = math.cos, math.sin
    rx = np.array([[1, 0, 0], [0, c(x), -s(x)], [0, s(x), c(x)]])
    ry = np.array([[c(y), 0, s(y)], [0, 1, 0], [-s(y), 0, c(y)]])
    rz = np.array([[c(z), -s(z), 0], [s(z), c(z), 0], [0, 0, 1]])
    return rz @ ry @ rx


def model_tris(blob):
    """(texture, triangles n x 3 x 3) per part."""
    P = G.positions(blob)
    return [(blob[p + 0xC], P[np.array(t)[:, :, 0]]) for p, t in SL.part_lists(blob) if t]


def world(room, common, blocks):
    """(texture, triangles in the room) of every placed object, and the trees' feet."""
    cache, out, feet = {}, [], []
    for s in [room, common] + blocks:
        for w in s.works:
            f = struct.unpack_from(">9f", w)
            src = common if struct.unpack_from(">I", w, 0x44)[0] & 0x10 else s
            if w[0x24] >= len(src.bins):
                continue
            key = (id(src), w[0x24])
            if key not in cache:
                cache[key] = model_tris(src.bins[w[0x24]])
            m = turn(f[3:6]) * np.array(f[6:9])
            if src is common and w[0x24] in TREES or src is common and w[0x24] in (2, 3):
                feet.append((f[0], f[2]))
                continue
            for tex, t in cache[key]:
                out.append((tex, t @ m.T + np.array(f[:3])))
    return out, np.array(feet)


class Ground:
    def __init__(self, tris):
        self.t = np.concatenate([t for tex, t in tris if tex in GROUND])

    def __call__(self, x, z, near=None):
        a, b, c = self.t[:, 0], self.t[:, 1], self.t[:, 2]
        den = (b[:, 2] - c[:, 2]) * (a[:, 0] - c[:, 0]) + (c[:, 0] - b[:, 0]) * (a[:, 2] - c[:, 2])
        den = np.where(np.abs(den) < 1, 1, den)
        l0 = ((b[:, 2] - c[:, 2]) * (x - c[:, 0]) + (c[:, 0] - b[:, 0]) * (z - c[:, 2])) / den
        l1 = ((c[:, 2] - a[:, 2]) * (x - c[:, 0]) + (a[:, 0] - c[:, 0]) * (z - c[:, 2])) / den
        k = (l0 >= 0) & (l1 >= 0) & (l0 + l1 <= 1)
        y = (l0 * a[:, 1] + l1 * b[:, 1] + (1 - l0 - l1) * c[:, 1])[k]
        if near is not None:
            y = y[np.abs(y - near) < 2500]
        return float(y.max()) if len(y) else None


def spread(points, count, rng, start=None):
    """`count` of the points, far apart from each other."""
    i = rng.integers(len(points)) if start is None else start
    pick, d = [i], np.linalg.norm(points - points[i], axis=1)
    while len(pick) < min(count, len(points)):
        i = int(d.argmax())
        pick.append(i)
        d = np.minimum(d, np.linalg.norm(points - points[i], axis=1))
    return points[pick]


def with_leaves(blob, count, size, colour, mask, rng):
    """The tree with one more part: `count` twigs hanging from its outer branches, seen from both sides."""
    P = G.positions(blob)
    nn = struct.unpack_from(">H", blob, 0x3A)[0]
    flags = struct.unpack_from(">I", blob, 0x20)[0]
    at = struct.unpack_from(">I", blob, 0x34)[0]
    N = (np.frombuffer(blob, ">i1", nn * 4, at).reshape(-1, 4)[:, :3] / 64.0 if flags & 0x20000000 else
         np.frombuffer(blob, ">i2", nn * 4, at).reshape(-1, 4)[:, :3] / 16384.0)
    clr = bool(flags & 0x80000000)
    groups, most = [], 0
    for p, t in SL.part_lists(blob):
        t = np.array(t)
        groups.append((p, t[:, :, [0, 1, -1]]))
        most = max(most, int(t[:, :, -1].max()))
    raw = np.frombuffer(blob, ">i2" if clr else ">u2", 2 * (most + 1), struct.unpack_from(">I", blob, 0x10)[0])
    T = raw.reshape(-1, 2) / (256.0 if clr else 32768.0)
    T = np.stack([T[:, 0], 1.0 - T[:, 1]], 1)
    crown = P[P[:, 1] > CLEAR + size]
    axis = np.array([crown[:, 0].mean(), 0, crown[:, 2].mean()])
    out = np.hypot(crown[:, 0] - axis[0], crown[:, 2] - axis[2])
    crown = crown[out > np.quantile(out, 0.25)]
    reach = 32700.0 / (1 << blob[0x28])  # what the model's numbers can say
    pv, nv, tv, f = [], [], [], []
    for q in spread(crown, count, rng):
        yaw, tilt, s = rng.uniform(0, 2 * math.pi), rng.uniform(-0.7, 0.7), size * rng.uniform(0.75, 1.25)
        side = np.array([math.cos(yaw), rng.uniform(-0.25, 0.25), math.sin(yaw)])
        down = np.array([-math.sin(yaw) * math.sin(tilt), -math.cos(tilt), math.cos(yaw) * math.sin(tilt)])
        top = q - down * s * 0.22
        u = 0.5 * rng.integers(2)
        k = len(pv)
        for a, b in ((-0.5, 0), (0.5, 0), (0.5, 1), (-0.5, 1)):
            v = np.clip(top + side * a * s + down * b * s, -reach, reach)
            pv.append(v)
            n = 0.15 * np.array([0, 1, 0]) + 0.9 * (v - axis - [0, v[1], 0]) / max(np.linalg.norm(v - axis - [0, v[1], 0]), 1)
            nv.append(n / np.linalg.norm(n))
            tv.append((u + 0.5 * (a + 0.5), 1.0 - b))
        for t in ((0, 1, 2), (0, 2, 3), (2, 1, 0), (3, 2, 0)):
            f.append([(len(P) + k + i, len(N) + k + i, len(T) + k + i) for i in t])
    head = bytearray(0x18)
    head[0x0B] = 4  # an alpha texture
    head[0x0C:0x10] = bytes([colour, 255, mask, 255])
    head[0x13], head[0x14] = 255, 0x58  # cut out below this alpha
    return bytes(HF.build_model(blob, np.concatenate([P, pv]), np.concatenate([N, nv]), np.concatenate([T, tv]),
                                groups + [(bytes(head), np.array(f))]))


def beam(template, moon, foot, ground, width, length, wide, tex, rng):
    """One moonbeam ending at `foot`, relative to it: a slanted card that shows its broad side to someone walking along
    x (wide = 0) or z (1), and its light on the ground."""
    look = np.array([1.0, 0, 0]) if wide == 0 else np.array([0, 0, 1.0])
    side = np.cross(moon, look)
    side /= np.linalg.norm(side)
    P, T, groups = [], [], []
    colour, shaft, spot = tex
    steps = 6
    # the pool first: a grid laid on the terrain, longer in the moon's direction
    flat = np.array([moon[0], 0, moon[2]]) / np.hypot(moon[0], moon[2])
    cross = np.array([-flat[2], 0, flat[0]])
    a, b = width * 1.15, width * 1.15 / moon[1]
    f = []
    for i in range(steps + 1):
        for j in range(steps + 1):
            u, v = i / steps, j / steps
            q = cross * (u - 0.5) * 2 * a + flat * (v - 0.5) * 2 * b
            y = ground(foot[0] + q[0], foot[2] + q[2], foot[1])
            q[1] = (y if y is not None else foot[1]) - foot[1] + 25
            P.append(q)
            T.append((u, v))
    for i in range(steps):
        for j in range(steps):
            k = i * (steps + 1) + j
            for t in ((k, k + 1, k + steps + 2), (k, k + steps + 2, k + steps + 1)):
                f.append([(x, 0, x) for x in t])
    groups.append((spot, f))
    k, f = len(P), []
    flip = rng.integers(2)
    for i in range(5):
        s = i / 4
        for e in (-0.5, 0.5):
            P.append(moon * (length * s - 150) + side * e * width * (1 - 0.25 * s) * 2)
            T.append((e + 0.5 if flip else 0.5 - e, s))
    for i in range(4):
        q = k + 2 * i
        for t in ((q, q + 1, q + 3), (q, q + 3, q + 2)):
            f.append([(x, 0, x) for x in t])
    groups.append((shaft, f))
    made = []
    for alpha, f in groups:
        head = bytearray(0x18)
        head[0x0B] = 4
        head[0x0C:0x10] = bytes([colour, 255, alpha, 255])
        head[0x13], head[0x14] = 255, 0
        made.append((bytes(head), np.array(f)))
    t = bytearray(template)
    struct.pack_into(">I", t, 0x20, struct.unpack_from(">I", t, 0x20)[0] & ~0xC0000000)
    P = np.array(P)
    t[0x28] = max(0, min(8, int(math.floor(math.log2(32000.0 / np.abs(P).max())))))
    return bytes(HF.build_model(bytes(t), P, np.array([moon]), np.array(T), made))


def chain(im, encode, fmt, like, least=8):
    levels = [im]
    while min(levels[-1].size) > least:
        w, h = levels[-1].size
        levels.append(levels[-1].resize((w // 2, h // 2), Image.BOX))
    return H.encode_levels(levels, fmt, like, encode)


def grey(x):
    return Image.fromarray(np.clip(x * 255, 0, 255).round().astype(np.uint8), "L")


def pictures(colour, mask, like, rng):
    """Twig colours and mask, the beams' colour, a shaft, a spot on the ground."""
    c = np.asarray(Image.open(colour).convert("RGB").resize((512, 256), Image.LANCZOS), float)
    m = np.asarray(Image.open(mask).convert("RGB").resize((512, 256), Image.LANCZOS), float)[..., 1] / 255
    fill = c[m > 0.6].mean(0)
    c = c * m[..., None] + fill * (1 - m[..., None])  # no black rims when filtered
    # leaves at night are nearly black against the mist; a few turn their wet side to the moon, a few are withered
    c = L.tone(c, 0.12, 0.13, (0.86, 1.0, 1.06), 0.9)
    old = L.step(L.noise((256, 512), 16, rng, 3), 0.74, 0.82)
    c = L.over(c, (30, 24, 17), 0.7 * old)
    glint = L.step(L.noise((256, 512), 22, rng, 3), 0.78, 0.86)
    c = c + (glint * 26)[..., None] * np.array([0.80, 0.95, 1.0])
    v, u = np.mgrid[0:256, 0:64] / np.array([255, 63])[:, None, None]
    d = (u - 0.5) * 2
    shaft = np.exp(-(d / 0.42) ** 2) * (1 - np.abs(d)) ** 0.5
    streak = L.noise((1, 64), 9, rng, 3)[0]
    dust = 0.75 + 0.25 * L.noise((256, 64), 5, rng, 3)
    shaft = shaft * (0.45 + 0.75 * streak[None]) * dust * L.step(v, 0.0, 0.10) * (1 - L.step(v, 0.40, 1.0))
    shaft *= 0.50 / shaft.max()
    y, x = np.mgrid[0:128, 0:128] / 63.5 - 1
    r = np.hypot(x, y)
    leaf = L.step(L.noise((128, 128), 9, rng, 3), 0.34, 0.62)  # the light the leaves let through
    spot = (1 - L.step(r, 0.25, 0.97)) * (0.10 + 0.90 * leaf) * 0.42
    spot[r > 0.97] = 0
    n = L.noise((64, 64), 14, rng, 4)
    ground = np.stack([110 + 90 * n, 112 + 88 * n, 104 + 84 * n], -1)
    rgb = lambda x: Image.fromarray(np.clip(x, 0, 255).round().astype(np.uint8)).convert("RGBA")  # noqa: E731
    i4 = H.enc_i4
    return [chain(rgb(c), H.enc_cmpr, 14, like), chain(grey(np.clip(m * 1.15, 0, 1)), i4, 0, like),
            chain(rgb(ground), H.enc_cmpr, 14, like), chain(grey(shaft), H.enc_i8, 1, like),
            chain(grey(spot), H.enc_i8, 1, like)]


def floor_tris(sat):
    o = struct.unpack_from(">I", sat, 4)[0] if sat[0] != 0xFF and sat[0] & 0x80 else 0
    s = S.parse(sat[o:])
    v = np.frombuffer(s["parts"][0], ">f4").reshape(-1, 3).astype(float)
    i = np.frombuffer(s["parts"][3], ">u2").reshape(-1, 10)[:s["nf"] + s["ns"], :3].astype(int)
    return v[i]


def inside(tris, x, z):
    a, b, c = (tris[:, k][:, [0, 2]] for k in range(3))
    q = np.array([x, z])
    s = [(e[:, 0] - d[:, 0]) * (q[1] - d[:, 1]) - (e[:, 1] - d[:, 1]) * (q[0] - d[:, 0]) for d, e in
         ((a, b), (b, c), (c, a))]
    return bool((((s[0] >= 0) & (s[1] >= 0) & (s[2] >= 0)) | ((s[0] <= 0) & (s[1] <= 0) & (s[2] <= 0))).any())


def moonlight(lit, beams, moon, colour, power):
    """The room's lights with one more in every cut for each beam: a spot down the beam (type 3) for figures, their
    clothes and weapons (mask 0x51), not for the scenery, whose light on the ground is drawn. No falloff with the way."""
    n, max_ = struct.unpack_from(">H", lit)[0], 0
    at = list(struct.unpack_from(">%dI" % n, lit, 4))
    more = b""
    for (x, y, z), width in beams:
        pos = np.array([x, y, z]) + moon * MOON_UP
        cone = math.degrees(math.atan(max(width * 2.0, 2000) / MOON_UP))
        w = bytearray(0x12C)
        struct.pack_into(">4B4f4Bf", w, 0, 7, 3, 0, 0x51, *pos, MOON_UP + 300, *colour, 128, power)
        w[0x1F] = 3
        struct.pack_into(">5f", w, 0x2C, *-moon, cone, 400)
        more += bytes(w)
    out, new = bytearray(lit[:min(o for o in at if o)]), {}
    for o in sorted({o for o in at if o}):
        k = struct.unpack_from(">I", lit, o + 4)[0]
        new[o] = len(out)
        cut = bytearray(lit[o:o + 0x104 + 0x12C * k] + more)
        struct.pack_into(">I", cut, 4, k + len(beams))
        max_ = max(max_, k + len(beams))
        out += cut
    assert max_ <= 85  # the pool: 100, ten kept free
    struct.pack_into(">%dI" % n, out, 4, *[new.get(o, 0) for o in at])
    out[3] = max_
    return bytes(out)


# The cabin's plan, upstairs too (x and z from .. to), and how much of the moon still falls on who stands in it
CABIN = ((-86100, -75700, -40700, -28400), (-75700, -72100, -40700, -32200))
CABIN_FLOOR, CABIN_HEIGHT, INDOORS = 450.0, 6000.0, 8


# Lights in it for figures alone (x y z, how far): without the moon the disc's lamps, small and near the walls, left Leon black
# (DevJunior's pictures 130727 .. 130729); and how much stronger those lamps are
CABIN_FILL = ((-81200, 3000, -34800, 8200), (-75200, 3000, -37000, 6000))
FILL, LAMPS = (124, 112, 92), 1.3


def lamps_in(lit):
    """The cabin's own lamps LAMPS times as strong (rooms and figures), and CABIN_FILL, warm, in every cut."""
    n, max_ = struct.unpack_from(">H", lit)[0], 0
    at = list(struct.unpack_from(">%dI" % n, lit, 4))
    more = b""
    for x, y, z, r in CABIN_FILL:
        w = bytearray(0x12C)
        struct.pack_into(">4B4f4Bf", w, 0, 7, 1, 0, 0x51, x, y, z, r, *FILL, 128, 1.0)
        w[0x1F] = 3
        struct.pack_into(">f", w, 0x2C, 600)
        more += bytes(w)
    out, new = bytearray(lit[:min(o for o in at if o)]), {}
    for o in sorted({o for o in at if o}):
        k = struct.unpack_from(">I", lit, o + 4)[0]
        new[o] = len(out)
        cut = bytearray(lit[o:o + 0x104 + 0x12C * k])
        for i in range(k):
            q = 0x104 + 0x12C * i
            x, _, z = struct.unpack_from(">3f", cut, q + 4)
            if cut[q] & 1 and cut[q + 1] in (2, 3) and -86500 < x < -71800 and -41000 < z < -28000:
                for c in range(3):
                    cut[q + 0x14 + c] = min(255, round(cut[q + 0x14 + c] * LAMPS))
        struct.pack_into(">I", cut, 4, k + len(CABIN_FILL))
        max_ = max(max_, k + len(CABIN_FILL))
        out += cut + more
    assert max_ <= 85
    struct.pack_into(">%dI" % n, out, 4, *[new.get(o, 0) for o in at])
    out[3] = max_
    return bytes(out)


def indoors(sar, lit):
    """Light areas (game/light_area.cpp) for the cabin: r100 has none, so its sun shines on figures through the roof. Beige
    it went unnoticed; a blue moon painted Leon and the Ganados among the warm walls (DevJunior, 24.12.2026: "a veces en la
    casa"). In them the moon, the cuts' light MOON, falls to INDOORS percent; the lamps do the rest."""
    found = set()
    for p in L.cuts(lit):
        n = struct.unpack_from(">I", lit, p + 4)[0]
        sky = []
        for i in range(n):
            q = p + 0x104 + 0x12C * i
            if lit[q] & 1 and lit[q + 1] == 5 and lit[q + 3] & 1:
                v = np.array(struct.unpack_from(">3f", lit, q + 0x2C))
                sky.append((v[1] / np.linalg.norm(v), i))
        if sky:
            found.add(max(sky)[1])
    assert len(found) == 1, "the moon is not the same light in every cut"
    assert struct.unpack_from(">I", sar)[0] == 0, "the room has light areas of its own"
    moon, out = found.pop(), bytearray(sar[:16].ljust(16, b"\0"))
    struct.pack_into(">I", out, 0, len(CABIN))
    for x0, x1, z0, z1 in CABIN:
        a = bytearray(0xD8)
        a[2] = a[3] = a[0x39] = moon
        a[4:6] = b"\1\1"  # in use, a quadrilateral
        struct.pack_into(">3f", a, 8, CABIN_FLOOR, CABIN_HEIGHT, 100)
        struct.pack_into(">8f", a, 0x14, x0, z0, x1, z0, x1, z1, x0, z1)
        a[0x38] = INDOORS
        out += a
    return bytes(out)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("das")
    a.add_argument("--leaves", nargs=2, required=True)
    a.add_argument("--blocks", nargs="+", required=True)
    a.add_argument("--trees", type=int, default=24)
    a.add_argument("--beams", type=int, default=46)
    a.add_argument("--moonlight", type=float, default=1.0, help="how strongly a beam lights who stands in it")
    a.add_argument("--out", required=True)
    o = a.parse_args()
    rng = np.random.default_rng(100)
    das = open(o.das, "rb").read()
    body = Y.yz2.decode(das, 0x400)[0]
    entries, tags = Y.archive(body)
    ir, ic = [i for i, t in enumerate(tags) if t == b"SMD\0"][:2]
    ix, il, isat = tags.index(b"SMX\0"), tags.index(b"LIT\0"), tags.index(b"SAT\0")
    room, common = Smd(entries[ir]), Smd(entries[ic])
    blocks = []
    for f in o.blocks:
        d = open(f, "rb").read()
        blocks.append(Smd(d[struct.unpack_from(">I", d, 0x10)[0]:]))
    # textures
    first = struct.unpack_from(">I", common.rest)[0]
    images = G.tpl_images(common.rest[first:])
    like = next(h for h, _ in images if struct.unpack_from(">I", h, 4)[0] == 14 and h[0x22])
    base = len(images)
    images += pictures(*o.leaves, like, rng)
    common.rest = common.rest[:first] + G.build_tpl(images)
    # leaves
    tris, feet = world(room, common, blocks)
    for i, (count, size) in TREES.items():
        before = len(common.bins[i])
        common.bins[i] = with_leaves(common.bins[i], count, size, base, base + 1, rng)
        print("  tree %2d: %d twigs, %d -> %d bytes" % (i, count, before, len(common.bins[i])))
    ground = Ground(tris)
    floor = floor_tris(entries[isat])
    built = np.concatenate([t.reshape(-1, 3) for tex, t in tris if tex in BUILT])[:, [0, 2]]
    roofs = np.concatenate([t for tex, t in tris if tex in BUILT])
    # more trees: outside the floor, near its edge
    edge = []
    for x in np.arange(-100000, 96000, 700.0):
        for z in np.arange(-42000, 24000, 700.0):
            if inside(floor, x, z):
                continue
            near = [inside(floor, x + r * math.cos(t), z + r * math.sin(t)) for r in (1500, 2600) for t in
                    np.arange(0, 2 * math.pi, math.pi / 6)]
            if any(near[:12]) or not any(near[12:]):
                continue
            y = ground(x, z)
            if y is None or np.hypot(*(built - [x, z]).T).min() < 2600 or np.hypot(*(feet - [x, z]).T).min() < 2600:
                continue
            if max(abs((ground(x + dx, z + dz) or y) - y) for dx, dz in ((900, 0), (-900, 0), (0, 900), (0, -900))) > 900:
                continue
            edge.append((x, y, z))
    kinds = [6, 10, 5, 6, 10, 4]
    spots = spread(np.array(edge), o.trees, rng)
    for i, (x, y, z) in enumerate(spots):
        room.place(kinds[i % len(kinds)], (x, y - 60, z), (0, rng.uniform(0, 6.28), 0), (rng.uniform(0.9, 1.15),) * 3,
                   flags=0x18)
    print("  %d places beside the way, %d trees" % (len(edge), len(spots)))
    # beams: on the floor under the open sky
    p = L.cuts(entries[il])[0]
    sky = []
    for i in range(struct.unpack_from(">I", entries[il], p + 4)[0]):
        q = p + 0x104 + 0x12C * i
        if entries[il][q] & 1 and entries[il][q + 1] == 5:
            v = np.array(struct.unpack_from(">3f", entries[il], q + 0x2C))
            sky.append(v / np.linalg.norm(v))
    moon = max(sky, key=lambda v: v[1])
    free = []
    for x in np.arange(-128000, 100000, 1100.0):
        for z in np.arange(-42000, 24000, 1100.0):
            y = ground(x, z)
            if y is None or not inside(floor, x, z):
                continue
            up = [np.array([x, 0, z]) + moon * h / moon[1] for h in (0, 2500)]
            if any(inside(roofs, q[0] + dx, q[2] + dz) for q in up for dx in (-1700, 0, 1700) for dz in (-1700, 0, 1700)):
                continue  # (24.12.2026: with room for the beam's lamp, which walls do not stop)
            round_ = [ground(x + 1300 * math.cos(t), z + 1300 * math.sin(t), y) for t in np.arange(0, 6.2, math.pi / 4)]
            if any(q is None or abs(q - y) > 450 for q in round_):
                continue  # a bank or a hole: the light would lie there in rags
            free.append((x, y, z))
    template = room.bins[0]
    lamps = []
    for i, foot in enumerate(spread(np.array(free), o.beams, rng)):
        width = rng.uniform(420, 1300)
        lamps.append((foot, width))
        blob = beam(template, moon, foot, ground, width, rng.uniform(13000, 17500), int(i % 3 == 2),
                    (base + 2, base + 3, base + 4), rng)
        room.bins.append(blob)
        room.place(len(room.bins) - 1, foot, number=NUMBER)
    entries[il] = moonlight(lamps_in(entries[il]), lamps, moon, (205, 224, 250), o.moonlight)
    isar = tags.index(b"SAR\0")
    entries[isar] = indoors(entries[isar], entries[il])
    # (flag 0x40, patch 1025: no depth; else what is drawn after them, hair, vanishes behind them)
    # their object entry: order type 1 (after the figures), both sides, the moon's light, adding
    row = bytes([NUMBER, 0, 1, 2]) + bytes.fromhex("ffffff11") + struct.pack(">I", 0x40) + bytes([255, 255, 255, 1]) + bytes(0x80)
    smx = entries[ix]
    n = smx[1]
    assert all(smx[0x10 + 0x90 * i] != NUMBER for i in range(n))
    entries[ix] = smx[:1] + bytes([n + 1]) + smx[2:0x10 + 0x90 * n] + row
    entries[ir], entries[ic] = room.build(), common.build()
    new = Y.build_archive(body, entries)
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(Y.rebuild(das, new))
    print("  %d free places, %d beams, room %d -> %d bytes" % (len(free), o.beams, len(body), len(new)))


if __name__ == "__main__":
    main()
