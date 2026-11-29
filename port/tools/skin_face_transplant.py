#!/usr/bin/env python3
"""A skin's head with the disc's eyes, lids and mouth (wish of DevJunior, 27.11.2026: "modelarás la cabeza nueva … y
le cambiarás los ojos por los del modelo clásico y la boca por la del modelo clásico … para que pueda concordar bien
con las cinemáticas"): the cutscenes move Leon's face by the shapes of the event's own head ev0001 (skin_shapes.py
carries them onto a skin's head by the nearest points; on a face of other proportions the lids and lips came out
wrong). This tool cuts the skin head's eyes and mouth out and puts the event head's in their place, so that those
parts are the event's own and take its shapes one to one:

    skin_face_transplant.py SKIN.drs OUT.drs --event r100s03.evd[.lfs] [--preview DIR]

- The event head (the PC release's or the disc's event file, converted to the GameCube's form) is put on the skin's
  face as skin_shapes.py puts it (heights piecewise by chin, mouth, nose, eyes, brow; depth by the front profile).
- Out of the skin's head (entry 2): its eyeballs and their wet layer, and the face's triangles around the eyes (an
  ellipse --eye-r around each eyeball's middle) and the mouth (--mouth-r around the lips' parting), in front.
- In: the event head's eyeballs, and its triangles within the same ellipses grown by --margin (lids, lashes' line,
  lips, teeth, tongue). Their outer edge is drawn onto the skin's surface (the nearest point of it, fading in over the
  margin), so the patch meets the face without a step.
- Their textures, new in the head's TPL: the skin's face colour at each texel's place (the nearest face texel), the
  inside of the mouth (more than --inside behind the face) a dark red, the eyeballs the skin's eye texture by each
  texel's offset from the ball's front.
- The skin's lashes (entry 4) are left out (emptied; they lay on the old lids and have no shapes); the head is weighted anew from the old
  head (skin_hair_fbx's way). The head gets its shape table here (do not run skin_shapes.py on it): the patch's
  positions the event's own movements, the rest of the face skin_shapes.carry_shapes'.

Disc and mod files never go into the repository; this tool only reads and writes the paths given."""
import argparse
import os
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
import uhd_skin_convert as U  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_face as F  # noqa: E402
import skin_shapes as S  # noqa: E402
import skin_head_fbx as HF  # noqa: E402
import skin_hair_fbx as H  # noqa: E402

HEAD, HEAD_TPL, FACE = 2, 3, 4


def event_model(path):
    """The event head ev0001 as a GameCube model, its positions and shapes (as skin_shapes.event_head)."""
    data = Path(path).read_bytes()
    if path.lower().endswith(".lfs"):
        import re4lfs
        data = re4lfs.unpack(data)
    at = 0
    while True:
        at = data.find(S.EVENT_HEAD, at)
        if at < 0:
            raise SystemExit("%s: no event head" % path)
        for e in "<>":
            off, size = struct.unpack_from(e + "II", data, at + 0x30)
            if 0 < off and off + size <= len(data) and size > 0x50 and \
                    struct.unpack_from(e + "I", data, off + 0x3C)[0] in S.VERSIONS:
                blob = data[off:off + size]
                if e == "<":
                    P, shapes = S.pc_head(blob)
                    gc = U.convert_model(blob, 4096, [])[0]
                else:
                    P, shapes = S.gc_head(blob)
                    gc = blob
                return gc, P, shapes
        at += 1


def event_texture(path, index=2):
    """The event head's texture `index` (RGBA array) from the disc's event file (its ev0001.tpl), else None."""
    if path.lower().endswith(".lfs"):
        return None
    data = Path(path).read_bytes()
    name = S.EVENT_HEAD.replace(b".bin", b".tpl")
    at = 0
    while True:
        at = data.find(name, at)
        if at < 0:
            return None
        off, size = struct.unpack_from(">II", data, at + 0x30)
        if 0 < off and off + size <= len(data) and data[off:off + 4] == bytes.fromhex("0020af30"):
            hdr, img = G.tpl_images(data[off:off + size])[index]
            h, w, f = struct.unpack_from(">HHI", hdr)
            return np.asarray(U.decode_gx(h, w, f, img).convert("RGBA"), dtype=np.float64)
        at += 1


def aligner(Sk, E, shapes):
    """The event's points onto the skin's face (as skin_shapes.carry_shapes puts them)."""
    ls, (sys_, sz) = S.landmarks(Sk)
    le, (eys, ez) = S.landmarks(E, opening=shapes[1] if len(shapes) > 1 else None)
    keys = ("chin", "mouth", "nose", "eyes", "brow", "top")
    xe, xs = [le[q] for q in keys], [ls[q] for q in keys]

    def align(Q):
        Q = np.asarray(Q, float)
        y = Q[:, 1]
        ys = np.interp(y, xe, xs) + np.where(y < xe[0], y - xe[0], 0) + np.where(y > xe[-1], y - xe[-1], 0)
        dz = np.interp(ys, sys_, sz) - np.interp(y, eys, ez)
        dz = np.where(np.isfinite(dz), dz, 0.0)
        front = np.clip(Q[:, 2] / 30.0, 0, 1)
        return np.stack([Q[:, 0], ys, Q[:, 2] + dz * front], 1)
    return align, ls, le


def tri_indices(blob, mat):
    """The position index of each corner of the triangles uhd_skin_convert.gc_triangles gives for texture `mat`, in
    the same order (positions repeat in a model: the shapes name the index, not the place)."""
    u = lambda o: struct.unpack_from(">I", blob, o)[0]
    clr = bool(u(0x20) & 0x80000000)
    out = []
    p = u(0x1C)
    for _ in range(struct.unpack_from(">H", blob, 0x1A)[0]):
        size, m = u(p + 0x18), blob[p + 0xC]
        s, e = p + 0x20, p + 0x20 + size
        while s < e and blob[s] != 0:
            op, cnt = blob[s], struct.unpack_from(">H", blob, s + 1)[0]
            per = 4 if clr else 3
            idx = [struct.unpack_from(">%dH" % per, blob, s + 3 + k * per * 2)[0] for k in range(cnt)]
            s += 3 + cnt * per * 2
            if m != mat:
                continue
            if op == 0x98:
                out += [(idx[k], idx[k + 1], idx[k + 2]) if k % 2 == 0 else (idx[k + 1], idx[k], idx[k + 2])
                        for k in range(cnt - 2)]
            elif op == 0x90:
                out += [(idx[k], idx[k + 1], idx[k + 2]) for k in range(0, cnt, 3)]
            elif op == 0x80:
                for k in range(0, cnt, 4):
                    out += [(idx[k], idx[k + 1], idx[k + 2]), (idx[k], idx[k + 2], idx[k + 3])]
        p = e
    return np.array(out, int).reshape(-1, 3)


def inside(Q, regions):
    """How deep each point lies in the nearest region (0 at the edge, 1 at the middle; < 0 outside)."""
    best = np.full(len(Q), -1e9)
    for cx, cy, rx, ry, zmin in regions:
        r = np.sqrt(((Q[:, 0] - cx) / rx) ** 2 + ((Q[:, 1] - cy) / ry) ** 2)
        v = np.where(Q[:, 2] > zmin, 1.0 - r, -1e9)
        best = np.maximum(best, v)
    return best


def boundary(tris):
    """The positions on the open edges (an edge of one triangle only) of a triangle soup (n x 3 x 3)."""
    key = lambda q: tuple(np.round(q, 3))
    count = {}
    for t in tris:
        for i in range(3):
            e = tuple(sorted((key(t[i]), key(t[(i + 1) % 3]))))
            count[e] = count.get(e, 0) + 1
    pts = {q for e, n in count.items() if n == 1 for q in e}
    return np.array(sorted(pts), float).reshape(-1, 3)


def open_edges(tris):
    """The open edges (n x 2 x 3) of a triangle soup."""
    key = lambda q: tuple(np.round(q, 3))
    count = {}
    for t in tris:
        for i in range(3):
            e = tuple(sorted((key(t[i]), key(t[(i + 1) % 3]))))
            count[e] = count.get(e, 0) + 1
    return np.array([e for e, n in count.items() if n == 1], float).reshape(-1, 2, 3)


def onto_edges(Q, edges):
    """Each point's nearest point on these segments."""
    from scipy.spatial import cKDTree
    mids = edges.mean(1)
    _d, j = cKDTree(mids).query(Q, k=min(8, len(mids)))
    best = np.full((len(Q), 3), np.nan)
    bd = np.full(len(Q), np.inf)
    for c in range(j.shape[1]):
        e = edges[j[:, c]]
        ab = e[:, 1] - e[:, 0]
        t = np.clip(((Q - e[:, 0]) * ab).sum(1) / np.maximum((ab * ab).sum(1), 1e-9), 0, 1)
        p = e[:, 0] + ab * t[:, None]
        d = np.linalg.norm(p - Q, axis=1)
        better = d < bd
        best[better], bd[better] = p[better], d[better]
    return best


