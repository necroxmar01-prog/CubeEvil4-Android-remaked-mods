#!/usr/bin/env python3
"""The words of the title's own menu (runtime/title_menu.cpp, title_scene_draw.h; DevJunior's picture of 27.12.2026) in the app's
languages, one picture a language: port/whole/data/title-words.bin; those of the options (runtime/options_menu.cpp) the same way:
port/whole/data/option-words.bin, when OUT is called so; those of the saved games: card-words.bin.

  title_words.py MONTSERRAT.ttf NOTO_CJK.ttc NOTO_DEVANAGARI.ttf NOTO_ARABIC.ttf OUT.bin [PREVIEW.png] [SPECIAL_ELITE.ttf]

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


# the list of saved games (runtime/card_list.cpp; DevJunior's picture of 27.12.2026): enum kC... in title_scene_draw.h has the
# same order. The heading and the slots' numbers in a typewriter's letters (Special Elite, Apache 2.0) where it has them.
CARD_KEYS = ("head B0 B1 B2 B3 B4 B5 B6 B7 B8 B9 B[ B] "
             "chapter final ended typewriter cleared T0 T1 T2 T3 T4 T5 T6 T7 T8 T9 T- "
             "load save mission place date saves time round level gold slots village castle island easy normal pro berserker last empty bad "
             "hload hsave hback m0 m1 m2 m3 m4 m5 m6 m7 m8 m9 m10 m11 m12 m13 S0 S1 S2 S3 S4 S5 S6 S7 S8 S9 S: S/ S, S\u00b7 SA SB").split()
C = {
    "en": """SAVED GAMES|CHAPTER|FINAL CHAPTER|END OF CHAPTER|TYPEWRITER|GAME COMPLETED
Choose the game to load|Choose where to save|Mission:|Place:|Date:|Saves:|Time:|Round:|Difficulty:|Pesetas:|Slot:|Village|Castle|Island|EASY|NORMAL|PROFESSIONAL|BERSERKER|LATEST SAVE|Empty slot|Damaged file|LOAD|SAVE|BACK
Search the village for Ashley|Cross the valley|Reach the church by the lake|Rescue Ashley from the church|Hold out in the cabin|Get out of the village|Get through the castle|Find Ashley|Cross the mines|Cross the ruins|Defeat Salazar|Escape with Ashley|Defeat Krauser|Defeat Saddler""",
    "es": """PARTIDAS GUARDADAS|CAPÍTULO|CAPÍTULO FINAL|FIN DE CAPÍTULO|MÁQUINA DE ESCRIBIR|JUEGO COMPLETADO
Elige la partida que quieres cargar|Elige dónde guardar|Misión:|Ubicación:|Fecha:|Guardados:|Tiempo:|Ronda:|Dificultad:|Pesetas:|Ranura:|Pueblo|Castillo|Isla|FÁCIL|NORMAL|PROFESIONAL|BERSERKER|ÚLTIMO GUARDADO|Ranura vacía|Archivo dañado|CARGAR|GUARDAR|VOLVER
Buscar a Ashley en el pueblo|Cruzar el valle|Llegar a la iglesia junto al lago|Rescatar a Ashley de la iglesia|Resistir en la cabaña|Salir del pueblo|Atravesar el castillo|Encontrar a Ashley|Cruzar las minas|Cruzar las ruinas|Derrotar a Salazar|Escapar con Ashley|Derrotar a Krauser|Derrotar a Saddler""",
    "de": """GESPEICHERTE SPIELE|KAPITEL|LETZTES KAPITEL|KAPITELENDE|SCHREIBMASCHINE|SPIEL BEENDET
Welches Spiel soll geladen werden?|Wo soll gespeichert werden?|Auftrag:|Ort:|Datum:|Gespeichert:|Zeit:|Runde:|Schwierigkeit:|Peseten:|Platz:|Dorf|Burg|Insel|LEICHT|NORMAL|PROFI|BERSERKER|ZULETZT GESPEICHERT|Leerer Platz|Beschädigte Datei|LADEN|SPEICHERN|ZURÜCK
Ashley im Dorf suchen|Das Tal durchqueren|Die Kirche am See erreichen|Ashley aus der Kirche retten|In der Hütte standhalten|Das Dorf verlassen|Durch die Burg gelangen|Ashley finden|Die Minen durchqueren|Die Ruinen durchqueren|Salazar besiegen|Mit Ashley fliehen|Krauser besiegen|Saddler besiegen""",
    "fr": """PARTIES SAUVEGARDÉES|CHAPITRE|CHAPITRE FINAL|FIN DU CHAPITRE|MACHINE À ÉCRIRE|JEU TERMINÉ
