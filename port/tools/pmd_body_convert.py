#!/usr/bin/env python3
"""A body of the PC release (RE4 2007 .pmd, e.g. "Leon musculoso" with pl00/pl08 folders of .pmd and .tga) into a
character archive of the disc (wish of DevJunior, 18.12.2026: that body for Leon Clásico, with and without the jacket):

    pmd_body_convert.py SKIN.drs OUT.drs PMD_FOLDER ENTRY=FILE.pmd[@REF.pmd] ... [ENTRY=-]

The PC models stand on the disc's skeleton (bones "born__NN": part NN; units a hundredth). Each ENTRY is built anew
(skin_head_fbx.build_model with the old model as template, one part per texture, the winding the template's): the
PMD's weights (two per vertex) by their bones' part numbers; a helper "born__NN_Dxx_yy_pp" the disc does not use
(not 6 or 12) split between xx and yy (pp % to yy); a PMD without weights (all on Scene_Root) takes them from the
four nearest points of @REF.pmd. ENTRY=- hides that model (every position at one point inside the chest, as the
mod's own stand-ins; an emptied model was converted differently by the app and the core). The textures go into
palette 1 at 512 a side at most (replacing the images only the rebuilt models drew with). Mod files never go into
the repository. Check with re4_format_compare --data.
"""
import sys, re, struct, collections
sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
import numpy as np
from PIL import Image
from scipy.spatial import cKDTree
import pmd_preview as PP, pmd_weapon_convert as W, skin_body_fbx as B, skin_head_fbx as HF, skin_hair_fbx as H
import skin_graft as G, skin_slim as S, uhd_skin_convert as U
src, out, folder = sys.argv[1:4]
specs = sys.argv[4:]  # ENTRY=FILE.pmd[@REF.pmd]  or  ENTRY=-  (emptied)
SIZE = 512
KEEP_D = {6, 12}  # the disc's own helpers (upper arms' twist)

