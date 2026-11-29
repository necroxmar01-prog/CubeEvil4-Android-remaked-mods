#!/usr/bin/env python3
"""A card hair from an FBX for a skin (wish of DevJunior, 10.11.2026: the Resident Evil Requiem Leon's hair, an FBX
exported with RE-Mesh-Editor, on Leon Black Coat):

    skin_hair_fbx.py SKIN.drs OUT.drs --fbx Leon.fbx --alpha Hair_ACOT.tga --albedo Hair_ALBS.tga
                     [--layers Hair00:0.35,Hair01:0.2,Hair02:1] [--colour R,G,B] [--preview DIR]

The skin's hair (archive entry 5, drawn with palette 3) is replaced by the FBX's hair meshes (named by their
material, "...__Hair00_Mat" and so on):

- Where: the FBX (metres, z up, facing -y) turned into the game's axes and put on the skin's head (entry 2) by a
  uniform scale and a shift: first by the eyeballs' centres (the FBX's "Eyeball_L/R" meshes onto the game's eye
  sockets), then fitted over the scalp (the FBX's face mesh above the eyes onto the head's, nearest points). What
  still lies inside the skull afterwards is lifted over it (skin_slim.cover, --cover GAP, in a narrow cone).
- How much: a card hair of a current game has tens of thousands of positions; per layer only the share given is
  kept, the outer cards first, in turns around the head (skin_slim.thin_cards' rule), so no side goes bald.
- Skinning: every position takes the weights of the skin's own hair (its nearest four positions, inverse squared
  distance, at most three bones; merged to the 255 entries s8 normals allow), so the hair keeps the game's hair
  physics if the skin's had it (skin_graft.py --hair-weights).
- Textures: the hair's colour and alpha textures (the ones its part draws with) anew: the alpha from the FBX
  texture's strand mask (--alpha, the red channel of an RE Engine "ACOT" texture, or --alpha-channel), 1024 x 512
  I8; the colour one colour (--colour, default the skin's old hair colour) shaded by the strands' brightness in
  --albedo (an RE Engine "ALBS": its colours are strand ids, only the brightness is used), 512 x 256 CMPR. Both
  with a full mipmap chain, the alpha's keeping the hair covered when it is seen small (coverage_mips, --thicken,
  --fill; DevJunior's device test of v28: without them only thin sheets of hair, the head showing through).
  The part's alpha compare reference --alpha-ref (default 64: clean strand tips). The head's scalp takes the
  hair's colour, darker (a thinned card hair has gaps).

Every other entry stays as it was. Skins, FBX files and textures never go into the repository; this tool only reads
and writes the paths given.
"""
import argparse
import collections
import struct
import sys
import zlib
from pathlib import Path

import numpy as np
from PIL import Image

# The largest player archive body the app reads (runtime/re4_runtime.h RE4_MOD_PLAYER_MAX: 6 MB in MEM1, 8 MB in the
# mods' place since 12.11.2026)
PLAYER_MAX = 0x800000

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_face as F  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_slim as S  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

HEAD, HEAD_TPL, HAIR = 2, 3, 5

# ---- a minimal binary FBX (7.x) reader -------------------------------------------------------------------------------

ARR = {b"f": "<f4", b"d": "<f8", b"l": "<i8", b"i": "<i4", b"b": "u1"}


class Node:
    def __init__(self, name, props, children):
        self.name, self.props, self.children = name, props, children

    def find(self, name):
        return [c for c in self.children if c.name == name]

    def first(self, name):
        r = self.find(name)
        return r[0] if r else None


def _prop(d, o):
    t = d[o:o + 1]
    o += 1
    fixed = {b"Y": ("<h", 2), b"I": ("<i", 4), b"F": ("<f", 4), b"D": ("<d", 8), b"L": ("<q", 8)}
    if t in fixed:
        f, n = fixed[t]
        return struct.unpack_from(f, d, o)[0], o + n
    if t == b"C":
        return d[o] != 0, o + 1
    if t in (b"S", b"R"):
        n = struct.unpack_from("<I", d, o)[0]
        v = d[o + 4:o + 4 + n]
        return (v.decode("utf8", "replace") if t == b"S" else v), o + 4 + n
    if t in ARR:
        n, enc, clen = struct.unpack_from("<III", d, o)
        raw = d[o + 12:o + 12 + clen]
        if enc:
            raw = zlib.decompress(raw)
        return np.frombuffer(raw, dtype=ARR[t], count=n), o + 12 + clen
    raise ValueError("FBX: property type %r at %d" % (t, o))


def _node(d, o, wide):
    if wide:
        end, n, _ = struct.unpack_from("<QQQ", d, o)
        o += 24
    else:
        end, n, _ = struct.unpack_from("<III", d, o)
        o += 12
    nl = d[o]
    o += 1
    if end == 0:
        return None, o
    name = d[o:o + nl].decode("ascii", "replace")
    o += nl
    props = []
    for _ in range(n):
        p, o = _prop(d, o)
        props.append(p)
    kids = []
    while o < end:
        c, o2 = _node(d, o, wide)
        o = o2
        if c is None:
            break
        kids.append(c)
    return Node(name, props, kids), end


def load_fbx(path):
    d = Path(path).read_bytes()
    if not d.startswith(b"Kaydara FBX Binary"):
        raise ValueError("%s: not a binary FBX (export it as binary)" % path)
    wide = struct.unpack_from("<I", d, 23)[0] >= 7500
    o, top = 27, []
    while o < len(d):
        n, o = _node(d, o, wide)
        if n is None:
            break
        top.append(n)
    return Node("root", [], top)


def meshes(root):
    """name (the material part of "Group_0_Sub_1__Hair01_Mat") -> (positions in the game's axes, triangles of
    (position, normal, uv) per corner, normals, uvs)."""
    out = {}
    for g in root.first("Objects").find("Geometry"):
        if len(g.props) < 3 or g.props[2] != "Mesh":
            continue
        name = g.props[1].split("\x00")[0].split("__")[-1]
        V = g.first("Vertices").props[0].reshape(-1, 3).astype(np.float64)
        pv = g.first("PolygonVertexIndex").props[0]
        corners = np.where(pv < 0, ~pv, pv)
        ends = np.nonzero(pv < 0)[0]
        tris, start = [], 0
        for e in ends:  # fans for polygons with more than three corners
            for k in range(start + 1, e):
                tris.append((start, k, k + 1))
            start = e + 1
        tris = np.array(tris, dtype=np.int64).reshape(-1, 3)

        def layer(kind, data, index):
            el = g.first(kind)
            vals = el.first(data).props[0]
            mapping = el.first("MappingInformationType").props[0]
            ref = el.first("ReferenceInformationType").props[0]
            idx = el.first(index).props[0] if ref == "IndexToDirect" else None
            if mapping == "ByPolygonVertex":
                return vals, (idx if idx is not None else np.arange(len(corners)))
            if mapping in ("ByVertice", "ByVertex"):
                return vals, (idx[corners] if idx is not None else corners)
            raise ValueError("%s: %s mapped %s" % (name, kind, mapping))

        Nv, nidx = layer("LayerElementNormal", "Normals", "NormalsIndex")
        UVv, tidx = layer("LayerElementUV", "UV", "UVIndex")
        N = Nv.reshape(-1, 3).astype(np.float64)
        T = UVv.reshape(-1, 2).astype(np.float64)
        # the game's axes: x, up = FBX z, forward = FBX -y; millimetres
        P = np.stack([V[:, 0], V[:, 2], -V[:, 1]], 1) * 1000.0
        N = np.stack([N[:, 0], N[:, 2], -N[:, 1]], 1)
        out[name] = (P, np.stack([corners[tris], nidx[tris], tidx[tris]], 2), N, T)
    return out


