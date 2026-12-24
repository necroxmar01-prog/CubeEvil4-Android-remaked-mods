#!/usr/bin/env python3
"""Item models of a mod pack (items/<name>.dat, runtime/mod_items.cpp; DevJunior, 23.12.2026: the remake's herbs, pots and
pesetas in the rooms, the case and the examine view).

    mod_items.py herbs|pesetas|mixed FOLDER TEMPLATE.drs HAIR.drs OUTDIR

FOLDER: the unpacked PC mod (xfile/obj/item/itmXX.pmd in the rooms, xfile/sub/Puzzle/pecXXX.pmd the case's piece,
xfile/obj/id/idmXXX.pmd the examine view); TEMPLATE a weapon's archive (entry 1: a rigid model's header), HAIR a skin (entry
5: a part with an alpha texture). Writes OUTDIR/items/<what>.dat and small models at OUTDIR/SS/cmn/itmXX.bin/.tpl (the
pickup's zoom of an item an enemy dropped). Leaves are drawn from both sides. "mixed": the mixed herbs' vials, their glass a
part with an even alpha, drawn last so that it blends over the powder and the label. Mod files never go into the repository."""
import glob
import os
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1])]
import pmd_preview as PM  # noqa: E402
import skin_body_fbx as B  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_head_fbx as HF  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

REF = 0x60  # alpha compare of the leaves


def pack(rows, entries):
    """rows: (item, kind, costume, bin entry, tpl entry); entries: (tag, bytes)."""
    n = len(entries)
    head = 0x10 + 8 * n
    at = U.align(head)
    ofs, body = [], bytearray(bytes(at))
    for _, d in entries:
        ofs.append(len(body))
        body += d + bytes(U.align(len(d)) - len(d))
    struct.pack_into(">I", body, 0, n)
    for i, (tag, _) in enumerate(entries):
        struct.pack_into(">I", body, 0x10 + i * 4, ofs[i])
        body[0x10 + n * 4 + i * 4:0x14 + n * 4 + i * 4] = tag
    start = U.align(0x10 + 8 * len(rows))
    out = bytearray(b"ITM1" + struct.pack(">3I", len(rows), start, 0))
    for r in rows:
        out += struct.pack(">HBBHH", *r)
    return bytes(out + bytes(start - len(out)) + body)


def rigid_template(weapon, centre=(0.0, 0.0, 0.0)):
    """A weapon model's header with one joint at `centre`."""
    t = bytearray(U.Archive(Path(weapon).read_bytes(), ">").entry(1))
    t[0x19] = 1
    t[0x20] &= 0x7F  # no vertex colours: finer texture coordinates
    struct.pack_into(">II", t, 0x40, 0, 0)
    t[0x60:0x70] = bytes((0, 0xFF, 0, 0)) + struct.pack(">3f", *centre)
    return t


def build(template, groups, ntex, per=None):
    """groups: (0x18-byte part header, P n x 3 x 3, N, T (v up)); rigid on joint 0 unless `per(P)` gives weights."""
    t = bytearray(template)
    reach = max(np.abs(g[1]).max() for g in groups)
    t[0x28] = 6
    while reach > 32767.0 / (1 << t[0x28]) and t[0x28] > 0:
        t[0x28] -= 1
    Ps, Ns, Ts, parts, o = [], [], [], [], 0
    for hdr, P, N, T in groups:
        k = len(P) * 3
        Ps.append(P.reshape(-1, 3)), Ns.append(N.reshape(-1, 3)), Ts.append(T.reshape(-1, 2))
        i = np.arange(o, o + k).reshape(-1, 3)
        o += k
        parts.append((bytes(hdr), np.stack([i] * 3, 2)))
    P, N, T = map(np.concatenate, (Ps, Ns, Ts))
    W = np.stack([T[:, 0], 1.0 - T[:, 1]], 1)  # whole turns off: the coordinates (v down) are 0..2, in 1/32768 steps
    W -= np.floor(W.reshape(-1, 3, 2).min(1)).repeat(3, 0)
    T = np.stack([W[:, 0], 1.0 - W[:, 1]], 1)
    blob = bytearray(HF.build_model(bytes(t), P, N, T, parts))
    struct.pack_into(">I", blob, 0x24, ntex)
    n = struct.unpack_from(">H", blob, 0x38)[0]
    w = [((0, 100.0),)] * n if per is None else [per[i] for i in B.model_positions_order(P, blob)]
    H.write_weights(blob, w)
    return bytes(blob)


