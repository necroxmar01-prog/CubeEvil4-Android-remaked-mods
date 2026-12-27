#!/usr/bin/env python3
"""The words of the title's own menu (runtime/title_menu.cpp, title_scene_draw.h; DevJunior's picture of 27.12.2026) in the app's
languages, one picture a language: port/whole/data/title-words.bin; those of the options (runtime/options_menu.cpp) the same way:
port/whole/data/option-words.bin, when OUT is called so.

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
from fontTools.ttLib import TTFont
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

# the options (runtime/options_menu.cpp): enum kO... in title_scene_draw.h has the same order. The long lines are small.
OPTION_KEYS = ("options retryload retry load pad bright sound back totitle invert vibra knife yes no type1 type2 stereo mono dolby "
               "minus plus d0 d1 d2 d3 d4 d5 d6 d7 d8 d9 "
               "hretryload hpad hbright hsound hback hretry hload htotitle hinvert hvibra hknife hlevel hmode qretry qtotitle").split()
O = {
    "en": """OPTIONS|RETRY / LOAD|RETRY|LOAD GAME|CONTROLLER|BRIGHTNESS|SOUND|BACK|QUIT TO TITLE|INVERT Y AXIS|VIBRATION|KNIFE ACCESS|YES|NO|TYPE I|TYPE II|STEREO|MONO|DOLBY PRO LOGIC II
Go back to the last point or load a game.|Aiming, vibration and knife.|How bright the picture is.|How the sound is played.|Leave this screen.|Go back to the last point.|Load a game from the memory card.|End the game and return to the title.|Turns up and down round while you aim.|The controller shakes with the action.|How the knife is drawn.|Move left or right.|Press A to use it.|Go back to the last point?|End the game and return to the title?""",
    "es": """OPCIONES|REANUDAR / CARGAR|REANUDAR|CARGAR PARTIDA|MANDO|BRILLO|SONIDO|VOLVER|SALIR AL TÍTULO|EJE Y INVERTIDO|VIBRACIÓN|ACCESO AL CUCHILLO|SÍ|NO|TIPO I|TIPO II|ESTÉREO|MONO|DOLBY PRO LOGIC II
Vuelve al último punto o carga una partida.|Puntería, vibración y cuchillo.|Ajusta el brillo de la imagen.|Elige la modalidad de audio.|Salir de esta pantalla.|Vuelve al último punto de control.|Carga una partida de la Memory Card.|Termina la partida y vuelve al título.|Invierte arriba y abajo al apuntar.|El mando vibra con la acción.|Cómo se saca el cuchillo.|Mueve a izquierda o derecha.|Pulsa A para usarla.|¿Volver al último punto de control?|¿Terminar la partida y volver al título?""",
    "de": """OPTIONEN|NEUER VERSUCH / LADEN|NEUER VERSUCH|SPIEL LADEN|CONTROLLER|HELLIGKEIT|TON|ZURÜCK|ZUM TITEL|Y-ACHSE UMKEHREN|VIBRATION|MESSERZUGRIFF|JA|NEIN|TYP I|TYP II|STEREO|MONO|DOLBY PRO LOGIC II
Zurück zum letzten Punkt oder ein Spiel laden.|Zielen, Vibration und Messer.|Wie hell das Bild ist.|Wie der Ton ausgegeben wird.|Diese Seite verlassen.|Zurück zum letzten Punkt.|Ein Spiel von der Speicherkarte laden.|Das Spiel beenden und zum Titel zurück.|Vertauscht oben und unten beim Zielen.|Der Controller vibriert mit.|Wie das Messer gezogen wird.|Nach links oder rechts bewegen.|Mit A übernehmen.|Zurück zum letzten Punkt?|Das Spiel beenden und zum Titel zurück?""",
    "fr": """OPTIONS|REPRENDRE / CHARGER|REPRENDRE|CHARGER|MANETTE|LUMINOSITÉ|SON|RETOUR|QUITTER VERS LE TITRE|AXE Y INVERSÉ|VIBRATION|ACCÈS AU COUTEAU|OUI|NON|TYPE I|TYPE II|STÉRÉO|MONO|DOLBY PRO LOGIC II
