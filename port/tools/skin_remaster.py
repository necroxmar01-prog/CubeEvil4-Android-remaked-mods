#!/usr/bin/env python3
"""An old skin made for the GameCube game (256 pixel pictures, seams in its light) brought closer to today's (DevJunior, 28.12.2026:
"ayúdame con esta skin", a HUNK skin of 2 MB).

    skin_remaster.py IN.drs OUT.drs --pictures DIR [--models 0,2] [--tpls 1,3] [--crease 60] [--grain 0.05] [--plain 3:1]

- Light: a corner's normal becomes the mean of the faces that meet at its place, across the seams of the picture's cut and of the
  mirrored halves, as far as they stand within --crease degrees of it; edges (pouches, straps) stay edges. Places, faces,
  weights and picture places stay as they are.
- Pictures: DIR/tE_K.png is the image K of palette E, larger (made by any picture upscaler). Its broad colours are led back to
  the skin's own, a part of the skin's own mottling stays, and a fine grain stands for the cloth's weave (not in --plain: a
  face). At most 1024 a side (the graphics processor's own limit), with a full chain of smaller ones.
Skins never go into the repository; this tool only reads and writes the paths given."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import uhd_skin_convert as U  # noqa: E402


def triangles(blob):
    """n x 3 x (position, normal), as drawn."""
    per = 4 if struct.unpack_from(">I", blob, 0x20)[0] & 0x80000000 else 3
    out = []
    for p in G.parts(blob):
        s = p + 0x20
        e = s + struct.unpack_from(">I", blob, p + 0x18)[0]
        while s < e and blob[s] != 0:
            op, n = blob[s] & 0xF8, struct.unpack_from(">H", blob, s + 1)[0]
            c = [struct.unpack_from(">HH", blob, s + 3 + k * per * 2) for k in range(n)]
            s += 3 + n * per * 2
            if op == 0x98:
                out += [(c[k], c[k + 1 + (k & 1)], c[k + 2 - (k & 1)]) for k in range(n - 2)]
            elif op == 0x90:
                out += [(c[k], c[k + 1], c[k + 2]) for k in range(0, n - 2, 3)]
            else:
                raise ValueError("a face list of kind %02x" % op)
    return np.array(out)


def smooth_light(blob, crease):
    b = bytearray(blob)
    H.split_shared_normals(b)
    no = struct.unpack_from(">I", b, 0x34)[0]
    nn = struct.unpack_from(">H", b, 0x3A)[0]
    P, T = np.asarray(G.positions(b), float), triangles(b)
    old = np.frombuffer(bytes(b), ">i1", nn * 4, no).reshape(-1, 4)[:, :3] / 64.0
    old = old / np.maximum(np.linalg.norm(old, axis=1, keepdims=True), 1e-6)
    q = P[T[:, :, 0]]
    face = np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0])
    size = np.linalg.norm(face, axis=1)
    keep = size > 1e-6
    T, q, unit = T[keep], q[keep], face[keep] / size[keep, None]
    if (unit[:, None] * old[T[:, :, 1]]).sum(-1).mean() < 0:
        unit = -unit  # (which way round the faces are wound)
    at = {}
    place = [tuple(v) for v in np.round(P, 1)]
    for f in range(len(T)):
        for c in range(3):
            u, v = q[f, (c + 1) % 3] - q[f, c], q[f, (c + 2) % 3] - q[f, c]
            angle = np.arccos(np.clip(u @ v / (np.linalg.norm(u) * np.linalg.norm(v) + 1e-9), -1, 1))
            at.setdefault(place[T[f, c, 0]], []).append((f, angle))
    limit, used, turned = np.cos(np.radians(crease)), {}, []
    for f in range(len(T)):
        for c in range(3):
            used.setdefault(T[f, c, 1], set()).add(place[T[f, c, 0]])
    for n, places in used.items():
        s = np.zeros(3)
        for w in places:
            for f, angle in at[w]:
                if unit[f] @ old[n] > limit:
                    s += unit[f] * angle
        if np.linalg.norm(s) < 1e-6:
            continue
        s /= np.linalg.norm(s)
        turned.append(np.degrees(np.arccos(np.clip(s @ old[n], -1, 1))))
        struct.pack_into(">3b", b, no + n * 4, *np.clip(np.round(s * 64), -127, 127).astype(int))
    print("light: %d normals, turned by %.0f degrees in the middle, %.0f at the 95th percent" %
          (len(turned), np.median(turned), np.percentile(turned, 95)))
    return bytes(b)


def picture(own, big, grain, seed):
    w, h = own.size
    W, Hh = min(1024, w * 4), min(1024, h * 4)
    a = np.asarray(own.convert("RGB").resize((W, Hh), Image.BICUBIC), float)
    broad = lambda x: np.asarray(Image.fromarray(np.uint8(np.clip(x, 0, 255))).filter(ImageFilter.GaussianBlur(10)), float)
    b = np.asarray(big.convert("RGB").resize((W, Hh), Image.LANCZOS), float)
    b = 0.72 * (b + broad(a) - broad(b)) + 0.28 * a
    if grain:
        r = np.random.default_rng(seed)
        y, x = np.mgrid[0:Hh, 0:W]
        weave = 0.5 * np.where((x // 2 + y // 2) & 1, 1.0, -1.0) + r.normal(0, 0.8, (Hh, W))
        b *= 1.0 + grain * np.clip(weave, -2, 2)[..., None]
    out = np.uint8(np.clip(b + 0.5, 0, 255))
    alpha = own.convert("RGBA").getchannel("A").resize((W, Hh), Image.BICUBIC)
    return Image.merge("RGBA", (*Image.fromarray(out).split(), alpha))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--pictures", required=True)
    ap.add_argument("--models", default="0,2")
    ap.add_argument("--tpls", default="1,3")
    ap.add_argument("--crease", type=float, default=60.0)
    ap.add_argument("--grain", type=float, default=0.05)
    ap.add_argument("--plain", default="")
    a = ap.parse_args()
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    ents = [bytes(arc.entry(i)) for i in range(len(arc.offsets))]
    for e in map(int, a.models.split(",")):
        ents[e] = smooth_light(ents[e], a.crease)
    for e in map(int, a.tpls.split(",")):
        imgs = G.tpl_images(ents[e])
        for k, (hdr, data) in enumerate(imgs):
            h, w, f = struct.unpack_from(">HHI", hdr)
            if f != 0xE:
                continue
            img = picture(U.decode_gx(h, w, f, data), Image.open(Path(a.pictures) / ("t%d_%d.png" % (e, k))),
                          0.0 if "%d:%d" % (e, k) in a.plain.split(",") else a.grain, 10 * e + k)
            imgs[k] = H.encode_levels([img] + [img.resize(s, Image.BOX) for s in H.mip_sizes(*img.size)[1:]], 0xE, hdr, H.enc_cmpr)
            print("picture %d:%d: %d x %d -> %d x %d" % (e, k, w, h, *img.size))
        ents[e] = G.build_tpl(imgs)
    body = U.build_body(ents, arc.types)
    data = U.build_archive(arc, body)
    Path(a.out).write_bytes(data)
    print("%s: %d bytes, data part %d (the player's place holds %d)" % (a.out, len(data), len(body), 0x800000))


if __name__ == "__main__":
    main()
