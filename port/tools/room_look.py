#!/usr/bin/env python3
"""A room's look made over from the player's own disc file: fog, lights and scenery textures, nothing else. Shapes,
collision, routes, enemies and scripts stay byte for byte.

    python3 port/tools/room_look.py St1/r100.das --out "<Pack>/St1/r100.das"

No picture comes with this tool: every texture is computed from the one in the file (twice the size, its own fine
grain laid over it, wet and cold, mud and moss from noise). Only r100 (the forest before the village) has a recipe.
The result is a game file: it never goes into the repository."""
import argparse
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..")]
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import uhd_skin_convert as U  # noqa: E402
import yz2_pack as Y  # noqa: E402

LUMA = np.array([0.30, 0.59, 0.11])

# r100: texture -> (recipe, size factor)
R100 = {
    0: ("bark", 2), 6: ("wood", 2), 3: ("wood", 2), 4: ("wood", 2), 5: ("wood", 2), 20: ("planks", 2),
    38: ("wood", 1), 41: ("wood", 1), 57: ("roof", 1), 7: ("wood", 1), 23: ("wood", 1),
    25: ("rock", 2), 31: ("rock", 2), 27: ("rock", 2), 26: ("leaves", 2), 32: ("leaves", 2), 29: ("path", 2),
    30: ("path", 2), 34: ("card", 1), 36: ("card", 1), 47: ("card", 1), 49: ("grass", 1), 51: ("grass", 1),
    45: ("shingle", 2), 40: ("plaster", 1), 46: ("stone", 2), 66: ("wood", 1), 67: ("stone", 2), 8: ("sky", 1),
}