def colour_image(im, size, hdr, bleed=True):
    """CMPR with mipmaps; under a cut-out leaf its own colour spread (no dark rims)."""
    a = np.asarray(im.convert("RGBA").resize(size, Image.LANCZOS), np.float64)
    if bleed and (a[..., 3] < 250).any():
        from scipy.ndimage import distance_transform_edt
        j = distance_transform_edt(a[..., 3] < 200, return_distances=False, return_indices=True)
        a[..., :3] = a[j[0], j[1], :3]
    a[..., 3] = 255
    return G.encode_image(Image.fromarray(a.astype(np.uint8), "RGBA"), mip_header(hdr, size))


def mip_header(hdr, size):
    h = bytearray(hdr)
    struct.pack_into(">HHI", h, 0, size[1], size[0], 0xE)
    h[0x21], h[0x22] = 0, int(np.log2(max(size)))
    return bytes(h)


def alpha_image(im, size, hdr):
    a = np.asarray(im.convert("RGBA").split()[3].resize(size, Image.LANCZOS), np.float64) / 255.0
    lv = H.coverage_mips(a, REF, 0.25)
    r = REF / 255.0
    lv = [np.where(x >= r, np.minimum(1.0, r + (x - r) * 6.0), x) for x in lv]
    return H.encode_levels([Image.fromarray((x * 255 + 0.5).astype(np.uint8), "L") for x in lv], 1, hdr, H.enc_i8)