Choisissez la partie à charger|Choisissez où sauvegarder|Mission :|Lieu :|Date :|Sauvegardes :|Temps :|Tour :|Difficulté :|Pesetas :|Emplacement :|Village|Château|Île|FACILE|NORMAL|PROFESSIONNEL|BERSERKER|DERNIÈRE SAUVEGARDE|Emplacement vide|Fichier endommagé|CHARGER|SAUVEGARDER|RETOUR
Chercher Ashley au village|Traverser la vallée|Atteindre l'église près du lac|Sauver Ashley de l'église|Tenir bon dans la cabane|Quitter le village|Traverser le château|Retrouver Ashley|Traverser les mines|Traverser les ruines|Vaincre Salazar|S'échapper avec Ashley|Vaincre Krauser|Vaincre Saddler""",
    "it": """PARTITE SALVATE|CAPITOLO|CAPITOLO FINALE|FINE CAPITOLO|MACCHINA DA SCRIVERE|GIOCO COMPLETATO
Scegli la partita da caricare|Scegli dove salvare|Missione:|Luogo:|Data:|Salvataggi:|Tempo:|Round:|Difficoltà:|Pesetas:|Slot:|Villaggio|Castello|Isola|FACILE|NORMALE|PROFESSIONISTA|BERSERKER|ULTIMO SALVATAGGIO|Slot vuoto|File danneggiato|CARICA|SALVA|INDIETRO
Cercare Ashley nel villaggio|Attraversare la valle|Raggiungere la chiesa sul lago|Salvare Ashley dalla chiesa|Resistere nella capanna|Lasciare il villaggio|Attraversare il castello|Trovare Ashley|Attraversare le miniere|Attraversare le rovine|Sconfiggere Salazar|Fuggire con Ashley|Sconfiggere Krauser|Sconfiggere Saddler""",
    "pt": """JOGOS SALVOS|CAPÍTULO|CAPÍTULO FINAL|FIM DO CAPÍTULO|MÁQUINA DE ESCREVER|JOGO CONCLUÍDO
Escolha o jogo para carregar|Escolha onde salvar|Missão:|Local:|Data:|Salvos:|Tempo:|Rodada:|Dificuldade:|Pesetas:|Espaço:|Vila|Castelo|Ilha|FÁCIL|NORMAL|PROFISSIONAL|BERSERKER|ÚLTIMO SALVO|Espaço vazio|Arquivo danificado|CARREGAR|SALVAR|VOLTAR
Procurar Ashley na vila|Atravessar o vale|Chegar à igreja junto ao lago|Resgatar Ashley da igreja|Resistir na cabana|Sair da vila|Atravessar o castelo|Encontrar Ashley|Atravessar as minas|Atravessar as ruínas|Derrotar Salazar|Escapar com Ashley|Derrotar Krauser|Derrotar Saddler""",
    "ru": """СОХРАНЕНИЯ|ГЛАВА|ПОСЛЕДНЯЯ ГЛАВА|КОНЕЦ ГЛАВЫ|ПИШУЩАЯ МАШИНКА|ИГРА ПРОЙДЕНА
Выберите игру для загрузки|Выберите место для сохранения|Задача:|Место:|Дата:|Сохранений:|Время:|Раунд:|Сложность:|Песеты:|Ячейка:|Деревня|Замок|Остров|ЛЕГКО|НОРМАЛЬНО|ПРОФЕССИОНАЛ|БЕРСЕРК|ПОСЛЕДНЕЕ|Пустая ячейка|Файл повреждён|ЗАГРУЗИТЬ|СОХРАНИТЬ|НАЗАД
Найти Эшли в деревне|Пересечь долину|Добраться до церкви у озера|Спасти Эшли из церкви|Продержаться в хижине|Выбраться из деревни|Пройти через замок|Найти Эшли|Пройти через шахты|Пройти через руины|Победить Салазара|Сбежать вместе с Эшли|Победить Краузера|Победить Сэддлера""",
    "in": """GAME TERSIMPAN|BAB|BAB TERAKHIR|AKHIR BAB|MESIN KETIK|GAME TAMAT
Pilih game yang akan dimuat|Pilih tempat menyimpan|Misi:|Lokasi:|Tanggal:|Simpanan:|Waktu:|Ronde:|Kesulitan:|Peseta:|Slot:|Desa|Kastel|Pulau|MUDAH|NORMAL|PROFESIONAL|BERSERKER|SIMPANAN TERBARU|Slot kosong|Berkas rusak|MUAT|SIMPAN|KEMBALI
Cari Ashley di desa|Seberangi lembah|Capai gereja di tepi danau|Selamatkan Ashley dari gereja|Bertahan di pondok|Tinggalkan desa|Lewati kastel|Temukan Ashley|Lewati tambang|Lewati reruntuhan|Kalahkan Salazar|Kabur bersama Ashley|Kalahkan Krauser|Kalahkan Saddler""",
    "hi": """सहेजे गए खेल|अध्याय|अंतिम अध्याय|अध्याय समाप्त|टाइपराइटर|खेल पूरा हुआ
लोड करने के लिए खेल चुनें|सहेजने की जगह चुनें|मिशन|स्थान|तारीख|सेव|समय|राउंड|कठिनाई|पेसेटा|स्लॉट|गाँव|किला|द्वीप|आसान|सामान्य|प्रोफ़ेशनल|बर्सर्कर|आखिरी सेव|खाली स्लॉट|खराब फ़ाइल|लोड करें|सहेजें|वापस
गाँव में एश्ली को खोजें|घाटी पार करें|झील के पास के चर्च तक पहुँचें|चर्च से एश्ली को बचाएँ|झोपड़ी में डटे रहें|गाँव से निकलें|किले को पार करें|एश्ली को खोजें|खदानें पार करें|खंडहर पार करें|सालाज़ार को हराएँ|एश्ली के साथ भागें|क्राउज़र को हराएँ|सैडलर को हराएँ""",
    "zh": """已保存的游戏|章节|最终章|章节结束|打字机|游戏通关
选择要读取的存档|选择保存位置|任务：|地点：|日期：|保存次数：|时间：|周目：|难度：|比塞塔：|栏位：|村庄|城堡|岛屿|简单|普通|专业|狂战士|最近存档|空栏位|文件损坏|读取|保存|返回
在村庄寻找阿什莉|穿过山谷|前往湖边的教堂|从教堂救出阿什莉|坚守小屋|离开村庄|穿过城堡|找到阿什莉|穿过矿坑|穿过遗迹|击败萨拉扎|与阿什莉一起逃离|击败克劳瑟|击败萨德勒""",
    "ar": """الألعاب المحفوظة|الفصل|الفصل الأخير|نهاية الفصل|آلة كاتبة|اكتملت اللعبة
اختر اللعبة المراد تحميلها|اختر مكان الحفظ|المهمة|المكان|التاريخ|مرات الحفظ|الوقت|الجولة|الصعوبة|بيزيتا|الخانة|القرية|القلعة|الجزيرة|سهل|عادي|محترف|بيرسيركر|آخر حفظ|خانة فارغة|ملف تالف|تحميل|حفظ|رجوع
البحث عن آشلي في القرية|عبور الوادي|الوصول إلى الكنيسة قرب البحيرة|إنقاذ آشلي من الكنيسة|الصمود في الكوخ|مغادرة القرية|عبور القلعة|العثور على آشلي|عبور المناجم|عبور الأنقاض|هزيمة سالازار|الهروب مع آشلي|هزيمة كراوزر|هزيمة سادلر""",
}