def noise(shape, cells, rng, octaves=4):
    """Periodic value noise 0..1 (the texture still tiles)."""
    h, w = shape
    out, amp, total = np.zeros(shape), 1.0, 0.0
    for _ in range(octaves):
        cy, cx = max(1, round(cells * h / max(h, w))), max(1, round(cells * w / max(h, w)))
        g = rng.random((cy, cx))
        y, x = np.arange(h) * cy / h, np.arange(w) * cx / w
        y0, x0 = y.astype(int), x.astype(int)
        fy, fx = y - y0, x - x0
        fy, fx = (fy * fy * (3 - 2 * fy))[:, None], (fx * fx * (3 - 2 * fx))[None]
        a, b = g[y0 % cy][:, x0 % cx], g[y0 % cy][:, (x0 + 1) % cx]
        c, d = g[(y0 + 1) % cy][:, x0 % cx], g[(y0 + 1) % cy][:, (x0 + 1) % cx]
        out += amp * ((a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy)
        total += amp
        amp, cells = amp * 0.5, cells * 2
    out /= total
    return (out - out.min()) / max(float(np.ptp(out)), 1e-6)


def blur(x, r):
    """Box blur, twice, wrapping at the edges."""
    for _ in range(2):
        for ax in (0, 1):
            x = sum(np.roll(x, k, ax) for k in range(-r, r + 1)) / (2 * r + 1)
    return x


def enlarge(x, k):
    """k times the size (wrapping), with the texture's own finest grain laid over it at the new size."""
    if k == 1:
        return x.copy()
    h, w = x.shape[:2]
    p = 8
    pad = np.pad(x, ((p, p), (p, p), (0, 0)), "wrap")
    ch = [np.asarray(Image.fromarray(pad[..., c].astype(np.float32), "F").resize(
        ((w + 2 * p) * k, (h + 2 * p) * k), Image.BICUBIC)) for c in range(3)]
    big = np.stack(ch, -1)[p * k:-p * k, p * k:-p * k].astype(np.float64)
    lum = x @ LUMA
    grain = np.tile(lum - blur(lum, 1), (k, k))
    # a shifted copy, so that the grain of the repeats does not line up with the shapes below
    grain = 0.5 * (np.roll(grain, (h // 3, w // 5), (0, 1)) + np.roll(grain, (h // 2 + 7, 2 * w // 3), (0, 1))) * 1.4
    level = big @ LUMA
    local = np.sqrt(blur((level - blur(level, 2)) ** 2, 4))
    return big + (grain * np.clip(local / (local.mean() + 1e-6), 0.3, 1.6) * 0.55)[..., None]


COLOUR = 1.6  # how much more of their own colour the textures keep than the recipes of the first night (v1 .. v6)


def tone(x, sat, gain, tint, contrast=1.0):
    sat = min(1.0, sat * COLOUR)
    lum = (x @ LUMA)[..., None]
    mean = lum.mean()
    x = lum + (x - lum) * sat
    x = mean + (x - mean) * contrast
    return x * gain * np.array(tint)


def wet(x, amount, colour=(0.80, 0.93, 1.0), power=3.0):
    """Cold light on the upper sides of what stands out: a wet surface under a grey sky."""
    lum = x @ LUMA
    rise = blur(lum, 1) - np.roll(blur(lum, 1), -2, 0)
    rise = np.clip(rise / (np.abs(rise).mean() * 4 + 1e-6), 0, 1) ** (power / 2)
    return x + (rise * amount)[..., None] * np.array(colour)


def over(x, colour, mask):
    """`colour` (r g b or a picture) laid over x where the mask is 1, keeping x's light and dark."""
    lum = (x @ LUMA)[..., None]
    c = np.asarray(colour, float) * (0.55 + 0.45 * lum / max(lum.mean(), 1e-6))
    m = mask[..., None]
    return x * (1 - m) + c * m


def step(x, a, b):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def mud(shape, rng):
    """Trodden wet mud (r g b) with small puddles, and the puddles' mask."""
    n = noise(shape, 9, rng, 6)
    f = noise(shape, 40, rng, 3)
    height = 0.7 * n + 0.3 * f
    slope = height - np.roll(height, -2, 0)
    slope /= np.abs(slope).mean() * 3 + 1e-6
    base = np.array([50.0, 43.0, 35.0]) * (0.62 + 0.75 * height)[..., None]
    base += np.clip(slope, 0, 1)[..., None] * np.array([26.0, 29.0, 31.0]) - np.clip(-slope, 0, 1)[..., None] * 14.0
    pool = 0.80 * step(noise(shape, 8, rng, 5), 0.60, 0.74)
    sky = np.array([92.0, 94.0, 88.0]) * (0.55 + 0.75 * noise(shape, 14, rng, 4))[..., None]
    return base * (1 - pool[..., None]) + sky * pool[..., None], pool


def recipe(kind, x, rng):
    s = x.shape[:2]
    if kind == "leaves":
        # at night: a dark, wet carpet, not single bright leaves; a few pale ones and the moon's glints stand out
        x = tone(x, 0.30, 0.36, (1.0, 1.0, 0.96), 0.80)
        x = over(x, (62, 52, 34), 0.55 * step(noise(s, 34, rng, 3), 0.76, 0.84))
        x = over(x, (22, 22, 21), 0.85 * step(noise(s, 6, rng), 0.42, 0.68))
        return wet(x, 20, (0.86, 1.0, 1.06)) if min(s) >= 128 else x
    if kind == "path":
        # these pictures run along x = 0..1 from side to side: the trodden part lies in the middle
        x = tone(x, 0.45, 0.60, (0.98, 1.0, 1.0), 1.0)
        u = np.linspace(0, 1, s[1])[None] + 0.10 * (noise(s, 6, rng) - 0.5)
        mid = step(u, 0.16, 0.34) * (1 - step(u, 0.66, 0.84))
        m, pool = mud(s, rng)
        rut = np.exp(-((u - 0.38) / 0.045) ** 2) + np.exp(-((u - 0.62) / 0.045) ** 2)
        m = m * (1 - 0.30 * rut[..., None])
        keep = 0.35 * step(noise(s, 24, rng), 0.55, 0.75) * (1 - pool)  # some leaves stay in the mud
        k = (mid * (0.92 - keep))[..., None]
        return wet(x * (1 - k) + m * k, 16)
    if kind == "bark":
        x = tone(x, 0.45, 0.62, (0.96, 1.0, 0.98), 1.25)
        x = over(x, (38, 42, 29), 0.45 * step(noise(s, 5, rng), 0.50, 0.75))
        return wet(x, 12)
    if kind == "rock":
        x = tone(x, 0.45, 0.72, (0.95, 1.0, 1.02), 1.15)
        x = over(x, (38, 43, 29), 0.55 * step(noise(s, 5, rng), 0.52, 0.72))
        return wet(x, 20)
    if kind in ("wood", "planks", "roof"):
        x = tone(x, 0.35, 0.66 if kind != "roof" else 0.55, (0.96, 1.0, 1.0), 1.12)
        x = x * (1 - 0.45 * step(noise(s, 4, rng), 0.5, 0.85)[..., None])  # damp stains
        if kind != "wood":
            x = over(x, (42, 50, 30), 0.45 * step(noise(s, 7, rng), 0.58, 0.80))
        return wet(x, 9)
    if kind == "shingle":
        x = tone(x, 0.45, 0.64, (0.95, 1.0, 0.98), 1.1)
        x = over(x, (40, 46, 31), 0.55 * step(noise(s, 5, rng), 0.45, 0.70))
        return wet(x, 14)
    if kind == "plaster":
        x = tone(x, 0.45, 0.66, (0.94, 1.0, 1.02), 1.15)
        return x * (1 - 0.40 * step(noise(s, 4, rng), 0.45, 0.85)[..., None])
    if kind == "stone":
        x = tone(x, 0.40, 0.72, (0.95, 1.0, 1.02), 1.1)
        return wet(over(x, (42, 50, 30), 0.45 * step(noise(s, 6, rng), 0.55, 0.78)), 12)
    if kind == "grass":
        return tone(x, 0.22, 0.30, (0.92, 1.0, 1.02), 1.0)
    if kind == "card":
        return tone(x, 0.25, 0.28, (0.96, 1.0, 1.0), 1.0)
    if kind == "sky":
        return tone(x, 0.1, 0.90, (0.74, 1.0, 1.18), 1.3)
    raise KeyError(kind)


def texture(hdr, data, kind, k, seed):
    h, w = struct.unpack_from(">HH", hdr)
    assert struct.unpack_from(">I", hdr, 4)[0] == 14, "only CMPR textures have a recipe"
    x = np.asarray(U.decode_gx(h, w, 14, data), dtype=np.float64).reshape(h, w, -1)[..., :3]
    y = np.clip(recipe(kind, enlarge(x, k), np.random.default_rng(seed)), 0, 255)
    im = Image.fromarray(y.round().astype(np.uint8)).convert("RGBA")
    n = hdr[0x22]
    levels = [im]
    if n:
        for _ in range(n + (k > 1)):
            a, b = levels[-1].size
            if min(a, b) <= 8:
                break
            levels.append(levels[-1].resize((a // 2, b // 2), Image.BOX))
    nh, nd = H.encode_levels(levels, 14, hdr, H.enc_cmpr)
    if not n:  # as the original: one level, its own filters
        nh = nh[:0x14] + hdr[0x14:0x24]
    return nh, nd


def cuts(lit):
    n = struct.unpack_from(">H", lit)[0]
    return [o for o in struct.unpack_from(">%dI" % n, lit, 4) if o]


# The night of the remake's first forest, measured on captures of it (mist 42 62 78 and up only where the moon falls in,
# the picture's middle value 7 .. 21, ground on average 13 21 28): fog colour, how far the fog's end stays, the other parallel lights' factors, the figures' ambient
# light, the moon's colour (at intensity 1).
# (24.12.2026, the player: "se pierden más los colores y debe de estar ligeramente más clarito") a little lighter, and the light
# less blue, so that wood, moss, mud and dead leaves keep their own hues; the cold comes from the mist and the beams.
NIGHTS = {
    "dark": ((32, 49, 61), 0.64, (0.17, 0.20, 0.23), (25, 26, 28), (128, 145, 165)),
    "clear": ((41, 61, 73), 0.68, (0.24, 0.28, 0.32), (31, 32, 34), (162, 180, 202)),
}
MOON_HEIGHT = 62.0  # degrees above the horizon (the room's highest light stands at 45)


def light(lit, fog, reach, sun, ambient, moon):
    """The fog blue and nearer; each cut's highest parallel light becomes the moon: high above, from the side it came
    from (the shadows laid on the ground stay right), cold and the strongest; the other parallel lights only fill.
    Lamps and windows stay as they are."""
    out = bytearray(lit)
    for p in cuts(lit):
        kind, start, end = struct.unpack_from(">Iff", lit, p + 8)
        if kind:
            struct.pack_into(">ff", out, p + 12, start * reach if start > 0 else start, end * reach)
            out[p + 20:p + 23] = bytes(fog)
        out[p + 0xFC:p + 0xFF] = bytes(ambient)
        sky = []
        for i in range(struct.unpack_from(">I", lit, p + 4)[0]):
            q = p + 0x104 + 0x12C * i
            if lit[q] & 1 and lit[q + 1] == 5:  # the parallel lights
                v = np.array(struct.unpack_from(">3f", lit, q + 0x2C), float)
                sky.append((v[1] / max(np.linalg.norm(v), 1e-6), q, v))
                for c in range(3):
                    out[q + 0x14 + c] = min(255, round(lit[q + 0x14 + c] * sun[c]))
        if sky and max(sky, key=lambda k: k[0])[0] > 0.4:
            _, q, v = max(sky, key=lambda k: k[0])
            far, flat = np.linalg.norm(v), np.array([v[0], 0.0, v[2]])
            up = math.radians(MOON_HEIGHT)
            v = far * (math.cos(up) * flat / max(np.linalg.norm(flat), 1e-6) + np.array([0.0, math.sin(up), 0.0]))
            struct.pack_into(">3f", out, q + 0x2C, *v)
            out[q + 0x14:q + 0x17] = bytes(moon)
            struct.pack_into(">f", out, q + 0x18, 1.0)
    return bytes(out)


INDOORS = (4, 11)  # r100's cuts for the first house: its rooms' own lights shine only in them, their fog begins further away
WINDOW = 10  # the look out through its blinds


def indoors(lit, disc):
    """The people in the house without the moon (DevJunior, 28.12.2026: "los personajes se ven azulados dentro de la casa"): the
    cut's sun lit the trees outside and everybody alike. Outside it stays the moon; the people get a light of their own in a
    slot the cut leaves empty: where the disc's sun stands, as warm as the walls. `lit` made by light(), `disc` the player's."""
    out = bytearray(lit)
    for c in INDOORS + (WINDOW,):
        p, d = cuts(lit)[c], cuts(disc)[c]
        out[p + 0xFC:p + 0xFF] = bytes((30, 28, 24) if c != WINDOW else (23, 22, 19))
        if c == WINDOW:
            continue
        at = [p + 0x104 + 0x12C * i for i in range(struct.unpack_from(">I", lit, p + 4)[0])]
        sun = next(q for q in at if lit[q] & 2 and lit[q + 1] == 5 and lit[q + 3] == 0x51)
        free = next(q for q in at[:31] if lit[q] == 5 and lit[q + 1] == 0 and not any(lit[q + 4:q + 0x18]))
        out[free:free + 0x12C] = disc[d + (sun - p):d + (sun - p) + 0x12C]
        out[free + 3] = 0x41  # the figures
        out[free + 0x14:free + 0x17] = bytes((152, 137, 112))
        struct.pack_into(">f", out, free + 0x18, 1.0)
        out[sun + 3] = 0x10   # the scenery
        for q in at:
            if q != sun and lit[q] & 2 and lit[q + 1] == 5:  # the weak ones that only fill
                out[q + 0x14:q + 0x17] = bytes((36, 33, 28) if lit[q + 3] == 0x47 else (27, 26, 24))
    return bytes(out)


def scenery(smd, table=R100):
    """The room's common scenery with the made-over textures (its last part is the one texture palette)."""
    at = struct.unpack_from(">I", smd, 8)[0]
    first = struct.unpack_from(">I", smd, at)[0]
    images = G.tpl_images(smd[at + first:])
    for i, (kind, k) in table.items():
        images[i] = texture(*images[i], kind, k, 100 + i)
        print("  texture %2d: %s x%d" % (i, kind, k), flush=True)
    assert struct.unpack_from(">I", smd, 12)[0] == len(smd), "this scenery list has motions"
    out = bytearray(smd[:at + first] + G.build_tpl(images))
    out += bytes(-len(out) % 32)
    struct.pack_into(">I", out, 12, len(out))  # the (empty) motion table stays at the end
    return bytes(out)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("das")
    a.add_argument("--out", required=True)
    a.add_argument("--night", choices=sorted(NIGHTS), default="dark")
    o = a.parse_args()
    das = open(o.das, "rb").read()
    body = Y.yz2.decode(das, 0x400)[0]
    entries, tags = Y.archive(body)
    smd = [i for i, t in enumerate(tags) if t == b"SMD\0"]
    assert os.path.basename(o.das).lower() == "r100.das" and len(smd) == 2, "only r100 has a recipe"
    for i, t in enumerate(tags):
        if t == b"LIT\0":
            disc = entries[i]
            entries[i] = light(disc, *NIGHTS[o.night])
            if len(cuts(disc)) == 16:
                entries[i] = indoors(entries[i], disc)
    entries[smd[1]] = scenery(entries[smd[1]])
    new = Y.build_archive(body, entries)
    back = Y.archive(new)[0]
    touched = {smd[1]} | {i for i, t in enumerate(tags) if t == b"LIT\0"}
    old = Y.archive(body)[0]
    for i in range(len(old)):
        assert i in touched or back[i] == old[i], "entry %d changed" % i
    data = Y.rebuild(das, new)
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(data)
    print("room archive %d -> %d bytes, file %d -> %d bytes" % (len(body), len(new), len(das), len(data)))


if __name__ == "__main__":
    main()