def _norm_blur(img, w, sigma):
    """Normalized convolution: img's colours where w > 0 spread over everything, by a gaussian of `sigma` texels."""
    from scipy.ndimage import gaussian_filter
    den = gaussian_filter(w, sigma) + 1e-6
    return np.stack([gaussian_filter(img[..., c] * w, sigma) / den for c in range(img.shape[2])], -1)


def retouch(a, img, pos, ok, eyeq, ls):
    """The skin head's face texture touched up (DevJunior, 28.11.2026: "the lid uses textures that do not look right",
    "the neck's textures", "the skin looks without much detail compared to the remake"):
    - lid skin: the texels on the lids (within --lid-skin units of an eyeball's surface, in front, above and below the
      opening) carried the RE head's lid lining and crease (red, dark); stretched over the closed eye they read as a
      wound. They take the surrounding skin's colour (a normalized blur of the texels around them), with their own
      fine detail kept at a third;
    - neck: below --neck-smooth the texture was stretched down the added neck ring (streaks); there the colour is the
      skin's, blurred along the neck (no grain by default), fading in over 10 units;
    - eye sockets: their painted shade (made for open eyes) lifted toward the skin around them (--socket-lift);
    - neck (off by default since skin_head_fbx's --neck-uv continue gives the ring the RE neck's own texture);
    - detail: an unsharp mask (radius 2.5 texels) times --detail brings the pores and fine wrinkles out;
    - the texels no triangle covers take their nearest covered neighbour's colour (no dark seams).
    Returns an RGBA image."""
    from scipy.ndimage import gaussian_filter
    out = img.copy()
    H, W = img.shape[:2]
    P = np.where(ok[..., None], pos, np.nan)
    if a.lid_skin and eyeq is not None:
        lid = np.zeros((H, W), bool)
        for side in (1, -1):
            q = eyeq[eyeq[:, 0] * side > 0]
            if len(q) < 50:
                continue
            c, r, _e = S._sphere(q)
            d = np.linalg.norm(P - c, axis=-1) - r
            front = (P[..., 2] - c[2]) > 0.3 * r
            near = (np.abs(P[..., 0] - c[0]) < r * 1.25) & (np.abs(P[..., 1] - c[1]) < r * 0.8)
            lid |= ok & front & near & (d > 0.15) & (d < a.lid_skin)
        if lid.any():
            skin = _norm_blur(img, (ok & ~lid).astype(float), 10.0)
            fine = img - gaussian_filter(img, (2.0, 2.0, 0))
            soft = gaussian_filter(lid.astype(float), 2.0)
            out = out * (1 - soft[..., None]) + (skin + fine / 3.0) * soft[..., None]
            print("retouch: %d lid texels to the skin around them" % int(lid.sum()))
    if a.socket_lift and eyeq is not None:
        # the eye sockets' painted shade (the RE head's albedo and the sculpt's occlusion, made for open eyes) read as
        # a bruise on the closed lid and as goggles in the cutscenes: around each eye (in front, 1.6 radii across,
        # from 1.1 radii below the centre to 0.55 above, under the brow) the texture's broad brightness is lifted
        # toward the skin's around it, by --socket-lift of the difference; its fine detail stays
        lum = out[..., :3].mean(-1)
        zone = np.zeros((H, W))
        for side in (1, -1):
            q = eyeq[eyeq[:, 0] * side > 0]
            if len(q) < 50:
                continue
            c, r, _e = S._sphere(q)
            ax = np.abs(P[..., 0] - c[0]) / (1.6 * r)
            dy = P[..., 1] - c[1]
            ay = np.where(dy > 0, dy / (0.55 * r), -dy / (1.1 * r))
            z = np.clip(1.5 - 1.5 * np.maximum(ax, ay), 0, 1) * ((P[..., 2] - c[2]) > -0.2 * r)
            zone = np.maximum(zone, np.nan_to_num(z))
        zone = gaussian_filter(zone, 3.0) * ok
        if zone.any():
            ref_w = (ok & (zone < 0.05)).astype(float) * (lum > np.percentile(lum[ok], 25))
            ref = _norm_blur(out, ref_w, 28.0)[..., :3].mean(-1)
            low = gaussian_filter(lum * ok, 9.0) / np.maximum(gaussian_filter(ok.astype(float), 9.0), 1e-3)
            gain = np.clip(ref / np.maximum(low, 1.0), 1.0, 1.8)
            gain = 1.0 + (gain - 1.0) * a.socket_lift * zone
            out[..., :3] *= gain[..., None]
            print("retouch: eye sockets lifted (up to x%.2f)" % float(gain.max()))
    if a.neck_smooth:
        y = np.where(ok, pos[..., 1], np.inf)
        w = np.clip((a.neck_smooth - y) / 10.0, 0, 1)
        if (w > 0).any():
            src = (ok & (y > a.neck_smooth) & (y < a.neck_smooth + 25)).astype(float)
            skin = _norm_blur(out, src, 24.0)
            grain = out - gaussian_filter(out, (1.5, 1.5, 0))
            # (the ring below the neck's edge stretches this band down ~60 units: any grain left reads as streaks)
            out = out * (1 - w[..., None]) + (skin + grain * a.neck_grain) * w[..., None]
            print("retouch: %d neck texels below y %.0f evened out" % (int((w > 0).sum()), a.neck_smooth))
    if a.detail:
        blur = gaussian_filter(out, (2.5, 2.5, 0))
        out = out + a.detail * (out - blur) * ok[..., None]
        print("retouch: detail times %.2f" % a.detail)
    # the texels no triangle covers take their nearest covered texel's colour: at the islands' seams (the jaw's
    # edge, the neck's) the filtered texture otherwise mixes in the blurs' dark rims, a dashed line on the model
    from scipy.ndimage import distance_transform_edt
    _d, (iy, ix) = distance_transform_edt(~ok, return_indices=True)
    out = out[iy, ix]
    out[..., 3] = 255
    return Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGBA")


def eye_joints(ents, types, centres, tol=0.5):
    """The eye parts' joints (0x20 right, 0x21 left) put at the eyeballs' centres, in every model of the skin whose
    joint is where the head's was (DevJunior, 28.11.2026, cutscene close-ups: "uno de los ojos queda mal en textura
    con una mancha negra ... la posición del párpado superior, a veces sucede a veces no"). The game turns the eyes
    about these joints (cPlayer::moveEyeNormal wanders up to 18 degrees, moveEyeMotion follows the cutscene's
    motion; cModel::setPartsOffset takes the rest place from the model's joint records, skinning undoes it); the
    joints sat ~10 units below and behind the new balls, so a turned ball swung out of its place: its top left the
    upper lid and the dark socket showed. The records keep their parents; a joint has no children here. Returns how
    many models changed."""
    import skin_blink as B
    count = 0
    for i, e in enumerate(ents):
        if i >= len(types) or types[i] != b"BIN\x00" or len(e) < 0x70 or not e[0x19]:
            continue
        b = bytearray(e)
        recs = {b[0x60 + j * 16]: j for j in range(b[0x19])}
        if not all(k in recs for k in centres) or any(b[0x61 + j * 16] in centres for j in range(b[0x19])):
            continue
        ok = True
        for bone, c in centres.items():
            ref = np.array([27.88 if bone == 0x21 else -27.88, 1725.75, 61.59])
            if np.abs(B.bone_world(bytes(b), bone) - ref).max() > tol:
                ok = False
        if not ok:
            continue
        for bone, c in centres.items():
            j = recs[bone]
            par = b[0x61 + j * 16]
            local = np.asarray(c, float) - B.bone_world(bytes(b), par)
            struct.pack_into(">3f", b, 0x64 + j * 16, *local)
        ents[i] = bytes(b)
        count += 1
    return count


EYE_PAIRS = ((10, 11), (14, 15), (16, 17))  # the event's one-sided eye and brow shapes, right / left