def re_dump(folder):
    """(Mods, 26.11.2026, RaspTea's "Classic Style Leon Hair" for the RE4 Remake, a .mesh without an FBX) every
    material of a dump of an RE Engine .mesh (port/android-decomp/tools/re_mesh_dump.cpp: NAME.P / .N / .T / .tri,
    metres, y up, +z ahead: the game's axes; v down) as meshes() gives an FBX's: name -> (positions in millimetres,
    triangles of (position, normal, uv) per corner, normals, uvs with v up)."""
    folder = Path(folder)
    out = {}
    for line in (folder / "index.txt").read_text().splitlines():
        name = line.split()[0]
        P = np.fromfile(folder / (name + ".P"), np.float32).reshape(-1, 3).astype(np.float64) * 1000.0
        N = np.fromfile(folder / (name + ".N"), np.float32).reshape(-1, 3).astype(np.float64)
        T = np.fromfile(folder / (name + ".T"), np.float32).reshape(-1, 2).astype(np.float64)
        T[:, 1] = 1.0 - T[:, 1]
        tri = np.fromfile(folder / (name + ".tri"), np.int32).reshape(-1, 3).astype(np.int64)
        key = name[:-4] + "_Mat" if name.lower().endswith("_mat") else name
        out[key] = (P, np.stack([tri, tri, tri], 2), N, T)
    return out


def alpha_from_albedo(albedo, out):
    """A strand mask for a hair whose ATOC is not at hand (RaspTea's hair ships only its ALBD, the ATOC is the
    game's): the RE Engine fills an ALBD's empty texels with one flat grey, so a texel is strand where the albedo
    varies around it (its 5 x 5 spread) or differs from that grey. Writes the mask (grey) to `out`."""
    from scipy.ndimage import uniform_filter
    a = np.asarray(Image.open(albedo).convert("L"), dtype=np.float64)
    bg = float(np.median(a))
    m = uniform_filter(a, 5)
    sd = np.sqrt(np.maximum(uniform_filter(a * a, 5) - m * m, 0))
    al = np.maximum(np.clip((sd - 1.0) / 3.0, 0, 1), np.clip((np.abs(a - bg) - 3.0) / 6.0, 0, 1))
    Image.fromarray((al * 255).astype(np.uint8)).save(out)
    return out


# ---- placing it on the skin's head -----------------------------------------------------------------------------------


# Leon's eye sockets in the game (the disc's head and the Remake mod's alike, port/tools/skin_face.py's profiles)
EYES = (np.array([28.0, 1722.0, 95.0]), np.array([-28.0, 1722.0, 95.0]))


def fringe_drop(P, drop, ref):
    """The hair's front brought down over the forehead (DevJunior, 28.11.2026: "su cabello a como lo trae lo hace ver
    frentón"): per position, `drop` units down and a third of that forward, times its share toward the front (from
    the hair's middle to its front) and toward the bottom (from the top to the lowest front strands); the crown and
    the back stay where they were."""
    zmid, zmax = float(np.median(ref[:, 2])), float(ref[:, 2].max())
    ytop = float(ref[:, 1].max())
    front = ref[ref[:, 2] > zmid + 0.6 * (zmax - zmid)]
    ylow = float(np.percentile(front[:, 1], 5)) if len(front) else ytop - 40.0
    fz = np.clip((P[:, 2] - zmid) / max(zmax - zmid, 1e-3), 0, 1) ** 1.5
    fy = np.clip((ytop - P[:, 1]) / max(ytop - ylow, 1e-3), 0, 1)
    w = fz * fy
    out = P.copy()
    out[:, 1] -= drop * w
    out[:, 2] += drop / 3.0 * w
    return out


def place(fbx, head):
    """(scale, shift) taking the FBX's head onto the skin's: the eyes first, then the scalp by nearest points."""
    from scipy.spatial import cKDTree
    H = G.positions(head)
    eyes = {k: v[0].mean(0) for k, v in fbx.items() if k.startswith("Eyeball_")}
    if len(eyes) == 2:
        fe = sorted(eyes.values(), key=lambda q: -q[0])
        se = EYES
        s = np.linalg.norm(se[0] - se[1]) / np.linalg.norm(fe[0] - fe[1])
        t = (se[0] + se[1]) / 2 - s * (fe[0] + fe[1]) / 2
        eye_y = (se[0][1] + se[1][1]) / 2
    else:
        s, t, eye_y = 1.0, np.zeros(3), 1722.0
    face = fbx.get("Face_Mat")
    if face is None:
        return s, t
    Fp = face[0]
    tree = cKDTree(H[H[:, 1] > eye_y + 5])
    for _ in range(30):
        Q = Fp * s + t
        src = Fp[Q[:, 1] > eye_y + 5]
        if len(src) < 50:
            break
        _, j = tree.query(src * s + t)
        dst = tree.data[j]
        sm, dm = src.mean(0), dst.mean(0)
        s = float(((src - sm) * (dst - dm)).sum() / ((src - sm) ** 2).sum())
        t = dm - s * sm
    return s, t


# ---- thinning --------------------------------------------------------------------------------------------------------


def pieces(P, tris):
    """Per triangle its card (connected by positions)."""
    parent = np.arange(len(P))

    def find(x):
        while parent[x] != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x

    for t in tris[:, :, 0]:
        a = find(t[0])
        for q in t[1:]:
            b = find(q)
            if b != a:
                parent[b] = a
    root = np.array([find(i) for i in range(len(P))])
    return root[tris[:, 0, 0]], root