Reprendre au dernier point ou charger une partie.|Visée, vibration et couteau.|Règle la luminosité de l'image.|Choisit la sortie du son.|Quitter cet écran.|Reprendre au dernier point.|Charger une partie de la carte mémoire.|Terminer la partie et revenir au titre.|Inverse haut et bas pendant la visée.|La manette vibre avec l'action.|Comment sortir le couteau.|Déplacez à gauche ou à droite.|Appuyez sur A pour l'utiliser.|Reprendre au dernier point ?|Terminer la partie et revenir au titre ?""",
    "it": """OPZIONI|RIPROVA / CARICA|RIPROVA|CARICA PARTITA|CONTROLLER|LUMINOSITÀ|AUDIO|INDIETRO|TORNA AL TITOLO|ASSE Y INVERTITO|VIBRAZIONE|ACCESSO AL COLTELLO|SÌ|NO|TIPO I|TIPO II|STEREO|MONO|DOLBY PRO LOGIC II
Torna all'ultimo punto o carica una partita.|Mira, vibrazione e coltello.|Regola la luminosità dell'immagine.|Scegli l'uscita audio.|Esci da questa schermata.|Torna all'ultimo punto.|Carica una partita dalla Memory Card.|Termina la partita e torna al titolo.|Inverte su e giù durante la mira.|Il controller vibra con l'azione.|Come si estrae il coltello.|Sposta a sinistra o a destra.|Premi A per usarla.|Tornare all'ultimo punto?|Terminare la partita e tornare al titolo?""",
    "pt": """OPÇÕES|CONTINUAR / CARREGAR|CONTINUAR|CARREGAR JOGO|CONTROLE|BRILHO|SOM|VOLTAR|SAIR PARA O TÍTULO|EIXO Y INVERTIDO|VIBRAÇÃO|ACESSO À FACA|SIM|NÃO|TIPO I|TIPO II|ESTÉREO|MONO|DOLBY PRO LOGIC II
Volta ao último ponto ou carrega um jogo.|Mira, vibração e faca.|Ajusta o brilho da imagem.|Escolhe a saída de som.|Sair desta tela.|Volta ao último ponto.|Carrega um jogo do Memory Card.|Termina o jogo e volta ao título.|Inverte cima e baixo ao mirar.|O controle vibra com a ação.|Como a faca é sacada.|Mova para a esquerda ou a direita.|Pressione A para usar.|Voltar ao último ponto?|Terminar o jogo e voltar ao título?""",
    "ru": """НАСТРОЙКИ|ЗАНОВО / ЗАГРУЗИТЬ|ЗАНОВО|ЗАГРУЗИТЬ|УПРАВЛЕНИЕ|ЯРКОСТЬ|ЗВУК|НАЗАД|ВЫЙТИ В МЕНЮ|ИНВЕРСИЯ ОСИ Y|ВИБРАЦИЯ|ДОСТУП К НОЖУ|ДА|НЕТ|ТИП I|ТИП II|СТЕРЕО|МОНО|DOLBY PRO LOGIC II
Вернуться к последней точке или загрузить игру.|Прицел, вибрация и нож.|Яркость изображения.|Режим вывода звука.|Выйти с этого экрана.|Вернуться к последней точке.|Загрузить игру с карты памяти.|Закончить игру и выйти в главное меню.|Меняет местами верх и низ при прицеливании.|Контроллер вибрирует во время действия.|Как достаётся нож.|Двигайте влево или вправо.|Нажмите A, чтобы выбрать.|Вернуться к последней точке?|Закончить игру и выйти в главное меню?""",
    "in": """OPSI|ULANGI / MUAT|ULANGI|MUAT GAME|KONTROLER|KECERAHAN|SUARA|KEMBALI|KELUAR KE JUDUL|BALIK SUMBU Y|GETARAN|AKSES PISAU|YA|TIDAK|TIPE I|TIPE II|STEREO|MONO|DOLBY PRO LOGIC II
Kembali ke titik terakhir atau muat game.|Bidikan, getaran, dan pisau.|Atur kecerahan gambar.|Pilih keluaran suara.|Keluar dari layar ini.|Kembali ke titik terakhir.|Muat game dari kartu memori.|Akhiri game dan kembali ke judul.|Membalik atas dan bawah saat membidik.|Kontroler bergetar mengikuti aksi.|Cara mengeluarkan pisau.|Geser ke kiri atau kanan.|Tekan A untuk memakainya.|Kembali ke titik terakhir?|Akhiri game dan kembali ke judul?""",
    "hi": """विकल्प|फिर से या लोड|फिर से|खेल लोड करें|कंट्रोलर|चमक|ध्वनि|वापस|टाइटल पर जाएँ|ऊपर नीचे उल्टा|कंपन|चाकू का तरीका|हाँ|नहीं|पहला|दूसरा|स्टीरियो|मोनो|DOLBY PRO LOGIC II
पिछले पॉइंट पर लौटें या खेल लोड करें।|निशाना कंपन और चाकू।|तस्वीर की चमक बदलें।|ध्वनि का प्रकार चुनें।|इस स्क्रीन से बाहर जाएँ।|पिछले पॉइंट पर लौटें।|मेमोरी कार्ड से खेल लोड करें।|खेल खत्म करके टाइटल पर लौटें।|निशाना लगाते समय ऊपर और नीचे उलट जाते हैं।|कंट्रोलर एक्शन के साथ कंपन करता है।|चाकू कैसे निकाला जाता है।|बाएँ या दाएँ ले जाएँ।|चुनने के लिए पुष्टि बटन दबाएँ।|पिछले पॉइंट पर लौटें|खेल खत्म करके टाइटल पर लौटें""",
    "zh": """选项|重试 / 读取|重试|读取存档|手柄|亮度|声音|返回|返回标题|Y轴反转|振动|小刀操作|是|否|类型 I|类型 II|立体声|单声道|DOLBY PRO LOGIC II
返回上一个检查点或读取存档。|瞄准、振动和小刀。|调整画面亮度。|选择声音输出方式。|离开此画面。|返回上一个检查点。|从记忆卡读取存档。|结束游戏并返回标题。|瞄准时上下颠倒。|手柄随动作振动。|拔出小刀的方式。|向左或向右移动。|按 A 键使用。|返回上一个检查点？|结束游戏并返回标题？""",
    "ar": """الخيارات|إعادة أو تحميل|إعادة|تحميل لعبة|وحدة التحكم|السطوع|الصوت|رجوع|الخروج إلى القائمة|عكس المحور الرأسي|الاهتزاز|استخدام السكين|نعم|لا|النوع الأول|النوع الثاني|ستيريو|أحادي|DOLBY PRO LOGIC II
العودة إلى آخر نقطة أو تحميل لعبة|التصويب والاهتزاز والسكين|ضبط سطوع الصورة|اختيار طريقة إخراج الصوت|مغادرة هذه الشاشة|العودة إلى آخر نقطة|تحميل لعبة من بطاقة الذاكرة|إنهاء اللعبة والعودة إلى القائمة|يعكس الأعلى والأسفل أثناء التصويب|تهتز وحدة التحكم مع الحركة|طريقة إخراج السكين|حرّك يمينًا أو يسارًا|اضغط زر التأكيد للاستخدام|العودة إلى آخر نقطة؟|إنهاء اللعبة والعودة إلى القائمة؟""",
}


