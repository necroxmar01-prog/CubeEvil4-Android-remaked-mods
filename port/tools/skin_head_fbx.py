#!/usr/bin/env python3
"""A head from an FBX for a skin (wish of DevJunior, 12.11.2026: "the head of Leon from Resident Evil Requiem on the
Leon Requiem model"; an FBX exported with RE-Mesh-Editor and the face's RE Engine textures):

    skin_head_fbx.py SKIN.drs OUT.drs --fbx Leon.fbx --albedo Face_ALBD.tga [--scot Face_SCOT.tga]
                     [--normal Face_NRMR.tga] [--beard-albedo Beard_ALBS.tga] [--tex 1024] [--preview DIR]

The skin's head (archive entry 2, drawn with palette 3) keeps its eyes (the parts drawing with --keep-mats, the
eyeballs) and takes the FBX's face mesh ("Face_Mat": face, ears, neck) for its skin part:

- Where: as skin_hair_fbx.place, the transform the hair from the same FBX already took (the FBX's eyeballs onto the
  game's eye sockets, then its scalp onto the skin's): the face, its eyes and the hair fit one another. Below
  --neck (default the old head's lowest point) the neck is cut off (the collar hides the seam).
- Skinning: every position takes the weights of the old head's nearest four (skin_hair_fbx.skin_weights; merged to
  the 255 entries s8 normals allow).
- Texture: the skin part's texture (palette 3, the part's own index) anew, --tex square (CMPR): the FBX face's albedo
  with its cavity (--scot, blue channel) as shade; its normal map (--normal) as a light from above and in front;
  the eyebrows (--scot red: their mask) darkened to a brow colour; the FBX's eyebrow, eyelash and beard cards
  (meshes "Eyebrow_Mat", "Eyelash_Mat", "Beard_Mat") painted onto the skin where they lie (a card texture of their
  own is not drawn: the game's one texture per part, and thousands of cards the device cannot afford); the scalp
  under the hair in the hair's colour (skin_hair_fbx.scalp).
- No face shapes: run skin_shapes.py on the result for the cutscenes' mouth and blinking.

Every other entry stays as it was. Skins, FBX files and textures never go into the repository; this tool only reads
and writes the paths given.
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
import skin_hair_fbx as H  # noqa: E402
import skin_slim as S  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

HEAD, HEAD_TPL, FACE, HAIR = 2, 3, 4, 5


def build_model(template, P, N, T, groups):
    """A GameCube model with the template's header, bones and tables, these positions (game units), normals (unit),
    texture coordinates (v up) and per part (template part offset or a 0x18-byte part header, triangles of (position,
    normal, uv) corners) that header and those triangles as triangle lists. s8 normals; weights set afterwards."""
    sec = S.sections(template)
    flags = struct.unpack_from(">I", template, 0x20)[0] | 0x20000000
    has_clr = bool(flags & 0x80000000)
    shift = template[0x28]
    ps = float(1 << shift)

    def unique(rows):
        index, out, ref = {}, [], []
        for r in rows:
            if r not in index:
                index[r] = len(out)
                out.append(r)
            ref.append(index[r])
        return out, np.array(ref)

    allt = np.concatenate([t for _, t in groups])
    used_p, used_n, used_t = (np.unique(allt[:, :, k]) for k in range(3))
    if np.abs(P[used_p]).max() > 32767.0 / ps:
        raise ValueError("the head reaches beyond the template's coordinate range")
    Pq, pref = unique([tuple(int(round(c * ps)) for c in P[i]) for i in used_p])
    Nn = N[used_n] / (np.linalg.norm(N[used_n], axis=1, keepdims=True) + 1e-12)
    Nq, nref = unique([tuple(int(max(-128, min(127, round(c * 64)))) for c in n) for n in Nn])
    uv_scale, lo, hi = (256.0, -32768, 32767) if has_clr else (32768.0, 0, 65535)
    Tq, tref = unique([(int(max(lo, min(hi, round(u * uv_scale)))), int(max(lo, min(hi, round((1.0 - v) * uv_scale)))))
                       for u, v in T[used_t]])
    if max(len(Pq), len(Nq), len(Tq)) > 0xFFFF:
        raise ValueError("more than 65535 positions, normals or texture coordinates")
    pmap = dict(zip(used_p.tolist(), pref.tolist()))
    nmap = dict(zip(used_n.tolist(), nref.tolist()))
    tmap = dict(zip(used_t.tolist(), tref.tolist()))
    out = bytearray(0x60)
    where = {}

    def put(name, data, a=32):
        out.extend(bytes(U.align(len(out), a) - len(out)))
        where[name] = len(out)
        out.extend(data)

    put("head", template[sec["head"][0]:sec["head"][0] + sec["head"][1]], 16)
    put("vtx", b"".join(struct.pack(">3hH", x, y, z, 0) for x, y, z in Pq))
    put("nrm", b"".join(struct.pack(">3bB", x, y, z, 0) for x, y, z in Nq))
    if has_clr:
        put("clr", template[sec["clr"][0]:sec["clr"][0] + sec["clr"][1]])
    put("tex", b"".join(struct.pack(">hh" if has_clr else ">HH", u, v) for u, v in Tq))
    put("wgt", template[sec["wgt"][0]:sec["wgt"][0] + sec["wgt"][1]])
    parts = bytearray()
    for p, tris in groups:
        stream = bytearray()
        corners = [(pmap[a], nmap[b], tmap[c]) for t in tris for a, b, c in t]
        step = 0xFFFF // 3 * 3
        for c0 in range(0, len(corners), step):
            chunk = corners[c0:c0 + step]
            stream += struct.pack(">BH", 0x90, len(chunk))
            for pi, ni, ti in chunk:
                stream += struct.pack(">4H", pi, ni, 0, ti) if has_clr else struct.pack(">3H", pi, ni, ti)
        stream += bytes(U.align(len(stream)) - len(stream))
        hdr = template[p:p + 0x18] if isinstance(p, int) else bytes(p)  # a part's header: the template's, or given
        parts += hdr + struct.pack(">II", len(stream), len(tris)) + stream
    put("parts", parts)
    for name in ("blend", "flip"):
        if name in sec:
            o, n = sec[name]
            put(name, template[o:o + n], 4)
    out.extend(bytes(U.align(len(out)) - len(out)))
    out[0:0x60] = template[0:0x60]
    for name, off in (("head", 0), ("clr", 0xC), ("tex", 0x10), ("wgt", 0x14), ("parts", 0x1C), ("vtx", 0x30),
                      ("nrm", 0x34)):
        struct.pack_into(">I", out, off, where.get(name, 0))
    struct.pack_into(">I", out, 0x20, flags)
    struct.pack_into(">I", out, 0x2C, 0)  # no shapes (skin_shapes.py)
    struct.pack_into(">H", out, 0x1A, len(groups))
    if "blend" in where or "flip" in where:
        # both tables' offsets (a weapon has the x-flip table alone: its old offset pointed into the new normals)
        struct.pack_into(">II", out, 0x40, where.get("blend", 0), where.get("flip", 0))
    struct.pack_into(">HH", out, 0x38, len(Pq), len(Nq))
    return out


def re_mesh(folder, face_tris):
    """(Mods, 26.11.2026, DevJunior's "Hybrid face" head, an RE Engine .mesh without an FBX) the meshes of a dump of
    the RE Engine head (port/android-decomp/tools/re_mesh_dump.cpp: per material NAME.P / .N / .T / .tri, metres,
    y up, +z ahead, v down) as H.meshes gives an FBX's: "Face_Mat" the face (reduced to face_tris triangles,
    skin_body_fbx.reduce), "Eyeball_L" / "Eyeball_R" the eyes' insides split at x = 0; the mouth's inside, the brows'
    and lashes' cards and the eyes' wet and shade layers left out."""
    import skin_body_fbx as B
    folder = Path(folder)
    out = {}
    for line in (folder / "index.txt").read_text().splitlines():
        name = line.split()[0]
        P = np.fromfile(folder / (name + ".P"), np.float32).reshape(-1, 3).astype(np.float64) * 1000.0
        N = np.fromfile(folder / (name + ".N"), np.float32).reshape(-1, 3).astype(np.float64)
        T = np.fromfile(folder / (name + ".T"), np.float32).reshape(-1, 2).astype(np.float64)
        T[:, 1] = 1.0 - T[:, 1]  # v up, as the FBX's
        tri = np.fromfile(folder / (name + ".tri"), np.int32).reshape(-1, 3).astype(np.int64)
        corners = np.stack([tri, tri, tri], 2)
        low = name.lower()
        if low.startswith("face"):
            if face_tris and len(tri) > face_tris:
                V, Vn, W, F, _p, _u = B.reduce(P, corners, T, face_tris)
                n = len(F)
                T2 = W.reshape(-1, 2)
                corners = np.stack([F, F, np.arange(3 * n).reshape(n, 3)], 2).astype(np.int64)
                P, N, T = V.astype(np.float64), Vn.astype(np.float64), T2
                print("face: %d triangles reduced to %d" % (len(tri), n))
            out["Face_Mat"] = (P, corners, N, T)
        elif low.startswith("eye_inside"):
            for side, key in ((1, "Eyeball_L"), (-1, "Eyeball_R")):
                m = P[tri].mean(1)[:, 0] * side > 0
                used = np.unique(tri[m])
                remap = np.full(len(P), -1)
                remap[used] = np.arange(len(used))
                t2 = remap[tri[m]]
                out[key] = (P[used], np.stack([t2, t2, t2], 2), N[used], T[used])
    return out


def despeckle(img, texel_pos, above, darker=14.0, radius=6.0):
    """Dark spots on the face texture above height `above` on the model (DevJunior, 26.11.2026, device test of Leon
    Clásico Remasterizado v4: moles and marks of the Hybrid face's albedo at the hairline showed as dark blots on the
    forehead under the new fringe): a texel darker than its surroundings (Gaussian, `radius`) by more than `darker`
    takes their colour, faded in over 8 levels. Returns (image, texels changed)."""
    from scipy.ndimage import gaussian_filter
    a = np.asarray(img.convert("RGBA"), dtype=np.float64).copy()
    lum = a[..., :3] @ np.array([0.3, 0.59, 0.11])
    with np.errstate(invalid="ignore"):
        on = np.where(np.isfinite(texel_pos[..., 1]), texel_pos[..., 1] > above, False)
    w = on.astype(np.float64)
    mean = np.dstack([gaussian_filter(a[..., c] * w, radius) for c in range(3)]) / \
        np.maximum(gaussian_filter(w, radius), 1e-6)[..., None]
    mlum = mean @ np.array([0.3, 0.59, 0.11])
    k = np.clip((mlum - lum - darker) / 8.0, 0, 1) * on
    k = np.clip(gaussian_filter(k, 1.0) * 1.5, 0, 1)
    a[..., :3] = a[..., :3] * (1 - k[..., None]) + mean * k[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA"), int((k > 0.5).sum())


def sculpt(img, texel_pos, Pc, Nc, ao=0.5, key=0.3, radius=18.0):
    """The face's form painted in (DevJunior, 27.11.2026, a close-up of the 2023 game's Leon: "details so it does not
    look so flat in the cutscenes"; the GameCube lights a head per vertex, the RE Engine face's own shading came from
    its normal and cavity maps and from its renderer): (1) an ambient occlusion from the mesh itself: per corner (Pc,
    Nc: positions and normals) the share of the mesh within `radius` in front of it, more than the face's usual: the
    eye sockets, the sides of the nose, the lips' line, under the jaw darker by up to `ao`; (2) a soft key light from
    above in front (the brows, the nose, the cheekbones and the chin cast their shade downwards) by `key`. Texels take
    their 6 nearest corners' values. Returns (image, texels darker by more than 10 %)."""
    from scipy.spatial import cKDTree
    P = Pc.reshape(-1, 3)
    N = Nc.reshape(-1, 3)
    N = N / np.maximum(np.linalg.norm(N, axis=1, keepdims=True), 1e-6)
    P, idx = np.unique(np.round(P, 2), axis=0, return_index=True)
    N = N[idx]
    tree = cKDTree(P)
    occl = np.zeros(len(P))
    for i, nb in enumerate(tree.query_ball_point(P, radius)):
        d = P[nb] - P[i]
        r = np.linalg.norm(d, axis=1)
        m = r > 1.0
        if m.any():
            occl[i] = np.clip((d[m] @ N[i]) / r[m], 0, 1).mean()
    base = np.median(occl)
    dark = np.clip((occl - base) / 0.25, 0, 1)
    L = np.array([0.0, 0.6, 0.8])
    lit = N @ L
    shade = (1.0 - ao * dark) * np.clip(1.0 + key * (lit - 0.55), 0.7, 1.15)
    shade /= np.median(shade)  # the face as bright as before on the whole: only its form shows
    a = np.asarray(img.convert("RGBA"), dtype=np.float64).copy()
    ok = np.isfinite(texel_pos[..., 1])
    dist, nn = tree.query(texel_pos[ok], k=6)
    w = 1.0 / np.maximum(dist, 0.3)
    val = (shade[nn] * w).sum(1) / w.sum(1)
    out = np.ones(ok.shape)
    out[ok] = val
    from scipy.ndimage import gaussian_filter
    out = gaussian_filter(out, 1.2)
    a[..., :3] *= out[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA"), int((out < 0.9).sum())


def calm_lids(img, texel_pos, eye_y, amount=0.8):
    """The eyelids' red taken back to the skin's (DevJunior, 26.11.2026, device pictures of a cutscene: the eyes looked
    sore, red rims round them): the RE Engine face's albedo paints the lids' wet inner rim red for its own eyeball and
    tear meshes, which this head does not have. Around the eyes (12 under to 10 over `eye_y`, 8..52 to the side, on the
    face's front) a texel redder than the cheeks (red over green) keeps its brightness and moves towards the cheeks'
    hue by `amount`, faded out over the last 4 units of the region. Returns (image, texels changed)."""
    from scipy.ndimage import gaussian_filter
    a = np.asarray(img.convert("RGBA"), dtype=np.float64).copy()
    mean = skin_mean(a, texel_pos)
    if mean is None:
        return img, 0
    x, y, z = texel_pos[..., 0], texel_pos[..., 1], texel_pos[..., 2]
    with np.errstate(invalid="ignore"):
        dy = np.where(y < eye_y, (eye_y - y) / 12.0, (y - eye_y) / 10.0)
        ax = np.abs(x)
        edge = np.minimum.reduce([(1.0 - dy) * 3.0, (ax - 8.0) / 4.0, (52.0 - ax) / 4.0])
        reg = np.where(np.isfinite(y) & (z > 40), np.clip(edge, 0, 1), 0.0)
    reg = gaussian_filter(reg, 1.0)
    ratio = mean[0] / max(mean[1], 1.0)
    g = np.maximum(a[..., 1], 1.0)
    red = np.clip((a[..., 0] / g - ratio * 1.04) / 0.15, 0, 1)
    k = reg * red * amount
    lum = a[..., :3] @ np.array([0.3, 0.59, 0.11])
    mlum = float(mean @ np.array([0.3, 0.59, 0.11]))
    tone = mean / mlum
    # (27.11.2026, the blink's close-up: the lid's wet lining, light pink, showed as a bright band over the closed eye)
    # no brighter than the cheeks there
    lum = np.minimum(lum, mlum * 0.95)
    a[..., :3] = a[..., :3] * (1 - k[..., None]) + (lum[..., None] * tone[None, None, :]) * k[..., None]
    return Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), "RGBA"), int((k > 0.3).sum())