def load(path):
    m = PP.read(path); P, N, T, Wt, tris = [], [], [], [], []
    for nd in m['nodes']:
        names = [m['bones'][b] for b, _ in nd['bones']]
        for tex, idx, vs in nd['meshes']:
            if not len(vs): continue
            V = np.array(vs); base = len(P) and sum(len(x) for x in P)
            t = np.array(idx[:len(idx) // 3 * 3]).reshape(-1, 3) + base
            name = m['mats'][tex][0] if 0 <= tex < len(m['mats']) else ''
            tris.append((name, t))
            P.append(V[:, 0:3] * 100.0); N.append(V[:, 7:10]); T.append(np.stack([V[:, 10], 1.0 - V[:, 11]], 1))
            for v in V:
                w = {}
                for wi, ii in ((v[3], v[5]), (v[4], v[6])):
                    if wi <= 0: continue
                    k = int(round(ii / 3)); nm = names[k] if k < len(names) else ''
                    mm = re.match(r'born__(\d+)(?:_D(\d+)_(\d+)_(\d+))?', nm or '')
                    if not mm: continue
                    b = int(mm.group(1))
                    if mm.group(2) and b not in KEEP_D:  # a helper the disc's rig has elsewhere: between its two bones
                        r = int(mm.group(4)) / 100.0
                        for bb, ww in ((int(mm.group(2)), 1 - r), (int(mm.group(3)), r)): w[bb] = w.get(bb, 0) + wi * ww
                    else: w[b] = w.get(b, 0) + wi
                Wt.append(w)
    return np.concatenate(P), np.concatenate(N), np.concatenate(T), Wt, tris

arc = U.Archive(open(src, 'rb').read(), '>'); entries = [arc.entry(i) for i in range(len(arc.offsets))]
TPL, USERS = 1, [0, 6, 9, 12]
imgs = G.tpl_images(entries[TPL]); old_users = B.users(entries, USERS)
targets = {}
for s in specs:
    e, _, f = s.partition('='); targets[int(e)] = f
freed = sorted(m for m, us in old_users.items() if set(us) <= set(targets))
hdr0 = bytes(imgs[freed[0] if freed else 0][0])
tex_index = {}
def tex(name):
    if name in tex_index: return tex_index[name]
    p = W.find_texture(folder, name) or W.find_texture(folder + '/..', name)
    if p is None and 'pants' in name.lower(): p = W.find_texture(folder, 'pants_diff.tga'); print('texture %s missing: pants_diff.tga' % name)
    img = Image.open(p).convert('RGBA'); w, h = img.size; k = SIZE / max(w, h)
    if k < 1: img = img.resize((max(8, int(w * k)), max(8, int(h * k))), Image.LANCZOS)
    img.putalpha(255)
    enc = G.encode_image(img, hdr0)
    if freed: i = freed.pop(0); imgs[i] = enc
    else: i = len(imgs); imgs.append(enc)
    tex_index[name] = i; print('texture %s -> image %d %s' % (name, i, img.size)); return i
for e, f in sorted(targets.items()):
    if f == '-':
        # hidden as the mod's own stand-ins: every position at one point inside the chest (an emptied model
        # converted differently in the app and the core, re4_format_compare)
        blob = bytearray(entries[e]); vo = struct.unpack_from('>I', blob, 0x30)[0]; sh = 1 << blob[0x28]
        for i in range(struct.unpack_from('>H', blob, 0x38)[0]):
            struct.pack_into('>3h', blob, vo + i * 8, 0, int(1300 * sh) if 1300 * sh < 32767 else 32767 // sh * sh, int(-60 * sh))
        entries[e] = bytes(blob); print('entry %d hidden at one point' % e); continue
    f, _, ref = f.partition('@')
    P, N, T, Wt, tris = load(folder + '/' + f)
    if ref:
        RP, _, _, RW, _ = load(folder + '/' + ref); d, nb = cKDTree(RP).query(P, k=4)
        Wt = []
        for dd, jj in zip(d, nb):
            acc = {}
            for di, j in zip(dd, jj):
                for b, v in RW[j].items(): acc[b] = acc.get(b, 0) + v / (di * di + 4.0)
            Wt.append(acc)
    template = entries[e]
    tc = [c for c in B.model_corners(template)]
    st = W.winding_sign(np.concatenate([c[1] for c in tc]), np.concatenate([c[2] for c in tc]))
    allt = np.concatenate([t for _, t in tris]); sp = W.winding_sign(P[allt], N[allt])
    head_part = next(p for p in G.parts(template) if not G.is_empty(template, p))
    groups = collections.OrderedDict()
    for name, t in tris:
        if sp != st: t = t[:, [0, 2, 1]]
        groups.setdefault(name, []).append(t)
    parts = []
    for name, tl in groups.items():
        h = bytearray(template[head_part:head_part + 0x18]); h[0xC] = tex(name); h[0xB] &= ~4 & 0xFF
        t = np.concatenate(tl); parts.append((bytes(h), np.stack([t, t, t], 2)))
    model = HF.build_model(template, P, N, T, parts)
    per = []
    for w in Wt:
        top = sorted(w.items(), key=lambda x: -x[1])[:3] or [(0, 1.0)]; tot = sum(v for _, v in top)
        per.append(tuple((b, 100.0 * v / tot) for b, v in top))
    order = B.model_positions_order(P, model)
    ne, step, bones = H.write_weights(model, [per[i] for i in order])
    entries[e] = bytes(model)
    print('entry %d <- %s: %d triangles, %d positions, %d weight entries (%d%% steps), bones %s' % (
        e, f, len(allt), struct.unpack_from('>H', model, 0x38)[0], ne, step, sorted(bones)))
for k in freed:
    imgs[k] = G.encode_image(Image.new('RGBA', (8, 8), (0, 0, 0, 255)), bytes(imgs[k][0]))
entries[TPL] = G.build_tpl(imgs)
body = U.build_body(entries, arc.types); data = U.build_archive(arc, body)
open(out, 'wb').write(data); print(out, len(data), 'data', len(body), 'of', 0x800000)
