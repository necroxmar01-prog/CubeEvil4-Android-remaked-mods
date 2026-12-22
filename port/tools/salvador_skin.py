#!/usr/bin/env python3
"""Dr. Salvador's skin for every room (runtime/salvador_skin.cpp, patch 1000): em/salvador.dat from a skin made for the
island's archive em/em20.drs, where he is one model (CubeEvil4 Studio's converter: entry 476, its textures 477).

    salvador_skin.py SKIN_em20.drs OUT/em/salvador.dat [--entry 476] [--tpl 477]

An archive of two entries, BIN and TPL, big-endian as on the disc. Mod and game files never go into the repository."""
import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import uhd_skin_convert as U  # noqa: E402


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("skin")
    ap.add_argument("out")
    ap.add_argument("--entry", type=int, default=476)
    ap.add_argument("--tpl", type=int, default=477)
    a = ap.parse_args()
    arc = U.Archive(Path(a.skin).read_bytes(), ">")
    if arc.kind(a.entry) != "BIN" or arc.kind(a.tpl) != "TPL":
        raise SystemExit("%s: entries %d / %d are %s / %s, not BIN / TPL" % (
            a.skin, a.entry, a.tpl, arc.kind(a.entry), arc.kind(a.tpl)))
    body = U.build_body([arc.entry(a.entry), arc.entry(a.tpl)], [b"BIN\x00", b"TPL\x00"])
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(body)
    print("%s: %d bytes" % (a.out, len(body)))


if __name__ == "__main__":
    main()
