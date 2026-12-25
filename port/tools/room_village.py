#!/usr/bin/env python3
"""r101 (the village) in the look of the 2023 remake, first part: tiled roofs, plaster coming off rubble walls, trodden wet
ground, rusty sheds, a pale overcast evening. Shapes, collision, routes, enemies and scripts stay byte for byte.

    python3 port/tools/room_village.py St1/r101.das --pictures DIR --out "<Pack>/St1/r101.das"

DIR: the player's own pictures (none is part of the repository): stone.jpg, stone2.jpg, plaster.jpg, soil.jpg, gravel.jpg,
rust.jpg, timber.jpg. Roof tiles, mud, moss and the sky are computed. The result is a game file: it never goes into the repository."""
import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..")]
import room_look as L  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_slim as SL  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
import yz2_pack as Y  # noqa: E402

FOG = (104, 97, 84)  # (red below 108: the app's dusk, gx_fixed_shaders.h kDuskFog)
FOG_START, FOG_END = -3000.0, 98000.0
# The game draws the scenery as far as fog end * (1 - this ratio): the disc's 175 m * 0.4 = 70 m. With the nearer fog and the disc's
# ratio (0.6) only 39 m were left: houses and the tower went, and the new roofs on them stood in the air (DevJunior, 24.12.2026:
# "se ven techos volando")
FAR_RATIO = 1.0 - 70000.0 / FOG_END
GAIN = 0.84  # all of the village darker than its sky
PICTURES = {}


def lum(x):
    return x @ L.LUMA


def level(x, mean, sat=1.0, tint=(1, 1, 1), contrast=1.0):
    """x with this mean light, its colours `sat` times as strong."""
    g = lum(x)[..., None]
    y = (g + (x - g) * sat) * np.array(tint, float)
    m = lum(y).mean()
    return (m + (y - m) * contrast) * (mean / max(m, 1e-6))