def corner_mesh(Pc, Nc, Tc):
    """Per-corner arrays (n x 3 x k) as (positions, triangles of (p, n, t) indices, normals, uvs)."""
    n = len(Pc)
    idx = np.arange(n * 3).reshape(n, 3)
    tris = np.stack([idx, idx, idx], 2)
    return Pc.reshape(-1, 3), tris, Nc.reshape(-1, 3), Tc.reshape(-1, 2)


def density(points, texel_pos, radius):
    """Per texel: how many of `points` lie within `radius` of its model position (0 where it has none)."""
    from scipy.spatial import cKDTree
    out = np.zeros(texel_pos.shape[:2])
    ok = np.isfinite(texel_pos[..., 0])
    if len(points) and ok.any():
        tree = cKDTree(points)
        out[ok] = [len(r) for r in tree.query_ball_point(texel_pos[ok], radius)]
    return out


def mirror_clean(img, texel_pos, below, darker=18.0):
    """The face texture's marks on one side only (the Virus face's growth on the neck) from the other side: below
    height `below` on the model, a texel darker than its mirror (u -> 1 - u: the face's texture is symmetric) by more
    than `darker` takes the mirror's colour, faded in over 12 and softened. Returns how many texels."""
    from scipy.ndimage import gaussian_filter
    lum = img[..., :3] @ np.array([0.3, 0.59, 0.11])
    mir = img[:, ::-1]
    diff = gaussian_filter(lum[:, ::-1] - lum, 2.0)
    with np.errstate(invalid="ignore"):
        low = np.where(np.isfinite(texel_pos[..., 1]), texel_pos[..., 1] < below, False)
    w = np.clip((diff - darker) / 12.0, 0, 1) * low
    w = np.clip(gaussian_filter(w, 3.0) * 1.6, 0, 1)
    img[..., :3] = img[..., :3] * (1 - w[..., None]) + mir[..., :3] * w[..., None]
    return int((w > 0.5).sum())


