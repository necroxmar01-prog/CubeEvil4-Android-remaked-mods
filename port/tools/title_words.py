#!/usr/bin/env python3
"""The words of the title's own menu (runtime/title_menu.cpp, title_scene_draw.h; DevJunior's picture of 27.12.2026) in the app's
languages, one picture a language: port/whole/data/title-words.bin.

  title_words.py MONTSERRAT.ttf NOTO_CJK.ttc NOTO_DEVANAGARI.ttf NOTO_ARABIC.ttf OUT.bin [PREVIEW.png]

Fonts: Montserrat, Noto Sans (all SIL OFL 1.1); needs Pillow with raqm (Arabic and Hindi are joined by it). The file: "TSW1", the
languages (u32 little-endian), the words a language (u32), then per language its code (4 bytes), the picture's width and height
(u16 each), its bytes and packed bytes (u32 each), 1 for right to left (u32), a box a word (x, y, w, h: u16 each) and the
picture: I4 as the graphics chip reads it, deflated. A box is as high as its line, the baseline at the same place in each.
"""
import struct
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont

BIG, SMALL = 44, 27          # pixels an em: the rows; the badge, the heading, the line below the lettering
KEYS = "new coop ada mercs load mods options exit berserker pro normal easy badge level by".split()
SMALLS = ("badge", "level", "by")
BY = "CubeEvil4 by Andiweli  ·  Mods by DevParalax"  # (DevJunior: "También agréga a Andiweli")
T = {
    "en": "NEW GAME|CO-OP|ASSIGNMENT ADA|THE MERCENARIES|LOAD GAME|MODS|OPTIONS|EXIT|BERSERKER|PROFESSIONAL|NORMAL|EASY|NEW|DIFFICULTY",
    "es": "INICIO|COOPERATIVO|ASSIGNMENT ADA|LOS MERCENARIOS|CARGAR PARTIDA|MODS|OPCIONES|SALIR|BERSERKER|PROFESIONAL|NORMAL|FÁCIL|NUEVO|DIFICULTAD",
    "de": "NEUES SPIEL|KOOPERATIV|ASSIGNMENT ADA|THE MERCENARIES|SPIEL LADEN|MODS|OPTIONEN|BEENDEN|BERSERKER|PROFI|NORMAL|LEICHT|NEU|SCHWIERIGKEIT",
    "fr": "NOUVELLE PARTIE|COOPÉRATIF|ASSIGNMENT ADA|LES MERCENAIRES|CHARGER|MODS|OPTIONS|QUITTER|BERSERKER|PROFESSIONNEL|NORMAL|FACILE|NOUVEAU|DIFFICULTÉ",
    "it": "NUOVA PARTITA|COOPERATIVA|ASSIGNMENT ADA|I MERCENARI|CARICA PARTITA|MOD|OPZIONI|ESCI|BERSERKER|PROFESSIONISTA|NORMALE|FACILE|NOVITÀ|DIFFICOLTÀ",
    "pt": "NOVO JOGO|COOPERATIVO|ASSIGNMENT ADA|OS MERCENÁRIOS|CARREGAR JOGO|MODS|OPÇÕES|SAIR|BERSERKER|PROFISSIONAL|NORMAL|FÁCIL|NOVO|DIFICULDADE",
    "ru": "НОВАЯ ИГРА|КООПЕРАТИВ|ASSIGNMENT ADA|НАЁМНИКИ|ЗАГРУЗИТЬ|МОДЫ|НАСТРОЙКИ|ВЫХОД|БЕРСЕРК|ПРОФЕССИОНАЛ|НОРМАЛЬНО|ЛЕГКО|НОВОЕ|СЛОЖНОСТЬ",
    "in": "GAME BARU|KOOPERATIF|ASSIGNMENT ADA|THE MERCENARIES|MUAT GAME|MOD|OPSI|KELUAR|BERSERKER|PROFESIONAL|NORMAL|MUDAH|BARU|TINGKAT KESULITAN",
    "hi": "नया खेल|को ऑप|ASSIGNMENT ADA|THE MERCENARIES|खेल लोड करें|मॉड|विकल्प|बाहर निकलें|बर्सर्कर|प्रोफ़ेशनल|सामान्य|आसान|नया|कठिनाई",
    "zh": "新游戏|双人合作|ASSIGNMENT ADA|佣兵模式|读取存档|模组|选项|退出|狂战士|专业|普通|简单|新|难度",
    "ar": "لعبة جديدة|لعب تعاوني|ASSIGNMENT ADA|المرتزقة|تحميل لعبة|التعديلات|الخيارات|خروج|بيرسيركر|محترف|عادي|سهل|جديد|الصعوبة",
}
W = 1024


def main():
    mont, cjk, deva, arab, out = sys.argv[1:6]

    def font(lang, text, size):
        if all(ord(c) < 0x530 for c in text):
            f = ImageFont.truetype(mont, size)
            f.set_variation_by_axes([600 if size == SMALL else 500])
            return f
        if lang == "zh":
            return ImageFont.truetype(cjk, size, index=2)  # (Noto Sans CJK SC)
        return ImageFont.truetype(deva if lang == "hi" else arab, size)

    langs, sheets = [], []
    for lang, line in T.items():
        words = line.split("|") + [BY]
        assert len(words) == len(KEYS), lang
        x = y = 0
        boxes, put, row = [], [], 0
        for key, text in zip(KEYS, words):
            size = SMALL if key in SMALLS else BIG
            f = font(lang, text, size)
            high = int(size * 1.6) // 2 * 2
            x0, _, x1, _ = f.getbbox(text, anchor="ls")
            wide = x1 - x0 + 4
            assert wide <= W
            if x + wide > W or high != row:
                x, y, row = 0, y + row, high
            boxes.append((x, y, wide, high))
            put.append((x + 2 - x0, y + int(high * .72), text, f))
            x += wide + 4
        h = (y + row + 7) // 8 * 8
        im = Image.new("L", (W, h))
        d = ImageDraw.Draw(im)
        for px, py, text, f in put:
            d.text((px, py), text, font=f, fill=255, anchor="ls")
        a = np.rint(np.asarray(im, np.float32) / 17).astype(np.uint8)
        b = a.reshape(h // 8, 8, W // 8, 8).swapaxes(1, 2).reshape(-1, 8, 8)
        raw = (b[..., 0::2] << 4 | b[..., 1::2]).tobytes()
        z = zlib.compress(raw, 9)
        z = z[2:-4]  # (the deflate stream alone, as title-scene.bin)
        langs.append(lang.encode().ljust(4, b"\0") + struct.pack("<HHIII", W, h, len(raw), len(z), lang == "ar")
                     + b"".join(struct.pack("<4H", *q) for q in boxes) + z)
        sheets.append(im)
    data = b"TSW1" + struct.pack("<II", len(langs), len(KEYS)) + b"".join(langs)
    open(out, "wb").write(data)
    print(len(data), "bytes,", len(langs), "languages, up to", max(s.height for s in sheets), "rows")
    if len(sys.argv) > 6:
        all_ = Image.new("L", (W, sum(s.height for s in sheets)))
        y = 0
        for s in sheets:
            all_.paste(s, (0, y))
            y += s.height
        all_.save(sys.argv[6])


main()