def picture(name, h, w, repeat=1):
    """A picture of the player's, `repeat` times across the width."""
    im = PICTURES[name]
    s = max(8, w // repeat)
    x = np.asarray(im.resize((s, s), Image.LANCZOS), float)
    return np.tile(x, (-(-h // s), -(-w // s), 1))[:h, :w]


def tiles(h, w, cols, rows, rng, light=58.0):
    """Barrel tiles seen from the front, eaves at the bottom: covers and channels in turn, every row overlapping the next."""
    x = (np.arange(w) + 0.5) / w * cols
    c = x.astype(int)
    lean = 0.10 * (rng.random((cols,)) - 0.5)
    y = (np.arange(h)[:, None] + 0.5) / h * rows + (0.34 * rng.random(cols))[c][None] + lean[c][None] * (x - c)[None]
    r = np.floor(y).astype(int) % rows
    down = y - np.floor(y)                        # 0 the upper end of a tile, 1 its lower edge
    u = 2 * (x - c) - 1
    cover = np.abs(u) < 0.62                      # the round tile on top, the rest is the channel beside it
    side = np.where(cover, u / 0.62, 0)
    body = np.sqrt(np.clip(1 - side ** 2, 0, 1))
    shade = np.where(cover, 0.42 + 0.62 * body - 0.20 * side, 0.30 + 0.12 * np.abs(u))[None]
    shade = shade * (0.80 + 0.28 * down)          # it rises towards its edge, over the next one
    shade = shade * (1 - 0.62 * np.exp(-(down / 0.09) ** 2)) + 0.16 * np.exp(-((1 - down) / 0.05) ** 2) * cover[None]
    kinds = np.array([(150, 84, 56), (136, 72, 50), (162, 100, 70), (122, 66, 48), (146, 104, 78), (112, 74, 60)], float)
    kind = rng.integers(0, len(kinds), (rows, cols))
    each = (0.80 + 0.36 * rng.random((rows, cols)))[..., None]
    out = (kinds[kind] * each)[r, np.broadcast_to(c[None], r.shape)] * shade[..., None]
    s = (h, w)
    out *= (0.80 + 0.40 * L.noise(s, 90, rng, 3))[..., None]
    out = L.over(out, (96, 92, 80), 0.55 * L.step(L.noise(s, 26, rng, 4), 0.62, 0.80))   # lichen
    out = L.over(out, (52, 56, 34), 0.60 * L.step(L.noise(s, 9, rng, 5), 0.60, 0.80))    # moss
    out *= (1 - 0.35 * L.step(L.noise(s, 5, rng, 4), 0.55, 0.85))[..., None]             # damp
    return level(out, light, 0.62)


def ground(h, w, rng, light, pools=0.7, repeat=2):
    """Trodden wet earth: soil and gravel, darker where it is wet, with shallow puddles that hold the sky."""
    s = (h, w)
    k = L.step(L.noise(s, 6, rng, 5), 0.40, 0.68)[..., None]
    x = level(picture("soil", h, w, repeat), light * 0.66, 0.24, (1.15, 0.98, 0.84), 1.2) * (1 - k)
    x = x + level(picture("gravel", h, w, repeat), light * 0.60, 0.24, (1.12, 0.985, 0.87), 1.15) * k
    n = L.noise(s, 7, rng, 6)
    damp = L.step(n, 0.40, 0.66)
    x = x * (1 - 0.42 * damp[..., None])
    pool = pools * L.step(n, 0.74, 0.86)
    sky = np.array(FOG, float) * (0.36 + 0.24 * L.noise(s, 10, rng, 3))[..., None]
    x = x * (1 - pool[..., None]) + sky * pool[..., None]
    return L.wet(x, 7, (1.0, 0.98, 0.90))


def grey(x, warm=0.55):
    """The purple cast of the disc's pictures out: their light, on a warm grey, some of their own colour left."""
    g = lum(x)[..., None]
    return (1 - warm) * (g + (x - g) * 0.45) + warm * g * np.array([1.07, 1.0, 0.88])


def walls(x, rng):
    h, w = x.shape[:2]
    s = (h, w)
    light = lum(x).mean()
    stone = level(picture("stone", h, w, 2), light * 0.58, 0.26, (1.075, 0.995, 0.90), 1.45)
    other = level(picture("stone2", h, w, 2), light * 0.60, 0.24, (1.075, 0.995, 0.90), 1.45)
    k = L.step(L.noise(s, 4, rng, 4), 0.42, 0.62)[..., None]
    stone = stone * (1 - k) + other * k
    height = np.linspace(1, 0, h)[:, None]        # plaster holds longest under the eaves
    n = 0.72 * L.noise(s, 5, rng, 6) + 0.28 * height
    on = L.step(n, 0.62, 0.65)
    edge = np.clip(L.blur(on, 3) - on, 0, 1)      # the broken edge throws a shadow on the stones
    coat = level(picture("plaster", h, w, 2), light * 0.88, 0.20, (1.03, 1.0, 0.93), 1.1)
    coat *= (1 - 0.30 * L.step(L.noise(s, 9, rng, 4), 0.50, 0.80))[..., None]
    y = stone * (1 - on[..., None]) + coat * on[..., None]
    y *= (1 - 0.55 * edge)[..., None]
    y *= (1 - 0.35 * np.exp(-((1 - height) / 0.14)) - 0.30 * np.exp(-(height / 0.16)))[..., None]  # soot above, splashes below
    return L.over(y, (44, 47, 32), 0.45 * L.step(L.noise(s, 6, rng, 4) + 0.25 * (1 - height), 0.78, 0.98))


def recipe(kind, x, rng):
    h, w = x.shape[:2]
    s = (h, w)
    light = lum(x).mean()
    if kind == "tiles35":  # below the eaves the disc's picture has a strip of wall, at the sides the gable's stones
        y = tiles(h, w, 30, 11, rng, 47.0)
        low = int(h * 0.865)
        y[low:] = grey(x[low:]) * 0.9
        y[int(h * 0.835):low] *= 0.25
        return y
    if kind == "tiles72":
        return tiles(h, w, 40, 7, rng, 40.0)
    if kind == "tiles39":
        return tiles(h, w, 28, 5, rng, 40.0)
    if kind == "rust":
        y = level(picture("rust", h, w, max(1, w // h)), 46.0, 0.62, contrast=1.15)
        return y * (1 - 0.4 * L.step(L.noise(s, 4, rng), 0.5, 0.85)[..., None])
    if kind == "walls":
        return walls(x, rng)
    if kind == "belfry":  # the watch tower: weathered plaster, dark and brown
        y = level(grey(x), light * 0.62, 1.0, (1.10, 0.99, 0.87), contrast=1.20)
        y *= (1 - 0.45 * L.step(L.noise(s, 4, rng, 5), 0.42, 0.75))[..., None]
        return L.over(y, (40, 40, 28), 0.40 * L.step(L.noise(s, 6, rng), 0.55, 0.80))
    if kind == "boards":  # upright weathered boards, each its own, gaps between them
        n = 13
        at = np.cumsum(np.r_[0, rng.uniform(0.7, 1.3, n)])
        at = at / at[-1] * w
        t = np.asarray(PICTURES["timber"].resize((h, h), Image.LANCZOS), float)
        y = np.zeros((h, w, 3))
        u = np.arange(w)
        for a, b in zip(at, at[1:]):
            c = np.nonzero((u >= a) & (u < b))[0]
            if not len(c):
                continue
            k = int(rng.integers(h - len(c)))
            board = np.roll(t[:, k:k + len(c)], int(rng.integers(h)), 0) * rng.uniform(0.62, 1.20)
            edge = np.minimum(c - a, b - 1 - c)
            y[:, c] = board * np.clip(0.16 + edge / 4.0, 0.16, 1)[None, :, None]
        y = level(y, light * 1.0, 0.35, (1.12, 1.0, 0.86), 1.15)
        y *= (1 - 0.45 * L.step(L.noise(s, 4, rng, 4), 0.5, 0.8))[..., None]
        for v in (0.02, 0.50, 0.98):  # the rails' shadow behind the nails
            y *= (1 - 0.35 * np.exp(-((np.linspace(0, 1, h) - v) / 0.012) ** 2))[:, None, None]
        return y
    if kind == "masonry":  # pictures with windows and arches in them: only their colours
        y = level(grey(x), light * 0.92, 1.0, contrast=1.08)
        return L.over(y, (46, 49, 34), 0.40 * L.step(L.noise(s, 5, rng), 0.55, 0.80))
    if kind == "planks":
        y = level(grey(x, 0.70), light * 1.02, contrast=1.12)
        y *= (1 - 0.32 * L.step(L.noise(s, 4, rng), 0.5, 0.85)[..., None])
        return L.over(y, (50, 52, 34), 0.30 * L.step(L.noise(s, 7, rng), 0.62, 0.82))
    if kind == "dim":  # near white on the disc
        return level(grey(x, 0.7), light * 0.38, 1.0, (1.06, 1.0, 0.90), 1.1)
    if kind == "bark":
        y = level(grey(x, 0.45), light * 0.62)
        return L.over(y, (44, 47, 30), 0.45 * L.step(L.noise(s, 5, rng), 0.50, 0.75))
    if kind == "leaves":  # a carpet of dead leaves, bare wet earth through it
        y = level(x, light * 0.80, 0.80, contrast=1.05)
        k = 0.80 * L.step(L.noise(s, 6, rng, 5), 0.48, 0.70)[..., None]
        return y * (1 - k) + ground(h, w, rng, light * 0.72, 0.0) * k
    if kind == "straw":
        y = level(grey(x, 0.25), light * 0.60)
        k = 0.75 * L.step(L.noise(s, 6, rng, 5), 0.42, 0.66)[..., None]
        return y * (1 - k) + ground(h, w, rng, light * 0.68, 0.25) * k
    if kind == "square":
        return ground(h, w, rng, light * 0.70, 0.75)
    if kind == "path":  # leaves at both sides (x), the trodden part between
        u = np.linspace(0, 1, w)[None] + 0.10 * (L.noise(s, 6, rng) - 0.5)
        mid = (L.step(u, 0.14, 0.32) * (1 - L.step(u, 0.68, 0.86)))[..., None]
        rut = np.exp(-((u - 0.40) / 0.04) ** 2) + np.exp(-((u - 0.61) / 0.04) ** 2)
        m = ground(h, w, rng, light * 0.68, 0.6, 1) * (1 - 0.28 * rut[..., None])
        return level(x, light * 0.78, 0.8) * (1 - mid) + m * mid
    if kind == "bank":
        return L.wet(level(grey(x, 0.60), light * 0.72, contrast=0.9), 5, (1, 0.96, 0.86))
    if kind == "sky":  # an even cover of cloud, palest over the hills
        g = 0.55 * L.blur(lum(x), 2) / 255 + 0.45 * L.noise(s, 5, rng, 5) * np.linspace(1, 0.5, h)[:, None]
        g = (g - g.min()) / max(float(np.ptp(g)), 1e-6)
        v = np.linspace(0, 1, h)[:, None]
        g = 0.50 + 0.34 * g + 0.34 * L.step(v, 0.20, 0.95)
        return np.clip(g, 0, 1.08)[..., None] * np.array([232.0, 226.0, 206.0])
    raise KeyError(kind)


R101 = {
    35: ("tiles35", 2), 72: ("tiles72", 2), 39: ("tiles39", 2), 61: ("rust", 2), 96: ("rust", 1), 38: ("walls", 2),
    64: ("belfry", 1), 65: ("belfry", 1), 67: ("masonry", 2), 74: ("masonry", 1), 59: ("masonry", 1), 71: ("masonry", 2),
    28: ("boards", 2), 26: ("planks", 2), 34: ("planks", 1), 62: ("planks", 2), 82: ("planks", 1), 57: ("planks", 1),
    63: ("dim", 1), 29: ("planks", 1), 27: ("planks", 1), 55: ("bark", 1), 48: ("leaves", 2), 46: ("bank", 2), 51: ("bank", 2), 52: ("bank", 2),
    49: ("straw", 2), 47: ("path", 2), 53: ("square", 2), 85: ("square", 2), 1: ("sky", 2),
}


# models whose parts with the sheds' sheet (39, now tiles) stand upright: rust (61) there
UPRIGHT, SHEET, RUST = (10, 32, 43), 39, 61


def upright(smd):
    out = bytearray(smd)
    at = struct.unpack_from(">I", smd, 4)[0]
    for number in UPRIGHT:
        o = at + struct.unpack_from(">I", smd, at + 4 * number)[0]
        found = [p for p, t in SL.part_lists(smd[o:]) if t and smd[o + p + 0xC] == SHEET]
        assert len(found) == 1, "model %d is another one" % number
        out[o + found[0] + 0xC] = RUST
    return bytes(out)


def texture(hdr, data, kind, k, seed):
    h, w = struct.unpack_from(">HH", hdr)
    assert struct.unpack_from(">I", hdr, 4)[0] == 14, "only CMPR textures have a recipe"
    x = np.asarray(U.decode_gx(h, w, 14, data), dtype=np.float64).reshape(h, w, -1)[..., :3]
    y = np.clip(recipe(kind, L.enlarge(x, k), np.random.default_rng(seed)), 0, 255)
    if kind != "sky":
        y = y * GAIN
    y[y.max(-1) < 1] = 1
    im = Image.fromarray(y.round().astype(np.uint8)).convert("RGBA")
    levels, n = [im], hdr[0x22]
    # small steps for all but the sky: the finer pictures would flicker in the distance without them
    steps = n + (k > 1) if n else (0 if kind == "sky" else 5)
    for _ in range(steps):
        a, b = levels[-1].size
        if min(a, b) <= 8:
            break
        levels.append(levels[-1].resize((a // 2, b // 2), Image.BOX))
    head = hdr if n or not steps else hdr[:0x14] + HDR_MIP[0x14:0x24]  # (how it repeats stays its own)
    nh, nd = H.encode_levels(levels, 14, head, H.enc_cmpr)
    if not steps:
        nh = nh[:0x14] + hdr[0x14:0x24]
    return nh, nd


HDR_MIP = None


def scenery(smd):
    global HDR_MIP
    at = struct.unpack_from(">I", smd, 8)[0]
    first = struct.unpack_from(">I", smd, at)[0]
    images = G.tpl_images(smd[at + first:])
    HDR_MIP = images[38][0]  # a repeating picture of the room with steps: its filters for those that had none
    for i, (kind, k) in R101.items():
        images[i] = texture(*images[i], kind, k, 200 + i)
        print("  texture %2d: %s x%d" % (i, kind, k), flush=True)
    assert struct.unpack_from(">I", smd, 12)[0] == len(smd), "this scenery list has motions"
    out = bytearray(smd[:at + first] + G.build_tpl(images))
    out += bytes(-len(out) % 32)
    struct.pack_into(">I", out, 12, len(out))
    return bytes(out)


def light(lit):
    """The haze only: every lamp and every light on the figures stays the disc's."""
    out = bytearray(lit)
    for p in L.cuts(lit):
        if struct.unpack_from(">I", lit, p + 8)[0]:
            struct.pack_into(">ff", out, p + 12, FOG_START, FOG_END)
            out[p + 20:p + 23] = bytes(FOG)
            struct.pack_into(">f", out, p + 0x44, FAR_RATIO)
    return bytes(out)


def brighter_sky(smx):
    """The object list's colour of the sky (number 0: 122 of 255 on the disc)."""
    out = bytearray(smx)
    assert out[0x10] == 0 and tuple(out[0x1C:0x1F]) == (122, 122, 122), "another object list"
    out[0x1C:0x1F] = bytes([176, 174, 168])
    return bytes(out)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("das")
    a.add_argument("--pictures", required=True)
    a.add_argument("--out", required=True)
    o = a.parse_args()
    for n in ("stone", "stone2", "plaster", "soil", "gravel", "rust", "timber"):
        PICTURES[n] = Image.open(os.path.join(o.pictures, n + ".jpg")).convert("RGB")
    das = open(o.das, "rb").read()
    body = Y.yz2.decode(das, 0x400)[0]
    entries, tags = Y.archive(body)
    smd = [i for i, t in enumerate(tags) if t == b"SMD\0"]
    assert os.path.basename(o.das).lower() == "r101.das" and len(smd) == 1, "only r101 has a recipe"
    lit = [i for i, t in enumerate(tags) if t == b"LIT\0"][0]
    entries[lit] = light(entries[lit])
    smx = tags.index(b"SMX\0")
    entries[smx] = brighter_sky(entries[smx])
    entries[smd[0]] = scenery(upright(entries[smd[0]]))
    new = Y.build_archive(body, entries)
    back, old = Y.archive(new)[0], Y.archive(body)[0]
    for i in range(len(old)):
        assert i in (lit, smx, smd[0]) or back[i] == old[i], "entry %d changed" % i
    data = Y.rebuild(das, new)
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(data)
    print("room archive %d -> %d bytes, file %d -> %d bytes" % (len(body), len(new), len(das), len(data)))


if __name__ == "__main__":
    main()