def skin_mean(img, texel_pos):
    """The cheeks' mean colour: texels on the face's front between the nose and the eyes' height, off the middle."""
    x, y, z = texel_pos[..., 0], texel_pos[..., 1], texel_pos[..., 2]
    with np.errstate(invalid="ignore"):
        m = (y > 1660) & (y < 1715) & (np.abs(x) > 18) & (np.abs(x) < 50) & (z > 60)
    return img[..., :3][m].mean(0) if m.sum() > 20 else None


def forehead_lines(img, texel_pos, strength, eye_y, sharp=2.0):
    """Light creases on the forehead and between the brows (DevJunior, 12.11.2026: a reference of Resident Evil
    Requiem's Leon "with slight expressions on his forehead"): three shallow arcs above the brows (16, 27 and 38 over
    the eyes, rising 0.004 per unit squared to the sides, fading out past |x| 42), each a thin shadow with a faint
    light edge above it, and two short upright lines between the brows; on the face's front (z > 55) only."""
    x, y, z = texel_pos[..., 0], texel_pos[..., 1], texel_pos[..., 2]
    ok = np.isfinite(x)
    x, y, z = (np.nan_to_num(v) for v in (x, y, z))
    front = np.clip((z - 55.0) / 10.0, 0, 1) * ok
    dark = np.zeros(x.shape)
    light = np.zeros(x.shape)
    for k, (dy, depth) in enumerate(((16.0, 0.7), (27.0, 1.0), (38.0, 0.75))):
        line = eye_y + dy + 0.004 * x * x
        d = y - line
        reach = np.clip((42.0 + 4 * k - np.abs(x)) / 12.0, 0, 1)
        dark = np.maximum(dark, depth * reach * np.exp(-(d / sharp) ** 2))
        light = np.maximum(light, depth * reach * np.exp(-((d - 2.2 * sharp) / (1.5 * sharp)) ** 2))
    for sx in (-5.5, 5.5):  # between the brows
        d = np.abs(x - sx - 0.08 * (y - eye_y - 12.0) * np.sign(sx))
        on = np.clip((y - (eye_y + 8.0)) / 3.0, 0, 1) * np.clip((eye_y + 24.0 - y) / 4.0, 0, 1)
        dark = np.maximum(dark, 0.6 * on * np.exp(-(d / sharp) ** 2))
    # uneven along their length, as skin folds are (not engraved lines)
    vary = 0.75 + 0.25 * np.clip(F.smooth_noise(np.stack([x, y * 0.2, z], -1), 1.0) * 0.5 + 0.5, 0, 1)
    dark, light = dark * vary, light * vary
    k = 1.0 - 0.16 * strength * dark * front + 0.05 * strength * light * front
    img[..., :3] *= k[..., None]
    return int(((dark * front) > 0.3).sum())


