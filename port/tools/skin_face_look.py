#!/usr/bin/env python3
"""The face's look of a Leon skin (wish of DevJunior, 02.12.2026, a close-up of Leon of the CG films as reference: "que
nuestro modelo tenga el rostro así"): only the face's colour texture of the head (entry 2, its palette entry 3, the
material with most triangles) is painted again; models, shapes, weights and every other texture keep their bytes.

  skin_face_look.py IN.drs OUT.drs [--preset cg] [--warm W] [--saturation S] [--smooth S] [--sculpt S] [--lids L]
                    [--brows B] [--lips L] [--lip-colour R,G,B] [--chin-crease C] [--preview DIR]

Where a texel lies on the head comes from the model (skin_face.uv_positions); the landmarks from the head itself:
the eyeballs (the head's material whose triangles form two spheres at eye height: sphere fits), the nose tip (the
front-most point), the lips (along the middle line: the darkest reddish band between nose and chin).
 --warm        the skin less pink, more peach (0 as it is .. 1)
 --saturation  colour of the skin x (1 as it is)
 --smooth      blotches evened out (a blur blended in, fine grain kept; 0 none .. 1)
 --sculpt      painted light and shade (cheek hollows and bones, nose bridge and sides, temples, jaw underside)
 --lids        the upper lid crease and the lash line darker (the look of the eyes)
 --brows       the brows darker and fuller (their own strokes, an ash-brown colour)
 --lips        the lips towards --lip-colour (soft rose), the seam kept
 --chin-crease the dark crease under the lower lip lighter (0 as it is .. 1)
--preset cg sets the values used for the CG films' look; options given after it override it.

Disc and mod files never go into the repository; this script only reads and writes the paths given."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
import uhd_skin_convert as U  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_face as F  # noqa: E402

HEAD, HEAD_TPL = 2, 3
PRESETS = {
    "cg": dict(warm=0.55, saturation=1.08, smooth=0.45, sculpt=1.5, lids=1.2, brows=1.0, lips=0.7,
               lip_colour="178,104,98", chin_crease=0.55),
}


def sphere_fit(P):
    """Centre and radius of the sphere through points P (n x 3), least squares."""
    A = np.c_[2 * P, np.ones(len(P))]
    b = (P ** 2).sum(1)
    sol = np.linalg.lstsq(A, b, rcond=None)[0]
    c = sol[:3]
    return c, float(np.sqrt(max(1e-6, sol[3] + c @ c)))


def landmarks(head, face_mat):
    """Eye centres and radius, nose tip, the head's front points (model space)."""
    mats = {head[p + 0xC] for p in G.parts(head) if not G.is_empty(head, p)} - {face_mat}
    eyes = None
    for m in sorted(mats):
        P = U.gc_triangles(head, m)[0].reshape(-1, 3)
        if len(P) < 30:
            continue
        L, R = P[P[:, 0] < 0], P[P[:, 0] > 0]
        if len(L) < 15 or len(R) < 15 or not (1690 < P[:, 1].mean() < 1770):
            continue
        (cl, rl), (cr, rr) = sphere_fit(L), sphere_fit(R)
        if 8 < rl < 22 and 8 < rr < 22 and abs(cl[1] - cr[1]) < 6:
            eyes = (cl, cr, (rl + rr) / 2)
            break
    if eyes is None:
        raise SystemExit("no eyeballs found on the head (entry %d)" % HEAD)
    P = np.asarray(G.positions(head), float)
    nose = P[np.argmax(P[:, 2])]
    return eyes, nose


def bump(pos, c, r):
    """A soft weight around c (radii r per axis), 1 at the centre, ~0 past 2 r."""
    d = (pos - np.asarray(c, float)) / np.asarray(r, float)
    return np.exp(-0.5 * (d ** 2).sum(-1))


def mirrored(pos, c, r):
    return np.maximum(bump(pos, c, r), bump(pos, (-c[0], c[1], c[2]), r))


def smoothstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def blur(img, sigma, valid=None):
    """A gaussian blur (texels); with `valid`, only valid texels count (no dark fill pulled over the islands' edges)."""
    r = max(1, int(sigma * 3 + 0.5))
    g = np.exp(-0.5 * (np.arange(-r, r + 1) / sigma) ** 2)
    g /= g.sum()

    def sep(m):
        for axis in (0, 1):
            pad = [(0, 0)] * m.ndim
            pad[axis] = (r, r)
            q = np.pad(m, pad, mode="edge")
            acc = np.zeros_like(m)
            for k, wk in enumerate(g):
                acc += wk * (q[k:k + m.shape[0]] if axis == 0 else q[:, k:k + m.shape[1]])
            m = acc
        return m

    if valid is None:
        return sep(img.astype(float))
    v = valid.astype(float)[..., None]
    return sep(img * v) / np.maximum(sep(v), 1e-3)


