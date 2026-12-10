#!/usr/bin/env python3
"""An outfit's colours and a pendant for a player archive (pl00/pl08 .drs; wish of DevJunior, 10.12.2026, three
pictures of Dante over Leon: "Me ayudas a hacer esta skin por favor": red leather jacket, black shirt, red-brown
straps, brown trousers, a silver chain with a red pendant on the shirt):

    skin_outfit.py SKIN.drs OUT.drs [--tint SLOT=R,G,B[@MAXGAIN]] ... [--pendant SLOT] [--tpl 1] [--entries 0,6,9,12]

--tint     the texture SLOT of palette --tpl in that mean colour: every used texel keeps its light and shade (its
           brightness against the texture's mean, at most MAXGAIN times it: fur or stitching does not glare) and takes
           the colour's hue; small grey metal (zip pulls, buckles: grey and bright) stays as it is
--pendant  a silver chain from the neck's sides down to the upper chest and a red shield-shaped gem with a silver rim painted on the
           shirt's texture SLOT (where its texels lie on the models of --entries; Leon's T-pose: neck about y 1580,
           the breastbone's front z > 40); the texture enlarged first to at least --pendant-size

Disc and mod files never go into the repository; this tool only reads and writes the paths given.
"""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_face as F  # noqa: E402
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


def used_mask(entries, users, mat, w, h):
    pos = F.uv_positions([entries[e] for e in users if entries[e]], mat, w, h)
    return pos, np.isfinite(pos[..., 0])


def tint(rgb, used, colour, max_gain):
    lum = rgb @ np.array([0.3, 0.59, 0.11])
    sat = rgb.max(-1) - rgb.min(-1)
    metal = (sat < 12) & (lum > 2.4 * max(lum[used].mean(), 1.0))
    on = used & ~metal
    if not on.any():
        return rgb, 0
    rel = np.minimum(lum / max(lum[on].mean(), 1.0), max_gain)
    target = np.array(colour, np.float32)
    out = rgb.copy()
    col = rel[..., None] * target[None, None, :]
    # bright leather turns towards a pale sheen, not a pure saturated red
    sheen = np.clip(rel - 1.4, 0, None)[..., None] * 0.25
    col = col * (1 - sheen) + sheen * (rel[..., None] * target.mean())
    out[on] = np.clip(col[on], 0, 255)
    return out, int(on.sum())