def tint(img, colour, amount):
    """An RGBA image (PIL) towards a colour at its own brightness (the iris)."""
    x = np.asarray(img.convert("RGBA"), dtype=np.float64)
    lum = x[..., :3] @ np.array([0.3, 0.59, 0.11])
    c = np.array(colour, dtype=np.float64)
    target = c[None, None, :] * (lum / max(float(c @ np.array([0.3, 0.59, 0.11])), 1.0))[..., None]
    x[..., :3] = x[..., :3] * (1 - amount) + target * amount
    return Image.fromarray(np.clip(x, 0, 255).astype(np.uint8), "RGBA")


def hair_levels(albedo, alpha, size, stops, streaks, contrast=0.5, seed=3, detail=0.0):
    """The hair's colour texture as a mipmap chain: the strands' shading (the RE Engine hair's albedo brightness on
    its strands, as skin_hair_fbx.textures) through a colour ramp shadow:middle:highlight (skin_face.ramp), with
    lighter streaks along the strands (random columns, smoothed: `streaks` of the highlight)."""
    from scipy.ndimage import gaussian_filter1d
    levels, _ = H.textures(albedo, alpha, "R", (128, 128, 128), 40, colour_size=size, contrast=contrast)
    shade = np.asarray(levels[0].convert("L"), dtype=np.float64) / 128.0
    t = np.clip((shade - 0.65) / 0.7, 0, 1)
    rng = np.random.default_rng(seed)
    cols = gaussian_filter1d(rng.standard_normal(size[0]), 2.0)
    cols = np.clip((cols - 0.6) / 0.8, 0, 1)  # about a quarter of the columns
    t = np.clip(t + streaks * cols[None, :], 0, 1)
    if detail > 0:
        # a busier strand texture (DevJunior, 27.11.2026: "una textura compleja en su cabello"): single strands a
        # little lighter or darker (thin columns), soft clumps along the strands (noise stretched down the
        # columns), and the clumps' tint between ash and warm
        from scipy.ndimage import gaussian_filter
        unit = lambda v: (v - v.mean()) / max(v.std(), 1e-6)
        fine = unit(gaussian_filter1d(rng.standard_normal(size[0]), 0.7))
        clump = unit(gaussian_filter(rng.standard_normal(t.shape), (t.shape[0] / 14.0, 1.2)))
        t = np.clip(t + detail * (0.16 * fine[None, :] + 0.10 * clump), 0, 1)
        tint = unit(gaussian_filter1d(rng.standard_normal(size[0]), 5.0))[None, :]
    rgb = F.ramp(t, stops)
    if detail > 0:
        rgb = rgb * (1.0 + detail * 0.05 * np.stack([tint, 0 * tint, -tint], -1))
    col = Image.fromarray(np.dstack([np.clip(rgb, 0, 255).astype(np.uint8),
                                     np.full(t.shape, 255, np.uint8)]), "RGBA")
    return [col] + [col.resize(sz, Image.BOX) for sz in H.mip_sizes(*col.size)[1:]]


def face_texture(a, size, texel_pos, cards, brow_colour, beard_colour, tone=None):
    """The face's colour texture (RGBA, size x size) from the FBX face's textures, see the module text."""
    load = lambda p: Image.open(p).convert("RGBA").resize((size, size), Image.LANCZOS)
    img = np.asarray(load(a.albedo), dtype=np.float64)
    if a.clean_below:
        print("face: %d texels marked on one side taken from the other" % mirror_clean(img, texel_pos, a.clean_below))
    if tone is not None and a.match > 0:
        have = skin_mean(img, texel_pos)
        if have is not None:
            k = (1 - a.match) + a.match * np.asarray(tone) / np.maximum(have, 1.0)
            img[..., :3] *= k[None, None, :]
            print("face: skin tone %s towards the skin's %s" % (tuple(int(v) for v in have), tuple(int(v) for v in tone)))
    if a.scot:
        sc = np.asarray(load(a.scot), dtype=np.float64) / 255.0
        cav = sc[..., 2]
        img[..., :3] *= (1.0 - a.cavity + a.cavity * cav)[..., None]
        brow = np.clip(1.0 - sc[..., 0], 0, 1) * a.brows  # red channel: 0 under the eyebrows
        img[..., :3] = img[..., :3] * (1 - brow[..., None]) + np.array(brow_colour)[None, None, :] * brow[..., None]
    if a.normal:
        nm = np.asarray(load(a.normal), dtype=np.float64) / 127.5 - 1.0
        light = np.array([0.0, 0.55, 0.0])  # tangent space: up the texture (above the face), slightly
        shade = 1.0 + a.relief * (nm[..., 0] * light[0] + nm[..., 1] * light[1])
        img[..., :3] *= np.clip(shade, 0.6, 1.4)[..., None]
    # the cards painted where they lie
    for key, colour, amount, radius, cap in (("Eyebrow_Mat", brow_colour, a.brow_cards, 1.2, 8.0),
                                              ("Eyelash_Mat", (25, 20, 18), a.lashes, 0.9, 6.0),
                                              ("Beard_Mat", beard_colour, a.beard, 1.0, 10.0)):
        if amount <= 0 or key not in cards:
            continue
        d = density(cards[key], texel_pos, radius)
        w = np.clip(d / cap, 0, 1) * amount
        img[..., :3] = img[..., :3] * (1 - w[..., None]) + np.array(colour)[None, None, :] * w[..., None]
        print("face: %s painted on %d texels" % (key, int((w > 0.2).sum())))
    if a.forehead > 0:
        print("face: forehead creases on %d texels" % forehead_lines(img, texel_pos, a.forehead, a.eye_y))
    img[..., 3] = 255
    return Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGBA")