def eye_guard(Pm, carried, eyeq, guard):
    """The eyes' lids kept by every shape but the blink, and the eyes' region alike on both sides (DevJunior,
    28.11.2026, cutscene close-ups of v31: "su párpado inferior está algo deformado y el superior con una textura mal y
    no es simétrico al otro"). The brows' and cheeks' shapes, carried from the event's head, moved the skin's lids too
    (up to 5 units: the upper lid went up off the eyeball, its socket showed dark), one side more than the other.
    (1) Per shape but slot 9, a position within `guard` of an eyeball's surface (in front of its centre, near it)
    moves only along the ball (its motion off or into the ball taken out), fading in to full from there over as much
    again; (2) around the eyes (30 units up or down)
    each shape's motion is the mean of its own and its mirror's (x mirrored; the pairs in EYE_PAIRS take each
    other's), where a mirrored position lies within 1.5 units. Returns (carried, log)."""
    from scipy.spatial import cKDTree
    keep = np.ones(len(Pm))
    nrm = np.zeros_like(Pm)
    eye_y = []
    for side in (1, -1):
        q = eyeq[eyeq[:, 0] * side > 0]
        if len(q) < 50:
            continue
        c, r, _e = S._sphere(q)
        eye_y.append(c[1])
        d = np.linalg.norm(Pm - c, axis=1) - r
        near = (np.abs(Pm[:, 0] - c[0]) < 1.5 * r) & (np.abs(Pm[:, 1] - c[1]) < 1.2 * r) & (Pm[:, 2] > c[2])
        k = np.where(near, np.clip((d - guard) / guard, 0, 1), 1.0)
        nrm[k < keep] = ((Pm - c) / np.linalg.norm(Pm - c, axis=1)[:, None])[k < keep]
        keep = np.minimum(keep, k)
    ey = float(np.mean(eye_y)) if eye_y else 1730.0
    M = Pm * np.array([-1.0, 1.0, 1.0])
    dm, mi = cKDTree(Pm).query(M)
    zone = (np.abs(Pm[:, 1] - ey) < 30) & (dm < 1.5)
    partner = {}
    for a_, b_ in EYE_PAIRS:
        partner[a_], partner[b_] = b_, a_
    flip = np.array([-1.0, 1.0, 1.0])
    out = []
    guarded = 0
    for slot, sh in enumerate(carried):
        if slot == 9 or not sh:
            out.append(sh)
            continue
        other = carried[partner[slot]] if slot in partner and partner[slot] < len(carried) else sh
        new = {}
        for v in set(sh) | {int(mi[u]) for u in other if zone[int(mi[u])]}:
            d = np.array(sh.get(v, (0.0, 0.0, 0.0)), float)
            if zone[v]:
                d = 0.5 * (d + flip * np.array(other.get(int(mi[v]), (0.0, 0.0, 0.0)), float))
            if keep[v] < 1.0:
                guarded += 1
            # (only the motion off or into the ball is taken out: the lids still slide over it, wider with the
            # brows up, narrower with a frown; DevJunior 29.11.2026, v38: with all of it gone the eyes stared)
            d = d - (1.0 - keep[v]) * float(np.dot(d, nrm[v])) * nrm[v]
            if np.abs(d).max() > 0.05:
                new[v] = tuple(d)
        out.append(new)
    return out, "eyes: lids kept by the shapes but the blink (%d motions within %.1f of the eyeballs damped); " \
                 "the eyes' region mirrored alike (%d positions)" % (guarded, guard, int(zone.sum()))


LID_LIFT = np.array([0.0, float(os.environ.get("LID_UP", 0.25)), float(os.environ.get("LID_FWD", 0.35))])


def lid_normals(model, blink, eyeq, strength):
    """The lids' normals for both of the blink's poses (DevJunior, 28.11.2026: "the lid uses textures that do not look
    right"): the game's shapes move positions only, so the closed lid kept the normals of the open one, the fold under
    the brow facing down and into the socket, and the light left it dark like a bruise. Per normal used by positions
    the blink moves, it leans toward the eyeball's outward direction (the mean of the open and the closed place's),
    by `strength` times the share of the side's largest motion (full from half of it). Returns (model, normals turned)."""
    import collections
    import skin_slim as SL
    P = G.positions(model)
    b = bytearray(model)
    s8 = bool(struct.unpack_from(">I", b, 0x20)[0] & 0x20000000)
    base = struct.unpack_from(">I", b, 0x34)[0]
    fmt, size, scale = (">bbb", 4, 64.0) if s8 else (">hhh", 8, 16384.0)
    users = collections.defaultdict(set)
    for _, tris in SL.part_lists(bytes(b)):
        for t in tris:
            for r in t:
                users[r[1]].add(r[0])
    cs = {}
    for side in (1, -1):
        q = eyeq[eyeq[:, 0] * side > 0]
        if len(q) >= 50:
            cs[side] = S._sphere(q)[0]
    top = {side: max([np.linalg.norm(d) for v, d in blink.items() if P[v, 0] * side > 0] or [1.0]) for side in cs}
    turned = 0
    for n, ps in users.items():
        moved = [v for v in ps if v in blink]
        if not moved:
            continue
        v = moved[0]
        side = 1 if P[v, 0] > 0 else -1
        if side not in cs:
            continue
        d = np.array(blink[v])
        k = strength * min(1.0, np.linalg.norm(d) / (0.5 * top[side]))
        out = (P[v] - cs[side]) / (np.linalg.norm(P[v] - cs[side]) + 1e-9)
        out += (P[v] + d - cs[side]) / (np.linalg.norm(P[v] + d - cs[side]) + 1e-9)
        out /= np.linalg.norm(out) + 1e-9
        out += LID_LIFT
        out /= np.linalg.norm(out) + 1e-9
        nv = np.array(struct.unpack_from(fmt, b, base + n * size), float) / scale
        nv = (1 - k) * nv + k * out
        nv /= np.linalg.norm(nv) + 1e-9
        struct.pack_into(fmt, b, base + n * size, *[int(round(c * (scale - 1))) for c in nv])
        turned += 1
    return bytes(b), turned


