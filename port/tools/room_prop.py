#!/usr/bin/env python3
"""Puts one more object into a room of the player's own disc: a model (OBJ with one texture) as a further entry of the
room's scenery list, with its texture at the end of the room's common palette. Nothing in the list moves, so the
scripts' numbers stay right. --box gives it walls (room_solid.py), for figures and shots.

    python3 port/tools/room_prop.py ROOM.das MODEL.obj TEXTURE.png --at X,Y,Z --turn DEGREES --length MM --out OUT.das
    ... --hide BLOCK.dat:WORK:OUT.dat     sinks a scenery object of a block file far under the ground

The results are game files: they never go into the repository."""
import argparse
import math
import os
import struct
import sys

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.join(HERE, "..", "..")]
import room_look as L  # noqa: E402
import room_solid as S  # noqa: E402
import skin_graft as G  # noqa: E402
import skin_hair_fbx as H  # noqa: E402
import skin_head_fbx as HF  # noqa: E402
import yz2_pack as Y  # noqa: E402

WORK = 0x48


def read_obj(path):
    """Positions, texture coordinates (v up), normals and triangles (n x 3 x (position, normal, uv))."""
    P, T, N, F = [], [], [], []
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == "v":
            P.append([float(x) for x in w[1:4]])
        elif w[0] == "vt":
            T.append([float(x) for x in w[1:3]])
        elif w[0] == "vn":
            N.append([float(x) for x in w[1:4]])
        elif w[0] == "f":
            c = [[int(x) - 1 for x in k.split("/")] for k in w[1:]]
            for i in range(1, len(c) - 1):
                F.append([(k[0], k[2], k[1]) for k in (c[0], c[i], c[i + 1])])
    return np.array(P), np.array(N), np.array(T), np.array(F)


def tables(smd):
    n, b, t, m = struct.unpack_from(">HIII", smd, 2)
    at = 0x10
    if smd[1] & 1:
        at += 4 + 4 * struct.unpack_from(">I", smd, 0x10)[0]
    return n, at, b, t, m


def bin_model(template, P, N, T, F, tex):
    """The model as a rigid scenery BIN: one part, texture `tex` of the palette, no vertex colours (their form of the
    texture coordinates is too coarse for an unwrapped picture)."""
    t = bytearray(template)
    struct.pack_into(">I", t, 0x20, struct.unpack_from(">I", t, 0x20)[0] & ~0xC0000000)
    limit = 32000.0 / np.abs(P).max()
    t[0x28] = max(0, min(8, int(math.floor(math.log2(limit)))))
    part = bytearray(0x18)
    part[0x0C:0x10] = bytes([tex, 255, 255, 255])
    first = next(iter(G.parts(template)))
    part[0x10:0x18] = template[first + 0x10:first + 0x18]
    return bytes(HF.build_model(bytes(t), P, N, T, [(bytes(part), F)]))