def under_hair(P, hair, start=1760.0, inset=3.0, cone=10.0):
    """Keeps the crown under the hair: a position above y `start` that lies further from the skull's middle than
    the hair's innermost positions in its direction (within `cone` degrees) goes `inset` inside them. The RE Engine
    head is a little taller than the disc's (DevJunior, 26.11.2026: the scalp showed through the hybrid head's
    parting). Returns how many moved (P is changed in place)."""
    H_ = hair[hair[:, 1] > start - 60.0]
    c = np.array([0.0, start - 40.0, float(np.median(H_[:, 2]))])
    hd = H_ - c
    hr = np.linalg.norm(hd, axis=1)
    hu = hd / hr[:, None]
    cos = np.cos(np.radians(cone))
    n = 0
    for i in np.nonzero(P[:, 1] > start)[0]:
        d = P[i] - c
        r = np.linalg.norm(d)
        u = d / r
        near = hu @ u > cos
        if not near.any():
            continue
        lim = hr[near].min() - inset
        if r > lim:
            P[i] = c + u * lim
            n += 1
    return n


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--fbx", help="the head as an FBX (RE-Mesh-Editor)")
    ap.add_argument("--re-mesh", help="the head as a dump of an RE Engine .mesh (tools/re_mesh_dump.cpp) instead")
    ap.add_argument("--face-tris", type=int, default=7000, help="with --re-mesh: the face reduced to this many")
    ap.add_argument("--albedo", required=True, help="the face's albedo (..._Face_..._ALBD.tga)")
    ap.add_argument("--scot", help="the face's SCOT texture: red the eyebrows' mask, blue the cavity")
    ap.add_argument("--normal", help="the face's normal map (..._NRMR.tga: red and green)")
    ap.add_argument("--beard-albedo", help="the beard's albedo (its average colour paints the beard)")
    ap.add_argument("--tex", type=int, default=1024, help="the face texture's size (power of two, default 1024)")
    ap.add_argument("--keep-mats", default="2", help="the old head's parts (texture indices) to keep: its eyes")
    ap.add_argument("--eyes-follow", type=int, default=1, help="1: the kept eyes moved onto the FBX's eyeballs")
    ap.add_argument("--tone", help="the cheeks' colour R,G,B the skin moves to (--match; default the old face's)")
    ap.add_argument("--forehead", type=float, default=0.0, help="light forehead creases this strong (0..2)")
    ap.add_argument("--eye-y", type=float, default=1732.0, help="the eyes' height (where the creases are counted from)")
    ap.add_argument("--iris", help="the iris (palette image 2) towards R,G,B[,AMOUNT] (default amount 0.6)")
    ap.add_argument("--hair-albedo", help="the RE Engine hair's ALBS: the hair's colour texture anew (with --hair-ramp)")
    ap.add_argument("--hair-alpha", help="the hair's ACOT (its red channel: the strands)")
    ap.add_argument("--hair-ramp", default="35,31,27:82,72,61:152,138,118", help="shadow:middle:highlight colours")
    ap.add_argument("--hair-tint", action="store_true",
                    help="the skin's own hair textures in --hair-ramp's colours (by their brightness)")
    ap.add_argument("--hair-streaks", type=float, default=0.35, help="lighter streaks along the strands (0..1)")
    ap.add_argument("--hair-image", type=int, default=0, help="the hair's colour image in palette 3")
    ap.add_argument("--eye-clear", type=float, default=0.2,
                    help="the face's triangles within the eyeballs' radius + this go (the RE Engine's eye sockets)")
    ap.add_argument("--eye-scale", type=float, default=0.97, help="the kept eyeballs scaled about their middles")
    ap.add_argument("--face-mips", type=int, default=1, help="1: the face texture with a mipmap chain (less shimmer)")
    ap.add_argument("--drop-mats", default="", help="the old head's parts (texture indices) to leave out (DevJunior, "
                    "12.11.2026, device test: the old head's dark eye cards (3) floated in front of the new lids)")
    ap.add_argument("--neck", type=float, help="cut the neck below this height (default: the old head's lowest)")
    ap.add_argument("--cavity", type=float, default=0.35, help="the cavity's shade (0..1)")
    ap.add_argument("--relief", type=float, default=0.25, help="the normal map's light (0..1)")
    ap.add_argument("--brows", type=float, default=0.75, help="the eyebrow mask darkened by this (0..1)")
    ap.add_argument("--brow-cards", type=float, default=0.6, help="the eyebrow cards painted this strong")
    ap.add_argument("--lashes", type=float, default=0.5, help="the eyelash cards painted this strong")
    ap.add_argument("--beard", type=float, default=0.35, help="the beard cards painted this strong")
    ap.add_argument("--brow-colour", default="48,38,30")
    ap.add_argument("--beard-colour", default="40,32,26", help="the beard cards' colour (--beard-albedo: its hue)")
    ap.add_argument("--clean-below", type=float, default=1660.0,
                    help="below this height marks on one side of the face only are taken from the other (0: off)")
    ap.add_argument("--match", type=float, default=0.6, help="the skin tone moved towards the old face's (0..1)")
    ap.add_argument("--neck-down", type=float, help="the face mesh's neck below this height stretched down to the old "
                    "head's lowest (an RE Engine face ends at the neck's top)")
    ap.add_argument("--neck-floor", type=float, default=1e9, help="--neck-down's ring at least this low all round")
    ap.add_argument("--neck-fit", type=float, default=1625.0,
                    help="below this height the neck no wider than the old head's (0: off): it fits the collar")
    ap.add_argument("--tuck", type=int, default=-1, help="the body entry whose collar the neck stays under (-1: off)")
    ap.add_argument("--hairline", type=float, help="the scalp painted above this height (skin_hair_fbx.scalp)")
    ap.add_argument("--hair-colour", default="44,35,25", help="the scalp under the hair (skin_hair_fbx.scalp)")
    ap.add_argument("--scalp-rules", action="store_true",
                    help="also skin_hair_fbx.scalp's fixed regions (made for the disc's head; the FBX face has a hairline)")
    ap.add_argument("--despeckle", type=float, metavar="Y", help="dark spots on the face texture above this height "
                    "evened out (despeckle)")
    ap.add_argument("--crown-under", type=float, help="the crown kept this far under the hair's inside (under_hair)")
    ap.add_argument("--scalp-depth", type=float, default=0.8)
    ap.add_argument("--neck-uv", default="continue", choices=("continue", "mirror"),
                    help="the neck ring's texture: continue the face's below the edge (default) or mirror its last step")
    ap.add_argument("--sculpt-ao", type=float, default=0.0, help="the mesh's own occlusion painted in this strong (0..1)")
    ap.add_argument("--sculpt-key", type=float, default=0.0, help="a soft key light from above painted in (0..1)")
    ap.add_argument("--lids", type=float, help="the eyelids' red rims towards the cheeks' hue this much (0..1)")
    ap.add_argument("--nape", type=float, help="the nape behind the ears painted as a short fade from this height")
    ap.add_argument("--scalp-reach", type=float, default=0.0)
    a = ap.parse_args(argv)

    arc = U.Archive(open(a.skin, "rb").read(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    head = entries[HEAD]
    fbx = re_mesh(a.re_mesh, a.face_tris) if a.re_mesh else H.meshes(H.load_fbx(a.fbx))
    s, t = H.place(fbx, head)
    print("FBX head on the skin's: scale %.3f, shift (%.1f, %.1f, %.1f)" % (s, *t))
    keep = [int(x) for x in a.keep_mats.split(",") if x]
    drop = [int(x) for x in a.drop_mats.split(",") if x]
    skin_part = [p for p in G.parts(head) if not G.is_empty(head, p) and head[p + 0xC] not in keep + drop]
    if len(skin_part) != 1:
        raise SystemExit("the old head has %d parts besides %s: give --keep-mats" % (len(skin_part), keep))
    skin_part = skin_part[0]
    skin_mat = head[skin_part + 0xC]
    old = G.positions(head)
    neck = a.neck if a.neck is not None else float(old[:, 1].min())
    # the face
    Pf, trisf, Nf, Tf = fbx["Face_Mat"]
    Pf = Pf * s + t
    keep_t = Pf[trisf[:, :, 0], 1].max(1) >= neck
    if a.neck is None:  # around the neck, each side as low as the old head reaches there (its back sits higher)
        ang = lambda X: ((np.arctan2(X[..., 0], X[..., 2] + 30.0) + np.pi) / (2 * np.pi) * 24).astype(int) % 24
        low = np.full(24, np.inf)
        np.minimum.at(low, ang(old), old[:, 1])
        for _ in range(3):
            low = np.where(np.isfinite(low), low, np.minimum(np.roll(low, 1), np.roll(low, -1)))
        C = Pf[trisf[:, :, 0]].mean(1)
        keep_t &= Pf[trisf[:, :, 0], 1].max(1) >= low[ang(C)]
        print("neck: cut as low as the old head reaches, per side %s" % np.round(low).astype(int).tolist())
    trisf = trisf[keep_t]
    if a.neck_down:
        # (DevJunior, 26.11.2026, device pictures: "el cuello está invisible") an RE Engine face's mesh ends at the
        # neck's top (y ~1610 in front); the old head's neck went down to ~1540 under the collar, and the body has no
        # neck of its own there: a gap under the jaw. v16 stretched the neck band down, and the jaw with it (27.11.2026:
        # "quedó mal la quijada y cuello"); now the face stays as it is and its open lower edge (the boundary edges
        # below --neck-down) gets a ring of its own below, per side 6 units under the old head's lowest there (the
        # same normals and texture places as the edge: the neck's skin runs on; --neck-fit then keeps it in the old
        # neck's width).
        angf = lambda X: ((np.arctan2(X[..., 0], X[..., 2] + 30.0) + np.pi) / (2 * np.pi) * 24).astype(int) % 24
        target = np.full(24, np.inf)
        np.minimum.at(target, angf(old), old[:, 1])
        for _ in range(3):
            target = np.where(np.isfinite(target), target, np.minimum(np.roll(target, 1), np.roll(target, -1)))
        edges = {}
        for ti, tri in enumerate(trisf):
            for k in range(3):
                e = (int(tri[k, 0]), int(tri[(k + 1) % 3, 0]))
                edges.setdefault((min(e), max(e)), []).append((ti, k))
        # only the neck's own open edge (27.11.2026, device video: "a bit or two sticking out of his face": the lips'
        # and nostrils' open edges below --neck-down got rings too): the boundary edges in loops (by shared
        # positions), the loop with the most positions below --neck-down
        bnd = [(i, j) for (i, j), uses in edges.items() if len(uses) == 1 and max(Pf[i, 1], Pf[j, 1]) < a.neck_down]
        parent = {}
        def root(v):
            while parent.setdefault(v, v) != v:
                parent[v] = parent[parent[v]]
                v = parent[v]
            return v
        for i, j in bnd:
            parent[root(i)] = root(j)
        loops = {}
        for i, j in bnd:
            loops.setdefault(root(i), set()).update((i, j))
        neck_loop = max(loops.values(), key=len) if loops else set()
        for vs in loops.values():
            if vs is not neck_loop:
                ys = Pf[list(vs), 1]
                print("neck: an open edge of %d positions (y %.0f..%.0f) left as it is" % (len(vs), ys.min(), ys.max()))
        # the ring's texture places (DevJunior, 27.11.2026, device pictures: "repair the neck, its texture", then "faults
        # in the face's texture at the mouth, jaw and neck"): straight down they read as streaks, and a place looked up
        # by position (v20) could lie in another island of the texture, its triangle sweeping across the face's
        # texture (a band along the jaw). Each lower corner takes the place of the edge corner's neighbour one step up
        # in the same triangle (the same island; the neck's skin mirrored at the edge by one step)
        up_t = {}
        for tri in trisf:
            for k in range(3):
                v = int(tri[k, 0])
                for j in range(3):
                    if j != k and Pf[int(tri[j, 0]), 1] > Pf[v, 1] + 0.5:
                        best = up_t.get((v, int(tri[k, 2])))
                        if best is None or Pf[int(tri[j, 0]), 1] > best[0]:
                            up_t[(v, int(tri[k, 2]))] = (Pf[int(tri[j, 0]), 1], int(tri[j, 2]), int(tri[j, 0]))
        ring = {}
        ring_uv, new_uv, Pn_low = {}, [], {}
        new_tris = []
        Pn = [Pf]
        count = len(Pf)
        for (i, j), uses in edges.items():
            if len(uses) != 1 or i not in neck_loop or j not in neck_loop or max(Pf[i, 1], Pf[j, 1]) >= a.neck_down:
                continue
            ti, k = uses[0]
            ca, cb = trisf[ti, k], trisf[ti, (k + 1) % 3]  # the edge as the triangle runs: a -> b
            for c in (ca, cb):
                v = int(c[0])
                if v not in ring:
                    q = Pf[v].copy()
                    # (27.11.2026, device video: "al disparar y recargar se le ve el hueco por la nuca") at the back the
                    # old head ended high (~1600) and the head bends forward aiming: the ring goes at least to
                    # --neck-floor there too
                    q[1] = min(q[1], target[angf(q)] - 6.0, a.neck_floor)
                    ring[v] = count
                    Pn_low[count] = q[1]
                    Pn.append(q[None])
                    count += 1
            a2 = ca.copy()
            b2 = cb.copy()
            a2[0], b2[0] = ring[int(ca[0])], ring[int(cb[0])]
            for c2, c0 in ((a2, ca), (b2, cb)):
                got = up_t.get((int(c0[0]), int(c0[2])))
                if got is not None:
                    if a.neck_uv == "mirror":
                        c2[2] = got[1]
                    else:
                        # (DevJunior, 28.11.2026, device pictures: "texturas del cuello") the mirrored place squeezed
                        # the ring's ~80 units into a texel or two along the island's edge: streaks. The RE face's
                        # texture goes on below its cut (the neck the FBX had, under --neck), so the ring's lower
                        # corner continues the edge's texture direction (from its neighbour one step up to the edge)
                        # by as far as it hangs below the edge
                        v = int(c0[0])
                        key = (v, int(c0[2]))
                        if key not in ring_uv:
                            e_uv, u_uv = Tf[int(c0[2])], Tf[got[1]]
                            step = e_uv - u_uv
                            ring_uv[key] = len(Tf) + len(new_uv)
                            # the direction from the step up, the length by the face's texel density at the
                            # edge (the median over the ring, below): a step mostly across would reach far
                            new_uv.append((e_uv, step / (np.linalg.norm(step) + 1e-9),
                                           np.linalg.norm(step) / (np.linalg.norm(Pf[v] - Pf[got[2]]) + 1e-9),
                                           Pf[v, 1] - Pn_low[ring[v]]))
                        c2[2] = ring_uv[key]
            new_tris += [np.stack([cb, ca, a2]), np.stack([cb, a2, b2])]
        if new_uv:
            # straight down the texture (the RE face's unwrap has the neck under the jaw; the steps up point every
            # way, their rows crossed), at the face's density, and short of the texture's lowest rows (the unwrap's
            # nape corners hold other things)
            dens = float(np.median([k for _e, _d, k, _h in new_uv]))
            down = np.array([0.0, 1.0]) if np.median([d[1] for _e, d, _k, _h in new_uv]) > 0 else np.array([0.0, -1.0])
            def room(e):
                corner = e[0] < 0.12 or e[0] > 0.88
                return max(0.0, (0.87 if corner else 0.99) - e[1]) if down[1] > 0 else \
                    max(0.0, e[1] - (0.13 if corner else 0.01))
            Tf = np.concatenate([Tf, np.array([np.clip(e + down * min(dens * h, room(e)), 0.0, 1.0)
                                               for e, _d, _k, h in new_uv], dtype=Tf.dtype)])
            print("neck: the ring's texture continues the face's below the edge (%.4f per unit)" % dens)
        if new_tris:
            Pf = np.concatenate(Pn)
            trisf = np.concatenate([trisf, np.stack(new_tris)])
        print("neck: %d edge positions below y %.0f given a ring below (%d triangles), down to y %.0f (the old head's "
              "from %.0f)" % (len(ring), a.neck_down, len(new_tris), Pf[trisf[:, :, 0], 1].min(), old[:, 1].min()))
    # the kept parts of the old head, per corner; with the FBX's eyeballs each eye moved into their place (the box
    # centres): the new lids close over the old eyes as over their own
    shift = {1: np.zeros(3), -1: np.zeros(3)}
    eyes = [k for k in fbx if k.startswith("Eyeball_")]
    if a.eyes_follow and len(eyes) == 2:
        iris = U.gc_triangles(head, keep[0])[0].reshape(-1, 3)
        new_eyes = np.concatenate([fbx[k][0] * s + t for k in eyes])
        for side in (1, -1):
            o, n = iris[iris[:, 0] * side > 0], new_eyes[new_eyes[:, 0] * side > 0]
            if len(o) and len(n):
                shift[side] = (n.min(0) + n.max(0)) / 2 - (o.min(0) + o.max(0)) / 2
        print("eyes: moved by %s (left) and %s (right)" % (np.round(shift[1], 1).tolist(), np.round(shift[-1], 1).tolist()))
    Ps, Ns, Ts, groups = [Pf], [Nf], [Tf], []
    po, no, to = len(Pf), len(Nf), len(Tf)
    for p in G.parts(head):
        if G.is_empty(head, p) or head[p + 0xC] not in keep:
            continue
        Pc, Nc, Tc = U.gc_triangles(head, head[p + 0xC])
        Pc = Pc + np.where((Pc.mean(1)[:, 0] > 0)[:, None, None], shift[1], shift[-1])
        if head[p + 0xC] == keep[0] and a.eye_scale != 1.0:  # the eyeballs a little smaller, about their middles
            for side in (1, -1):
                m = Pc.mean(1)[:, 0] * side > 0
                if m.any():
                    q = Pc[m].reshape(-1, 3)
                    c = (q.min(0) + q.max(0)) / 2
                    Pc[m] = c + (Pc[m] - c) * a.eye_scale
        Tc = Tc.copy()
        Tc[..., 1] = 1.0 - Tc[..., 1]  # build_model takes v up, as the FBX
        P2, t2, N2, T2 = corner_mesh(Pc, Nc, Tc)
        groups.append((p, t2 + np.array([po, no, to])))
        Ps.append(P2), Ns.append(N2), Ts.append(T2)
        po, no, to = po + len(P2), no + len(N2), to + len(T2)
        print("kept: the old head's part with texture %d, %d triangles" % (head[p + 0xC], len(Pc)))
    if a.eye_clear is not None and keep:
        # the RE Engine face's own eye sockets (lid linings, the inside of the lids) lie on and inside its eyeballs;
        # around the old eyeballs they cut through them, and the game's depth test shows both in turns (DevJunior,
        # 12.11.2026, device test: the eyes "glitter" in a pattern of triangles): the face's triangles within the
        # eyeballs' radius + eye_clear of their middles go
        iris = U.gc_triangles(head, keep[0])[0].reshape(-1, 3)
        drop = np.zeros(len(trisf), bool)
        for side in (1, -1):
            q = iris[iris[:, 0] * side > 0] + shift[side]
            if not len(q):
                continue
            c = (q.min(0) + q.max(0)) / 2
            r = float(np.median(np.linalg.norm(q - c, axis=1))) * a.eye_scale
            d = np.linalg.norm(Pf[trisf[:, :, 0]] - c, axis=2).max(1)
            drop |= d < r + a.eye_clear
        trisf = trisf[~drop]
        print("eyes: %d face triangles inside the eyeballs left out" % int(drop.sum()))
    groups.insert(0, (skin_part, trisf))
    P, N, T = np.concatenate(Ps), np.concatenate(Ns), np.concatenate(Ts)
    if a.crown_under is not None and entries[HAIR]:
        n = under_hair(P, G.positions(entries[HAIR]), inset=a.crown_under)
        print("crown: %d positions kept under the hair" % n)
    model = build_model(head, P, N, T, groups)
    if a.neck_fit:
        model, n = S.tuck(bytes(model), head, top=a.neck_fit, inset=0.0)
        model = bytearray(model)
        print("neck: %d positions below y %.0f kept within the old head's neck" % (n, a.neck_fit))
    if a.tuck >= 0 and entries[a.tuck]:
        model, n = S.tuck(bytes(model), entries[a.tuck])
        model = bytearray(model)
        print("neck: %d positions kept under the collar of entry %d" % (n, a.tuck))
    ne, step, bones = H.skin_weights(model, head, physics=0.0)
    print("head: %d positions, %d normals, %d face triangles (neck from y %.0f); weights from the old head: %d entries "
          "(%d%% steps), bones %s" % (struct.unpack_from(">H", model, 0x38)[0], struct.unpack_from(">H", model, 0x3A)[0],
                                      len(trisf), neck, ne, step, bones))
    entries[HEAD] = bytes(model)
    # the face texture
    imgs = G.tpl_images(entries[HEAD_TPL])
    hdr = bytearray(imgs[skin_mat][0])
    struct.pack_into(">HH", hdr, 0, a.tex, a.tex)
    texel_pos = F.uv_positions([entries[HEAD]], skin_mat, a.tex, a.tex)
    cards = {k: fbx[k][0] * s + t for k in ("Eyebrow_Mat", "Eyelash_Mat", "Beard_Mat") if k in fbx}
    beard_colour = np.array([float(x) for x in a.beard_colour.split(",")])
    if a.beard_albedo:  # the RE Engine tints its beards: the texture is pale, its hue at the beard's brightness
        b = np.asarray(Image.open(a.beard_albedo).convert("RGB"), dtype=np.float64).reshape(-1, 3).mean(0)
        beard_colour = b * (beard_colour @ [0.3, 0.59, 0.11]) / (b @ [0.3, 0.59, 0.11])
    beard_colour = tuple(int(x) for x in beard_colour)
    old_pos = F.uv_positions([head], skin_mat, *struct.unpack_from(">HH", imgs[skin_mat][0])[::-1])
    old_img = np.asarray(U.decode_gx(*struct.unpack_from(">HHI", imgs[skin_mat][0]), imgs[skin_mat][1])
                         .convert("RGBA"), dtype=np.float64)
    tone = skin_mean(old_img, old_pos)
    if a.tone:  # a skin tone of its own (a reference's) instead of the old face's
        tone = np.array([float(x) for x in a.tone.split(",")])
    brow_colour = tuple(int(x) for x in a.brow_colour.split(","))
    face = face_texture(a, a.tex, texel_pos, cards, brow_colour, beard_colour, tone)
    if a.despeckle is not None:
        face, n = despeckle(face, texel_pos, a.despeckle)
        print("face: %d texels of dark spots above y %.0f evened out" % (n, a.despeckle))
    if a.sculpt_ao or a.sculpt_key:
        Pc_, Nc_, _ = U.gc_triangles(entries[HEAD], skin_mat)
        face, n = sculpt(face, texel_pos, Pc_, Nc_, a.sculpt_ao, a.sculpt_key)
        print("face: form painted in (occlusion %.2f, key light %.2f), %d texels darker" % (a.sculpt_ao, a.sculpt_key, n))
    if a.lids:
        face, n = calm_lids(face, texel_pos, a.eye_y, a.lids)
        print("face: %d texels of the lids' red calmed" % n)
    imgs[skin_mat] = G.encode_image(face, bytes(hdr))
    hair = G.positions(entries[HAIR]) if entries[HAIR] else None
    colour = tuple(int(x) for x in a.hair_colour.split(","))
    for mc, n in H.scalp(imgs, entries[HEAD], entries[FACE], colour, depth=a.scalp_depth, hair=hair,
                         reach=a.scalp_reach, hairline=a.hairline,
                         rules=a.scalp_rules, nape=a.nape):
        print("scalp: texture %d, %d texels in the hair's colour" % (mc, n))
    if a.iris:
        v = [float(x) for x in a.iris.split(",")]
        k = 2
        hdr_i = imgs[k][0]
        cur = U.decode_gx(*struct.unpack_from(">HHI", hdr_i), imgs[k][1]).convert("RGBA")
        imgs[k] = G.encode_image(tint(cur, v[:3], v[3] if len(v) > 3 else 0.6), hdr_i)
        print("iris: towards %s" % (v[:3],))
    if a.hair_albedo and a.hair_alpha:
        k = a.hair_image
        w, h = struct.unpack_from(">HH", imgs[k][0])[::-1]
        stops = [tuple(float(c) for c in x.split(",")) for x in a.hair_ramp.split(":")]
        levels = hair_levels(a.hair_albedo, a.hair_alpha, (w, h), stops, a.hair_streaks)
        imgs[k] = H.encode_levels(levels, 0xE, imgs[k][0], H.enc_cmpr)
        print("hair: colour image %d anew, %dx%d, %d levels, ramp %s" % (k, w, h, len(levels), a.hair_ramp))
    if a.hair_tint and entries[HAIR]:  # the skin's own hair in the ramp's colours (its strands' light kept)
        stops = np.array([[float(c) for c in x.split(",")] for x in a.hair_ramp.split(":")])
        done = set()
        for p in G.parts(entries[HAIR]):
            k = entries[HAIR][p + 0xC]
            if k in done or k == 0xFF or struct.unpack_from(">I", imgs[k][0], 4)[0] != 0xE:
                continue
            done.add(k)
            hdr_h = imgs[k][0]
            img = np.asarray(U.decode_gx(*struct.unpack_from(">HHI", hdr_h), imgs[k][1]).convert("RGBA"),
                             dtype=np.float64)
            lum = img[..., :3] @ np.array([0.3, 0.59, 0.11])
            seen = lum[img[..., 3] > 128] if (img[..., 3] > 128).any() else lum.ravel()
            lo, hi = np.percentile(seen, 5), np.percentile(seen, 97)
            t = np.clip((lum - lo) / max(hi - lo, 1.0), 0, 1) * (len(stops) - 1)
            i = np.minimum(t.astype(int), len(stops) - 2)
            f = (t - i)[..., None]
            img[..., :3] = stops[i] * (1 - f) + stops[i + 1] * f
            imgs[k] = G.encode_image(Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGBA"), hdr_h)
            print("hair: texture %d in the ramp %s" % (k, a.hair_ramp))
    if a.face_mips:  # a mipmap chain: seen small, beard, brows and creases no longer shimmer into blotches
        hdr_f = imgs[skin_mat][0]
        base = U.decode_gx(*struct.unpack_from(">HHI", hdr_f), imgs[skin_mat][1]).convert("RGBA")
        levels = [base] + [base.resize(sz, Image.BOX) for sz in H.mip_sizes(*base.size)[1:]]
        imgs[skin_mat] = H.encode_levels(levels, 0xE, hdr_f, H.enc_cmpr)
        print("face texture: %d mipmap levels" % len(levels))
    entries[HEAD_TPL] = G.build_tpl(imgs)
    print("face texture: %d, %dx%d (beard colour %s)" % (skin_mat, a.tex, a.tex, beard_colour))
    body = U.build_body(entries, arc.types)
    data = U.build_archive(arc, body)
    Path(a.out).write_bytes(data)
    print("%s: %d bytes, data part %d bytes (the player's places hold %d)" % (a.out, len(data), len(body), 0x800000))
    if len(body) > 0x800000:
        raise SystemExit("too large: a smaller face texture (--tex 512)")


if __name__ == "__main__":
    main()
