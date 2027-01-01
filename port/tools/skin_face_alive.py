#!/usr/bin/env python3
"""A skin whose face is part of its body, made to speak (DevJunior, 01.01.2027: "y luego no habla").

  skin_face_alive.py IN.drs OUT.drs

The game's faces move in the head's model (2), the hair's place is model 5. Parts of the body (0) that lie wholly above the chin
go there with their pictures; skin_shapes.py then gives the head its shapes. On the way:
- the hair's inner sides, seen between its strands, lie in the shade;
- the neck's normals (model 6) go around the neck instead of up, where the sky lit it."""
import sys
from pathlib import Path

import numpy as np

import skin_mix as M

A, B, G, T, U = M.A, M.B, M.G, M.T, M.U
CHIN, AXIS = 1590.0, np.array([0.0, 0.0, -12.0])


def unit(v):
    return v / (np.linalg.norm(v, axis=-1, keepdims=True) + 1e-9)


def outer(P):
    """Which triangles look away from the head's middle."""
    n = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
    return (n * (P.mean(1) - np.array([0, 1715.0, -8.0]))).sum(1) > 0


def main():
    src, dst = sys.argv[1:3]
    arc, E = M.entries(src)
    body, head, hair, rest = [], [], [], []
    for p, P, N, t, w in B.model_corners(E[0]):
        h = bytes(E[0][p:p + 0x18])
        (head if P.reshape(-1, 3)[:, 1].min() > CHIN else body).append((h, P, N, t, w))
    if len(head) < 2:
        raise SystemExit("no head in the body's model")
    head.sort(key=lambda c: len({b for x in c[4] for b in x} & {27, 28, 32, 33}), reverse=True)  # the face: jaw, lip and eyes
    head, hair = head[:1], head[1:]
    old, new = list(G.tpl_images(E[1])), list(G.tpl_images(E[3]))

    def moved(cs, shade):
        out = []
        for h, P, N, t, w in cs:
            h = bytearray(h)
            new.append(old[h[0xC]])
            h[0xC] = len(new) - 1
            if shade:
                k = ~outer(P)
                N = N.copy()
                N[k] = unit(N[k] * .25 + np.array([0, -1.0, 0]))
                print("hair: %d of %d triangles are inner sides, shaded" % (k.sum(), len(k)))
            w = [{b if b in (3, 4, 27, 28, 32, 33) else 4: v for b, v in x.items()} for x in w]
            out.append((bytes(h), P, N, t, w))
        return out
    head, hair = moved(head, False), moved(hair, True)
    h, P, N, t, w = head[0]
    g = M.pieces(P)
    names, n = np.unique(g, return_counts=True)
    for q in names[n > 300]:  # a second skin inside out under the first: never seen, and in the way of the lips
        k = g == q
        if outer(P[k]).mean() < .35:
            P, N, t, w, g = P[~k], N[~k], t[~k], [w[i * 3 + j] for i in np.nonzero(~k)[0] for j in range(3)], g[~k]
            print("face: %d triangles of its inside left out" % k.sum())
    head, ball, lash = [(h, P, N, t, w)], np.zeros(len(P), bool), np.zeros(len(P), bool)
    for q in np.unique(g):  # the eyeballs a part of their own (for the blink): small caps, nearly round, behind the lids
        k = g == q
        R = P[k].reshape(-1, 3)
        size = np.ptp(R, axis=0)
        box = R[:, 1].min() > 1690 and R[:, 1].max() < 1735 and size.max() < 32
        lash |= k & (box and k.sum() >= 60)
        ball |= k & (25 < k.sum() < 60 and R[:, 1].min() > 1690 and R[:, 1].max() < 1735 and size[2] < 24 and size.max() < 30)
    if ball.any():
        pick = lambda k: (h, P[k], N[k], t[k], [w[i * 3 + j] for i in np.nonzero(k)[0] for j in range(3)])
        head = [pick(~ball & ~lash), pick(ball)] + ([pick(lash)] if lash.any() else [])
        print("eyeballs: %d triangles" % ball.sum())
    for p, P, N, t, w in B.model_corners(E[6]):
        R = P.reshape(-1, 3)
        y = R[:, 1]
        # the neck's skin: closed round the axis, between the collar bones and the chin
        if y.min() > 1400 and 1800 < y.max() < 1860 and np.ptp(R[:, 0]) < 230 and len(P) < 600 and {3} <= {b for x in w for b in x}:
            V, i = np.unique(np.round(R, 1), axis=0, return_inverse=True)
            fn = np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0])
            side = np.sign((fn * unit(P.mean(1) * [1, 0, 1] - AXIS)).sum(1))[:, None, None]
            round_ = unit((P - AXIS) * [1, 0, 1]) + np.array([0, .12, 0])
            low = A.smooth((1530 - P[..., 1:2]) / 50) * .35
            N = unit(round_ + np.array([0, 1.0, 0]) * low) * np.where(side == 0, 1, side)
            print("neck: %d triangles' normals around it" % len(P))
        rest.append((bytes(E[6][p:p + 0x18]), P, N, t, w))
    used = {c[0][0xC] for c in body + rest}
    for e in (9, 12):
        used |= {E[e][p + 0xC] for p, *_ in B.model_corners(E[e])}
    for h, *_ in body + rest:
        used |= {x for x in h[0xC:0xF] if x != 0xFF}
    images = [im if i in used or len(im[1]) <= 4096 else M.blank(im) for i, im in enumerate(old)]
    E[1], E[3] = G.build_tpl(images), G.build_tpl(new)
    for e, cs in ((0, body), (2, head), (5, hair), (6, rest)):
        E[e] = T.build(E[e], [], None, extra=cs)[0]
    data = U.build_archive(arc, U.build_body(E, arc.types))
    Path(dst).write_bytes(data)
    print("%s: face %d, hair %d triangles; %d bytes" % (dst, sum(len(c[1]) for c in head), sum(len(c[1]) for c in hair), len(data)))


if __name__ == "__main__":
    main()