def add_work(smd, blob, at, angle, scale, number):
    """The scenery list with one more model and placement at their ends."""
    n, works, bt, tt, mt = tables(smd)
    first = struct.unpack_from(">I", smd, bt)[0]  # the table ends where the first model starts
    ofs = struct.unpack_from(">%dI" % (first // 4), smd, bt)
    count = 0
    while 4 * count < first and ofs[count]:
        count += 1
    assert 4 * count < first, "no free place in the room's model table"
    end = works + (n + 1) * WORK
    grow = max(0, -(-(end - bt) // 32) * 32)
    head = bytearray(smd[:works + n * WORK])
    # flags 8 as the room's other plain objects: its own model, the common palette
    head += struct.pack(">9f4B", *at, *angle, *([scale] * 3), count, 0, 255, number) + bytes(WORK - 0x2C) + b"\0\0\0\x08"
    head += bytes(bt + grow - len(head))
    models = bytearray(smd[bt:tt])
    models += bytes(-len(models) % 32)
    struct.pack_into(">I", models, 4 * count, len(models))
    models += blob + bytes(-len(blob) % 32)
    more = len(models) - (tt - bt)
    struct.pack_into(">H", head, 2, n + 1)
    struct.pack_into(">III", head, 4, bt + grow, tt + grow + more, mt + grow + more if mt >= tt else mt)
    return bytes(head) + bytes(models) + smd[tt:]


def add_smx(smx, like, number):
    """The object list's entry for `number`: light, colour and order as object `like` has them."""
    n = smx[1]
    rows = [smx[0x10 + 0x90 * i:0x10 + 0x90 * (i + 1)] for i in range(n)]
    assert n < 255 and all(r[0] != number for r in rows)
    src = next(r for r in rows if r[0] == like)
    return smx[:1] + bytes([n + 1]) + smx[2:0x10] + b"".join(rows) + bytes([number]) + src[1:]


def picture(path, like, size, gain):
    im = Image.open(path).convert("RGB").resize((size, size), Image.LANCZOS)
    x = L.wet(L.tone(np.asarray(im, float), 0.55, gain, (0.96, 1.0, 1.0), 1.1), 6)
    levels = [Image.fromarray(np.clip(x, 0, 255).round().astype(np.uint8)).convert("RGBA")]
    while levels[-1].size[0] > 16:
        a = levels[-1].size[0] // 2
        levels.append(levels[-1].resize((a, a), Image.BOX))
    return H.encode_levels(levels, 14, like, H.enc_cmpr)


def main():
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("das"), a.add_argument("obj"), a.add_argument("texture")
    a.add_argument("--at", required=True)
    a.add_argument("--turn", type=float, default=0)
    a.add_argument("--length", type=float, required=True, help="longest side in game units (mm)")
    a.add_argument("--size", type=int, default=512)
    a.add_argument("--gain", type=float, default=0.8)
    a.add_argument("--like", type=int, default=3, help="the object whose light and colour it takes")
    a.add_argument("--number", type=int, default=9, help="a free object number of the room")
    a.add_argument("--box", action="append", default=[], help="X,Z,WIDTH,DEPTH,TURN,LOW,HIGH")
    a.add_argument("--hide", action="append", default=[])
    a.add_argument("--out", required=True)
    o = a.parse_args()
    das = open(o.das, "rb").read()
    body = Y.yz2.decode(das, 0x400)[0]
    entries, tags = Y.archive(body)
    room, common = [i for i, t in enumerate(tags) if t == b"SMD\0"][:2]
    smx = tags.index(b"SMX\0")
    P, N, T, F = read_obj(o.obj)
    P = P * (o.length / np.ptp(P, 0).max())
    n, works, bt, tt, mt = tables(entries[common])
    first = struct.unpack_from(">I", entries[common], tt)[0]
    images = G.tpl_images(entries[common][tt + first:])
    like = next(h for h, _ in images if struct.unpack_from(">I", h, 4)[0] == 14 and h[0x22])
    images.append(picture(o.texture, like, o.size, o.gain))
    assert mt == len(entries[common]), "this scenery list has motions"
    whole = bytearray(entries[common][:tt + first] + G.build_tpl(images))
    whole += bytes(-len(whole) % 32)
    struct.pack_into(">I", whole, 12, len(whole))  # the (empty) motion table stays at the end
    entries[common] = bytes(whole)
    rn, rw, rb, rt, rm = tables(entries[room])
    blob = bin_model(entries[room][rb + struct.unpack_from(">I", entries[room], rb)[0]:rt], P, N, T, F, len(images) - 1)
    at = [float(x) for x in o.at.split(",")]
    entries[room] = add_work(entries[room], blob, at, (0.0, math.radians(o.turn), 0.0), 1.0, o.number)
    entries[smx] = add_smx(entries[smx].rstrip(b"\0").ljust(0x10 + 0x90 * entries[smx][1], b"\0"), o.like, o.number)
    boxes = [[float(x) for x in b.split(",")] for b in o.box]
    if boxes:
        for tag in (b"SAT\0", b"EAT\0"):
            entries[tags.index(tag)] = S.entry(entries[tags.index(tag)], boxes)
    new = Y.build_archive(body, entries)
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(Y.rebuild(das, new))
    print("%d triangles, model %d bytes, texture %d, room %d -> %d bytes" % (len(F), len(blob), len(images) - 1, len(body), len(new)))
    for h in o.hide:
        src, work, dst = h.rsplit(":", 2)
        d = bytearray(open(src, "rb").read())
        s = struct.unpack_from(">I", d, 0x10)[0] or 0x20
        count, w, *_ = tables(bytes(d[s:]))
        assert int(work) < count
        struct.pack_into(">f", d, s + w + int(work) * WORK + 4, -40000.0)
        with open(dst, "wb") as f:
            f.write(d)


if __name__ == "__main__":
    main()
