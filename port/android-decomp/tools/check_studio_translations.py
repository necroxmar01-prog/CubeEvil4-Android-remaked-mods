#!/usr/bin/env python3
"""CubeEvil4 Studio's translations (app/src/main/res/values-<language>/strings_studio.xml) against the English
texts (values/strings_studio.xml), which Android shows for every language without a file of its own (decision of
the project owner, 10.12.2026: the Studio in the phone's language, English when there is none).

For each language with a file: every text of the English file is there and no other; each has the same
placeholders (%1$s, %2$d, ...) and the same formatted="false"; no apostrophe or quote without its backslash; no @
or ? at the start. Also: every R.string.studio_* that StudioActivity.java uses is in the English file.

    tools/check_studio_translations.py [RES_DIR]

Exit code 1 on any error; prints one line per language.
"""

import re
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RES = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "app/src/main/res"
NAME = "strings_studio.xml"
JAVA = ROOT / "app/src/main/java/com/ast/re4decomp/StudioActivity.java"
PLACEHOLDER = re.compile(r"%(?:\d+\$)?[-#+ 0,(]*\d*(?:\.\d+)?[a-zA-Z%]")


def load(path):
    texts, errors = {}, []
    raw = path.read_text(encoding="utf-8")
    for m in re.finditer(r'<string name="([^"]+)"([^>]*)>(.*?)</string>', raw, re.S):
        name, attrs, body = m.group(1), m.group(2), m.group(3)
        if name in texts:
            errors.append(f"{name}: twice")
        if re.search(r"(?<!\\)'", body) or re.search(r'(?<!\\)"', body):
            errors.append(f"{name}: an apostrophe or quote without its backslash")
        if body[:1] in "@?":
            errors.append(f"{name}: starts with {body[:1]}")
        texts[name] = (body, 'formatted="false"' in attrs)
    ET.fromstring(raw.encode("utf-8"))  # well formed
    return texts, errors


def holders(body, plain):
    return [] if plain else sorted(PLACEHOLDER.findall(body))


def main():
    english, errors = load(RES / "values" / NAME)
    ok = True
    for e in errors:
        print(f"en: {e}")
        ok = False
    used = set(re.findall(r"R\.string\.(studio_\w+)", JAVA.read_text(encoding="utf-8")))
    for name in sorted(used - english.keys()):
        print(f"en: {name} used in StudioActivity.java but not in values/{NAME}")
        ok = False
    print(f"en: {len(english)} texts, {len(used)} used")
    for folder in sorted(RES.glob("values-*")):
        f = folder / NAME
        if not f.exists():
            continue
        lang = folder.name[len("values-"):]
        texts, errs = load(f)
        for name in sorted(english.keys() - texts.keys()):
            errs.append(f"{name}: missing")
        for name in sorted(texts.keys() - english.keys()):
            errs.append(f"{name}: not in English")
        for name in sorted(english.keys() & texts.keys()):
            (eb, ep), (tb, tp) = english[name], texts[name]
            if ep != tp:
                errs.append(f"{name}: formatted=\"false\" differs")
            elif holders(eb, ep) != holders(tb, tp):
                errs.append(f"{name}: placeholders {holders(eb, ep)} against {holders(tb, tp)}")
        for e in errs:
            print(f"{lang}: {e}")
        if errs:
            ok = False
        else:
            print(f"{lang}: {len(texts)} texts, ok")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