def lip_band(img, pos, nose, valid):
    """The lips along the middle line: (top, seam, bottom) heights, from the darkest reddish texels under the nose."""
    x, y, z = pos[..., 0], pos[..., 1], pos[..., 2]
    lum = img.mean(-1)
    rows = []
    for yy in np.arange(nose[1] - 50, nose[1] - 18, 1.0):
        m = valid & (np.abs(x) < 4) & (np.abs(y - yy) < 0.75) & (z > nose[2] - 45)
        if m.sum() > 5:
            rows.append((yy, lum[m].mean(), (img[m][:, 0] - img[m][:, 1]).mean()))
    rows = np.array(rows)
    # the seam: the darkest row in the upper half of the span (the chin crease lies lower)
    span = rows[rows[:, 0] > nose[1] - 40]
    seam = span[np.argmin(span[:, 1]), 0]
    return seam + 7.0, seam, seam - 8.0


def look(img, pos, eyes, nose, a, log):
    valid = ~np.isnan(pos[..., 0])
    P = np.where(valid[..., None], pos, 0.0)
    x, y, z = P[..., 0], P[..., 1], P[..., 2]
    out = img.copy()
    front = smoothstep(nose[2] - 95, nose[2] - 60, z) * valid  # the face, not the back of the head
    lum = out.mean(-1, keepdims=True)

    # skin: less pink, a little more colour
    if a.warm:
        w = a.warm * front[..., None]
        peach = np.stack([out[..., 0] * 0.985, out[..., 1] * 1.05 + 2.0, out[..., 2] * 1.0], -1)
        out = out * (1 - w) + peach * w
    if a.saturation != 1:
        lum = out.mean(-1, keepdims=True)
        out = lum + (out - lum) * (1 + (a.saturation - 1) * front[..., None])
    # even out: the blur of the skin blended in, the finest grain (a 1-texel high pass) kept
    if a.smooth:
        soft = blur(out, 3.0, valid)
        fine = out - blur(out, 1.0, valid)
        w = (a.smooth * front)[..., None]
        out = out * (1 - w) + (soft + fine * 0.8) * w

    cl, cr, er = eyes
    ey = (cl[1] + cr[1]) / 2
    ex = (abs(cl[0]) + abs(cr[0])) / 2
    ez = (cl[2] + cr[2]) / 2
    shade = np.ones(x.shape)
    if a.sculpt:
        s = a.sculpt
        # cheek hollows under the cheekbones, the bones above them lit
        shade *= 1 - 0.11 * s * mirrored(P, (ex + 16, nose[1] - 18, ez + 2), (8, 9, 10))
        shade *= 1 + 0.05 * s * mirrored(P, (ex + 10, ey - 16, ez + 8), (8, 5, 8))
        # the nose: its bridge lit, its sides in shade
        shade *= 1 + 0.06 * s * bump(P, (0, (ey + nose[1]) / 2 + 3, nose[2] - 6), (3.5, 14, 8))
        shade *= 1 - 0.08 * s * mirrored(P, (9, (ey + nose[1]) / 2, nose[2] - 16), (3, 12, 6))
        # temples, the jaw's underside and the sides under the jaw line
        shade *= 1 - 0.08 * s * mirrored(P, (ex + 30, ey + 8, ez - 30), (8, 14, 14))
        jaw = smoothstep(nose[1] - 70, nose[1] - 92, y) * smoothstep(18, 40, np.abs(x))
        shade *= 1 - 0.12 * s * jaw * valid
        # deep-set eyes: the inner orbit by the nose bridge and the brow ridge's underside in shade
        shade *= 1 - 0.12 * s * mirrored(P, (ex - 15, ey + 3, ez + 14), (4.5, 6, 6))
        shade *= 1 - 0.07 * s * mirrored(P, (ex - 2, ey + 9, ez + 12), (11, 3.5, 6))
        log("sculpt: cheek hollows, cheekbones, nose bridge and sides, temples, jaw (x%.2f)" % s)
    if a.lids:
        # distance from each eyeball's surface: the lash line (0.5..3 mm out) and the crease above (3..8 mm), the
        # upper half of the eye only, fading to its corners
        for c in (cl, cr):
            d = np.sqrt(((P - c) ** 2).sum(-1)) - er
            up = smoothstep(c[1] - 2, c[1] + 4, y)
            side = 1 - smoothstep(er * 0.7, er * 1.25, np.abs(x - c[0]))
            lash = np.exp(-0.5 * ((d - 1.6) / 1.1) ** 2)
            crease = np.exp(-0.5 * ((d - 5.5) / 2.0) ** 2) * smoothstep(c[1] + 3, c[1] + 7, y)
            shade *= 1 - a.lids * valid * side * (0.28 * lash * up + 0.12 * crease)
        log("lids: lash line and crease (x%.2f)" % a.lids)
    out = out * shade[..., None]

    if a.brows:
        band = valid * smoothstep(ey + 0, ey + 3, y) * (1 - smoothstep(ey + 12, ey + 16, y)) \
            * smoothstep(6, 12, np.abs(x)) * (1 - smoothstep(ex + 22, ex + 30, np.abs(x))) * (z > ez - 25)
        lum = out.mean(-1)
        local = blur(out, 10.0, valid).mean(-1)
        stroke = smoothstep(0.04, 0.18, (local - lum) / np.maximum(local, 1)) * band
        # fuller: the strokes spread a little (a soft dilation), the band's core filled in a touch
        stroke = np.maximum(stroke, np.clip(blur(stroke[..., None], 1.5)[..., 0] * 1.5, 0, 1) * band)
        brow_colour = np.array([62.0, 50.0, 41.0])
        k = np.clip(a.brows * (0.6 * stroke + 0.12 * band), 0, 0.9)[..., None]
        out = out * (1 - k) + np.minimum(out, brow_colour * 1.4) * 0.55 * k + brow_colour * 0.45 * k
        log("brows: %d stroke texels darker (x%.2f)" % (int((stroke > 0.5).sum()), a.brows))

    top, seam, bottom = lip_band(out, P, nose, valid)
    if a.lips:
        lip = valid * smoothstep(bottom - 2, bottom + 1.5, y) * (1 - smoothstep(top - 1.5, top + 2, y)) \
            * (1 - smoothstep(20, 26, np.abs(x))) * (z > nose[2] - 45)
        seam_w = np.exp(-0.5 * ((y - seam) / 1.2) ** 2)
        tgt = np.array([float(v) for v in a.lip_colour.split(",")])
        lum = out.mean(-1, keepdims=True)
        rose = tgt * (lum / max(1.0, tgt.mean())) ** 0.6
        k = (a.lips * lip * (1 - 0.7 * seam_w))[..., None]
        out = out * (1 - k) + rose * k
        log("lips: %.0f..%.0f, seam %.0f (x%.2f, %s)" % (bottom, top, seam, a.lips, a.lip_colour))
    if a.chin_crease:
        crease = valid * np.exp(-0.5 * ((y - (bottom - 6)) / 2.2) ** 2) * (1 - smoothstep(14, 24, np.abs(x))) \
            * (z > nose[2] - 45)
        lum = out.mean(-1)
        local = blur(out, 5.0, valid).mean(-1)
        lift = np.clip(local / np.maximum(lum, 1), 1, 1.8)
        out = out * (1 + (lift - 1) * a.chin_crease * crease)[..., None]
        log("chin crease lighter (x%.2f)" % a.chin_crease)
    return np.clip(out, 0, 255)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("inp")
    ap.add_argument("out")
    ap.add_argument("--preset", choices=sorted(PRESETS))
    ap.add_argument("--warm", type=float, default=0.0)
    ap.add_argument("--saturation", type=float, default=1.0)
    ap.add_argument("--smooth", type=float, default=0.0)
    ap.add_argument("--sculpt", type=float, default=0.0)
    ap.add_argument("--lids", type=float, default=0.0)
    ap.add_argument("--brows", type=float, default=0.0)
    ap.add_argument("--lips", type=float, default=0.0)
    ap.add_argument("--lip-colour", default="178,104,98")
    ap.add_argument("--chin-crease", type=float, default=0.0)
    ap.add_argument("--preview", metavar="DIR", help="the face texture before and after as PNG")
    argv = sys.argv[1:] if argv is None else argv
    a = ap.parse_args(argv)
    if a.preset:
        ap.set_defaults(**PRESETS[a.preset])
        a = ap.parse_args(argv)
    arc = U.Archive(Path(a.inp).read_bytes(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    head = entries[HEAD]
    imgs = G.tpl_images(entries[HEAD_TPL])
    mats = {head[p + 0xC] for p in G.parts(head) if not G.is_empty(head, p)}
    face = max(mats, key=lambda m: len(U.gc_triangles(head, m)[0]))
    hdr = imgs[face][0]
    h, w, f = struct.unpack_from(">HHI", hdr)
    rgba = np.asarray(U.decode_gx(h, w, f, imgs[face][1]).convert("RGBA")).astype(float)
    eyes, nose = landmarks(head, face)
    print("face: texture %d (%dx%d), eyes %s / %s r %.1f, nose tip %s" % (
        face, w, h, np.round(eyes[0]), np.round(eyes[1]), eyes[2], np.round(nose)))
    pos = F.uv_positions([head], face, w, h)
    rgb = look(rgba[..., :3], pos, eyes, nose, a, print)
    out = np.concatenate([rgb, rgba[..., 3:]], -1).round().astype(np.uint8)
    if a.preview:
        Path(a.preview).mkdir(parents=True, exist_ok=True)
        Image.fromarray(rgba.astype(np.uint8), "RGBA").save(Path(a.preview) / "face_before.png")
        Image.fromarray(out, "RGBA").save(Path(a.preview) / "face_after.png")
    imgs[face] = G.encode_image(Image.fromarray(out, "RGBA"), hdr)
    entries[HEAD_TPL] = G.build_tpl(imgs)
    data = U.build_archive(arc, U.build_body(entries, arc.types))
    Path(a.out).write_bytes(data)
    print("written %s (%d bytes)" % (a.out, len(data)))


if __name__ == "__main__":
    main()
