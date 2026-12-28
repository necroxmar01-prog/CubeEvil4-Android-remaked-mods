#!/usr/bin/env python3
"""A pack of skins for modest phones (DevJunior, 28.12.2026: "qué más podemos optimizar para teléfonos gama baja?"): the same
models with fewer vertices, which the processor bends to the bones in every picture. Textures, bones and faces' shapes stay.

    skin_light.py PACK.zip OUT.zip [--body 0.42] [--hair 0.42]

Every character archive (em/plXX.drs, em/emXX.drs) in the pack: its models of more than 2500 positions lightened by skin_slim's
reduce_model (corners stay corners of the old model: weights, normals and texture places kept; what a face shape moves stays).
Faces are not touched: a model of the head alone stays whole, and of a body with its head the part above the collar.
The mod's id gets "-ligero": the shop gives that one to phones with the profile "Low" (ShopCards.light)."""
import argparse
import sys
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1])]
import skin_graft as G  # noqa: E402
import skin_slim as SL  # noqa: E402
import uhd_skin_convert as U  # noqa: E402

LEAST = 2500
COLLAR, HEAD = 1490.0, 125.0  # mm: above it and this near the middle a body's own head begins


def lighter(data, shares, error):
    base = U.Archive(data, ">")
    entries = [base.entry(i) for i in range(len(base.types))]
    was = now = 0
    for i, t in enumerate(base.types):
        b = entries[i]
        if t != b"BIN\0" or len(b) < 0x60 or "vtx" not in SL.sections(b):
            continue
        n = len(G.positions(b))
        was += n
        if n >= LEAST:
            P = G.positions(b)
            above = P[:, 1].min() > 1390
            kind = "face" if above and i in (2, 3) else "hair" if above and i in (4, 5) else "body"
            if kind == "face":
                now += n
                continue
            still = None if kind == "hair" else (P[:, 1] > COLLAR) & (abs(P[:, 0]) < HEAD)
            entries[i], t0, t1 = SL.reduce_model(b, shares[kind], error * (2 if kind == "hair" else 1),
                                                 0.0 if kind == "hair" else 0.35, still)
            print("    %3d %s: %d -> %d positions, %d -> %d triangles" % (i, kind, n, len(G.positions(entries[i])), t0, t1))
        now += len(G.positions(entries[i]))
    return U.build_archive(base, U.build_body(entries, base.types)), was, now


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pack")
    ap.add_argument("out")
    ap.add_argument("--body", type=float, default=0.42)
    ap.add_argument("--hair", type=float, default=0.42)
    ap.add_argument("--error", type=float, default=0.01)
    a = ap.parse_args()
    shares = {"body": a.body, "hair": a.hair}
    done = {}
    with zipfile.ZipFile(a.pack) as z, zipfile.ZipFile(a.out, "w", zipfile.ZIP_DEFLATED) as o:
        for n in z.namelist():
            if n.endswith("/"):
                continue
            d = z.read(n)
            low = n.lower()
            if low.endswith(".drs") and Path(low).name[:2] in ("pl", "em"):
                if d not in done:
                    print("  " + n)
                    done[d], was, now = lighter(d, shares, a.error)
                    print("    %d -> %d positions, %d -> %d bytes" % (was, now, len(d), len(done[d])))
                d = done[d]
            elif low.endswith(".cubemod"):
                p = Path(n)
                n = str(p.with_name(p.stem + "-ligero.cubemod"))
                lines = d.decode("utf8").splitlines()
                d = "\n".join(x + " (ligero)" if x.startswith("name=") else x for x in lines).encode() + b"\n"
            top, rest = n.split("/", 1)
            o.writestr(top + " Ligero/" + rest, d)


if __name__ == "__main__":
    main()