def meshes(path):
    """[(texture name, P (game units), N, T (v up))]"""
    m = PM.read(path)
    out = {}
    for node in m["nodes"]:
        for tex, idx, vs in node["meshes"]:
            V = np.array(vs, np.float64)
            t = np.array(idx[:len(idx) // 3 * 3]).reshape(-1, 3)
            P = V[t][:, :, 0:3] * 100.0
            ok = np.linalg.norm(np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), axis=1) > 1e-4
            t = t[ok]
            out.setdefault(m["mats"][tex][0], []).append((P[ok], V[t][:, :, 7:10], np.stack([V[t][:, :, 10], 1 - V[t][:, :, 11]], 2)))
    centre = [r[1][-4:-1] for r, b in zip(m["skel"], m["bones"]) if b == "_00"]
    c = tuple(x * 100.0 for x in centre[0]) if centre else (0.0, 0.0, 0.0)
    return [(k, *(np.concatenate([x[i] for x in v]) for i in range(3))) for k, v in out.items()], c


def fewer(P, N, T, target):
    if len(P) <= target:
        return P, N, T
    q = P.reshape(-1, 3)
    i = np.arange(len(q)).reshape(-1, 3)
    V, VN, WT, F, _, _ = B.reduce(q, np.stack([i] * 3, 2), T.reshape(-1, 2), target)
    P2, N2 = V[F], VN[F]
    # the side the mod drew it from: its own normals decide
    from scipy.spatial import cKDTree
    near = cKDTree(q).query(P2.mean(1))[1]
    fn = np.cross(P2[:, 1] - P2[:, 0], P2[:, 2] - P2[:, 0])
    flat = np.linalg.norm(fn, axis=1) > 1e-6
    del near
    return P2[flat], N2[flat], WT[flat]


def outward(P, N, T):
    """Turned as the game draws a front: clockwise seen from outside (the disc's weapons' winding)."""
    fn = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    back = np.einsum("ij,ij->i", fn, N.mean(1)) * WIND < 0
    P, N, T = P.copy(), N.copy(), T.copy()
    for x in (P, N, T):
        x[back] = x[back][:, ::-1]
    return P, N, T


def both(P, N, T):
    return np.concatenate([P, P[:, ::-1]]), np.concatenate([N, -N[:, ::-1]]), np.concatenate([T, T[:, ::-1]])


WIND = 1


def main():
    global WIND
    what, folder, weapon, hair, out = sys.argv[1:]
    sk = U.Archive(Path(hair).read_bytes(), ">")
    skin = sk.entry(5)
    ih = G.tpl_images(sk.entry(1))[12][0]
    plain = bytearray(bytes(12) + b"\x00\xff\xff\xff" + bytes(4) + b"\x00\x00\x00\xff")
    p0 = next(iter(G.parts(skin)))
    leafy = bytearray(skin[p0:p0 + 0x18])
    leafy[0x14] = REF
    # the winding of the skin's own body, whose normals point outwards
    P, N = (np.concatenate(x) for x in zip(*[(c[1], c[2]) for c in B.model_corners(sk.entry(0))]))
    WIND = 1 if np.einsum("ij,ij->i", np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), N.mean(1)).sum() > 0 else -1
    files = {os.path.basename(f).lower(): f for f in glob.glob(os.path.join(folder, "**", "xfile", "**", "*.pmd"), recursive=True)
             if "opcional" not in f.lower()}
    items = {"herbs": (0x06, 0x19, 0x1C), "pesetas": (0x78, 0x79), "mixed": (0x12, 0x13, 0x14, 0x15, 0x16, 0xA8)}[what]
    rows, entries, small = [], [], []
    for item in items:
        kinds = [("itm%02x.pmd" % item, 0, 2600 if what == "herbs" else 3000), ("pec%03x.pmd" % item, 1, 1200), ("idm%03x.pmd" % item, 2, 2200)]
        tex, order = {}, []
        made = []
        for name, kind, most in kinds:
            if name not in files:
                continue
            ms, c = meshes(files[name])
            groups = []
            if what == "mixed":  # (the frame of the piece, wholly transparent, is no use here)
                ms = sorted((x for x in ms if "waku" not in x[0].lower()), key=lambda x: x[0].lower().startswith("g+a+a"))
            for t, P, N, T in ms:
                src = [p for p in glob.glob(os.path.join(os.path.dirname(files[name]), "*")) if os.path.basename(p).lower() == t.lower()][0]
                im = Image.open(src).convert("RGBA")
                key = ("glass" if what == "mixed" and t.lower().startswith("g+a+a") else "vial" if what == "mixed" else "leaf" if (np.asarray(im)[..., 3] < 128).mean() > 0.05 else os.path.basename(src).split("-")[0].split("_")[0].lower())
                if key not in tex:
                    tex[key] = im
                    order.append(key)
                total = sum(len(x[1]) for x in ms)
                goal = most * (len(P) / total if what != "herbs" else 1) if key == "leaf" or what != "herbs" else 700
                if key == "leaf" and item == 0x19:
                    goal = 5200 if kind == 1 else goal * 1.5  # its cord does not stand fewer triangles
                P, N, T = fewer(P, N, T, int(goal))
                P, N, T = outward(P, N, T)
                groups.append((key, P, N, T))
            made.append((kind, c, groups))
        # the palette: a leaf's colour and alpha, the pot; or the sack and the coins
        slot, imgs, tiny = {}, [], []
        for key in order:
            slot[key] = len(imgs)
            if key == "glass":
                flat = np.asarray(tex[key]).reshape(-1, 4).mean(0).round().astype(np.uint8)
                print("glass", flat)
                even = Image.new("RGBA", (32, 32), tuple(int(x) for x in flat[:3]) + (255,))
                imgs.append(colour_image(even, (32, 32), ih, False))
                imgs.append(H.encode_levels([Image.new("L", (32 >> k, 32 >> k), int(flat[3])) for k in range(6)], 1, ih, H.enc_i8))
                continue
            imgs.append(colour_image(tex[key], (512, 512), ih))
            tiny.append(colour_image(tex[key], (256, 256) if key == "leaf" else (128, 128), ih))
            if key == "leaf":
                imgs.append(alpha_image(tex[key], (512, 512), ih))
                tiny.append(alpha_image(tex[key], (256, 256), ih))
        tpl = len(entries)
        entries.append((b"TPL\x00", G.build_tpl(imgs)))
        for kind, c, groups in made:
            def parts(gs):
                o = []
                for key, P, N, T in gs:
                    h = bytearray(leafy if key == "leaf" else plain)
                    h[0xC] = slot[key]
                    if key == "glass":
                        h[0xB], h[0xE], h[0x14] = leafy[0xB], slot[key] + 1, 0
                    if key == "leaf":
                        h[0xE] = slot[key] + 1
                        P, N, T = both(P, N, T)
                    o.append((h, P, N, T))
                return o
            model = build(rigid_template(weapon, c), parts(groups), len(imgs))
            rows.append((item, kind, 0, len(entries), tpl))
            entries.append((b"BIN\x00", model))
            print("item 0x%02x kind %d: %s triangles, %d bytes, %s" % (item, kind, [(g[0], len(g[1])) for g in groups], len(model), np.round(c)))
            if kind == 0 and item != 0x19 and what != "mixed":  # (the red one's stays too large for the room's heap)
                gs = [(g[0], *outward(*fewer(*g[1:], 900 if g[0] == "leaf" else 500))) for g in groups]
                small.append((item, build(rigid_template(weapon, c), parts(gs), len(imgs)), G.build_tpl(tiny)))
    data = pack(rows, entries)
    p = Path(out)
    (p / "items").mkdir(parents=True, exist_ok=True)
    if small:
        (p / "SS/cmn").mkdir(parents=True, exist_ok=True)
    (p / "items" / (what + ".dat")).write_bytes(data)
    for item, b, t in small:
        (p / ("SS/cmn/itm%02x.bin" % item)).write_bytes(b)
        (p / ("SS/cmn/itm%02x.tpl" % item)).write_bytes(t)
        print("zoom 0x%02x: %d + %d bytes" % (item, len(b), len(t)))
    print("%s.dat: %d bytes" % (what, len(data)))


if __name__ == "__main__":
    main()
