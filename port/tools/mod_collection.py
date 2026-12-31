#!/usr/bin/env python3
"""Mod packs with their version, and all of them in one .zip (DevJunior, 26.12.2026: "un sistema de actualización de mods en la
app? ya me estoy empezando a confundir"). The app side: ModPack.java.

usage: mod_collection.py OUT.zip [--single] [--pictures=DIR] ID=VERSION=PACK.zip ...
Each PACK.zip as it was delivered (one folder at its top, or the disc's folders themselves); mod_collection.json gives the id's
name, the older folder names it replaces and whether it comes switched off where it is new. --single: one pack alone. DIR/ID.jpg: the
picture of its card in the app's mod library (author, about and kind of the json are the card's words).
Mod files never go into the repository, this tool only reads and writes the paths given."""
import json
import sys
import zipfile
from pathlib import Path

DISC = {"em", "files", "etc", "bio4", "melee", "music", "sound", "event", "evd", "ss", "voice", "items", "ui"}


def info(key, version, entry):
    out = ["name=" + entry["name"], "version=%d" % version]
    for k in ("author", "about", "kind"):
        if entry.get(k):
            out.append(k + "=" + entry[k])
    if entry.get("start"):
        out.append("start=" + entry["start"])
    if entry.get("replaces"):
        out.append("replaces=" + entry["replaces"])
    return ("\n".join(out) + "\n").encode()


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    pictures = next((Path(a[11:]) for a in sys.argv[1:] if a.startswith("--pictures=")), None)
    out, packs = args[0], args[1:]
    known = json.loads((Path(__file__).resolve().parent / "mod_collection.json").read_text(encoding="utf-8"))
    if "--single" in sys.argv and len(packs) != 1:
        raise SystemExit("--single: one pack")
    seen = {}
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED, compresslevel=6) as z:
        for spec in packs:
            key, version, path = spec.split("=", 2)
            entry = known[key]
            if entry["name"] in seen:
                raise SystemExit("twice: " + key)
            with zipfile.ZipFile(path) as src:
                names = [n for n in src.namelist() if not n.endswith("/") and not n.lower().endswith((".cubemod", ".jpg"))]
                top = {n.split("/")[0] for n in names}
                strip = len(top) == 1 and next(iter(top)).lower() not in DISC and all("/" in n for n in names)
                for n in names:
                    rel = n.split("/", 1)[1] if strip else n
                    if rel.split("/")[0].lower() not in DISC and not rel.lower().startswith("st"):
                        raise SystemExit("%s: %s is no folder of the disc" % (path, rel))
                    z.writestr(entry["name"] + "/" + rel, src.read(n))
            z.writestr("%s/%s.cubemod" % (entry["name"], key), info(key, int(version), entry))
            if pictures and (pictures / (key + ".jpg")).is_file():
                z.write(pictures / (key + ".jpg"), "%s/%s.jpg" % (entry["name"], key))
            seen[entry["name"]] = (key, int(version), len(names))
    for n, (k, v, c) in sorted(seen.items()):
        print("%-32s v%-3d %2d files  (%s)" % (n, v, c, k))
    print("%s: %d packs, %.1f MB" % (out, len(seen), Path(out).stat().st_size / 1e6))


if __name__ == "__main__":
    main()