def bake(tris_pos, tris_uv, size, colour_of):
    """A texture of `size` for these triangles: colour_of(points) -> colours (n x 4) at each covered texel's place."""
    W, H_ = size
    pos = np.full((H_, W, 3), np.nan)
    lab = np.zeros((H_, W), np.int8)
    from skin_face_bake import raster, fill_holes
    raster(tris_pos, tris_uv, W, H_, pos, lab, 1)
    ok = lab > 0
    img = np.zeros((H_, W, 4))
    img[ok] = colour_of(pos[ok])
    img[..., 3] = 255
    return Image.fromarray(np.clip(fill_holes(img, ok), 0, 255).astype(np.uint8), "RGBA")


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--event", required=True)
    ap.add_argument("--eye-r", default="21,12", help="the eyes' ellipses (x, y radii, model units)")
    ap.add_argument("--mouth-r", default="27,14", help="the mouth's ellipse (x, y radii)")
    ap.add_argument("--margin", type=float, default=0.3, help="the patch reaches this share beyond the hole")
    ap.add_argument("--parts", default="inside", choices=("inside", "mouth", "eyes,mouth"),
                    help="what to take from the event head: inside (default, DevJunior 28.11.2026: the transplanted lips "
                         "looked transplanted): only the mouth's inside (teeth, tongue, its dark walls) behind the "
                         "skin's own lips, which open onto it instead of onto the back of the head; mouth: the lips too "
                         "(the eyes keep the skin's own lids "
                         "with a blink made for them, skin_shapes' way) or the eyes too (their blink stays weak: the "
                         "event closes them mostly with its lashes and its separate eye models)")
    ap.add_argument("--bag-depth", type=float, default=7.0, help="with --parts inside: the skin's triangles this "
                    "far behind the lips' front (in the mouth) are its mouth bag, drawn dark")
    ap.add_argument("--no-texture-parting", dest="texture_parting", action="store_false",
                    help="keep the guessed mouth height (nose - 36) instead of the texture's darkest line")
    ap.add_argument("--no-cut", dest="cut", action="store_false", help="with --parts inside: leave the skin's "
                    "lips joined in front")
    ap.add_argument("--bag-behind", type=float, default=3.0, help="with --parts inside: behind both lips' fronts "
                    "by this, the skin's triangles are the mouth's bag")
    ap.add_argument("--bag-colour", default="38,16,16", help="the mouth bag's colour (r,g,b)")
    ap.add_argument("--inside-back", type=float, default=1.5, help="with --parts inside: the pieces this far back")
    ap.add_argument("--lid-skin", type=float, default=7.0, help="the lids' texels within this of an eyeball's "
                    "surface take the skin's colour around them (0: off)")
    ap.add_argument("--socket-lift", type=float, default=0.8, help="the eye sockets' painted shade lifted toward the "
                    "skin around them by this share (0: off)")
    ap.add_argument("--neck-smooth", type=float, default=0.0, help="below this height the face texture is the "
                    "neck skin's, blurred (0: off)")
    ap.add_argument("--neck-grain", type=float, default=0.0, help="the neck's fine grain kept below --neck-smooth")
    ap.add_argument("--detail", type=float, default=0.8, help="unsharp mask on the face texture (0: off)")
    ap.add_argument("--keep-face-lashes", dest="drop_face_lashes", action="store_false",
                    help="keep the skin's lash cards (entry 4; they have no shapes and stay put when the lids move)")
    ap.add_argument("--lid-follow", type=float, default=0.4, help="the upper lids' share of the eyes' turn "
                    "(the lower a third of it; 0: off)")
    ap.add_argument("--lid-follow-reach", type=float, default=6.0, help="how far outside the eyeballs the lids follow")
    ap.add_argument("--keep-wet", action="store_true",
                    help="keep the skin's dark lash shell around the eyes (left out by default)")
    ap.add_argument("--keep-eye-joints", dest="eye_joints", action="store_false",
                    help="leave the eye parts' joints and the eyeballs' weights as they were (eye_joints)")
    ap.add_argument("--eye-guard", type=float, default=2.5, help="every shape but the blink leaves the skin within "
                    "this of an eyeball alone (fading in over as much again), and the eyes' region is made alike on "
                    "both sides (0: off)")
    ap.add_argument("--lid-normals", type=float, default=0.8, help="the blink's lids' normals lean this share toward "
                    "the eyeball's outward direction, open and closed alike (0: off)")
    ap.add_argument("--lid-shell", type=float, default=3.0,
                    help="the blink moves the skin within this of the eyeball's surface (fading out to twice that)")
    ap.add_argument("--lid-reach", type=float, default=5.0,
                    help="the blink moves the skin this far above the upper lid's rim (skin_shapes: 9, the brows came "
                         "down with it)")
    ap.add_argument("--blend", type=float, default=5.0, help="the patch's texture fades into the skin's over this")
    ap.add_argument("--eye-gain", type=float, default=0.5,
                    help="the carried eye shapes (10..13) times this (as the skin packs: the event's squint and "
                         "widening are strong on a larger eye)")
    ap.add_argument("--eye-forward", type=float, default=1.0, help="the event's lids this far ahead of the skin's")
    ap.add_argument("--inside", type=float, default=4.0, help="deeper than this behind the face: the mouth's inside")
    ap.add_argument("--tex", type=int, default=512, help="the patch's texture size")
    ap.add_argument("--preview", help="a folder for the patch's textures (PNG)")
    a = ap.parse_args(argv)
    from scipy.spatial import cKDTree
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    ents = [arc.entry(i) for i in range(len(arc.offsets))]
    head = ents[HEAD]
    imgs = G.tpl_images(ents[HEAD_TPL])
    gc, E, shapes = event_model(a.event)
    Sk = G.positions(head)
    _align, ls, _le = aligner(Sk, E, shapes)
    # the skin's parts: its face (the largest), its eyeballs (the part nearest the eyes), the rest
    parts = [(p, head[p + 0xC]) for p in G.parts(head) if not G.is_empty(head, p)]
    sizes = {m: len(U.gc_triangles(head, m)[0]) for _p, m in parts}
    face_mat = max(sizes, key=sizes.get)
    eye_mat = None
    for _p, m in parts:
        if m == face_mat:
            continue
        q = U.gc_triangles(head, m)[0].reshape(-1, 3)
        if abs(q[:, 1].mean() - ls["eyes"]) < 15 and q[:, 0].std() > 15:
            # the eyeballs lie behind their wet layer
            zm = lambda mm: U.gc_triangles(head, mm)[0].reshape(-1, 3)[:, 2].mean()
            eye_mat = m if eye_mat is None or zm(m) < zm(eye_mat) else eye_mat
    eyeq = U.gc_triangles(head, eye_mat)[0].reshape(-1, 3) if eye_mat is not None else None
    ex, ey = (28.0, ls["eyes"])
    if eyeq is not None:
        ex = float(np.abs(eyeq[:, 0]).mean())
        ey = float(eyeq[:, 1].mean())
    erx, ery = (float(v) for v in a.eye_r.split(","))
    mrx, mry = (float(v) for v in a.mouth_r.split(","))
    holes = [(ex, ey, erx, ery, 30.0), (-ex, ey, erx, ery, 30.0), (0.0, ls["mouth"], mrx, mry, 30.0)]
    with_eyes = a.parts == "eyes,mouth"
    only_inside = a.parts == "inside"
    if not with_eyes:
        holes = [holes[2], holes[2], holes[2]]
    if only_inside:
        holes = [(0.0, ls["mouth"], 1e-3, 1e-3, 1e9)] * 3  # the face stays whole
    grown = [(cx, cy, rx * (1 + a.margin), ry * (1 + a.margin), z) for cx, cy, rx, ry, z in holes]
    # the skin's face: its triangles outside the holes; the texels of its face texture as a colour source
    fp, fn, ft = U.gc_triangles(head, face_mat)
    holes_grown = [(cx, cy, rx * (1 + a.margin), ry * (1 + a.margin), z) for cx, cy, rx, ry, z in holes]
    # a face triangle stays unless all its corners lie in a grown hole, or its middle lies in the hole itself: its
    # edge covers the patch's (no gap)
    keep = (inside(fp.reshape(-1, 3), holes_grown) < 0).reshape(-1, 3).any(1) & (inside(fp.mean(1), holes) < 0)
    fh, fw, ff = struct.unpack_from(">HHI", imgs[face_mat][0])
    face_img = np.asarray(U.decode_gx(fh, fw, ff, imgs[face_mat][1]).convert("RGBA"), dtype=np.float64)
    fpos = F.uv_positions([head], face_mat, fw, fh)
    fok = np.isfinite(fpos[..., 0])
    ftree = cKDTree(fpos[fok])
    fcol = face_img[fok]
    # the parting as the face's texture paints it (DevJunior's Remake head: the mesh's crease and the painted line sit
    # some 6 units above the guessed mouth height, nose - 36): per 2 units across, the darkest front texels; it is the
    # mouth's height from here on (landmarks, the teeth's place, the shapes' lip groups)
    tex_part = None
    fq, fl = fpos[fok], fcol[:, :3].mean(1)
    px, py = [], []
    for x in np.arange(-16.0, 16.1, 2.0):
        sel = (np.abs(fq[:, 0] - x) < 1.0) & (np.abs(fq[:, 1] - ls["mouth"]) < 9.0) & (fq[:, 2] > 60)
        if sel.sum() < 30:
            continue
        q, l = fq[sel], fl[sel]
        yb = np.round(q[:, 1] * 2) / 2
        best = None
        for y in np.unique(yb):
            r = yb == y
            zt = q[r, 2].max()
            lum = l[r & (q[:, 2] > zt - 2.0)].mean()
            if best is None or lum < best[0]:
                best = (lum, y)
        px.append(x)
        py.append(best[1])
    if len(px) >= 5 and a.texture_parting:
        cc = np.polyfit(px, py, 2)
        tex_part = lambda x, cc=cc, lo=min(px), hi=max(px): np.polyval(cc, np.clip(x, lo, hi))
        print("lips' parting from the texture: %s from the guessed mouth height" %
              np.round(np.polyval(cc, np.array([-12.0, 0.0, 12.0])) - ls["mouth"], 1).tolist())
        ls["mouth"] = float(np.polyval(cc, 0.0))
    # the event head (ev0001): texture 2 its head in one piece (the eyes' surfaces in it, the lids around them; the
    # blink, slot 9, moves only the lids) and three loose pieces in the mouth (the teeth above and below, the
    # tongue); texture 0 the lashes' cards (left out: their colour is in the alpha of a texture this tool has not)
    from scipy.sparse import coo_matrix
    from scipy.sparse.csgraph import connected_components

    def mid(q):
        return (q.min(0) + q.max(0)) / 2

    def lip_front(Q, y):
        sel = (np.abs(Q[:, 0]) < 4) & (np.abs(Q[:, 1] - y) < 4) & (Q[:, 2] > 40)
        return float(Q[sel, 2].max()) if sel.any() else 0.0
    etree = cKDTree(E)
    big = max((gc[p + 0xC] for p in G.parts(gc) if not G.is_empty(gc, p)),
              key=lambda m: len(U.gc_triangles(gc, m)[0]))
    P, N, T = U.gc_triangles(gc, big)
    vi = tri_indices(gc, big)
    r, c = np.r_[vi[:, 0], vi[:, 1], vi[:, 2]], np.r_[vi[:, 1], vi[:, 2], vi[:, 0]]
    _n, lab = connected_components(coo_matrix((np.ones(len(r)), (r, c)), shape=(len(E), len(E))), directed=False)
    tl = lab[vi[:, 0]]
    head_comp = np.bincount(tl).argmax()
    blink = shapes[9] if len(shapes) > 9 else {}
    lids = np.array(sorted(blink), int)
    lidq = E[lids] if len(lids) else np.zeros((0, 3))
    ecs = {}
    for side in (1, -1):
        q = lidq[lidq[:, 0] * side > 0]
        ecs[side] = (q.min(0) + q.max(0)) / 2 if len(q) else np.array([side * 30.0, _le["eyes"], 75.0])
    moves = {}
    for side in (1, -1):
        sk = mid(eyeq[eyeq[:, 0] * side > 0]) if eyeq is not None else np.array([side * ex, ey, ecs[side][2]])
        moves[side] = np.array([sk[0] - ecs[side][0], sk[1] - ecs[side][1], 0.0])
        # the depth: the event's eye opening as far forward as the skin's eyeballs' front
        if eyeq is not None:
            q = eyeq[eyeq[:, 0] * side > 0]
            moves[side][2] = float(q[:, 2].max()) - float(E[lids][E[lids][:, 0] * side > 0][:, 2].max()) + 2.0
    mouth_move = np.array([0.0, ls["mouth"] - _le["mouth"], lip_front(Sk, ls["mouth"]) - lip_front(E, _le["mouth"])])
    ecx = float(abs(ecs[1][0]))
    ecy = float((ecs[1][1] + ecs[-1][1]) / 2)
    ev_holes = [(ecs[1][0], ecs[1][1], erx, ery, 30.0), (ecs[-1][0], ecs[-1][1], erx, ery, 30.0),
                (0.0, _le["mouth"], mrx, mry, 30.0)]
    if not with_eyes:
        ev_holes = [ev_holes[2]] * 3
    ev_grown = [(cx, cy, rx * (1 + a.margin), ry * (1 + a.margin), z) for cx, cy, rx, ry, z in ev_holes]
    # each eye's patch fitted to the skin's eye opening: the event head's eye hole (its open edges near the eye) on
    # the skin face's (around its eyeballs) by their boxes (x, y scaled, the middles on each other) and their mean
    # depth; the event's shapes there scaled alike
    # (the event head's eye sockets are closed pockets: its openings measured by the lids that the blink moves more
    # than 3 units, about 1.15 times the opening's width; the skin's by its face's open edge around each eyeball)
    sk_open = boundary(fp)
    fits = {}
    for side in (1, -1):
        mv = np.array([v for v, dv in blink.items() if np.linalg.norm(dv) > 3 and E[v, 0] * side > 0], int)
        sc = mid(eyeq[eyeq[:, 0] * side > 0]) if eyeq is not None else np.array([side * ex, ey, 70.0])
        qs = sk_open[(np.abs(sk_open[:, 0] - sc[0]) < 22) & (np.abs(sk_open[:, 1] - sc[1]) < 14) &
                     (sk_open[:, 2] > 40)]
        if len(mv) < 6 or len(qs) < 6:
            fits[side] = (np.ones(3), ecs[side], ecs[side] + moves[side])
            continue
        qe = E[mv]
        ce = np.array([mid(qe)[0], ecs[side][1], qe[:, 2].mean()])
        cs = np.array([mid(qs)[0], mid(qs)[1], qs[:, 2].mean() + a.eye_forward])
        k = np.ptp(qs[:, 0]) / max(np.ptp(qe[:, 0]) / 1.15, 1e-3)
        fits[side] = (np.array([k, k, 1.0]), ce, cs)
    print("eyes: the event's openings scaled by %s / %s onto the skin's; mouth moved by %s" %
          (np.round(fits[1][0][:2], 2).tolist(), np.round(fits[-1][0][:2], 2).tolist(),
           np.round(mouth_move, 1).tolist()))

    def region_of(Q):
        """1 / -1 the eyes by side, 0 the mouth: the event hole a point lies deepest in (the upper lip reaches higher
        than half way to the nose)."""
        dm = inside(Q, [ev_grown[2]])
        de = inside(Q, ev_grown[:2])
        mouth = dm >= de
        return np.where(mouth, 0, np.where(Q[:, 0] >= 0, 1, -1))

    def place(Q):
        out = Q.copy()
        r = region_of(Q)
        for side in (1, -1):
            sel = r == side
            scale, ce, cs = fits[side]
            out[sel] = cs + (Q[sel] - ce) * scale
        out[r == 0] += mouth_move
        return out
    # the triangles taken: the head's within the grown ellipses, the mouth's loose pieces whole; their kinds: the
    # skin, the teeth, the mouth's inside
    cen = P.mean(1)
    take = (tl != head_comp) | (inside(cen, ev_grown) >= 0)
    kind = np.zeros(len(P), int)  # 0 skin, 2 teeth, 3 inside
    loose = sorted((int((tl == k).sum()), k) for k in np.unique(tl) if k != head_comp)
    for n_, k in loose:
        kind[tl == k] = 3 if k == loose[0][1] else 2  # the tongue the smallest, the teeth's rows the others
    P0, N0, T0, k0, v0 = P[take], N[take], T[take], kind[take], vi[take]
    A = place(P0.reshape(-1, 3))
    # the head's triangles in the mouth more than `inside` behind the skin's face (the lips' inner sides, the
    # mouth's walls): the mouth's inside
    dsk, _ = ftree.query(A.reshape(P0.shape).mean(1))
    cm = A.reshape(P0.shape).mean(1)
    k0[(k0 == 0) & (dsk > a.inside) & (np.abs(cm[:, 1] - ls["mouth"]) < mry * 0.5) & (np.abs(cm[:, 0]) < mrx * 0.6) &
       (N0.mean(1)[:, 2] < 0.0)] = 3  # (facing back: the walls; the chin's crease in front stays skin)
    if only_inside:
        # the teeth, the tongue and the walls only, a little further in (behind the skin's lips: they are fuller)
        sel = k0 != 0
        P0, N0, T0, k0, v0 = P0[sel], N0[sel], T0[sel], k0[sel], v0[sel]
        A = A.reshape(-1, 3, 3)[sel].reshape(-1, 3) - np.array([0.0, 0.0, a.inside_back])
        take_idx = np.where(take)[0][sel]
        take = np.zeros(len(P), bool)
        take[take_idx] = True
    reg = region_of(P0.reshape(-1, 3))
    shape_scale = np.ones((len(A), 3))
    for side in (1, -1):
        shape_scale[reg == side] = fits[side][0]
    # the patch's open edge onto the skin hole's edge (the skin cut by the grown ellipses, so nothing lies twice), the
    # move fading out over 6 units into the patch
    # (onto the face that stays, 0.4 units behind it: the face's border triangles cover the seam)
    stay = fpos[fok][inside(fpos[fok], holes_grown) < 0]
    pe = boundary(A.reshape(P0.shape)[(tl[take] == head_comp) & (k0 == 0)]) if not only_inside else np.zeros((0, 3))
    if not len(pe):
        pe = np.array([[0.0, 0.0, -1e6]] * 4) + np.arange(4)[:, None]
    _d, jb = cKDTree(stay).query(pe)
    shift = stay[jb] - pe - np.array([0.0, 0.0, 0.4])
    bt = cKDTree(pe)
    dd, jj = bt.query(A, k=4)
    ww = 1.0 / (dd + 0.5) ** 2
    disp = (shift[jj] * ww[..., None]).sum(1) / ww.sum(1)[:, None]
    w = np.clip(1.0 - dd[:, 0] / 4.0, 0, 1) * np.repeat((tl[take] == head_comp) & (k0 == 0), 3)
    A = A + disp * w[:, None]
    # the shapes: the event's own but within 1.5 units of the seam (there the face's carried ones, so the seam holds)
    ws = np.clip(1.0 - dd[:, 0] / 1.5, 0, 1) * np.repeat((tl[take] == head_comp) & (k0 == 0), 3)
    patch_src = [(A, v0.reshape(-1), ws, shape_scale)]
    A = A.reshape(P0.shape)
    print("event patch: %d triangles: %d skin, %d eyes, %d teeth, %d the mouth's inside" %
          tuple([len(A)] + [int((k0 == q).sum()) for q in range(4)]))
    new_imgs = list(imgs)
    if a.lid_skin or a.neck_smooth or a.detail:
        new_imgs[face_mat] = G.encode_image(retouch(a, face_img, fpos, fok, eyeq, ls), imgs[face_mat][0])
    groups = []
    etex = event_texture(a.event)
    if etex is not None:
        # the disc's event head brings its own texture and coordinates (lips, teeth, tongue, the mouth's inside):
        # taken as they are, its colours brought to the skin's (per channel, by the skin's front colour at the
        # patch's skin), and within --blend units of the seam faded into the skin's colour
        Tn = T0.copy()
        H_, W_ = etex.shape[:2]
        pos = np.full((H_, W_, 3), np.nan)
        lab = np.zeros((H_, W_), np.int8)
        from skin_face_bake import raster
        sk = k0 == 0
        raster(A[sk], Tn[sk], W_, H_, pos, lab, 1)
        okp = lab > 0
        Q = pos[okp] if okp.any() else np.zeros((1, 3))
        dz, jz = ftree.query(Q)
        skin_c = fcol[jz]
        ev_c = etex[okp] if okp.any() else np.zeros((1, 4))
        near = dz < 1.5  # texels on the old surface: their colours compare
        gain = np.ones(4)
        if near.sum() > 50 and not only_inside:
            gain[:3] = np.median(skin_c[near, :3], 0) / np.maximum(np.median(ev_c[near, :3], 0), 1.0)
        img = etex.copy()
        img[..., :3] *= gain[:3]
        seam = boundary(A[sk]) if sk.any() else np.zeros((0, 3))
        if len(seam):
            ds, _ = cKDTree(seam).query(Q)
            w = np.clip(1.0 - ds / a.blend, 0, 1)[:, None]
            img[okp] = img[okp] * (1 - w) + skin_c * w
        img[..., 3] = 255
        img = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGBA")
        print("patch: the event's own texture, colours times %s, seam blended over %.1f units" %
              (np.round(gain[:3], 2).tolist(), a.blend))
        S_ = W_
    else:
        # (the PC release's event file: its coordinates do not survive the conversion) a front projection of the
        # patch's box into one new texture, beside it a strip for the teeth and one for the mouth's inside
        S_ = a.tex
        Tn = np.zeros(A.shape[:2] + (2,))
        sk = k0 == 0
        flat = A[sk].reshape(-1, 3)
        lo, hi = flat.min(0), flat.max(0)
        Tn[sk, :, 0] = (A[sk][..., 0] - lo[0]) / (hi[0] - lo[0]) * 0.8
        Tn[sk, :, 1] = 1.0 - (A[sk][..., 1] - lo[1]) / (hi[1] - lo[1])
        Tn[k0 == 2] = (0.85, 0.5)
        Tn[k0 == 3] = (0.95, 0.5)
        fp3 = fpos[fok]
        gx = np.round(fp3[:, 0] * 2).astype(int)
        gy = np.round(fp3[:, 1] * 2).astype(int)
        keyg = gx * 100000 + gy
        order = np.argsort(keyg)
        ks, zs = keyg[order], fp3[order, 2]
        starts = np.r_[0, np.where(np.diff(ks))[0] + 1]
        zmax = np.maximum.reduceat(zs, starts)
        front = np.zeros(len(fp3), bool)
        grp = np.repeat(np.arange(len(starts)), np.diff(np.r_[starts, len(ks)]))
        front[order] = zs >= zmax[grp] - 2.0
        fronttree = cKDTree(fp3[front][:, :2])
        frontcol = fcol[front]

        def colour_of(Q):
            dd, jj = fronttree.query(Q[:, :2], k=4)
            ww = 1.0 / np.maximum(dd, 0.05)
            return (frontcol[jj] * ww[..., None]).sum(1) / ww.sum(1)[:, None]
        img = bake(A[sk], Tn[sk], (S_, S_), colour_of)
        arr = np.asarray(img).copy()
        arr[:, int(0.8 * S_):int(0.9 * S_)] = (196, 186, 166, 255)  # the teeth
        arr[:, int(0.9 * S_):] = (104, 44, 44, 255)  # the tongue, the mouth's inside
        img = Image.fromarray(arr, "RGBA")
    if a.preview:
        Path(a.preview).mkdir(parents=True, exist_ok=True)
        img.save(Path(a.preview) / "patch.png")
    hdr = bytearray(imgs[face_mat][0])
    struct.pack_into(">HH", hdr, 0, S_, S_)
    new_imgs.append(G.encode_image(img, bytes(hdr)))
    notes = k0 != 1
    groups.append((len(new_imgs) - 1, A[notes], N0[notes], Tn[notes]))
    if eye_mat is not None and (k0 == 1).any():
        sel_e = k0 == 1
        Ae = A[sel_e]
        Te = np.zeros(Ae.shape[:2] + (2,))
        kk = 0.227 / 5.5
        for side in (1, -1):
            sel = Ae.mean(1)[:, 0] * side > 0
            q = Ae[sel].reshape(-1, 3)
            if not len(q):
                continue
            f = (q.min(0) + q.max(0)) / 2
            Te[sel, :, 0] = np.clip(0.5 + (Ae[sel][..., 0] - f[0]) * kk * side, 0.0, 1.0)
            Te[sel, :, 1] = np.clip(0.5 - (Ae[sel][..., 1] - f[1]) * kk, 0.0, 1.0)
        groups.append((eye_mat, Ae, N0[sel_e], Te))
    if len(new_imgs) > 255:
        raise SystemExit("too many textures")
    # the new head: the skin's face (without the holes), its other parts but the eyeballs and their wet layer, the
    # event's patch; each part header the face's, its texture the patch's own
    face_hdr = next(p for p, m in parts if m == face_mat)
    Ps, Ns, Ts, gl = [], [], [], []
    po = no = to = 0

    def add(hdr, Pc, Nc, Tc):
        nonlocal po, no, to
        Tc = Tc.copy()
        Tc[..., 1] = 1.0 - Tc[..., 1]
        P2, t2, N2, T2 = HF.corner_mesh(Pc, Nc, Tc)
        gl.append((hdr, t2 + np.array([po, no, to])))
        Ps.append(P2), Ns.append(N2), Ts.append(T2)
        po, no, to = po + len(P2), no + len(N2), to + len(T2)

    if os.environ.get("TRANSPLANT_NO_FACE"):  # (debugging: the patch alone)
        keep = keep & (fp.mean(1)[:, 2] < 0)
    if only_inside:
        # the skin's own mouth bag (its triangles behind the lips, inside the mouth's ellipse): dark, so the open
        # mouth shows a cavity with the event's teeth and tongue, not the lips' pink stretched between them
        lipz = max(float(fp.reshape(-1, 3)[(np.abs(fp.reshape(-1, 3)[:, 0]) < 4) &
                                           (np.abs(fp.reshape(-1, 3)[:, 1] - ls["mouth"]) < 4), 2].max()), 0.0)
        # (hidden at rest: another face surface lies more than 1.5 units in front of it, on a 0.5 unit grid of the
        # face's corners and middles, or it faces backwards)
        cf = fp.mean(1)
        pts = np.concatenate([fp.reshape(-1, 3), cf])
        key = lambda q: np.round(q[:, 0] * 2).astype(np.int64) * 100000 + np.round(q[:, 1] * 2).astype(np.int64)
        kz = {}
        for k_, z_ in zip(key(pts).tolist(), pts[:, 2].tolist()):
            if z_ > kz.get(k_, -1e9):
                kz[k_] = z_
        front_z = np.array([max(kz.get(k_ + dx * 100000 + dy, -1e9) for dx in (-1, 0, 1) for dy in (-1, 0, 1))
                            for k_ in key(cf).tolist()])
        # every corner hidden (the lips' rims that show at rest keep the skin's colour: no dark sawtooth)
        cz = fp.reshape(-1, 3)
        front_c = np.array([max(kz.get(k_ + dx * 100000 + dy, -1e9) for dx in (-1, 0, 1) for dy in (-1, 0, 1))
                            for k_ in key(cz).tolist()]).reshape(-1, 3)
        # or behind both lips' fronts in its column (the mouth's bag between the lips: seen at rest only as the
        # parting's line, stretched open by the jaw)
        lipside = S.lip_sides(cz, None, ls["mouth"])
        both = np.full(len(cz), -1e9)
        if lipside is not None:
            colk = np.round(cz[:, 0] / 2.0).astype(int)
            for ck in np.unique(colk[lipside > 0]):
                inc = (np.abs(colk - ck) <= 0) & (lipside > 0)
                fu = cz[inc & (lipside == 1), 2]
                fl = cz[inc & (lipside == 2), 2]
                if len(fu) and len(fl):
                    both[np.abs(colk - ck) <= 0] = min(fu.max(), fl.max())
        both = both.reshape(-1, 3)
        hidden = (fp[..., 2] < front_c - 2.0).all(1) | (fp[..., 2] < both - a.bag_behind - 3.0).all(1)
        bag = keep & (inside(cf, [(0.0, ls["mouth"], mrx, 6.0, -1e9)]) > 0) & hidden & \
            (fp[..., 2] < lipz - 3.0).all(1)
        dark = Image.new("RGBA", (8, 8), tuple(int(v) for v in a.bag_colour.split(",")) + (255,))
        dh = bytearray(imgs[face_mat][0])
        struct.pack_into(">HH", dh, 0, 8, 8)
        new_imgs.append(G.encode_image(dark, bytes(dh)))
        bh = bytearray(head[face_hdr:face_hdr + 0x18])
        bh[0xC] = len(new_imgs) - 1
        add(bytes(bh), fp[bag], fn[bag], np.full(ft[bag].shape, 0.5))
        keep = keep & ~bag
        print("mouth bag: %d triangles dark (behind %.1f)" % (int(bag.sum()), lipz - a.bag_depth))
    cut_lower, up_only = set(), set()
    part_curve = None
    if only_inside and a.cut:
        # the skin's lips are one closed surface in front (DevJunior, 28.11.2026: "can its mouth really open?"): cut
        # it along the parting, so the jaw opens them. The front triangles (within 4 units of their column's front)
        # in the lips' box go to the lip their middle lies in; a corner the two lips share gets a copy for the lower
        # lip, 0.07 units lower (the model welds equal places)
        fpk = fp[keep]
        sides, part = S.lip_sides(fpk.reshape(-1, 3), None, ls["mouth"], curve=True)
        if tex_part is not None:
            part = tex_part
        cmid = fpk.mean(1)
        colk = np.round(cmid[:, 0] / 2.0).astype(int)
        inbox = (np.abs(cmid[:, 0]) < 20) & (np.abs(cmid[:, 1] - part(cmid[:, 0])) < 8)
        below0 = cmid[:, 1] < part(cmid[:, 0])
        # each lip's own front per column (the lower lip lies further back than the upper)
        colfront = {}
        for ck, z_, ib, bl in zip(colk.tolist(), fpk[..., 2].max(1).tolist(), inbox.tolist(), below0.tolist()):
            if ib:
                colfront[(ck, bl)] = max(colfront.get((ck, bl), -1e9), z_)
        front_t = inbox & (cmid[:, 2] > np.array([colfront.get((c, b), 1e9) for c, b in
                                                  zip(colk.tolist(), below0.tolist())]) - 4.0)
        # behind the fronts, the lips' inner faces: the lower lip's face up, the upper lip's down (their places say
        # less: the lower lip's top rises above the parting inside)
        kk = lambda q: tuple(np.round(q, 3))
        # (each inner triangle goes to the lip whose front lies nearer along the mesh: the inner faces part in the
        # bag's depth)
        below = cmid[:, 1] < part(cmid[:, 0])
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import dijkstra
        tidx = np.where(inbox)[0]
        vk = {}
        for i, t in enumerate(tidx):
            for c in range(3):
                vk.setdefault(kk(fpk[t, c]) if False else tuple(np.round(fpk[t, c], 3)), []).append(i)
        ra, rb = [], []
        for lst in vk.values():
            for i in lst:
                for j in lst:
                    if i < j:
                        ra.append(i)
                        rb.append(j)
        ra, rb = np.array(ra, int), np.array(rb, int)
        wgt = np.linalg.norm(cmid[tidx[ra]] - cmid[tidx[rb]], axis=1) + 1e-6
        gph = coo_matrix((np.r_[wgt, wgt], (np.r_[ra, rb], np.r_[rb, ra])), shape=(len(tidx), len(tidx))).tocsr()
        fr_l = np.where(front_t[tidx] & below[tidx])[0]
        fr_u = np.where(front_t[tidx] & ~below[tidx])[0]
        low_t = inbox & below
        if len(fr_l) and len(fr_u):
            dl = dijkstra(gph, indices=fr_l, min_only=True)
            du = dijkstra(gph, indices=fr_u, min_only=True)
            sub = np.where(np.isfinite(np.minimum(dl, du)), dl < du, below[tidx])
            sub[fr_l], sub[fr_u] = True, False
            low_t = np.zeros(len(fpk), bool)
            low_t[tidx] = sub
        up_t = inbox & ~low_t
        kk = lambda q: tuple(np.round(q, 3))
        up_keys = {kk(q) for q in fpk[up_t].reshape(-1, 3)}
        shared = {kk(q) for q in fpk[low_t].reshape(-1, 3)} & up_keys
        # the lower lip's triangles and every other one below the parting outside the box (the chin, the corners)
        # take the copies: a triangle left on an original would tear when the lower lip drops
        lower_any = low_t | (~inbox & (cmid[:, 1] < part(cmid[:, 0])) & (cmid[:, 1] > ls["mouth"] - 30))
        for t in np.where(lower_any)[0]:
            for c in range(3):
                if kk(fpk[t, c]) in shared:
                    fpk[t, c, 1] -= 0.07
                    cut_lower.add(kk(fpk[t, c]))
        low_only = {kk(q) for q in fpk[low_t].reshape(-1, 3)}
        up_only = {kk(q) for q in fpk[up_t].reshape(-1, 3)} - low_only
        cut_lower |= low_only
        part_curve = part
        fp2 = fp.copy()
        fp2[keep] = fpk
        fp = fp2
        if os.environ.get("TRANSPLANT_DUMP"):
            for t in np.where((np.abs(cmid[:, 0]) < 8) & (cmid[:, 1] < ls["mouth"] + 1) & (cmid[:, 1] > ls["mouth"] - 8) &
                              (cmid[:, 2] > 76))[0]:
                print("  t x%5.1f y%+5.1f z%5.1f below %d front %d low %d" % (cmid[t, 0], cmid[t, 1] - ls["mouth"],
                      cmid[t, 2], below0[t], front_t[t], low_t[t]))
        print("lips cut: %d triangles upper, %d lower (%d of them in front)" %
              (int(up_t.sum()), int(low_t.sum()), int(front_t.sum())))
    if os.environ.get("TRANSPLANT_SHOW_LOWER") and cut_lower:  # (debugging: the lower lip's triangles green)
        kq = lambda q: tuple(np.round(q, 3))
        lowm = keep & np.array([any(kq(c) in cut_lower for c in t) for t in fp])
        gimg = Image.new("RGBA", (8, 8), (0, 255, 0, 255))
        gh = bytearray(imgs[face_mat][0])
        struct.pack_into(">HH", gh, 0, 8, 8)
        new_imgs.append(G.encode_image(gimg, bytes(gh)))
        bh = bytearray(head[face_hdr:face_hdr + 0x18])
        bh[0xC] = len(new_imgs) - 1
        add(bytes(bh), fp[lowm], fn[lowm], np.full(ft[lowm].shape, 0.5))
        keep = keep & ~lowm
    add(face_hdr, fp[keep], fn[keep], ft[keep])
    wet = [m for _p, m in parts if m not in (face_mat, eye_mat) and
           abs(U.gc_triangles(head, m)[0].reshape(-1, 3)[:, 1].mean() - ey) < 15]
    # the skin's eyeballs and their wet layer stay (the event head has none: its eye sockets are closed pockets, the
    # event draws its eyes apart), set back so that the event's lids, closed (the blink, slot 9), lie 0.8 units in
    # front of each ball's front
    back = {1: 0.0, -1: 0.0}
    eye_pts = []
    if with_eyes and eyeq is not None and len(blink):
        closed = E.copy()
        for v, dv in blink.items():
            closed[v] = closed[v] + np.array(dv)
        closed = place(closed)
        for side in (1, -1):
            q = eyeq[eyeq[:, 0] * side > 0]
            c = mid(q)
            lidv = np.zeros(len(E), bool)
            lidv[np.unique(vi[tl == head_comp])] = True  # the head's own (not the lashes' nor loose ones)
            near = closed[lidv & (np.abs(closed[:, 0] - c[0]) < 4) & (np.abs(closed[:, 1] - c[1]) < 4) &
                          (closed[:, 2] > 40)]
            if len(near):
                back[side] = max(0.0, float(q[:, 2].max()) - (float(near[:, 2].max()) - 0.8))
        print("eyeballs set back by %.1f / %.1f units" % (back[1], back[-1]))
    for p, m in parts:
        if m == face_mat:
            continue
        if m in wet and not a.keep_wet:
            # (the RE head's dark lash shell around the eyes: weighted on the head and the in-play lid part, it stayed
            # while the event's lids moved, and at the game's resolution its strands read as dotted lines over and
            # under the eyes in every close-up, DevJunior 28.11.2026; the event's patch brings lids of its own)
            continue
        Pc, Nc, Tc = U.gc_triangles(head, m)
        if m == eye_mat or m in wet:
            Pc = Pc.copy()
            side = np.where(Pc.mean(1)[:, 0] >= 0, 1, -1)
            Pc[..., 2] -= np.where(side > 0, back[1], back[-1])[:, None]
            eye_pts.append(Pc.reshape(-1, 3))
        add(p, Pc, Nc, Tc)
    for tex, A, N, T in groups:
        hdr = bytearray(head[face_hdr:face_hdr + 0x18])
        hdr[0xC] = tex
        add(bytes(hdr), A, N, T)
    P, N, T = np.concatenate(Ps), np.concatenate(Ns), np.concatenate(Ts)
    model = HF.build_model(head, P, N, T, gl)
    eye_fixed, eye_centres = {}, {}
    if a.eye_joints and eye_mat is not None:
        # every eyeball position on its eye's part alone (0x21 the left, x > 0; 0x20 the right), and the balls'
        # centres for the joints below
        import skin_slim as SL
        Pm0 = G.positions(bytes(model))
        balls = set()
        for hp, tris in SL.part_lists(bytes(model)):
            if model[hp + 0xC] == eye_mat:
                balls.update(r[0] for t in tris for r in t)
        for side, bone in ((1, 0x21), (-1, 0x20)):
            idx = [v for v in balls if Pm0[v, 0] * side > 0]
            if len(idx) < 50:
                continue
            eye_centres[bone] = S._sphere(Pm0[idx])[0]
            eye_fixed.update({v: ((bone, 100.0),) for v in idx})
    # (the face's lids took the eye parts' weights from the old head's nearest positions, up to 70 %: DevJunior,
    # 28.11.2026, the disc's r100s03 turns the eye parts 13 to 29 degrees about x in every close-up, and those lids
    # went with the ball: the upper lid lifted off it and showed the dark socket, "a veces sí a veces no" as the
    # cutscene's gaze changed. Only the eyeballs follow the eye parts now)
    # the lids follow the gaze a little (DevJunior, 29.11.2026, v38: "se le salen los ojos casi casi": the cutscenes
    # turn the eyes 12 to 29 degrees down while the lids stayed, the whites showed all round): a face position up to
    # --lid-follow-reach units outside an eyeball, in front, takes --lid-follow of its eye part above the ball's
    # middle (the upper lid), a third of it below, fading out over the last 3 units. The joints sit at the balls'
    # centres, so a lid turned with the ball stays on it
    mix = {}
    if eye_fixed and a.lid_follow > 0:
        Pm0 = G.positions(bytes(model))
        for bone, c in eye_centres.items():
            side = 1 if bone == 0x21 else -1
            q = Pm0[[v for v, w_ in eye_fixed.items() if w_[0][0] == bone]]
            r = float(np.median(np.linalg.norm(q - c, axis=1)))
            dd = np.linalg.norm(Pm0 - c, axis=1) - r
            near = (np.abs(Pm0[:, 0] - c[0]) < 1.5 * r) & (np.abs(Pm0[:, 1] - c[1]) < 1.2 * r) & \
                   (Pm0[:, 2] > c[2]) & (Pm0[:, 0] * side > 0) & (dd > -0.5) & (dd < a.lid_follow_reach)
            for v in np.nonzero(near)[0]:
                if int(v) in eye_fixed:
                    continue
                f = a.lid_follow * (1.0 if Pm0[v, 1] >= c[1] else 1.0 / 3.0) * \
                    min(1.0, (a.lid_follow_reach - dd[v]) / 3.0)
                if f > 0.01:
                    mix[int(v)] = (bone, f)
        print("lids: %d positions follow the eyes' turn (up to %.0f %%)" % (len(mix), 100 * a.lid_follow))
    ne, step, bones = H.skin_weights(model, head, physics=0.0, fixed=eye_fixed,
                                     strip=(0x20, 0x21) if eye_fixed else (), mix=mix)
    # the cutscenes' shapes: the event's own on the patch (each patch position takes its event vertex's movement,
    # faded out over the margin), skin_shapes' carry for the rest of the face
    Pm = G.positions(bytes(model))
    skin_sides = S.lip_sides(Pm, None, ls["mouth"])
    if part_curve is not None and skin_sides is not None:
        lipbox = (np.abs(Pm[:, 0]) < 20) & (np.abs(Pm[:, 1] - ls["mouth"]) < 14) & (Pm[:, 2] > 30)
        skin_sides = np.where(lipbox, np.where(Pm[:, 1] >= part_curve(Pm[:, 0]), 1, 2), 0)
    if cut_lower and skin_sides is not None:
        key3 = lambda q: tuple(np.round(q, 3))
        cl = cKDTree(np.array(sorted(cut_lower)))
        dcl, _ = cl.query(Pm)
        skin_sides[dcl < 0.04] = 2
        cu = cKDTree(np.array(sorted(up_only)))
        dcu, _ = cu.query(Pm)
        skin_sides[(dcu < 0.04) & (dcl >= 0.04)] = 1
    carried, _ls2, _le2 = S.carry_shapes(Pm, E, shapes, eye_gain=a.eye_gain, skin_mouth=ls["mouth"], skin_tris=S.model_tris(bytes(model)),
                                         event_tris=S.model_tris(gc), skin_sides=skin_sides)
    pa = np.concatenate([q for q, _v, _w, _s in patch_src])
    pv = np.concatenate([v for _q, v, _w, _s in patch_src])
    pw = np.concatenate([w for _q, _v, w, _s in patch_src])
    ps = np.concatenate([sc for _q, _v, _w, sc in patch_src])
    d, j = cKDTree(pa).query(Pm)
    on_patch = np.where(d < 0.2)[0]
    for slot in range(len(carried)):
        if slot >= len(shapes):
            break
        sh = dict(carried[slot])
        ev = shapes[slot]
        for i in on_patch:
            k = j[i]
            own = np.array(ev.get(int(pv[k]), (0.0, 0.0, 0.0))) * ps[k]
            mix = own * (1 - pw[k]) + np.array(sh.get(int(i), (0.0, 0.0, 0.0))) * pw[k]
            if np.abs(mix).max() > 0.05:
                sh[int(i)] = tuple(mix)
            else:
                sh.pop(int(i), None)
        carried[slot] = sh
    # the skin's eyeballs and their wet layer never move with the face (the carry would pull them with the lids)
    balls = eye_pts
    if balls:
        db, _ = cKDTree(np.concatenate(balls)).query(Pm)
        still = set(np.where(db < 0.1)[0].tolist())
        carried = [{v: d for v, d in sh.items() if v not in still} for sh in carried]
    if not with_eyes and len(carried) > 9:
        own_blink, line = S.synth_blink(bytes(model), up=a.lid_reach, shell=a.lid_shell)  # (not the brows: 5 units above the rim)
        print(line)
        if own_blink:
            carried[9] = {v: dv for v, dv in own_blink.items() if max(abs(c) for c in dv) > 0.05}
            if a.lid_normals and eyeq is not None:
                model, turned = lid_normals(bytes(model), carried[9], eyeq, a.lid_normals)
                print("lid normals: %d turned toward the eyeballs' outside" % turned)
    if a.eye_guard and eyeq is not None:
        carried, line = eye_guard(Pm, carried, eyeq, a.eye_guard)
        print(line)
    table, counts = S.shape_table(carried, model[0x28])
    print("shapes: %d positions on the event's patch take its own; moved per slot %s" %
          (len(on_patch), "/".join(str(c) for c in counts)))
    ents[HEAD] = S.with_shapes(bytes(model), table)
    if a.drop_face_lashes and len(ents) > FACE and ents[FACE]:
        # (DevJunior, 28.11.2026, cutscene close-ups: dotted dark lines over and under one eye) the skin's lash cards
        # (entry 4) have no shapes: they stay where the old lids were while the new lids blink and move, and at the
        # game's resolution their strands read as dots. The head's own lashes (with its eyes) move with its lids
        blank = bytearray(ents[FACE])
        print("face lashes (entry 4): %d parts left empty" % G.empty_parts(blank, lambda m: True))
        ents[FACE] = bytes(blank)
    ents[HEAD_TPL] = G.build_tpl(new_imgs)
    if eye_centres:
        moved = eye_joints(ents, arc.types, eye_centres)
        print("eye joints 0x20/0x21 to the balls' centres (%s) in %d models" %
              (", ".join("%#x %.1f %.1f %.1f" % ((b,) + tuple(c)) for b, c in sorted(eye_centres.items())), moved))
    out = U.build_archive(arc, U.build_body(ents, arc.types))
    Path(a.out).write_bytes(out)
    print("transplant: face %d -> %d triangles (holes: eyes at x +-%.1f y %.1f, mouth at y %.1f); the event's patch %s; "
          "eyeballs (texture %s) and wet layers %s out; weights %d entries, bones %s; %s: %d bytes, data part %d" %
          (len(fp), int(keep.sum()), ex, ey, ls["mouth"],
           ["%d triangles (texture %d)" % (len(A_), t) for t, A_, _n, _t in groups], eye_mat, wet, ne, bones, a.out,
           len(out), U.Archive(out, ">").parts[0][1]))


if __name__ == "__main__":
    main()