def card(text):
    a, b, c = text.split("\n")
    head, rest = a.split("|", 1)
    return "|".join([head, *"0123456789[]", rest, *"0123456789-", b, c, *"0123456789:/,\u00b7AB"])


W = 1024


def main():
    mont, cjk, deva, arab, out = sys.argv[1:6]
    of_options, of_card = "option-words" in out, "card-words" in out
    keys = OPTION_KEYS if of_options else KEYS
    texts = {k: options(v) for k, v in O.items()} if of_options else {k: v + "|" + BY for k, v in T.items()}
    if of_card:
        keys, texts = CARD_KEYS, {k: card(v) for k, v in C.items()}
    first_small = CARD_KEYS.index("load")

    def style(key, lang, text):
        """pixels an em, and the font: the card's three kinds of letters"""
        if not of_card:
            size = SMALL if key in smalls else BIG
            return size, font(lang, text, size)
        if key == "head" or key[0] == "B":
            old = ImageFont.truetype(sys.argv[7], 52)
            has = TTFont(sys.argv[7]).getBestCmap()
            return 52, old if all(ord(c) in has for c in text) else font(lang, text, 48)
        size = 29 if keys.index(key) >= first_small else 38
        f = font(lang, text, size)
        if all(ord(c) < 0x530 for c in text):
            f.set_variation_by_axes([600 if size == 38 or text.endswith(":") else 500])
        return size, f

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
            size, f = style(key, lang, text)
            high = int(size * 1.6) // 2 * 2
            x0, _, x1, _ = f.getbbox(text, anchor="ls")
            wide = x1 - x0 + 4
            if of_card and len(text) == 1 and key[0] in "BTS":  # (a figure keeps its own room, so a number is set as the font would)
                x0, wide = 2, int(np.ceil(f.getlength(text)))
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
