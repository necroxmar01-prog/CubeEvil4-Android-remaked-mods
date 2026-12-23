#!/usr/bin/env python3
"""A mod pack's weapon sounds (runtime/weapon_sound.cpp, patch 1010; wish of DevJunior, 23.12.2026: "los sonidos de las
armas") from a PC mod's wave banks (BIO4/snd/wepNN.xwb and pl00.xwb/.xsb, XACT 3, PCM 16 bit).

  weapon_sounds.py --banks BIO4/snd --disc 01=em/wep01.drs --disc 07=em/wep07.drs ... --out pack/sound/weapons.dat

The weapon banks come without their cue tables; KEYS says which wave is which sound number of the game's weapon block
(block 2: SndCall(2, no)). It was made by the lengths: a bank keeps the lengths of the disc's samples, and the order of
its waves is that of the sound numbers. The shot is a pair of equal waves (the disc's left and right voice, numbers 0
and 1): one stereo wave plays here for both, number 1 only comes chained to 0.

--disc: the player's own weapon archives, only read, to bring each wave to the loudness of the sample it replaces (the
loudest 30 ms, LOUDER times it); a sound without one gets the usual gain of its kind. Nothing of the disc goes into the
output, and no sound file belongs in the repository.

weapons.dat, little-endian: "WSD1", u32 waves, u32 keys; keys: u8 bank (weapon file number, 0 = pl00, block 1), u8
number, u16 wave, u16 gain (256 = 1), u16 flags (1 a shot: rings out when the weapon changes); waves: u32 offset, u32
frames, u32 channels; then 32 kHz 16 bit samples.
"""
import argparse
import os
import struct
import sys

import numpy as np

RATE = 32000
LOUDER = 1.12
SHOT = 1
# bank: {sound number: wave}; 0 the shot, 0x16 / 0x20 / 0x21 (2 / 7 on the long guns) the reload at its three levels
KEYS = {
    1: {0x00: 7, 0x16: 0, 0x20: 0, 0x21: 10},
    2: {0x00: 11, 0x02: 10, 0x16: 1, 0x20: 1, 0x21: 13},
    3: {0x00: 11, 0x17: 3, 0x16: 1, 0x02: 7, 0x20: 7, 0x03: 8, 0x21: 8},
    4: {0x00: 12, 0x18: 10, 0x16: 1, 0x20: 1, 0x21: 6},
    5: {0x00: 11, 0x16: 2, 0x20: 7, 0x21: 8},
    6: {0x00: 11, 0x16: 6, 0x20: 6, 0x21: 7, 0x18: 8},
    7: {0x00: 10, 0x07: 2, 0x20: 2, 0x21: 5, 0x02: 3},
    8: {0x00: 11, 0x02: 6, 0x20: 7, 0x21: 8, 0x04: 4},
    9: {0x00: 11, 0x02: 2, 0x20: 7, 0x21: 8, 0x04: 3},
    10: {0x00: 11, 0x02: 6, 0x20: 7, 0x21: 8},
    11: {0x00: 8, 0x04: 2},
    12: {0x00: 8, 0x02: 5, 0x20: 6, 0x21: 7},
    15: {0x00: 8},
    17: {0x00: 11, 0x18: 10, 0x16: 6, 0x20: 6, 0x21: 7},
    28: {0x01: 1},
    29: {0x00: 3, 0x04: 10},
    33: {0x00: 1, 0x07: 10, 0x02: 9},
    39: {0x00: 8, 0x04: 4},
    40: {0x00: 1, 0x02: 7},
    43: {0x00: 1, 0x02: 3},
    44: {0x00: 1, 0x16: 7, 0x20: 7, 0x21: 6},
}
# weapon files with the same weapon in another build (a stock, a scope): the bank they take
SAME = {18: 3, 20: 11, 21: 9, 24: 9, 31: 10, 32: 10, 38: 1, 47: 10}
AUTOMATIC = (11, 12, 20, 29, 39)
USUAL = {"shot": 0.42, "else": 0.30}  # the loudest 30 ms (rms, full scale 1) without the disc's sample


