#!/usr/bin/env python3
"""The face shapes of one skin on another that wears the same head (DevJunior, 31.12.2026: "Ashley con sus nuevas skin no mueven
la boca"): new outfits under the same face had lost them.

    skin_shapes_copy.py FROM.drs TO.drs OUT.drs ENTRY [ENTRY_TO]

Every point of the model ENTRY of FROM that a shape moves is looked for at its place in TO's; the same way is written there. Stops
when more than 1 in 100 of them has no point there. Mod files never go into the repository."""
import sys
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1])]
import skin_graft as G  # noqa: E402
import skin_shapes as S  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

SAME = 0.3  # mm


def copy(src, dst):
    from scipy.spatial import cKDTree
    P, shapes = S.gc_head(src)
    Q = np.asarray(G.positions(dst), float)
    far, at = cKDTree(np.asarray(P, float)).query(Q)
    here = {}
    for q, (d, p) in enumerate(zip(far, at)):
        if d < SAME:
            here.setdefault(tuple(np.round(P[p], 2)), []).append(q)
    drawn = G.part_positions(src, set(range(256)))  # (points no triangle uses are left over from earlier work)
    moved = {v for v in drawn} & {v for sh in shapes for v, d in sh.items() if any(d)}
    lost = [v for v in moved if tuple(np.round(P[v], 2)) not in here]
    print("%d shapes, %d points move, %d of them not in the other model" % (len(shapes), len(moved), len(lost)))
    if len(lost) * 100 > len(moved):
        raise SystemExit("not the same face")
    new = []
    for sh in shapes:
        out = {}
        for v, d in sh.items():
            for q in here.get(tuple(np.round(P[v], 2)), ()):
                if q not in out or sum(abs(x) for x in d) > sum(abs(x) for x in out[q]):
                    out[q] = d
        new.append(out)
    table, counts = S.shape_table(new, dst[0x28])
    return S.with_shapes(dst, table), counts


def main():
    a, b, out, entry = sys.argv[1:5]
    to = int(sys.argv[5]) if len(sys.argv) > 5 else int(entry)
    A, B = (U.Archive(Path(f).read_bytes(), ">") for f in (a, b))
    E = [B.entry(i) for i in range(len(B.types))]
    E[to], counts = copy(A.entry(int(entry)), E[to])
    body = U.build_body(E, B.types)
    Path(out).write_bytes(U.build_archive(B, body))
    print("%s: shapes of %s points; the data part %d bytes" % (out, counts, len(body)))


if __name__ == "__main__":
    main()