def thin(P, tris, keep, centre=(0.0, 1720.0, 0.0)):
    """The triangles of the share `keep` of the cards, the outer ones first in each cell of the head (30 degrees
    around, 40 high), as skin_slim.thin_cards."""
    if keep >= 1.0:
        return tris, None
    tri_piece, root = pieces(P, tris)
    c = np.array(centre)
    cells = collections.defaultdict(list)
    for r in np.unique(root):
        idx = np.nonzero(root == r)[0]
        q = P[idx].mean(0) - c
        dist = np.linalg.norm(P[idx] - c, axis=1).max()
        cells[(int((np.degrees(np.arctan2(q[0], q[2])) + 180) // 30), int(q[1] // 40))].append((dist, r))
    kept = set()
    for cell in cells.values():
        cell.sort(reverse=True)
        kept.update(r for _, r in cell[:max(1, int(round(len(cell) * keep)))])
    return tris[np.isin(tri_piece, list(kept))], (len(cells), len(np.unique(root)), len(kept))


# ---- the model -------------------------------------------------------------------------------------------------------


def build_hair(template, P, N, T, tris, colour=0):
    """A GameCube model with the template's header, bones, colours, weights, blend and flip tables and its first
    part's header, and these positions (game units), normals (unit), texture coordinates (FBX, v up) and triangles
    (three (position, normal, uv) corners each), one part, as triangle lists. Positions and normals take weight
    entry 0 (skin_graft.transfer_weights sets them)."""
    sec = S.sections(template)
    flags = struct.unpack_from(">I", template, 0x20)[0]
    if not flags & 0x20000000:
        raise ValueError("the skin's hair has s16 normals (more than 255 weights): not handled")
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

    used_p = np.unique(tris[:, :, 0])
    used_n = np.unique(tris[:, :, 1])
    used_t = np.unique(tris[:, :, 2])
    lim = 32767.0 / ps
    if np.abs(P[used_p]).max() > lim:
        raise ValueError("the hair reaches beyond the template's coordinate range (%.0f)" % lim)
    Pq, pref = unique([tuple(int(round(c * ps)) for c in P[i]) for i in used_p])
    Nn = N[used_n] / (np.linalg.norm(N[used_n], axis=1, keepdims=True) + 1e-12)
    Nq, nref = unique([tuple(int(max(-128, min(127, round(c * 64)))) for c in n) for n in Nn])
    uv_scale, lo, hi = (256.0, -32768, 32767) if has_clr else (32768.0, 0, 65535)
    Tq, tref = unique([(int(max(lo, min(hi, round(u * uv_scale)))), int(max(lo, min(hi, round((1.0 - v) * uv_scale)))))
                       for u, v in T[used_t]])
    if len(Pq) > 0xFFFF or len(Nq) > 0xFFFF or len(Tq) > 0xFFFF:
        raise ValueError("more than 65535 positions, normals or texture coordinates: keep fewer cards (--layers)")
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
    stream = bytearray()
    corners = [(pmap[a], nmap[b], tmap[c]) for t in tris for a, b, c in t]
    step = 0xFFFF // 3 * 3
    for c0 in range(0, len(corners), step):
        chunk = corners[c0:c0 + step]
        stream += struct.pack(">BH", 0x90, len(chunk))
        for pi, ni, ti in chunk:
            stream += struct.pack(">4H", pi, ni, colour, ti) if has_clr else struct.pack(">3H", pi, ni, ti)
    stream += bytes(U.align(len(stream)) - len(stream))
    p0 = list(G.parts(template))[0]
    put("parts", template[p0:p0 + 0x18] + struct.pack(">II", len(stream), len(tris)) + stream)
    for name in ("blend", "flip"):
        if name in sec:
            o, n = sec[name]
            put(name, template[o:o + n], 4)
    out.extend(bytes(U.align(len(out)) - len(out)))
    out[0:0x60] = template[0:0x60]
    for name, off in (("head", 0), ("clr", 0xC), ("tex", 0x10), ("wgt", 0x14), ("parts", 0x1C), ("vtx", 0x30),
                      ("nrm", 0x34)):
        struct.pack_into(">I", out, off, where.get(name, 0))
    struct.pack_into(">I", out, 0x2C, 0)  # no shapes
    struct.pack_into(">H", out, 0x1A, 1)  # one part
    if "blend" in where:
        struct.pack_into(">II", out, 0x40, where["blend"], where["flip"])
    struct.pack_into(">HH", out, 0x38, len(Pq), len(Nq))
    return out


def skin_weights(blob, ref, k=4, cap=0xFF, physics=1.0, fixed=None, strip=(), mix=None):
    """`blob` (bytearray, the new hair) skinned as `ref` (the skin's old hair), as skin_graft.transfer_weights but
    merged to `cap` entries (uhd_skin_convert.merge_weights: coarser steps until they fit). `physics` scales the
    shares of the hair's swinging bones (65..85, pl_cloth.cpp leonHair): 0 = the hair moves with the head alone
    (DevJunior, 11.11.2026, device test: "the bald head still shows": a card close to the skull, swung by its
    chain, sinks into it; the renders show the rest pose). `fixed` ({position: ((bone, percent), ...)}) sets those
    positions' weights outright; the bones in `strip` are taken out of every other position's (the rest renormalised,
    the main bone where nothing is left); `mix` ({position: (bone, share)}) gives that bone the share of the position,
    its two largest others the rest. Returns (entries, step, bones)."""
    from scipy.spatial import cKDTree
    P, Q = G.positions(blob), G.positions(ref)
    rw = G.model_weights(ref)
    vo = struct.unpack_from(">I", ref, 0x30)[0]
    qw = [rw[struct.unpack_from(">H", ref, vo + i * 8 + 6)[0]] for i in range(len(Q))]
    d, j = cKDTree(Q).query(P, k=min(k, len(Q)))
    d, j = d.reshape(len(P), -1), j.reshape(len(P), -1)
    swing = lambda b: 64 < b <= 85
    still = collections.Counter(b for w in qw for b, r in w if not swing(b))
    main = still.most_common(1)[0][0] if still else 4
    per = []
    for dd, jj in zip(d, j):
        acc = {}
        for dist, q in zip(dd, jj):
            f = 1.0 / (dist * dist + 1.0)
            for b, r in qw[q]:
                acc[b] = acc.get(b, 0.0) + f * r * (physics if swing(b) else 1.0)
        acc = {b: v for b, v in acc.items() if v > 1e-9 and b not in strip} or {main: 1.0}
        top = sorted(acc.items(), key=lambda x: -x[1])[:3]
        total = sum(v for _, v in top)
        per.append(tuple((b, 100.0 * v / total) for b, v in top))
    for i, (b, f) in (mix or {}).items():
        rest = [(bb, v) for bb, v in per[i] if bb != b][:2]
        tot = sum(v for _, v in rest) or 1.0
        per[i] = tuple([(b, 100.0 * f)] + [(bb, 100.0 * (1.0 - f) * v / tot) for bb, v in rest])
    for i, w in (fixed or {}).items():
        per[i] = tuple(w)
    return write_weights(blob, per, cap)


def write_weights(blob, per, cap=0xFF):
    """Per position of `blob` (bytearray) its weights ((bone, percent), at most three) merged to `cap` entries
    (uhd_skin_convert.merge_weights), set on the positions and on the normals each draws with (the first position a
    normal is drawn with gives it), the table appended. Returns (entries, step, bones)."""
    entries, remap, step = U.merge_weights(per, cap)
    P = G.positions(blob)
    flags = struct.unpack_from(">I", blob, 0x20)[0]
    vo, no = struct.unpack_from(">I", blob, 0x30)[0], struct.unpack_from(">I", blob, 0x34)[0]
    for i in range(len(P)):
        struct.pack_into(">H", blob, vo + i * 8 + 6, remap[i])
    rec = 4 if flags & 0x80000000 else 3
    done = set()
    for p in G.parts(blob):
        size = struct.unpack_from(">I", blob, p + 0x18)[0]
        s, e = p + 0x20, p + 0x20 + size
        while s < e and blob[s] != 0:
            cnt = struct.unpack_from(">H", blob, s + 1)[0]
            for c in range(cnt):
                pi, ni = struct.unpack_from(">HH", blob, s + 3 + c * rec * 2)
                if ni not in done:
                    done.add(ni)
                    blob[no + ni * 4 + 3] = remap[pi]
            s += 3 + cnt * rec * 2
    wb = bytearray()
    for e in entries:
        ids = [b for b, _ in e] + [0] * (3 - len(e))
        rates = [r for _, r in e] + [0] * (3 - len(e))
        wb += struct.pack(">4B4B", ids[0], ids[1], ids[2], len(e), rates[0], rates[1], rates[2], 0)
    blob.extend(bytes(U.align(len(blob)) - len(blob)))
    struct.pack_into(">I", blob, 0x14, len(blob))
    blob[0x18] = len(entries)
    struct.pack_into(">H", blob, 0x2A, len(entries))
    blob.extend(wb)
    blob.extend(bytes(U.align(len(blob)) - len(blob)))
    split_shared_normals(blob)
    return len(entries), step, sorted({b for e in entries for b, _ in e})


def split_shared_normals(blob):
    """A normal drawn with positions of different weight entries gets a copy per entry (in place; DevJunior,
    12.11.2026, device test of the RE9 head: dark dots across the forehead and cheeks, the eyes a mosaic when they
    move). The game skins a normal with the weight entry in its own fourth byte (the first position it is drawn with,
    write_weights); the s8 normals are deduplicated by direction over the whole model, so a face normal could carry
    an eye's or the jaw's entry and turned the wrong way when that bone moved. The copies go behind the normal array,
    the sections after it move by a multiple of 32 and the header's offsets with them; positions, shapes and weights
    stay; a normal whose own entry is not its first position's takes that one. Returns the number of normals
    copied or mended."""
    flags = struct.unpack_from(">I", blob, 0x20)[0]
    if not flags & 0x20000000:
        return 0  # s16 normals (8 bytes): not written by these tools
    vo, no = struct.unpack_from(">II", blob, 0x30)
    nv, nn = struct.unpack_from(">HH", blob, 0x38)
    rec = 4 if flags & 0x80000000 else 3
    pw = [struct.unpack_from(">H", blob, vo + i * 8 + 6)[0] for i in range(nv)]
    owner = {}
    extra = {}
    corners = []  # (byte offset of the corner's normal index, new index)
    for p in G.parts(blob):
        size = struct.unpack_from(">I", blob, p + 0x18)[0]
        s, e = p + 0x20, p + 0x20 + size
        while s < e and blob[s] != 0:
            cnt = struct.unpack_from(">H", blob, s + 1)[0]
            for c in range(cnt):
                at = s + 3 + c * rec * 2
                pi, ni = struct.unpack_from(">HH", blob, at)
                w = pw[pi] if pi < nv else 0
                o = owner.setdefault(ni, w)
                if o != w:
                    key = (ni, w)
                    if key not in extra:
                        extra[key] = nn + len(extra)
                    corners.append((at + 2, extra[key]))
            s += 3 + cnt * rec * 2
    mended = 0
    for ni, w in owner.items():
        if ni < nn and w <= 0xFF and blob[no + ni * 4 + 3] != w:
            blob[no + ni * 4 + 3] = w  # its first position's entry (a converted model's could differ)
            mended += 1
    if not extra:
        return mended
    if nn + len(extra) > 0xFFFF or max(w for _, w in extra) > 0xFF:
        raise ValueError("too many normals after splitting them by weight")
    end = no + nn * 4
    fields = [o for o in (0x00, 0x0C, 0x10, 0x14, 0x1C, 0x2C, 0x30, 0x34) if struct.unpack_from(">I", blob, o)[0]]
    if struct.unpack_from(">I", blob, 0x3C)[0] == 0x20030818:
        fields += [o for o in (0x40, 0x44) if struct.unpack_from(">I", blob, o)[0]]
    after = [struct.unpack_from(">I", blob, o)[0] for o in fields]
    nxt = min([x for x in after if x >= end] + [len(blob)])
    new_next = U.align(end + 4 * len(extra))
    shift = max(0, new_next - nxt)
    blob[nxt:nxt] = bytes(shift)
    for (ni, w), k in extra.items():
        blob[no + k * 4:no + k * 4 + 4] = blob[no + ni * 4:no + ni * 4 + 3] + bytes([w])
    for at, k in corners:
        struct.pack_into(">H", blob, at + (shift if at >= nxt else 0), k)
    for o, x in zip(fields, after):
        if x >= nxt:
            struct.pack_into(">I", blob, o, x + shift)
    struct.pack_into(">H", blob, 0x3A, nn + len(extra))
    return len(extra) + mended


# ---- textures --------------------------------------------------------------------------------------------------------


def hair_colour(imgs, mc, ma):
    """The skin's old hair colour: its colour texture's mean where its alpha mask is opaque."""
    dec = lambda k: np.asarray(U.decode_gx(*struct.unpack_from(">HHI", imgs[k][0]), imgs[k][1]).convert("RGBA"),
                               dtype=np.float64)
    col, msk = dec(mc), dec(ma)
    if msk.shape[:2] != col.shape[:2]:
        msk = np.asarray(Image.fromarray(msk.astype(np.uint8)).resize(col.shape[1::-1]), dtype=np.float64)
    w = msk[..., 0] / 255.0
    w = np.where(w > 0.5, 1.0, 0.0) if (w > 0.5).sum() > 100 else np.ones_like(w)
    return tuple(int(round((col[..., c] * w).sum() / w.sum())) for c in range(3))


def mip_sizes(w, h):
    """The sizes of a full GX mipmap chain from w x h down to 1 x 1."""
    out = [(w, h)]
    while out[-1] != (1, 1):
        w, h = max(1, w // 2), max(1, h // 2)
        out.append((w, h))
    return out


def coverage_mips(base, ref, fill=0.5):
    """An alpha mask's mipmap chain that keeps the hair covered as it is seen smaller (DevJunior, 10.11.2026, device
    test of the RE9 hair: "only thin sheets of hair, his whole head shows"): averaged alone, single strands fade to a
    grey under the alpha compare reference and the cards vanish; without mipmaps the few texels a pixel picks are
    mostly gaps. Each level is the coverage averaged over boxes and scaled so that as many texels pass `ref` as at
    the base, plus `fill` of the rest the further down (a card hair seen small stands for many layers).
    `base`: floats 0..1. Returns float levels."""
    f0 = float((base * 255 >= ref).mean())
    out = [base]
    for k, (w, h) in enumerate(mip_sizes(base.shape[1], base.shape[0])[1:], 1):
        avg = np.asarray(Image.fromarray(out[0].astype(np.float32), "F").resize((w, h), Image.BOX), dtype=np.float64)
        target = min(0.97, f0 + (1 - f0) * fill * (1 - 0.5 ** k))
        lo, hi = 0.5, 64.0
        for _ in range(30):
            g = (lo * hi) ** 0.5
            if (np.clip(avg * g, 0, 1) * 255 >= ref).mean() < target:
                lo = g
            else:
                hi = g
        out.append(np.clip(avg * hi, 0, 1))
    return out


def encode_levels(levels, fmt, hdr, encode):
    """A TPL image (header, data) from mipmap levels (PIL images, base first): each level padded to whole tiles,
    the header's size, format, trilinear filtering and LOD range set (texture.cpp / trans.cpp take a mipmapped
    texture where minLOD differs from maxLOD)."""
    data = bytearray()
    tw, th = G.GX_TILE[fmt]
    for im in levels:
        w, h = im.size
        pw, ph = -(-w // tw) * tw, -(-h // th) * th
        if (pw, ph) != (w, h):
            pad = Image.new(im.mode, (pw, ph))
            pad.paste(im, (0, 0))
            for x in range(w, pw):  # repeat the edge (no seams when filtered)
                pad.paste(im.crop((w - 1, 0, w, h)), (x, 0))
            for y in range(h, ph):
                pad.paste(pad.crop((0, h - 1, pw, h)), (0, y))
            im = pad
        data += encode(im)
    hdr = bytearray(hdr)
    w, h = levels[0].size
    struct.pack_into(">HHI", hdr, 0, h, w, fmt)
    struct.pack_into(">II", hdr, 0x14, 5 if len(levels) > 1 else 1, 1)  # LIN_MIP_LIN, linear
    hdr[0x21], hdr[0x22] = 0, len(levels) - 1
    return bytes(hdr), bytes(data)


def _px(im):
    raw = im.convert("RGBA").tobytes()
    return [tuple(raw[k:k + 4]) for k in range(0, len(raw), 4)], im.size[0], im.size[1]


def enc_i8(im):
    px, w, h = _px(Image.merge("RGBA", (im, im, im, im)))
    return U.enc_i8(px, w, h)


def enc_i4(im):
    """GX I4 (8 x 8 tiles, two texels a byte, the first in the high nibble) from the brightness (or the alpha of an
    image with one, as enc_i8): half the bytes of I8, 16 steps (DevJunior, 12.11.2026: "more quality for the hair":
    an alpha twice as wide and high in the room of 1.5 times the old one)."""
    a = np.asarray(im.convert("RGBA"), dtype=np.float64)
    v = a[..., 3] if (a[..., 3] < 255).any() else a[..., 0] * 0.3 + a[..., 1] * 0.6 + a[..., 2] * 0.1
    q = np.clip(np.rint(v / 17.0), 0, 15).astype(np.uint8)
    h, w = q.shape
    t = q.reshape(h // 8, 8, w // 8, 8).transpose(0, 2, 1, 3).reshape(-1, 2)
    return bytes((t[:, 0] << 4 | t[:, 1]).astype(np.uint8))


def enc_cmpr(im):
    return U.enc_cmpr(*_px(im))


def textures(albedo, alpha, channel, colour, ref, alpha_size=(1024, 512), colour_size=(512, 256), thicken=0.5,
             straighten=0.0,
             fill=0.5, solid=0.0, harden=1.0, contrast=1.0):
    """(colour levels RGBA, alpha levels L), each a full mipmap chain. The alpha: the strand mask (`channel` of
    `alpha`) at `alpha_size`, its strands `thicken`ed (a share of the mask spread one texel: the few cards of a
    GameCube hair stand for many layers), then coverage_mips. The colour: one `colour`, shaded by the brightness of
    `albedo` on the strands, plain around them (no dark fringes when filtered)."""
    from PIL import ImageFilter
    a_img = Image.open(alpha).convert("RGBA").split()["RGBA".index(channel)]
    m0 = a_img.resize(alpha_size, Image.LANCZOS)
    base = np.asarray(m0, dtype=np.float64) / 255.0
    if straighten > 0:
        # the strands combed straight (DevJunior, 13.11.2026, device test of v14: "the hair looks curly"): the RE9
        # strands wave across their cards (which run top to bottom); averaged along the card over `straighten` of
        # its height the waves become straight streaks, brought back to the strands' strength
        from scipy.ndimage import uniform_filter1d
        n = max(1, int(round(straighten * alpha_size[1])))
        sm = uniform_filter1d(base, size=n, axis=0, mode="nearest")
        top = np.percentile(sm[sm > 0.05], 90) if (sm > 0.05).sum() > 100 else 1.0
        base = np.clip(sm / max(top, 1e-3), 0.0, 1.0)
        m0 = Image.fromarray((base * 255 + 0.5).astype(np.uint8), "L")
    if thicken > 0:
        grown = np.asarray(m0.filter(ImageFilter.MaxFilter(3)), dtype=np.float64) / 255.0
        base = np.maximum(base, grown * thicken)
    if solid > 0:
        # the strands' surroundings filled (DevJunior, 11.11.2026, device test of v29: "the hair is still see-through,
        # his scalp shows"): the RE engine lays hundreds of such cards over each other, the few kept here show the
        # background between their strands where the screen is large enough for the full-size texture (the
        # emulator's 3x resolution). Where the mask blurred over 3 texels is dense, the card is solid by `solid`.
        dens = np.asarray(m0.filter(ImageFilter.GaussianBlur(3)), dtype=np.float64) / 255.0
        base = np.maximum(base, np.clip(dens * 3.0, 0, 1) * solid)
    levels = coverage_mips(base, ref, fill)
    if harden > 1:
        # the game blends a hair part by its alpha (trans.cpp bl[0]: source alpha, after the alpha compare): a texel
        # just over `ref` shows the scalp through it. Over `ref`, alpha rises `harden` times as fast to opaque.
        r = ref / 255.0
        levels = [np.where(lv >= r, np.minimum(1.0, r + (lv - r) * harden), lv) for lv in levels]
    alpha_levels = [Image.fromarray((lv * 255 + 0.5).astype(np.uint8), "L") for lv in levels]
    c = np.array(colour, dtype=np.float64)
    if albedo:
        lum = np.asarray(Image.open(albedo).convert("L").resize(colour_size, Image.LANCZOS), dtype=np.float64)
        m = np.asarray(a_img.resize(colour_size, Image.LANCZOS), dtype=np.float64) / 255.0
        mid = np.median(lum[m > 0.5]) if (m > 0.5).sum() > 100 else lum.mean()
        shade = np.clip(lum / max(mid, 1.0), 0.65, 1.35)
        if contrast != 1.0:
            # softer strands, and the filled surroundings (solid) take the strands' shading blurred instead of the
            # plain colour (DevJunior, 11.11.2026: "the texture looks odd": flat patches between sharp strands)
            from scipy.ndimage import gaussian_filter
            shade = 1.0 + (shade - 1.0) * contrast
            sm = gaussian_filter(shade * m, 4.0)
            mm = gaussian_filter(m, 4.0)
            around = np.where(mm > 0.02, sm / np.maximum(mm, 0.02), 1.0)
            shade = shade * m + around * (1 - m)
        else:
            shade = shade * m + 1.0 * (1 - m)
    else:
        shade = np.ones(colour_size[::-1])
    rgb = np.clip(c[None, None, :] * shade[..., None], 0, 255).astype(np.uint8)
    col = Image.fromarray(np.dstack([rgb, np.full(rgb.shape[:2], 255, np.uint8)]), "RGBA")
    colour_levels = [col] + [col.resize(sz, Image.BOX) for sz in mip_sizes(*col.size)[1:]]
    return colour_levels, alpha_levels


def scalp(imgs, head, face, colour, depth=0.6, dark=40.0, hair=None, reach=0.0, brow=1770.0, hairline=None,
          rules=True, nape=None):
    """The head's scalp in the hair's colour (darker by `depth`): a card hair has gaps, and a head made for a hair
    of its own (the Remake mod's) is painted near black there. The head's colour textures' texels that lie above
    y 1700 on the model (at the back, z < -20, above 1630: the nape), not on the brow (in front, z > 60, below
    y 1765), and are dark (brightness under `dark`, faded in over 20); and, whatever their brightness, the ones
    under the hair: above y 1800, and above 1700 behind z 30 (not the ears). With `hair` (its positions) and `reach`
    also every texel above y `brow` with a hair position within `reach` of it, faded out over the last third
    (DevJunior, 11.11.2026, device test: "the bald head still shows": the brow and temples under the fringe).
    With `hairline` (a height): everything above a hairline at that height over the brow's middle, 0.3 lower per unit
    to the side (the temples), faded in over 8 units: no skin above it shows between the cards.
    With `nape` (a height): the back of the neck behind the ears painted from there up as a short fade haircut,
    faded in over 45 units (DevJunior, 26.11.2026, device picture while aiming: the bright skin between the collar
    and the hair at the nape reads as a hole when the head bends forward).
    rules=False: only `hair`, `hairline` and `nape`, not the fixed regions above (they fit the disc's head and the Remake
    mod's; a face with its own hairline painted, as an RE Engine face's albedo, keeps it, skin_head_fbx.py).
    Returns (texture, texels changed) pairs."""
    out = []
    for p in G.parts(head):
        mc = head[p + 0xC]
        if mc in [m for m, _ in out] or mc == 0xFF:
            continue
        h, w, f = struct.unpack_from(">HHI", imgs[mc][0])
        if f != 0xE or max(w, h) < 256:
            continue
        pos = F.uv_positions([head] + ([face] if face else []), mc, w, h)
        img = np.asarray(U.decode_gx(h, w, f, imgs[mc][1]).convert("RGBA"), dtype=np.float64)
        lum = img[..., 0] * 0.3 + img[..., 1] * 0.59 + img[..., 2] * 0.11
        y, z = pos[..., 1], pos[..., 2]
        x = pos[..., 0]
        with np.errstate(invalid="ignore"):
            where = ((y > 1700) | ((z < -20) & (y > 1630))) & ~((z > 60) & (y < 1765))
            # under the hair whatever its brightness: the crown and the back and sides of the skull (not the ears)
            under = ((y > 1800) | ((y > 1700) & (z < 30))) & ~((np.abs(x) > 62) & (y < 1745) & (z > -35))
        wgt = np.where(where, np.clip((dark + 20.0 - lum) / 20.0, 0, 1), 0.0)
        wgt = np.where(under, 1.0, wgt)
        if not rules:
            wgt = np.zeros_like(wgt)
        d = None
        if hair is not None:
            from scipy.spatial import cKDTree
            ok = np.isfinite(y) & (y > brow)
            d = np.full(y.shape, np.inf)
            if ok.any():
                d[ok] = cKDTree(hair).query(pos[ok], k=1)[0]
        if hair is not None and reach > 0:
            near = np.clip((reach - d) / (reach / 3.0), 0, 1)
            wgt = np.maximum(wgt, near)
        if hairline is not None:
            with np.errstate(invalid="ignore"):
                line = hairline - 0.3 * np.abs(x)
                top = np.where(np.isfinite(y), np.clip((y - line) / 8.0, 0, 1), 0.0)
                top = np.where((np.abs(x) > 62) & (y < 1745) & (z > -35), 0.0, top)  # not the ears
                if d is not None:
                    # (DevJunior, 27.11.2026: "the painted bald part shows" where the fringe parts) on the forehead only
                    # under hair: no hair within 14 units, no paint (faded over 8)
                    top = np.where(z > 25, top * np.clip((14.0 - d) / 8.0, 0, 1), top)
            wgt = np.maximum(wgt, top)
        if nape is not None:
            with np.errstate(invalid="ignore"):
                back = np.clip((-15.0 - z) / 20.0, 0, 1)  # behind the ears, faded in towards the back
                fade = np.where(np.isfinite(y), np.clip((y - nape) / 45.0, 0, 1) * back, 0.0)
            wgt = np.maximum(wgt, 0.9 * fade)
        if d is not None:
            # (DevJunior, 27.11.2026, device pictures: "the painted bald part shows") the RE Engine face's albedo has
            # its own hairline painted (dark hair roots); where this hair does not cover the forehead (no position
            # within 9 units: the fringe's parting), those roots read as a bald patch painted on: back to the
            # forehead's skin there
            with np.errstate(invalid="ignore"):
                band = np.isfinite(y) & (y > 1735) & (y < 1765) & (z > 40)
                if band.sum() > 100:
                    skin = np.median(img[band][:, :3], axis=0)
                    slum = float(skin @ np.array([0.3, 0.59, 0.11]))
                    # uncovered: no hair position over the texel, outwards from the skull's middle (within 2.5 units
                    # of that line, 0.5..14 units out)
                    # (27.11.2026, second round: "it still has spots on the forehead": the scalp paint itself showed at the
                    # temples beside the fringe) every texel of the forehead and the temples, dark or not
                    cand = np.isfinite(y) & (y > 1745) & (z > 15)
                    cov = np.zeros(y.shape)
                    if cand.any():
                        Q = pos[cand]
                        out_ = Q - np.array([0.0, 1715.0, -10.0])
                        out_ /= np.linalg.norm(out_, axis=1, keepdims=True)
                        tree = cKDTree(hair)
                        got = np.zeros(len(Q))
                        for i, nb in enumerate(tree.query_ball_point(Q, 14.0)):
                            if not nb:
                                continue
                            v = hair[nb] - Q[i]
                            along = v @ out_[i]
                            side = np.linalg.norm(v - along[:, None] * out_[i], axis=1)
                            got[i] = float(((along > 0.5) & (side < 3.0)).any())
                        cov[cand] = got
                    # the painted roots below the top of the forehead go whatever covers them: seen from the front the
                    # temples show beside the fringe even where hair lies over them sideways
                    low = np.clip((1815.0 - 0.25 * np.abs(x) - y) / 10.0, 0, 1)
                    k = np.where(cand, np.maximum(1.0 - cov, low) * np.clip((slum - 8.0 - lum) / 20.0, 0, 1), 0.0)
                    from scipy.ndimage import gaussian_filter
                    k = np.where(np.isfinite(y), np.minimum(gaussian_filter(k, 1.5), 1.0), 0.0)
                    covs = np.where(cand, gaussian_filter(cov, 2.0), 1.0)
                    wgt = np.where(cand, wgt * np.clip(covs * 1.5, 0, 1) * (1.0 - low), wgt)  # no scalp paint there
                    img[..., :3] = img[..., :3] * (1 - k[..., None]) + skin[None, None, :] * k[..., None]
                    wgt = np.where(k > 0, wgt * (1 - k), wgt)
                    print("scalp: %d forehead texels of painted hair roots without hair over them back to skin"
                          % int((k > 0.5).sum()))
        if (wgt > 0.5).sum() < 50:
            continue
        # the texels outside every triangle next to painted ones too: filtering and the mipmaps blend them in at
        # the UV seams (DevJunior, 26.11.2026: skin specks between the cards on the hybrid head's crown)
        from scipy.ndimage import maximum_filter
        wgt = np.where(np.isfinite(y), wgt, maximum_filter(wgt, 7))
        rng = np.random.default_rng(5)
        streak = 0.85 + 0.3 * np.repeat(rng.random((1, w)), h, 0)  # a faint vertical grain
        tgt = np.array(colour, dtype=np.float64)[None, None, :] * depth * streak[..., None]
        img[..., :3] = img[..., :3] * (1 - wgt[..., None]) + tgt * wgt[..., None]
        imgs[mc] = G.encode_image(Image.fromarray(np.clip(img, 0, 255).astype(np.uint8), "RGBA"), imgs[mc][0])
        out.append((mc, int((wgt > 0.5).sum())))
    return out


# ---- main ------------------------------------------------------------------------------------------------------------


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--fbx", help="the hair as an FBX (with the head's Face_Mat and Eyeball_L/R for placing it)")
    ap.add_argument("--re-mesh", metavar="DIR", help="instead of --fbx: the hair as a dump of an RE Engine .mesh "
                    "(port/android-decomp/tools/re_mesh_dump.cpp), placed by --re-head")
    ap.add_argument("--place-on", metavar="SKIN.drs", help="place the hair by this skin's head (the one the new head "
                    "was placed on: skin_head_fbx.py's input), not the skin's own (its crown is pulled under the hair)")
    ap.add_argument("--template", metavar="SKIN.drs", help="build the hair on this skin's hair model (s8 normals: "
                    "at most 255 weights), with the skin's own hair textures")
    ap.add_argument("--re-head", metavar="DIR", help="with --re-mesh: the dump of the head the hair was made for")
    ap.add_argument("--alpha", required=True, help="(\"auto\": made from --albedo, alpha_from_albedo) ""the hair's strand mask texture (e.g. ..._Hair_ACOT.tga)")
    ap.add_argument("--albedo-contrast", type=float, default=1.0, metavar="K",
                    help="the albedo's brightness spread K times about its middle grey first (an ALBD meant for the "
                    "RE Engine's tinting has its strands within a few levels of the grey)")
    ap.add_argument("--alpha-channel", default="R", choices=list("RGBA"))
    ap.add_argument("--albedo", help="the hair's albedo (its brightness shades the colour)")
    ap.add_argument("--layers", default="Hair00:0.35,Hair01:0.2,Hair02:1",
                    help="FBX hair meshes (material names without _Mat) and the share of their cards to keep")
    ap.add_argument("--colour", help="R,G,B of the hair (default: the skin's old hair colour)")
    ap.add_argument("--alpha-ref", type=int, default=64)
    ap.add_argument("--alpha-size", default="1024x512",
                    help="the alpha texture's size (WxH, default 1024x512; at most 1024 each: GX's limit)")
    ap.add_argument("--alpha-format", default="I8", choices=("I8", "I4"),
                    help="I4: half the bytes of I8 (16 steps), for a larger --alpha-size")
    ap.add_argument("--colour-size", default="512x256", help="the colour texture's size (WxH, default 512x256)")
    ap.add_argument("--ramp", help="SHADOW:MIDDLE:HIGHLIGHT (R,G,B each): the colour texture through this ramp "
                    "with --streaks, as skin_head_fbx.py --hair-ramp, instead of --colour")
    ap.add_argument("--streaks", type=float, default=0.3, help="lighter streaks with --ramp (default 0.3)")
    ap.add_argument("--colour-image", metavar="PNG",
                    help="the colour texture from another skin's hair texture (strands top to bottom): the rows "
                         "--colour-rows of it, stretched along the strands, tiled across, shaded a little by --albedo")
    ap.add_argument("--colour-rows", default="0.45:0.85", metavar="LO:HI",
                    help="with --colour-image: the share of its rows to take (its lit middle, not roots nor tips)")
    ap.add_argument("--strand-detail", type=float, default=0.0,
                    help="with --ramp: single strands, clumps and an ash/warm tint in the colour texture (e.g. 1.0)")
    ap.add_argument("--thicken", type=float, default=0.5, help="spread this share of the strand mask one texel")
    ap.add_argument("--straighten", type=float, default=0.0, metavar="SHARE",
                    help="average the strand mask along the cards over this share of their height (straight "
                         "streaks instead of the RE9 strands' waves; e.g. 0.02)")
    ap.add_argument("--fill", type=float, default=0.5,
                    help="the smaller mipmap levels cover this share of the gaps more (see coverage_mips)")
    ap.add_argument("--solid", type=float, default=0.0,
                    help="fill the strands' surroundings on each card by this (0..1, see textures)")
    ap.add_argument("--harden", type=float, default=1.0,
                    help="the alpha over the compare reference rises this many times as fast to opaque (the game "
                         "blends the hair by its alpha)")
    ap.add_argument("--shade-contrast", type=float, default=1.0,
                    help="the strands' shading from the albedo times this; other than 1 the surroundings take it "
                         "blurred (see textures)")
    ap.add_argument("--scalp-depth", type=float, default=0.6, help="the scalp in the hair's colour times this")
    ap.add_argument("--cover", type=float, default=1.0, metavar="GAP",
                    help="lift the hair positions inside the head's skull GAP over it (default 1; negative: "
                         "leave them)")
    ap.add_argument("--cover-low", type=float, default=1700.0, metavar="Y",
                    help="lift only hair positions above this height (default 1700; the temples and the fringe over "
                         "the brow lie lower)")
    ap.add_argument("--scalp-reach", type=float, default=0.0, metavar="UNITS",
                    help="also paint the head under the hair wherever a hair position lies within this distance, "
                         "above the brow (see scalp; default 0: off)")
    ap.add_argument("--fringe-drop", type=float, default=0.0, metavar="UNITS",
                    help="bring the hair's front this far down over the forehead (fringe_drop)")
    ap.add_argument("--hairline", type=float, metavar="Y",
                    help="paint the head above a hairline at this height (brow middle; lower to the sides) in the "
                         "hair's colour (see scalp)")
    ap.add_argument("--physics", type=float, default=1.0,
                    help="the swinging hair bones' shares times this (0: the hair is fixed to the head)")
    ap.add_argument("--weights-from", metavar="SKIN.drs",
                    help="take the hair's bone weights from this skin's hair (entry 5) instead of the input's: "
                         "a hair with the game's swinging hair bones (65..85) brings their physics back")
    ap.add_argument("--double-sided", action="store_true", help="the cards drawn from both sides (the game culls one)")
    ap.add_argument("--no-scalp", action="store_true", help="keep the head's scalp as it is (see scalp())")
    a = ap.parse_args(argv)
    if a.albedo and a.albedo_contrast != 1.0:
        import tempfile
        im = np.asarray(Image.open(a.albedo).convert("RGB"), dtype=np.float64)
        mid = float(np.median(im))
        im = np.clip(mid + (im - mid) * a.albedo_contrast, 0, 255).astype(np.uint8)
        if a.alpha == "auto":  # the mask from the albedo as it came
            a.alpha = alpha_from_albedo(a.albedo, str(Path(tempfile.mkdtemp()) / "alpha.png"))
            print("alpha: made from the albedo")
        a.albedo = str(Path(tempfile.mkdtemp()) / "albedo.png")
        Image.fromarray(im).save(a.albedo)
        print("albedo: brightness spread %.1f times about %.0f" % (a.albedo_contrast, mid))
    if a.alpha == "auto":
        import tempfile
        a.alpha = alpha_from_albedo(a.albedo, str(Path(tempfile.mkdtemp()) / "alpha.png"))
        print("alpha: made from the albedo")

    arc = U.Archive(open(a.skin, "rb").read(), ">")
    entries = [arc.entry(i) for i in range(len(arc.offsets))]
    template, head = entries[HAIR], entries[HEAD]
    if a.re_mesh:
        import skin_head_fbx as HF  # here: it imports this module
        fbx = dict(re_dump(a.re_mesh))
        if a.re_head:
            fbx.update(HF.re_mesh(a.re_head, 7000))  # as skin_head_fbx.py reduces it: the same placing
    elif a.fbx:
        fbx = meshes(load_fbx(a.fbx))
    else:
        raise SystemExit("give --fbx or --re-mesh")
    s, t = place(fbx, U.Archive(open(a.place_on, "rb").read(), ">").entry(HEAD) if a.place_on else head)
    own = entries[HAIR]
    if a.template:
        template = U.Archive(open(a.template, "rb").read(), ">").entry(HAIR)
    print("FBX head on the skin's: scale %.3f, shift (%.1f, %.1f, %.1f)" % (s, *t))
    allP, allN, allT, allTris = [], [], [], []
    po = no = to = 0
    # the drop's frame: the whole hair's (all layers) top and front, so the layers move alike
    ref = np.concatenate([fbx[(n.split(":")[0] if n.split(":")[0].endswith("_Mat") else n.split(":")[0] + "_Mat")][0]
                          for n in a.layers.split(",")]) * s + t
    for spec in a.layers.split(","):
        name, keep = spec.split(":")
        key = name if name.endswith("_Mat") else name + "_Mat"
        if key not in fbx:
            raise SystemExit("the FBX has no mesh %s (it has: %s)" % (key, ", ".join(sorted(fbx))))
        P, tris, N, T = fbx[key]
        P = P * s + t
        if a.fringe_drop:
            P = fringe_drop(P, a.fringe_drop, ref)
        kept, info = thin(P, tris, float(keep))
        print("%s: %d of %d triangles%s" % (key, len(kept), len(tris),
                                              " (%d of %d cards)" % (info[2], info[1]) if info else ""))
        allP.append(P)
        allN.append(N)
        allT.append(T)
        allTris.append(kept + np.array([po, no, to]))
        po, no, to = po + len(P), no + len(N), to + len(T)
    P, N, T = np.concatenate(allP), np.concatenate(allN), np.concatenate(allT)
    tris = np.concatenate(allTris)
    if a.double_sided:
        # (DevJunior, 27.11.2026, device pictures: "strands disappear in the rendering") the game culls one side of
        # every model (trans.cpp: cModel::CullMode 0 for all); the RE Engine draws its hair cards from both sides: each
        # card again with its corners in the other order and its normals turned
        back = tris[:, ::-1, :].copy()  # the same normals: both sides lit alike (no darker copy on top)
        print("hair: %d triangles drawn from both sides (%d in all)" % (len(tris), 2 * len(tris)))
        tris = np.concatenate([tris, back])
    hair = build_hair(template, P, N, T, tris)
    wref = U.Archive(open(a.weights_from, "rb").read(), ">").entry(HAIR) if a.weights_from else template
    ne, step, bones = skin_weights(hair, wref, physics=a.physics)
    print("hair: %d positions, %d normals, %d triangles; weights from the skin's hair: %d entries (%d%% steps), "
          "bones %s" % (struct.unpack_from(">H", hair, 0x38)[0], struct.unpack_from(">H", hair, 0x3A)[0], len(tris),
                        ne, step, bones))
    hair = bytes(hair)
    if a.cover >= 0:
        hair, n, most = S.cover(hair, head, gap=a.cover, cone=4.0, low=a.cover_low)
        print("hair: %d positions lifted over the skull, at most %.0f" % (n, most))
    # the part's textures anew
    p0 = list(G.parts(hair))[0]
    if a.template:  # the skin's own hair textures (the template's indexes are another TPL's)
        q0 = list(G.parts(own))[0]
        hair = bytearray(hair)
        hair[p0 + 0xC], hair[p0 + 0xE] = own[q0 + 0xC], own[q0 + 0xE]
        hair = bytes(hair)
    mc, ma = hair[p0 + 0xC], hair[p0 + 0xE]
    imgs = G.tpl_images(entries[HEAD_TPL])
    colour = tuple(int(x) for x in a.colour.split(",")) if a.colour else hair_colour(imgs, mc, ma)
    aw, ah = (int(v) for v in a.alpha_size.lower().split("x"))
    ref = max(0, min(254, a.alpha_ref))
    cw, ch = (int(v) for v in a.colour_size.lower().split("x"))
    if max(aw, ah, cw, ch) > 1024:
        # GX textures are at most 1024 x 1024 (TEXIMAGE0 holds width - 1 and height - 1 in 10 bits each): a 2048 wide
        # one is read 1024 wide, its tile rows interleaved (DevJunior, 13.11.2026, device test of v14 with the 2048 x
        # 1024 alpha of v11: "the hair looks curly"); the renders here read the TPL header and showed it right
        raise SystemExit("--alpha-size and --colour-size: GX textures are at most 1024 x 1024")
    cols, masks = textures(a.albedo, a.alpha, a.alpha_channel, colour, ref, alpha_size=(aw, ah),
                           colour_size=(cw, ch), thicken=a.thicken, fill=a.fill, solid=a.solid, harden=a.harden,
                           contrast=a.shade_contrast, straighten=a.straighten)
    if a.ramp:
        import skin_head_fbx as HF  # here: it imports this module
        stops = [tuple(float(c) for c in x.split(",")) for x in a.ramp.split(":")]
        cols = HF.hair_levels(a.albedo, a.alpha, (cw, ch), stops, a.streaks, detail=a.strand_detail)
    if a.colour_image:
        # (DevJunior, 27.11.2026: "podrías utilizar la textura de cabello de él", a Leon skin's hair) its colours and
        # strands as they are; no gradient along the strands (which end is the root differs between the two hairs)
        src = Image.open(a.colour_image).convert("RGB")
        lo, hi = (float(v) for v in a.colour_rows.split(":"))
        band = src.crop((0, int(lo * src.height), src.width, max(int(lo * src.height) + 1, int(hi * src.height))))
        tile_w = src.width  # its strands as wide as there
        band = np.asarray(band.resize((tile_w, ch), Image.LANCZOS), dtype=np.float64)
        rgb = np.concatenate([band] * (cw // tile_w + 1), axis=1)[:, :cw]
        shade = np.asarray(cols[0].convert("L"), dtype=np.float64) / float(np.median(np.asarray(cols[0].convert("L"))))
        rgb *= np.clip(1.0 + 0.5 * (shade - 1.0), 0.85, 1.15)[..., None]
        col = Image.fromarray(np.dstack([np.clip(rgb, 0, 255).astype(np.uint8), np.full((ch, cw), 255, np.uint8)]),
                              "RGBA")
        cols = [col] + [col.resize(sz, Image.BOX) for sz in mip_sizes(*col.size)[1:]]
        print("hair: colour from %s (rows %.2f..%.2f), mean %s" % (a.colour_image, lo, hi,
                                                                  tuple(int(v) for v in rgb.reshape(-1, 3).mean(0))))
    imgs[mc] = encode_levels(cols, 0xE, imgs[mc][0], enc_cmpr)
    imgs[ma] = (encode_levels(masks, 0x0, imgs[ma][0], enc_i4) if a.alpha_format == "I4" else
                encode_levels(masks, 0x1, imgs[ma][0], enc_i8))
    if not a.no_scalp:
        for mc_, n in scalp(imgs, head, entries[4], colour, depth=a.scalp_depth, hair=G.positions(hair),
                            reach=a.scalp_reach, hairline=a.hairline):
            print("scalp: texture %d, %d texels in the hair's colour" % (mc_, n))
    hair = bytearray(hair)
    hair[p0 + 0xB] |= 4
    hair[p0 + 0x14] = ref
    entries[HAIR] = bytes(hair)
    entries[HEAD_TPL] = G.build_tpl(imgs)
    print("textures: colour %d (%d,%d,%d) %dx%d, alpha %d %dx%d, %d mipmap levels each" %
          (mc, *colour, *cols[0].size, ma, *masks[0].size, len(masks)))
    body = U.build_body(entries, arc.types)
    data = U.build_archive(arc, body)
    Path(a.out).write_bytes(data)
    print("%s: %d bytes, data part %d bytes (the player's places hold %d)" % (a.out, len(data), len(body), PLAYER_MAX))
    if len(body) > PLAYER_MAX:
        raise SystemExit("too large: keep fewer cards (--layers)")


if __name__ == "__main__":
    main()