def wave_bank(path):
    b = open(path, "rb").read()
    if b[:4] != b"WBND":
        raise SystemExit("%s: no XACT wave bank" % path)
    seg = [struct.unpack_from("<II", b, 12 + 8 * i) for i in range(5)]
    n = struct.unpack_from("<I", b, seg[0][0] + 4)[0]
    size = struct.unpack_from("<I", b, seg[0][0] + 72)[0]
    out = []
    for i in range(n):
        _, fmt, at, length = struct.unpack_from("<4I", b, seg[1][0] + i * size)
        if fmt & 3 or not fmt >> 31:
            out.append(None)
            continue
        ch = (fmt >> 2) & 7
        d = np.frombuffer(b, "<i2", length // 2 // ch * ch, seg[4][0] + at).reshape(-1, ch) / 32768.0
        out.append(((fmt >> 5) & 0x3FFFF, d))
    return out


def loudest(a, rate):
    k = max(1, int(rate * 0.03))
    p = np.concatenate([[0.0], np.cumsum((a ** 2).mean(axis=1))])
    return 0.0 if len(p) <= k else float(np.sqrt(np.max(p[k:] - p[:-k]) / k))


def resample(a, rate):
    if rate == RATE:
        return a
    if rate > RATE:  # a windowed sinc before the step down (else the crack's top folds back)
        t = np.arange(-32, 33)
        h = np.sinc(t * RATE / rate) * np.blackman(65)
        h /= h.sum()
        a = np.stack([np.convolve(a[:, c], h, "same") for c in range(a.shape[1])], 1)
    x = np.arange(int(len(a) * RATE / rate)) * rate / RATE
    return np.stack([np.interp(x, np.arange(len(a)), a[:, c]) for c in range(a.shape[1])], 1)


def disc_samples(path):
    """{sound number: (rate, samples)} of a weapon archive's sound block"""
    raw = open(path, "rb").read()
    mark = b"\xca\xb6\xbe\x20" * 8
    i = raw.find(mark, 0x400)
    while i >= 0 and struct.unpack_from(">I", raw, i + 0x2C)[0] != 0x400:
        i = raw.find(mark, i + 4)
    if i < 0:
        raise SystemExit("%s: no sound block" % path)
    b = raw[i:]
    m = b[0x420:0x400 + struct.unpack_from(">I", b, 0x24)[0]]
    pcm = b[struct.unpack_from(">I", b, 0x4C)[0]:]
    n, wt_at, sit_at = struct.unpack_from(">3I", m, 0)
    w = m[wt_at:]
    h = struct.unpack_from(">6I", w, 0)
    out, done = {}, {}
    for no in range(n):
        s = struct.unpack_from(">H", m, sit_at + no * 24)[0]
        flag = struct.unpack_from(">H", m, sit_at + no * 24 + 22)[0]
        if flag & 0x8000 or not flag & 7:
            continue
        reg = struct.unpack_from(">H", w, h[1] + (s >> 8) * 256 + (s & 255) * 2)[0]
        smp = struct.unpack_from(">I", w, h[2] + reg * 24 + 20)[0]
        if smp not in done:
            _, rate, at, length, ad = struct.unpack_from(">HHIIH", w, h[4] + smp * 16)
            coef = struct.unpack_from(">16h", w, h[5] + ad * 46)
            data, x, y1, y2 = pcm[at // 2:], [], 0, 0
            for f in range((length + 13) // 14):
                fr = data[f * 8:f * 8 + 8]
                if len(fr) < 8:
                    break
                c1, c2, sc = coef[(fr[0] >> 4) * 2 & 15], coef[((fr[0] >> 4) * 2 + 1) & 15], 1 << (fr[0] & 15)
                for k in range(14):
                    v = fr[1 + k // 2] >> (0 if k & 1 else 4) & 15
                    v = v - 16 if v > 7 else v
                    y = max(-32768, min(32767, ((v * sc << 11) + 1024 + c1 * y1 + c2 * y2) >> 11))
                    x.append(y)
                    y2, y1 = y1, y
            done[smp] = (rate, np.array(x[:length], float)[:, None] / 32768.0)
        out[no] = done[smp]
    return out


def shaped(a, shot, longest):
    """no silence before a shot, no silent tail, at most `longest` seconds"""
    p = np.abs(a).max(axis=1)
    if shot:
        a = a[max(0, int(np.argmax(p > p.max() * 0.03)) - 64):]
        p = np.abs(a).max(axis=1)
    on = np.nonzero(p > p.max() * 0.006)[0]
    end = min(len(a), int(on[-1]) + 800, int(longest * RATE))
    a = a[:end].copy()
    fade = min(len(a) // 3 if shot else 640, int(0.6 * RATE))
    a[-fade:] *= (np.linspace(1, 0, fade) ** 2)[:, None]
    if a.shape[1] == 2 and np.sqrt(((a[:, 0] - a[:, 1]) ** 2).mean()) < 0.06 * np.sqrt((a ** 2).mean()):  # mono
        a = a[:, :1]
    return a


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--banks", required=True)
    ap.add_argument("--disc", action="append", default=[], metavar="NN=FILE")
    ap.add_argument("--player", action="append", default=[], metavar="NO=WAVE", help="block 1 numbers from pl00.xwb")
    ap.add_argument("--player-disc", help="pl00.drs, for their loudness")
    ap.add_argument("--out", required=True)
    o = ap.parse_args()
    disc = {int(k): disc_samples(f) for k, f in (s.split("=", 1) for s in o.disc)}
    keys = dict(KEYS)
    if o.player:
        keys[0] = {int(k, 0): int(v) for k, v in (s.split("=") for s in o.player)}
        if o.player_disc:
            disc[0] = disc_samples(o.player_disc)
    waves, rows, seen = [], [], {}
    for bank in sorted(keys):
        x = wave_bank(os.path.join(o.banks, "pl00.xwb" if bank == 0 else "wep%02d.xwb" % bank))
        for no, k in sorted(keys[bank].items()):
            if x[k] is None:
                raise SystemExit("bank %d wave %d is not 16-bit PCM" % (bank, k))
            shot = no == 0 and bank != 28 or bank == 0
            rate, a = x[k]
            key = (a.tobytes(), shot)
            if key not in seen:
                w = shaped(resample(a, rate), shot, (1.1 if bank in AUTOMATIC else 3.2) if shot else 4.0)
                seen[key] = len(waves)
                waves.append(w)
            w = waves[seen[key]]
            ref = disc.get(bank, {}).get(no)
            want = LOUDER * loudest(ref[1], ref[0]) if ref else USUAL["shot" if shot else "else"]
            gain = min(1.0, want / max(loudest(w, RATE), 1e-6))
            rows.append((bank, no, seen[key], int(gain * 256 + 0.5), SHOT if shot else 0))
            print("bank %2d no %02x: wave %2d %5.2f s %d ch gain %.2f%s" % (
                bank, no, k, len(w) / RATE, w.shape[1], gain, "" if ref else "  (no disc sample)"))
    for a, b in SAME.items():
        if a not in keys:
            rows += [(a,) + r[1:] for r in rows if r[0] == b]
    rows.sort()
    at = 12 + 8 * len(rows) + 12 * len(waves)
    head = b"WSD1" + struct.pack("<II", len(waves), len(rows)) + b"".join(struct.pack("<BBHHH", *r) for r in rows)
    body = b""
    for w in waves:
        head += struct.pack("<III", at + len(body), len(w), w.shape[1])
        body += np.clip(np.round(w * 32767), -32768, 32767).astype("<i2").tobytes()
    os.makedirs(os.path.dirname(os.path.abspath(o.out)), exist_ok=True)
    with open(o.out, "wb") as f:
        f.write(head + body)
    print("%s: %d waves, %d keys, %.1f MB" % (o.out, len(waves), len(rows), (len(head) + len(body)) / 1e6))


if __name__ == "__main__":
    sys.exit(main())