def pendant(rgb, pos):
    """The chain (two strands of silver links) and the gem, painted by model position."""
    x, y, z = (np.nan_to_num(pos[..., k], nan=-1e9) for k in range(3))
    front = z > -5
    out = rgb.astype(np.float32).copy()
    # the chain: a curve from the neck's sides (x +-62, y 1590) to the pendant's top (x 0, y 1395)
    top_y, low_y, side = 1590.0, 1478.0, 60.0
    t = np.clip((top_y - y) / (top_y - low_y), 0, 1)
    cx = side * (1 - t) ** 0.8
    d = np.minimum(np.abs(x - cx), np.abs(x + cx))
    on_chain = front & (y < top_y + 6) & (y > low_y - 2) & (d < 2.2)
    link = 0.65 + 0.35 * (np.cos(y * 1.6) > 0)  # the links: bright and dark beads along the chain
    silver = np.stack([200 * link, 202 * link, 210 * link], -1)
    a = np.clip(1.0 - d / 2.2, 0, 1)[..., None] * on_chain[..., None]
    out = out * (1 - a) + silver * a
    # the gem: a drop (pointed below) of 18 x 30 mm under the chain's end, a silver rim
    gx, gy = x / 9.0, (y - 1466.0) / 13.0
    # a shield: round above, narrowing to a point 1.4 below the centre
    half = np.where(gy >= 0, np.sqrt(np.clip(1 - gy ** 2, 0, 1)), np.clip(1 + gy / 1.4, 0, 1))
    inside = front & (gy > -1.4) & (gy < 1.0) & (np.abs(gx) < half)
    edge = half - np.abs(gx)
    rim = inside & ((edge < 0.2) | (gy > 0.85) | (gy < -1.25))
    shade = np.clip(1.0 - 0.3 * np.abs(gx) + 0.25 * gy, 0.55, 1.25)  # symmetric: the shirt's halves share texels
    gem = np.stack([150 * shade, 10 * shade, 20 * shade], -1)
    glint = (np.hypot(gx, gy - 0.4) < 0.17)[..., None]
    gem = np.where(glint, np.array([250.0, 190.0, 195.0]), gem)
    out = np.where((inside & ~rim)[..., None], gem, out)
    out = np.where(rim[..., None], np.array([205.0, 205.0, 212.0]), out)
    return np.clip(out, 0, 255), int(on_chain.sum()), int(inside.sum())


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--tpl", type=int, default=1)
    ap.add_argument("--entries", default="0,6,9,12", help="the models drawing with palette --tpl")
    ap.add_argument("--tint", action="append", default=[], metavar="SLOT=R,G,B[@MAXGAIN]")
    ap.add_argument("--pendant", type=int, metavar="SLOT")
    ap.add_argument("--below", action="append", default=[], metavar="SLOT@Y[@BAND]",
                    help="texels of SLOT below height Y take the mean colour of those in the BAND (default 25) above "
                         "it, their own light and shade kept (a neck's hidden lower end that a lower collar shows)")
    ap.add_argument("--above", action="append", default=[], metavar="SLOT=R,G,B@Y[@Z]",
                    help="texels of SLOT above height Y (or, above Y - 60, behind depth Z) painted R,G,B with a "
                         "little grain (a scalp under a card hair with gaps)")
    ap.add_argument("--pendant-size", type=int, default=512)
    a = ap.parse_args(argv)
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    users = [int(v) for v in a.entries.split(",") if int(v) < len(entries)]
    imgs = G.tpl_images(entries[a.tpl])

    def load(slot):
        hdr, dat = imgs[slot]
        return np.asarray(U.decode_gx(*struct.unpack_from(">HHI", hdr), dat).convert("RGBA")).astype(np.float32)

    for spec in a.tint:
        slot, rest = spec.split("=")
        slot = int(slot)
        colour, _, gain = rest.partition("@")
        img = load(slot)
        _, used = used_mask(entries, users, slot, img.shape[1], img.shape[0])
        img[..., :3], n = tint(img[..., :3], used, [float(v) for v in colour.split(",")], float(gain or 2.0))
        imgs[slot] = G.encode_image(Image.fromarray(img.astype(np.uint8), "RGBA"), imgs[slot][0])
        print("palette %d texture %d: %d texels to %s" % (a.tpl, slot, n, colour))
    for spec in a.below:
        parts = spec.split("@")
        slot, y0 = int(parts[0]), float(parts[1])
        band = float(parts[2]) if len(parts) > 2 else 25.0
        img = load(slot)
        pos, used = used_mask(entries, users, slot, img.shape[1], img.shape[0])
        y = np.nan_to_num(pos[..., 1], nan=1e9)
        src = used & (y >= y0) & (y < y0 + band)
        dst = used & (y < y0)
        if src.any() and dst.any():
            mean = img[..., :3][src].mean(0)
            lum = img[..., :3].mean(-1, keepdims=True)
            rel = np.clip(lum / max(float(lum[dst].mean()), 1.0), 0.75, 1.25)
            img[..., :3] = np.where(dst[..., None], mean[None, None] * rel, img[..., :3])
            imgs[slot] = G.encode_image(Image.fromarray(img.astype(np.uint8), "RGBA"), imgs[slot][0])
        print("palette %d texture %d: %d texels below %.0f in the colour %s" % (a.tpl, slot, int(dst.sum()), y0,
                                                                              np.round(mean).tolist() if src.any() else None))
    for spec in a.above:
        slot, rest = spec.split("=")
        slot = int(slot)
        parts = rest.split("@")
        colour, y0 = np.array([float(v) for v in parts[0].split(",")]), float(parts[1])
        z0 = float(parts[2]) if len(parts) > 2 else None
        img = load(slot)
        pos, used = used_mask(entries, users, slot, img.shape[1], img.shape[0])
        y, z = np.nan_to_num(pos[..., 1], nan=-1e9), np.nan_to_num(pos[..., 2], nan=1e9)
        on = used & ((y > y0) | ((z0 is not None) & (y > y0 - 60) & (z < (z0 if z0 is not None else 0))))
        rng = np.random.default_rng(5)
        grain = 1 + 0.12 * rng.standard_normal(on.shape)
        img[..., :3][on] = np.clip(colour[None, :] * grain[on][:, None], 0, 255)
        imgs[slot] = G.encode_image(Image.fromarray(img.astype(np.uint8), "RGBA"), imgs[slot][0])
        print("palette %d texture %d: %d texels above %.0f painted %s" % (a.tpl, slot, int(on.sum()), y0, parts[0]))
    if a.pendant is not None:
        img = load(a.pendant)
        if max(img.shape[:2]) < a.pendant_size:
            k = a.pendant_size / max(img.shape[:2])
            img = np.asarray(Image.fromarray(img.astype(np.uint8), "RGBA").resize(
                (int(img.shape[1] * k), int(img.shape[0] * k)), Image.LANCZOS)).astype(np.float32)
        pos, _ = used_mask(entries, users, a.pendant, img.shape[1], img.shape[0])
        img[..., :3], nc, ng = pendant(img[..., :3], pos)
        imgs[a.pendant] = G.encode_image(Image.fromarray(img.astype(np.uint8), "RGBA"), imgs[a.pendant][0])
        print("palette %d texture %d (%dx%d): chain %d texels, gem %d texels" % (
            a.tpl, a.pendant, img.shape[1], img.shape[0], nc, ng))
    entries[a.tpl] = G.build_tpl(imgs)
    Path(a.out).write_bytes(U.build_archive(arc, U.build_body(entries, arc.types)))
    print("%s: %d bytes" % (a.out, Path(a.out).stat().st_size))


if __name__ == "__main__":
    main()