def options(text):
    big, small = text.split("\n")
    return "|".join([big, "\u2212|+|0|1|2|3|4|5|6|7|8|9", small])


W = 1024


def main():
    mont, cjk, deva, arab, out = sys.argv[1:6]
    of_options = "option-words" in out
    keys = OPTION_KEYS if of_options else KEYS
    texts = {k: options(v) for k, v in O.items()} if of_options else {k: v + "|" + BY for k, v in T.items()}
    smalls = [k for k in OPTION_KEYS if len(k) > 2 and k[0] in "hq"] if of_options else SMALLS

    def font(lang, text, size):
        if all(ord(c) < 0x530 or c == "\u2212" for c in text):
            f = ImageFont.truetype(mont, size)
            f.set_variation_by_axes([600 if size == SMALL else 500])
            return f
        if lang == "zh":
            return ImageFont.truetype(cjk, size, index=2)  # (Noto Sans CJK SC)
        name = deva if lang == "hi" else arab
        missing = {c for c in text if ord(c) not in TTFont(name).getBestCmap()}
        if missing:
            print(lang, text, "without", missing)
        return ImageFont.truetype(name, size)

    langs, sheets = [], []
    for lang, line in texts.items():
        words = line.split("|")
        assert len(words) == len(keys), (lang, len(words))
        x = y = 0
        boxes, put, row = [], [], 0
        for key, text in zip(keys, words):
            size = SMALL if key in smalls else BIG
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
        assert h <= 1024, (lang, h)
        langs.append(lang.encode().ljust(4, b"\0") + struct.pack("<HHIII", W, h, len(raw), len(z), lang == "ar")
                     + b"".join(struct.pack("<4H", *q) for q in boxes) + z)
        sheets.append(im)
    data = b"TSW1" + struct.pack("<II", len(langs), len(keys)) + b"".join(langs)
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
