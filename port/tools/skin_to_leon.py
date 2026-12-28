#!/usr/bin/env python3
"""A HUNK skin (em/pl06.drs) on Leon (DevJunior, 28.12.2026: "¿puedes hacer la skin de Ghost también para Leon?"). HUNK has Leon's
skeleton and his hands' very meshes, so the body and the head go over as they are.

    skin_to_leon.py HUNK_SKIN.drs LEON.drs OUT.drs --disc-hunk pl06.drs

LEON.drs is a skin archive of the wanted costume (pl00, pl08, pl09) whose own head and hair are already folded away; of it stay
the motions, the knife, the hands' shapes and what the game reads besides.
- entries 0, 1: the body and its pictures (in the places of the archive's own suit, the disc's pictures before them stay);
- 2, 3: the head, without face shapes: a mask does not speak;
- 6, 12: the archive's own gear folded away;
- 8: the head that falls, from the same head (its place by the disc's HUNK, whose fallen head is his own head too);
- 13: the gloves, for all eight hands.
Skins never go into the repository; this tool only reads and writes the paths given."""
import argparse
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import skin_graft as G  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

HEAD_AT = (23, 39)  # the head's pictures in the converted archives' palette 3


def load(path):
    a = U.Archive(Path(path).read_bytes(), ">")
    return a, [bytes(a.entry(i)) for i in range(len(a.offsets))]


def repaint(blob, places):
    b = bytearray(blob)
    for p in G.parts(blob):
        if b[p + 0xC] not in places:
            raise ValueError("a part with picture %d" % b[p + 0xC])
        b[p + 0xC] = places[b[p + 0xC]]
    return bytes(b)




def fallen(head, disc):
    """The head on one bone round its own middle."""
    b = bytearray(head)
    P, whole, off = np.asarray(G.positions(head), float), np.asarray(G.positions(disc[2]), float), np.asarray(G.positions(disc[8]), float)
    # the disc's two heads laid on each other: their crowns, faces and sides
    shift = np.array([0.5 * (whole[:, 0].max() + whole[:, 0].min() - off[:, 0].max() - off[:, 0].min()),
                      whole[:, 1].max() - off[:, 1].max(), whole[:, 2].max() - off[:, 2].max()])
    for i, q in enumerate(P - shift):
        G.set_position(b, i, q)
    at = struct.unpack_from(">I", b, 0x14)[0]
    if struct.unpack_from(">H", b, 0x2A)[0] > 0xFF:
        raise ValueError("a head with more than 255 weights")
    for i in range(b[0x18]):
        b[at + i * 8:at + i * 8 + 8] = bytes((0, 0, 0, 1, 100, 0, 0, 0))
    print("the fallen head: moved by", shift.round(1).tolist())
    return bytes(b)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("hunk"), ap.add_argument("leon"), ap.add_argument("out")
    ap.add_argument("--disc-hunk", required=True)
    a = ap.parse_args()
    _, h = load(a.hunk)
    _, disc = load(a.disc_hunk)
    arc, e = load(a.leon)
    first = e[0][next(iter(G.parts(e[0]))) + 0xC]  # the archive's own suit begins here
    body, head = G.tpl_images(h[1]), G.tpl_images(h[3])
    e[1] = G.build_tpl(G.tpl_images(e[1])[:first] + body)
    e[0] = repaint(h[0], {k: first + k for k in range(len(body))})
    imgs = G.tpl_images(e[3])
    small = next(i for i in imgs if struct.unpack_from(">HH", i[0]) == (8, 8))
    for k in range(len(imgs)):
        if k not in HEAD_AT and max(struct.unpack_from(">HH", imgs[k][0])) > 256:
            imgs[k] = small
    for k, i in zip(HEAD_AT, head):
        imgs[k] = i
    e[3] = G.build_tpl(imgs)
    e[2] = repaint(h[2], dict(enumerate(HEAD_AT)))
    e[8] = fallen(e[2], disc)
    e[6] = e[10]
    if len(G.positions(e[12])) > 200:
        e[12] = e[10]
    own, glove = G.tpl_images(h[13]), G.tpl_images(e[13])
    e[13] = G.build_tpl([own[0]] + glove[1:])
    out = U.build_body(e, arc.types)
    data = U.build_archive(arc, out)
    Path(a.out).write_bytes(data)
    print("%s: %d bytes, data part %d (the player's place holds %d)" % (a.out, len(data), len(out), 0x800000))


if __name__ == "__main__":
    main()
