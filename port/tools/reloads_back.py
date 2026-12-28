#!/usr/bin/env python3
"""The handgun reloads of an older move.dat put back into a newer one (DevJunior, 28.12.2026: "las animaciones de recarga de las
pistolas, quedaron mal las nuevas, mejor las anteriores": those of re9_pistol_reloads.py go, RE6's come back).

    reloads_back.py NEW/move.dat OLD/move.dat OUT/move.dat

Rows 0xB0..0xB2 and 0xB4..0xB6 as OLD has them, 0xB3 and 0xB7 (rounds left, the magazine's way) gone: runtime/locomotion.cpp then
plays the one reload for both and leaves the magazine to the game. Pack files never go into the repository."""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import long_weapon_reloads as L  # noqa: E402

BACK, GONE = (0xB0, 0xB1, 0xB2, 0xB4, 0xB5, 0xB6), (0xB3, 0xB7)


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    rows, ents, steps = L.read_move(sys.argv[1])
    orows, oents, osteps = L.read_move(sys.argv[2])
    old = {r[0]: (r, oents[struct.unpack_from(">H", r, 2)[0]], s) for r, s in zip(orows, osteps) if r[0] in BACK}
    assert len(old) == len(BACK) and not any(r[0] in GONE for r in orows), "the old one has no plain reloads"
    out, st, ents = [], [], list(ents)
    for r, s in zip(rows, steps):
        if r[0] in GONE:
            continue
        if r[0] in BACK:
            row, data, s = old[r[0]]
            r = row[:2] + struct.pack(">H", len(ents)) + row[4:]
            ents.append(data)
        out.append(r)
        st.append(s)
    L.write_move(sys.argv[3], out, ents, st)


if __name__ == "__main__":
    main()
