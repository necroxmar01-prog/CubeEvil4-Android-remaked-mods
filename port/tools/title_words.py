#!/usr/bin/env python3
"""The words of the title's own menu (runtime/title_menu.cpp, title_scene_draw.h; DevJunior's picture of 27.12.2026) in the app's
languages, one picture a language: port/whole/data/title-words.bin; those of the options (runtime/options_menu.cpp) the same way:
port/whole/data/option-words.bin, when OUT is called so; those of the saved games: card-words.bin.

  title_words.py MONTSERRAT.ttf NOTO_CJK.ttc NOTO_DEVANAGARI.ttf NOTO_ARABIC.ttf OUT.bin [PREVIEW.png SERIF.ttf BOLD.ttf MEDIUM.ttf REGULAR.ttf]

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
               "hretryload hpad hbright hsound hback hretry hload htotitle hinvert hvibra hknife hlevel hmode qretry qtotitle shortcut hpick hassign hchange hremove").split()
O = {
    "en": """OPTIONS|RETRY / LOAD|RETRY|LOAD GAME|CONTROLLER|BRIGHTNESS|SOUND|BACK|QUIT TO TITLE|INVERT Y AXIS|VIBRATION|KNIFE ACCESS|YES|NO|TYPE I|TYPE II|STEREO|MONO|DOLBY PRO LOGIC II
Go back to the last point or load a game.|Aiming, vibration and knife.|How bright the picture is.|How the sound is played.|Leave this screen.|Go back to the last point.|Load a game from the memory card.|End the game and return to the title.|Turns up and down round while you aim.|The controller shakes with the action.|How the knife is drawn.|Move left or right.|Press A to use it.|Go back to the last point?|End the game and return to the title?|SHORTCUT|Press a direction, again for the outer place. A sets it.|Set a shortcut|Change or remove shortcut|A removes it. Another direction moves it.""",
    "es": """OPCIONES|REANUDAR / CARGAR|REANUDAR|CARGAR PARTIDA|MANDO|BRILLO|SONIDO|VOLVER|SALIR AL TÍTULO|EJE Y INVERTIDO|VIBRACIÓN|ACCESO AL CUCHILLO|SÍ|NO|TIPO I|TIPO II|ESTÉREO|MONO|DOLBY PRO LOGIC II
Vuelve al último punto o carga una partida.|Puntería, vibración y cuchillo.|Ajusta el brillo de la imagen.|Elige la modalidad de audio.|Salir de esta pantalla.|Vuelve al último punto de control.|Carga una partida de la Memory Card.|Termina la partida y vuelve al título.|Invierte arriba y abajo al apuntar.|El mando vibra con la acción.|Cómo se saca el cuchillo.|Mueve a izquierda o derecha.|Pulsa A para usarla.|¿Volver al último punto de control?|¿Terminar la partida y volver al título?|ACCESO RÁPIDO|Pulsa una dirección, otra vez para el de afuera. A lo asigna.|Asignar acceso rápido|Cambiar o quitar acceso rápido|A lo quita de la cruceta. Otra dirección lo mueve.""",
    "de": """OPTIONEN|NEUER VERSUCH / LADEN|NEUER VERSUCH|SPIEL LADEN|CONTROLLER|HELLIGKEIT|TON|ZURÜCK|ZUM TITEL|Y-ACHSE UMKEHREN|VIBRATION|MESSERZUGRIFF|JA|NEIN|TYP I|TYP II|STEREO|MONO|DOLBY PRO LOGIC II
Zurück zum letzten Punkt oder ein Spiel laden.|Zielen, Vibration und Messer.|Wie hell das Bild ist.|Wie der Ton ausgegeben wird.|Diese Seite verlassen.|Zurück zum letzten Punkt.|Ein Spiel von der Speicherkarte laden.|Das Spiel beenden und zum Titel zurück.|Vertauscht oben und unten beim Zielen.|Der Controller vibriert mit.|Wie das Messer gezogen wird.|Nach links oder rechts bewegen.|Mit A übernehmen.|Zurück zum letzten Punkt?|Das Spiel beenden und zum Titel zurück?|SCHNELLZUGRIFF|Richtung drücken, nochmals für den äußeren Platz. A legt fest.|Schnellzugriff festlegen|Schnellzugriff ändern oder entfernen|A entfernt ihn. Eine andere Richtung verschiebt ihn.""",
    "fr": """OPTIONS|REPRENDRE / CHARGER|REPRENDRE|CHARGER|MANETTE|LUMINOSITÉ|SON|RETOUR|QUITTER VERS LE TITRE|AXE Y INVERSÉ|VIBRATION|ACCÈS AU COUTEAU|OUI|NON|TYPE I|TYPE II|STÉRÉO|MONO|DOLBY PRO LOGIC II
Reprendre au dernier point ou charger une partie.|Visée, vibration et couteau.|Règle la luminosité de l'image.|Choisit la sortie du son.|Quitter cet écran.|Reprendre au dernier point.|Charger une partie de la carte mémoire.|Terminer la partie et revenir au titre.|Inverse haut et bas pendant la visée.|La manette vibre avec l'action.|Comment sortir le couteau.|Déplacez à gauche ou à droite.|Appuyez sur A pour l'utiliser.|Reprendre au dernier point ?|Terminer la partie et revenir au titre ?|RACCOURCI|Appuyez sur une direction, deux fois pour l'extérieur. A valide.|Définir un raccourci|Changer ou retirer le raccourci|A le retire. Une autre direction le déplace.""",
    "it": """OPZIONI|RIPROVA / CARICA|RIPROVA|CARICA PARTITA|CONTROLLER|LUMINOSITÀ|AUDIO|INDIETRO|TORNA AL TITOLO|ASSE Y INVERTITO|VIBRAZIONE|ACCESSO AL COLTELLO|SÌ|NO|TIPO I|TIPO II|STEREO|MONO|DOLBY PRO LOGIC II
Torna all'ultimo punto o carica una partita.|Mira, vibrazione e coltello.|Regola la luminosità dell'immagine.|Scegli l'uscita audio.|Esci da questa schermata.|Torna all'ultimo punto.|Carica una partita dalla Memory Card.|Termina la partita e torna al titolo.|Inverte su e giù durante la mira.|Il controller vibra con l'azione.|Come si estrae il coltello.|Sposta a sinistra o a destra.|Premi A per usarla.|Tornare all'ultimo punto?|Terminare la partita e tornare al titolo?|SCORCIATOIA|Premi una direzione, di nuovo per quella esterna. A conferma.|Imposta scorciatoia|Cambia o togli scorciatoia|A la toglie. Un'altra direzione la sposta.""",
    "pt": """OPÇÕES|CONTINUAR / CARREGAR|CONTINUAR|CARREGAR JOGO|CONTROLE|BRILHO|SOM|VOLTAR|SAIR PARA O TÍTULO|EIXO Y INVERTIDO|VIBRAÇÃO|ACESSO À FACA|SIM|NÃO|TIPO I|TIPO II|ESTÉREO|MONO|DOLBY PRO LOGIC II
Volta ao último ponto ou carrega um jogo.|Mira, vibração e faca.|Ajusta o brilho da imagem.|Escolhe a saída de som.|Sair desta tela.|Volta ao último ponto.|Carrega um jogo do Memory Card.|Termina o jogo e volta ao título.|Inverte cima e baixo ao mirar.|O controle vibra com a ação.|Como a faca é sacada.|Mova para a esquerda ou a direita.|Pressione A para usar.|Voltar ao último ponto?|Terminar o jogo e voltar ao título?|ATALHO|Pressione uma direção, de novo para o de fora. A define.|Definir atalho|Mudar ou remover atalho|A remove. Outra direção move.""",
    "ru": """НАСТРОЙКИ|ЗАНОВО / ЗАГРУЗИТЬ|ЗАНОВО|ЗАГРУЗИТЬ|УПРАВЛЕНИЕ|ЯРКОСТЬ|ЗВУК|НАЗАД|ВЫЙТИ В МЕНЮ|ИНВЕРСИЯ ОСИ Y|ВИБРАЦИЯ|ДОСТУП К НОЖУ|ДА|НЕТ|ТИП I|ТИП II|СТЕРЕО|МОНО|DOLBY PRO LOGIC II
Вернуться к последней точке или загрузить игру.|Прицел, вибрация и нож.|Яркость изображения.|Режим вывода звука.|Выйти с этого экрана.|Вернуться к последней точке.|Загрузить игру с карты памяти.|Закончить игру и выйти в главное меню.|Меняет местами верх и низ при прицеливании.|Контроллер вибрирует во время действия.|Как достаётся нож.|Двигайте влево или вправо.|Нажмите A, чтобы выбрать.|Вернуться к последней точке?|Закончить игру и выйти в главное меню?|БЫСТРЫЙ ДОСТУП|Нажмите направление, ещё раз для внешнего. A назначает.|Назначить быстрый доступ|Изменить или убрать быстрый доступ|A убирает. Другое направление переносит.""",
    "in": """OPSI|ULANGI / MUAT|ULANGI|MUAT GAME|KONTROLER|KECERAHAN|SUARA|KEMBALI|KELUAR KE JUDUL|BALIK SUMBU Y|GETARAN|AKSES PISAU|YA|TIDAK|TIPE I|TIPE II|STEREO|MONO|DOLBY PRO LOGIC II
Kembali ke titik terakhir atau muat game.|Bidikan, getaran, dan pisau.|Atur kecerahan gambar.|Pilih keluaran suara.|Keluar dari layar ini.|Kembali ke titik terakhir.|Muat game dari kartu memori.|Akhiri game dan kembali ke judul.|Membalik atas dan bawah saat membidik.|Kontroler bergetar mengikuti aksi.|Cara mengeluarkan pisau.|Geser ke kiri atau kanan.|Tekan A untuk memakainya.|Kembali ke titik terakhir?|Akhiri game dan kembali ke judul?|PINTASAN|Tekan satu arah, sekali lagi untuk yang luar. A menetapkan.|Atur pintasan|Ubah atau hapus pintasan|A menghapusnya. Arah lain memindahkannya.""",
    "hi": """विकल्प|फिर से या लोड|फिर से|खेल लोड करें|कंट्रोलर|चमक|ध्वनि|वापस|टाइटल पर जाएँ|ऊपर नीचे उल्टा|कंपन|चाकू का तरीका|हाँ|नहीं|पहला|दूसरा|स्टीरियो|मोनो|DOLBY PRO LOGIC II
पिछले पॉइंट पर लौटें या खेल लोड करें।|निशाना कंपन और चाकू।|तस्वीर की चमक बदलें।|ध्वनि का प्रकार चुनें।|इस स्क्रीन से बाहर जाएँ।|पिछले पॉइंट पर लौटें।|मेमोरी कार्ड से खेल लोड करें।|खेल खत्म करके टाइटल पर लौटें।|निशाना लगाते समय ऊपर और नीचे उलट जाते हैं।|कंट्रोलर एक्शन के साथ कंपन करता है।|चाकू कैसे निकाला जाता है।|बाएँ या दाएँ ले जाएँ।|चुनने के लिए पुष्टि बटन दबाएँ।|पिछले पॉइंट पर लौटें|खेल खत्म करके टाइटल पर लौटें|शॉर्टकट|दिशा दबाएँ और बाहरी जगह के लिए फिर से दबाएँ|शॉर्टकट सेट करें|शॉर्टकट बदलें या हटाएँ|फिर से चुनने पर शॉर्टकट हट जाता है""",
    "zh": """选项|重试 / 读取|重试|读取存档|手柄|亮度|声音|返回|返回标题|Y轴反转|振动|小刀操作|是|否|类型 I|类型 II|立体声|单声道|DOLBY PRO LOGIC II
返回上一个检查点或读取存档。|瞄准、振动和小刀。|调整画面亮度。|选择声音输出方式。|离开此画面。|返回上一个检查点。|从记忆卡读取存档。|结束游戏并返回标题。|瞄准时上下颠倒。|手柄随动作振动。|拔出小刀的方式。|向左或向右移动。|按 A 键使用。|返回上一个检查点？|结束游戏并返回标题？|快捷栏|按方向键选择，再按一次选外侧。按 A 确定。|设置快捷栏|更改或移除快捷栏|按 A 移除。选其他方向可移动。""",
    "ar": """الخيارات|إعادة أو تحميل|إعادة|تحميل لعبة|وحدة التحكم|السطوع|الصوت|رجوع|الخروج إلى القائمة|عكس المحور الرأسي|الاهتزاز|استخدام السكين|نعم|لا|النوع الأول|النوع الثاني|ستيريو|أحادي|DOLBY PRO LOGIC II
العودة إلى آخر نقطة أو تحميل لعبة|التصويب والاهتزاز والسكين|ضبط سطوع الصورة|اختيار طريقة إخراج الصوت|مغادرة هذه الشاشة|العودة إلى آخر نقطة|تحميل لعبة من بطاقة الذاكرة|إنهاء اللعبة والعودة إلى القائمة|يعكس الأعلى والأسفل أثناء التصويب|تهتز وحدة التحكم مع الحركة|طريقة إخراج السكين|حرّك يمينًا أو يسارًا|اضغط زر التأكيد للاستخدام|العودة إلى آخر نقطة؟|إنهاء اللعبة والعودة إلى القائمة؟|اختصار|اضغط اتجاهًا ومرة أخرى للمكان الخارجي|تعيين اختصار|تغيير الاختصار أو إزالته|اضغط مرة أخرى لإزالة الاختصار""",
}


def options(text):
    big, small = text.split("\n")
    return "|".join([big, "\u2212|+|0|1|2|3|4|5|6|7|8|9", small])


# the list of saved games (runtime/card_list.cpp; DevJunior's picture of 27.12.2026: "que se vea igual al concepto"): enum kC...
# in title_scene_draw.h has the same order. Noto Serif for the heading, Roboto Condensed for the rest (both SIL OFL 1.1).
CARD_KEYS = ("head N0 N1 N2 N3 N4 N5 N6 N7 N8 N9 N[ N] "
             "chapter final ended typewriter cleared T0 T1 T2 T3 T4 T5 T6 T7 T8 T9 T- T: "
             "load save mission place saves time round level gold slots lastsave mode village castle island easy normal pro berserker last empty "
             "nodata bad hload hsave hdelete hback hdetails m0 m1 m2 m3 m4 m5 m6 m7 m8 m9 " + " ".join("m%d" % i for i in range(10, 30)) + " "
            
             + " ".join("p%d" % i for i in range(36)) + " date continues health ask gone yes no ashley threat askload asksave askover askquit "
             "ptas S0 S1 S2 S3 S4 S5 S6 S7 S8 S9 S: S/ S, S- S\u2022 S[ S] SA SB SX SY S!").split()
CARD_GOLD = "mission place time round level gold slots lastsave mode date continues health ashley threat".split()  # (names of what follows)
C = {
    "en": """SAVED GAMES|CHAPTER|FINAL CHAPTER|END OF CHAPTER|TYPEWRITER|GAME COMPLETED
TYPEWRITER \u2022 SELECT FILE|TYPEWRITER \u2022 SELECT SLOT|Mission:|Location:|Saves|Time:|Round:|Difficulty:|Gold:|Slots:|Last save:|Mode:|Village|Castle|Island|EASY|NORMAL|PROFESSIONAL|BERSERKER|LATEST SAVE|EMPTY SLOT \u2022 NEW SAVE|No saved data|Damaged file|LOAD GAME|SAVE GAME|DELETE|BACK|CHAPTER DETAILS
Search the village for the president's daughter|Cross the valley to the chief's house|Reach the church by the lake|Rescue Ashley from the church|Hold out in the cabin with Luis|Get out of the village with Ashley|Get through the castle with Ashley|Find Ashley|Cross the mines|Cross the underground ruins|Defeat Salazar|Escape the island with Ashley|Defeat Krauser|Defeat Saddler and rescue Ashley
Forest road|Village square|Farm|Fish farm|Cable car|Church|Cemetery|Quarry|Lake|Cabin|Courtyard|Halls|Catapults|Dragon hall|Mine railway|Cliff
Date:|Continues:|Health:|Delete this saved game?|This cannot be undone.|YES|NO""",
    "es": """PARTIDAS GUARDADAS|CAPÍTULO|CAPÍTULO FINAL|FIN CAPÍTULO|MÁQUINA DE ESCRIBIR|JUEGO COMPLETADO
MÁQUINA DE ESCRIBIR \u2022 SELECCIONAR ARCHIVO|MÁQUINA DE ESCRIBIR \u2022 SELECCIONAR RANURA|Misión:|Ubicación:|Guardados|Tiempo:|Ronda:|Dificultad:|Oro:|Ranuras:|Último guardado:|Modo:|Pueblo|Castillo|Isla|FÁCIL|NORMAL|PROFESIONAL|BERSERKER|ÚLTIMO GUARDADO|RANURA VACÍA \u2022 NUEVO GUARDADO|Sin datos guardados|Archivo dañado|CARGAR PARTIDA|GUARDAR PARTIDA|ELIMINAR|VOLVER|DETALLES DE CAPÍTULO
Buscar a la hija del presidente en el pueblo|Cruzar el valle hasta la casa del jefe|Llegar a la iglesia junto al lago|Rescatar a Ashley de la iglesia|Resistir en la cabaña con Luis|Salir del pueblo con Ashley|Atravesar el castillo con Ashley|Encontrar a Ashley|Cruzar las minas|Cruzar las ruinas subterráneas|Derrotar a Salazar|Escapar de la isla con Ashley|Derrotar a Krauser|Derrotar a Saddler y rescatar a Ashley
Camino del bosque|Plaza del pueblo|Granja|Piscifactoría|Teleférico|Iglesia|Cementerio|Cantera|Lago|Cabaña|Patio|Salones|Catapultas|Salón del dragón|Vagonetas de la mina|Acantilado
Fecha:|Continuaciones:|Vida:|¿Eliminar esta partida?|No se puede deshacer.|SÍ|NO""",
    "de": """GESPEICHERTE SPIELE|KAPITEL|LETZTES KAPITEL|KAPITELENDE|SCHREIBMASCHINE|SPIEL BEENDET
SCHREIBMASCHINE \u2022 DATEI WÄHLEN|SCHREIBMASCHINE \u2022 PLATZ WÄHLEN|Auftrag:|Ort:|Speicherungen|Zeit:|Runde:|Schwierigkeit:|Gold:|Plätze:|Zuletzt:|Modus:|Dorf|Burg|Insel|LEICHT|NORMAL|PROFI|BERSERKER|ZULETZT GESPEICHERT|LEERER PLATZ \u2022 NEUER SPIELSTAND|Keine Daten gespeichert|Beschädigte Datei|SPIEL LADEN|SPIEL SPEICHERN|LÖSCHEN|ZURÜCK|KAPITELDETAILS
Die Tochter des Präsidenten im Dorf suchen|Durch das Tal zum Haus des Anführers|Die Kirche am See erreichen|Ashley aus der Kirche retten|Mit Luis in der Hütte standhalten|Mit Ashley das Dorf verlassen|Mit Ashley durch die Burg|Ashley finden|Die Minen durchqueren|Die unterirdischen Ruinen durchqueren|Salazar besiegen|Mit Ashley von der Insel fliehen|Krauser besiegen|Saddler besiegen und Ashley retten
Waldweg|Dorfplatz|Bauernhof|Fischfarm|Seilbahn|Kirche|Friedhof|Steinbruch|See|Hütte|Burghof|Säle|Katapulte|Drachensaal|Grubenbahn|Klippe
Datum:|Fortsetzungen:|Leben:|Diesen Spielstand löschen?|Das kann nicht rückgängig gemacht werden.|JA|NEIN""",
    "fr": """PARTIES SAUVEGARDÉES|CHAPITRE|CHAPITRE FINAL|FIN DU CHAPITRE|MACHINE À ÉCRIRE|JEU TERMINÉ
MACHINE À ÉCRIRE \u2022 CHOISIR UN FICHIER|MACHINE À ÉCRIRE \u2022 CHOISIR UN EMPLACEMENT|Mission :|Lieu :|Sauvegardes|Temps :|Tour :|Difficulté :|Or :|Emplacements :|Dernière :|Mode :|Village|Château|Île|FACILE|NORMAL|PROFESSIONNEL|BERSERKER|DERNIÈRE SAUVEGARDE|EMPLACEMENT VIDE \u2022 NOUVELLE SAUVEGARDE|Aucune donnée|Fichier endommagé|CHARGER|SAUVEGARDER|SUPPRIMER|RETOUR|DÉTAILS DU CHAPITRE
Chercher la fille du président au village|Traverser la vallée vers la maison du chef|Atteindre l'église près du lac|Sauver Ashley de l'église|Tenir bon dans la cabane avec Luis|Quitter le village avec Ashley|Traverser le château avec Ashley|Retrouver Ashley|Traverser les mines|Traverser les ruines souterraines|Vaincre Salazar|Fuir l'île avec Ashley|Vaincre Krauser|Vaincre Saddler et sauver Ashley
Chemin forestier|Place du village|Ferme|Pisciculture|Téléphérique|Église|Cimetière|Carrière|Lac|Cabane|Cour|Salles|Catapultes|Salle du dragon|Wagonnets de la mine|Falaise
Date :|Continuations :|Santé :|Supprimer cette sauvegarde ?|Cette action est définitive.|OUI|NON""",
    "it": """PARTITE SALVATE|CAPITOLO|CAPITOLO FINALE|FINE CAPITOLO|MACCHINA DA SCRIVERE|GIOCO COMPLETATO
MACCHINA DA SCRIVERE \u2022 SELEZIONA FILE|MACCHINA DA SCRIVERE \u2022 SELEZIONA SLOT|Missione:|Luogo:|Salvataggi|Tempo:|Round:|Difficoltà:|Oro:|Slot:|Ultimo:|Modalità:|Villaggio|Castello|Isola|FACILE|NORMALE|PROFESSIONISTA|BERSERKER|ULTIMO SALVATAGGIO|SLOT VUOTO \u2022 NUOVO SALVATAGGIO|Nessun dato salvato|File danneggiato|CARICA PARTITA|SALVA PARTITA|ELIMINA|INDIETRO|DETTAGLI CAPITOLO
Cercare la figlia del presidente nel villaggio|Attraversare la valle fino alla casa del capo|Raggiungere la chiesa sul lago|Salvare Ashley dalla chiesa|Resistere nella capanna con Luis|Lasciare il villaggio con Ashley|Attraversare il castello con Ashley|Trovare Ashley|Attraversare le miniere|Attraversare le rovine sotterranee|Sconfiggere Salazar|Fuggire dall'isola con Ashley|Sconfiggere Krauser|Sconfiggere Saddler e salvare Ashley
Strada nel bosco|Piazza del villaggio|Fattoria|Allevamento ittico|Funivia|Chiesa|Cimitero|Cava|Lago|Capanna|Cortile|Saloni|Catapulte|Sala del drago|Carrelli della miniera|Scogliera
Data:|Continua usati:|Salute:|Eliminare questa partita?|Non si può annullare.|SÌ|NO""",
    "pt": """JOGOS SALVOS|CAPÍTULO|CAPÍTULO FINAL|FIM DO CAPÍTULO|MÁQUINA DE ESCREVER|JOGO CONCLUÍDO
MÁQUINA DE ESCREVER \u2022 SELECIONAR ARQUIVO|MÁQUINA DE ESCREVER \u2022 SELECIONAR ESPAÇO|Missão:|Local:|Salvos|Tempo:|Rodada:|Dificuldade:|Ouro:|Espaços:|Último salvo:|Modo:|Vila|Castelo|Ilha|FÁCIL|NORMAL|PROFISSIONAL|BERSERKER|ÚLTIMO SALVO|ESPAÇO VAZIO \u2022 NOVO SALVO|Sem dados salvos|Arquivo danificado|CARREGAR JOGO|SALVAR JOGO|APAGAR|VOLTAR|DETALHES DO CAPÍTULO
Procurar a filha do presidente na vila|Atravessar o vale até a casa do chefe|Chegar à igreja junto ao lago|Resgatar Ashley da igreja|Resistir na cabana com Luis|Sair da vila com Ashley|Atravessar o castelo com Ashley|Encontrar Ashley|Atravessar as minas|Atravessar as ruínas subterrâneas|Derrotar Salazar|Escapar da ilha com Ashley|Derrotar Krauser|Derrotar Saddler e resgatar Ashley
Estrada da floresta|Praça da vila|Fazenda|Piscicultura|Teleférico|Igreja|Cemitério|Pedreira|Lago|Cabana|Pátio|Salões|Catapultas|Salão do dragão|Vagonetes da mina|Penhasco
Data:|Continuações:|Vida:|Apagar este jogo salvo?|Não pode ser desfeito.|SIM|NÃO""",
    "ru": """СОХРАНЕНИЯ|ГЛАВА|ПОСЛЕДНЯЯ ГЛАВА|КОНЕЦ ГЛАВЫ|ПИШУЩАЯ МАШИНКА|ИГРА ПРОЙДЕНА
ПИШУЩАЯ МАШИНКА \u2022 ВЫБОР ФАЙЛА|ПИШУЩАЯ МАШИНКА \u2022 ВЫБОР ЯЧЕЙКИ|Задача:|Место:|Сохранений|Время:|Раунд:|Сложность:|Золото:|Ячейки:|Последнее:|Режим:|Деревня|Замок|Остров|ЛЕГКО|НОРМАЛЬНО|ПРОФЕССИОНАЛ|БЕРСЕРК|ПОСЛЕДНЕЕ|ПУСТАЯ ЯЧЕЙКА \u2022 НОВОЕ СОХРАНЕНИЕ|Нет данных|Файл повреждён|ЗАГРУЗИТЬ|СОХРАНИТЬ|УДАЛИТЬ|НАЗАД|О ГЛАВЕ
Найти дочь президента в деревне|Пройти через долину к дому вождя|Добраться до церкви у озера|Спасти Эшли из церкви|Продержаться в хижине с Луисом|Выбраться из деревни вместе с Эшли|Пройти через замок вместе с Эшли|Найти Эшли|Пройти через шахты|Пройти через подземные руины|Победить Салазара|Сбежать с острова вместе с Эшли|Победить Краузера|Победить Сэддлера и спасти Эшли
Лесная дорога|Площадь деревни|Ферма|Рыбная ферма|Канатная дорога|Церковь|Кладбище|Карьер|Озеро|Хижина|Двор|Залы|Катапульты|Зал дракона|Шахтная дорога|Утёс
Дата:|Продолжений:|Здоровье:|Удалить это сохранение?|Это нельзя отменить.|ДА|НЕТ""",
    "in": """GAME TERSIMPAN|BAB|BAB TERAKHIR|AKHIR BAB|MESIN KETIK|GAME TAMAT
MESIN KETIK \u2022 PILIH BERKAS|MESIN KETIK \u2022 PILIH SLOT|Misi:|Lokasi:|Simpanan|Waktu:|Ronde:|Kesulitan:|Emas:|Slot:|Terakhir:|Mode:|Desa|Kastel|Pulau|MUDAH|NORMAL|PROFESIONAL|BERSERKER|SIMPANAN TERBARU|SLOT KOSONG \u2022 SIMPANAN BARU|Tidak ada data|Berkas rusak|MUAT GAME|SIMPAN GAME|HAPUS|KEMBALI|DETAIL BAB
Cari putri presiden di desa|Lewati lembah ke rumah kepala desa|Capai gereja di tepi danau|Selamatkan Ashley dari gereja|Bertahan di pondok bersama Luis|Keluar dari desa bersama Ashley|Lewati kastel bersama Ashley|Temukan Ashley|Lewati tambang|Lewati reruntuhan bawah tanah|Kalahkan Salazar|Kabur dari pulau bersama Ashley|Kalahkan Krauser|Kalahkan Saddler dan selamatkan Ashley
Jalan hutan|Alun-alun desa|Peternakan|Tambak ikan|Kereta gantung|Gereja|Pemakaman|Tambang batu|Danau|Pondok|Halaman|Aula|Katapel|Aula naga|Kereta tambang|Tebing
Tanggal:|Lanjutan:|Kesehatan:|Hapus simpanan ini?|Tidak dapat dibatalkan.|YA|TIDAK""",
    "hi": """सहेजे गए खेल|अध्याय|अंतिम अध्याय|अध्याय समाप्त|टाइपराइटर|खेल पूरा हुआ
टाइपराइटर में फ़ाइल चुनें|टाइपराइटर में स्लॉट चुनें|मिशन|स्थान|सेव|समय|राउंड|कठिनाई|सोना|स्लॉट|आखिरी सेव|मोड|गाँव|किला|द्वीप|आसान|सामान्य|प्रोफ़ेशनल|बर्सर्कर|आखिरी सेव|खाली स्लॉट|कोई डेटा नहीं|खराब फ़ाइल|खेल लोड करें|खेल सहेजें|हटाएँ|वापस|अध्याय का विवरण
गाँव में राष्ट्रपति की बेटी को खोजें|घाटी पार करके मुखिया के घर जाएँ|झील के पास के चर्च तक पहुँचें|चर्च से एश्ली को बचाएँ|लुइस के साथ झोपड़ी में डटे रहें|एश्ली के साथ गाँव से निकलें|एश्ली के साथ किला पार करें|एश्ली को खोजें|खदानें पार करें|भूमिगत खंडहर पार करें|सालाज़ार को हराएँ|एश्ली के साथ द्वीप से भागें|क्राउज़र को हराएँ|सैडलर को हराकर एश्ली को बचाएँ
जंगल का रास्ता|गाँव का चौक|खेत|मछली फ़ार्म|केबल कार|चर्च|कब्रिस्तान|खदान|झील|झोपड़ी|आँगन|हॉल|गुलेल|ड्रैगन हॉल|खदान की रेल|चट्टान
तारीख|कंटिन्यू|सेहत|यह सेव हटाएँ|इसे वापस नहीं लाया जा सकता|हाँ|नहीं""",
    "zh": """已保存的游戏|章节|最终章|章节结束|打字机|游戏通关
打字机 \u2022 选择存档|打字机 \u2022 选择栏位|任务：|地点：|次保存|时间：|周目：|难度：|金币：|栏位：|最近保存：|模式：|村庄|城堡|岛屿|简单|普通|专业|狂战士|最近存档|空栏位 \u2022 新存档|没有存档数据|文件损坏|读取存档|保存游戏|删除|返回|章节详情
在村庄寻找总统的女儿|穿过山谷前往村长家|前往湖边的教堂|从教堂救出阿什莉|与路易斯坚守小屋|与阿什莉离开村庄|与阿什莉穿过城堡|找到阿什莉|穿过矿坑|穿过地下遗迹|击败萨拉扎|与阿什莉逃离岛屿|击败克劳瑟|击败萨德勒并救出阿什莉
林间小路|村庄广场|农场|养鱼场|缆车|教堂|墓地|采石场|湖泊|小屋|庭院|大厅|投石机|龙之厅|矿车轨道|悬崖
日期：|续关次数：|生命：|删除这个存档？|此操作无法撤销。|是|否""",
    "ar": """الألعاب المحفوظة|الفصل|الفصل الأخير|نهاية الفصل|آلة كاتبة|اكتملت اللعبة
الآلة الكاتبة واختيار الملف|الآلة الكاتبة واختيار الخانة|المهمة|المكان|مرات الحفظ|الوقت|الجولة|الصعوبة|الذهب|الخانات|آخر حفظ|الوضع|القرية|القلعة|الجزيرة|سهل|عادي|محترف|بيرسيركر|آخر حفظ|خانة فارغة|لا توجد بيانات محفوظة|ملف تالف|تحميل اللعبة|حفظ اللعبة|حذف|رجوع|تفاصيل الفصل
البحث عن ابنة الرئيس في القرية|عبور الوادي إلى منزل الزعيم|الوصول إلى الكنيسة قرب البحيرة|إنقاذ آشلي من الكنيسة|الصمود في الكوخ مع لويس|مغادرة القرية مع آشلي|عبور القلعة مع آشلي|العثور على آشلي|عبور المناجم|عبور الأنقاض تحت الأرض|هزيمة سالازار|الهروب من الجزيرة مع آشلي|هزيمة كراوزر|هزيمة سادلر وإنقاذ آشلي
طريق الغابة|ساحة القرية|المزرعة|مزرعة الأسماك|التلفريك|الكنيسة|المقبرة|المحجر|البحيرة|الكوخ|الفناء|القاعات|المجانيق|قاعة التنين|عربات المنجم|الجرف
التاريخ|مرات المتابعة|الصحة|هل تريد حذف هذه اللعبة|لا يمكن التراجع عن ذلك|نعم|لا""",
}


# what there is to do and where, room by room (card_list.cpp's kRooms): the missions 14 to 29, the places 16 to 35 (the first ones stand in C),
# then the case's owner, how hard the game is on him just now and the questions
MORE = {
    "en": """Cross the farm and follow the road|Get past the boulders and search the house|Bring the two halves of the emblem together|Find the key in the chief's house|Solve the riddle of the cemetery|Cross the quarry towards the lake|Defeat the monster of the lake|Recover the insignia at the dam|Defeat Chief Mendez|Gather the pieces of the crest|Survive the Verdugo|Get onto the island|Get the card for Ashley's cell|Free Ashley from the cell|Escape the caged creature|Advance with the helicopter's support
Tunnel|Valley|Chief's house|Boulder road|Dam|Barn|Castle gate|Gallery|Sewers|Hedge maze|Mines|Ruins|Clock tower|Throne room|Laboratory|Cells|Laser corridor|Enemy camp|Crane|Dock
Ashley:|Threat:|Load this game?|Save here?|Overwrite this game?|Leave this screen?""",
    "es": """Cruzar la granja y seguir el camino|Esquivar las rocas y registrar la casa|Reunir las dos mitades del emblema|Encontrar la llave en la casa del jefe|Resolver el acertijo del cementerio|Cruzar la cantera hacia el lago|Derrotar al monstruo del lago|Recuperar la insignia de la presa|Derrotar al jefe Méndez|Reunir las piezas del escudo|Sobrevivir al Verdugo|Entrar en la isla|Conseguir la tarjeta de la celda de Ashley|Liberar a Ashley de la celda|Escapar de la criatura enjaulada|Avanzar con el apoyo del helicóptero
Túnel|Valle|Casa del jefe|Camino de las rocas|Presa|Granero|Puerta del castillo|Galería|Alcantarillas|Laberinto|Minas|Ruinas|Torre del reloj|Salón del trono|Laboratorio|Celdas|Pasillo de láseres|Campamento enemigo|Grúa|Muelle
Ashley:|Amenaza:|¿Cargar esta partida?|¿Guardar aquí?|¿Sobrescribir esta partida?|¿Salir de esta pantalla?""",
    "de": """Den Bauernhof durchqueren und dem Weg folgen|An den Felsen vorbei das Haus durchsuchen|Die zwei Hälften des Emblems vereinen|Den Schlüssel im Haus des Anführers finden|Das Rätsel des Friedhofs lösen|Durch den Steinbruch zum See|Das Ungeheuer im See besiegen|Die Insignie am Damm holen|Häuptling Mendez besiegen|Die Teile des Wappens sammeln|Den Verdugo überleben|Auf die Insel gelangen|Die Karte für Ashleys Zelle holen|Ashley aus der Zelle befreien|Der Kreatur im Käfig entkommen|Mit Hilfe des Hubschraubers vorrücken
Tunnel|Tal|Haus des Anführers|Felsenweg|Damm|Scheune|Burgtor|Galerie|Kanalisation|Heckenlabyrinth|Minen|Ruinen|Uhrturm|Thronsaal|Labor|Zellen|Lasergang|Feindlager|Kran|Anleger
Ashley:|Bedrohung:|Diesen Spielstand laden?|Hier speichern?|Diesen Spielstand überschreiben?|Diesen Bildschirm verlassen?""",
    "fr": """Traverser la ferme et suivre la route|Éviter les rochers et fouiller la maison|Réunir les deux moitiés de l'emblème|Trouver la clé dans la maison du chef|Résoudre l'énigme du cimetière|Traverser la carrière vers le lac|Vaincre le monstre du lac|Récupérer l'insigne au barrage|Vaincre le chef Mendez|Réunir les pièces du blason|Survivre au Verdugo|Entrer sur l'île|Obtenir la carte de la cellule d'Ashley|Libérer Ashley de la cellule|Échapper à la créature en cage|Avancer avec l'appui de l'hélicoptère
Tunnel|Vallée|Maison du chef|Chemin des rochers|Barrage|Grange|Porte du château|Galerie|Égouts|Labyrinthe|Mines|Ruines|Tour de l'horloge|Salle du trône|Laboratoire|Cellules|Couloir des lasers|Camp ennemi|Grue|Quai
Ashley :|Menace :|Charger cette partie ?|Sauvegarder ici ?|Écraser cette sauvegarde ?|Quitter cet écran ?""",
    "it": """Attraversare la fattoria e seguire la strada|Evitare i massi e perquisire la casa|Riunire le due metà dell'emblema|Trovare la chiave nella casa del capo|Risolvere l'enigma del cimitero|Attraversare la cava verso il lago|Sconfiggere il mostro del lago|Recuperare l'insegna alla diga|Sconfiggere il capo Mendez|Raccogliere i pezzi dello stemma|Sopravvivere al Verdugo|Entrare nell'isola|Ottenere la tessera della cella di Ashley|Liberare Ashley dalla cella|Fuggire dalla creatura in gabbia|Avanzare con l'appoggio dell'elicottero
Tunnel|Valle|Casa del capo|Strada dei massi|Diga|Fienile|Porta del castello|Galleria|Fogne|Labirinto|Miniere|Rovine|Torre dell'orologio|Sala del trono|Laboratorio|Celle|Corridoio laser|Campo nemico|Gru|Molo
Ashley:|Minaccia:|Caricare questa partita?|Salvare qui?|Sovrascrivere questa partita?|Uscire da questa schermata?""",
    "pt": """Atravessar a fazenda e seguir a estrada|Desviar das pedras e revistar a casa|Reunir as duas metades do emblema|Encontrar a chave na casa do chefe|Resolver o enigma do cemitério|Atravessar a pedreira até o lago|Derrotar o monstro do lago|Recuperar a insígnia na represa|Derrotar o chefe Mendez|Reunir as peças do brasão|Sobreviver ao Verdugo|Entrar na ilha|Obter o cartão da cela de Ashley|Libertar Ashley da cela|Escapar da criatura enjaulada|Avançar com o apoio do helicóptero
Túnel|Vale|Casa do chefe|Estrada das pedras|Represa|Celeiro|Portão do castelo|Galeria|Esgotos|Labirinto|Minas|Ruínas|Torre do relógio|Sala do trono|Laboratório|Celas|Corredor de lasers|Acampamento inimigo|Guindaste|Cais
Ashley:|Ameaça:|Carregar este jogo?|Salvar aqui?|Sobrescrever este jogo?|Sair desta tela?""",
    "ru": """Пройти ферму и идти по дороге|Уйти от валунов и обыскать дом|Соединить две половины эмблемы|Найти ключ в доме вождя|Разгадать загадку кладбища|Пройти через карьер к озеру|Победить чудовище озера|Забрать знак у плотины|Победить вождя Мендеса|Собрать части герба|Выстоять против Вердуго|Попасть на остров|Добыть карту от камеры Эшли|Освободить Эшли из камеры|Уйти от твари в клетке|Наступать при поддержке вертолёта
Туннель|Долина|Дом вождя|Дорога валунов|Плотина|Амбар|Ворота замка|Галерея|Канализация|Лабиринт|Шахты|Руины|Часовая башня|Тронный зал|Лаборатория|Камеры|Лазерный коридор|Лагерь врага|Кран|Причал
Эшли:|Угроза:|Загрузить эту игру?|Сохранить здесь?|Перезаписать сохранение?|Выйти с этого экрана?""",
    "in": """Lewati peternakan dan ikuti jalan|Hindari batu besar dan periksa rumah|Satukan dua belahan emblem|Temukan kunci di rumah kepala desa|Pecahkan teka-teki pemakaman|Lewati tambang batu ke danau|Kalahkan monster danau|Ambil lencana di bendungan|Kalahkan kepala desa Mendez|Kumpulkan bagian lambang|Bertahan dari Verdugo|Masuk ke pulau|Dapatkan kartu sel Ashley|Bebaskan Ashley dari sel|Kabur dari makhluk di kandang|Maju dengan bantuan helikopter
Terowongan|Lembah|Rumah kepala desa|Jalan batu besar|Bendungan|Lumbung|Gerbang kastel|Galeri|Saluran bawah tanah|Labirin|Tambang|Reruntuhan|Menara jam|Ruang takhta|Laboratorium|Sel tahanan|Lorong laser|Kamp musuh|Derek|Dermaga
Ashley:|Ancaman:|Muat game ini?|Simpan di sini?|Timpa simpanan ini?|Keluar dari layar ini?""",
    "hi": """खेत पार करके रास्ते पर बढ़ें|चट्टानों से बचकर घर की तलाशी लें|चिह्न के दोनों हिस्से जोड़ें|मुखिया के घर में चाबी खोजें|कब्रिस्तान की पहेली सुलझाएँ|खदान पार करके झील तक जाएँ|झील के राक्षस को हराएँ|बाँध से निशान वापस लाएँ|मुखिया मेंडेज़ को हराएँ|ढाल के टुकड़े इकट्ठा करें|वर्दुगो से बचें|द्वीप में घुसें|एश्ली की कोठरी का कार्ड पाएँ|एश्ली को कोठरी से छुड़ाएँ|पिंजरे के जीव से भागें|हेलिकॉप्टर की मदद से आगे बढ़ें
सुरंग|घाटी|मुखिया का घर|चट्टानों का रास्ता|बाँध|खलिहान|किले का द्वार|गैलरी|नाले|भूलभुलैया|खदानें|खंडहर|घंटाघर|सिंहासन कक्ष|प्रयोगशाला|कोठरियाँ|लेज़र गलियारा|दुश्मन का शिविर|क्रेन|घाट
एश्ली|खतरा|यह खेल लोड करें|यहाँ सहेजें|इस सेव को बदलें|इस स्क्रीन से बाहर जाएँ""",
    "zh": """穿过农场沿路前进|躲开巨石并搜查房屋|合并两半徽章|在村长家找到钥匙|解开墓地的谜题|穿过采石场前往湖边|击败湖中怪物|在水坝取回徽记|击败村长门德斯|收集纹章碎片|从行刑者手中活下来|潜入岛屿|取得阿什莉牢房的门卡|从牢房救出阿什莉|逃离笼中怪物|在直升机支援下推进
隧道|山谷|村长家|巨石小路|水坝|谷仓|城堡大门|画廊|下水道|迷宫|矿坑|遗迹|钟楼|王座厅|实验室|牢房|激光走廊|敌人营地|起重机|码头
阿什莉：|威胁：|读取这个存档？|在这里保存？|覆盖这个存档？|离开此画面？""",
    "ar": """عبور المزرعة ومتابعة الطريق|تفادي الصخور وتفتيش المنزل|جمع نصفي الشعار|العثور على المفتاح في منزل الزعيم|حل لغز المقبرة|عبور المحجر نحو البحيرة|هزيمة وحش البحيرة|استعادة الشارة من السد|هزيمة الزعيم مينديز|جمع قطع الدرع|النجاة من فيردوغو|دخول الجزيرة|الحصول على بطاقة زنزانة آشلي|تحرير آشلي من الزنزانة|الهروب من المخلوق المحبوس|التقدم بدعم المروحية
النفق|الوادي|منزل الزعيم|طريق الصخور|السد|الحظيرة|بوابة القلعة|المعرض|المجاري|المتاهة|المناجم|الأنقاض|برج الساعة|قاعة العرش|المختبر|الزنازين|ممر الليزر|معسكر العدو|الرافعة|الرصيف
آشلي|الخطر|تحميل هذه اللعبة|الحفظ هنا|الكتابة فوق هذا الحفظ|مغادرة هذه الشاشة""",
}


def card(text, more):
    a, b, missions, places, d = text.split("\n")
    m, p, q = more.split("\n")
    assert (len(m.split("|")), len(p.split("|")), len(q.split("|"))) == (16, 20, 6), more
    head, rest = a.split("|", 1)
    return "|".join([head, *"0123456789[]", rest, *"0123456789-:", b, missions, m, places, p, d, q, "PTAS", *"0123456789:/,-\u2022[]ABXY!"])


W = 1024


def main():
    mont, cjk, deva, arab, out = sys.argv[1:6]
    of_options, of_card = "option-words" in out, "card-words" in out
    keys = OPTION_KEYS if of_options else KEYS
    texts = {k: options(v) for k, v in O.items()} if of_options else {k: v + "|" + BY for k, v in T.items()}
    if of_card:
        keys, texts = CARD_KEYS, {k: card(v, MORE[k]) for k, v in C.items()}
    first_small = CARD_KEYS.index("load")

    def style(key, lang, text):
        """pixels an em, and the font: the card's three kinds of letters"""
        if not of_card:
            size = SMALL if key in smalls else BIG
            return size, font(lang, text, size)
        serif, bold, middle, plain = sys.argv[7:11]
        latin = all(ord(c) < 0x530 or c == "\u2022" for c in text)
        # (a texel is 1.25 of the design's: kCardTexel in title_scene_draw.h; larger ones lost thin strokes when they were shrunk)
        if key == "head":
            return 40, ImageFont.truetype(serif, 40) if latin else font(lang, text, 38)
        size = 37 if key[0] == "N" and len(key) == 2 else 23 if keys.index(key) >= first_small else 30
        if size == 23 and lang == "zh" and not latin:
            size = 22
        name = bold if size > 23 or key in ("yes", "no", "last") else middle if key in CARD_GOLD or key[:1] == "h" and key != "health" else plain
        return size, ImageFont.truetype(name, size) if latin else font(lang, text, size)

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
        boxes, put, row, rows = [], [], 0, []
        for key, text in zip(keys, words):
            size, f = style(key, lang, text)
            high = int(size * 1.6) // 2 * 2
            x0, _, x1, _ = f.getbbox(text, anchor="ls")
            wide = x1 - x0 + 4
            if of_card and len(text) == 1 and key[0] in "NTS":  # (a figure keeps its own room, so a number is set as the font would)
                x0, wide = 2, int(round(f.getlength(text)))
            assert wide <= W
            old = next((r for r in rows if r[2] == high and r[0] + wide <= W), None) if of_options or of_card else None
            if old:  # (there are so many words that a row's rest counts)
                px, py = old[0], old[1]
                old[0] += wide + 4
            else:
                if x + wide > W or high != row or of_options or of_card:
                    x, y, row = 0, y + row, high
                px, py = x, y
                x += wide + 4
                rows.append([x, y, high])
            boxes.append((px, py, wide, high))
            put.append((px + 2 - x0, py + int(high * .72), text, f))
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
    if len(sys.argv) > 6 and sys.argv[6]:
        all_ = Image.new("L", (W, sum(s.height for s in sheets)))
        y = 0
        for s in sheets:
            all_.paste(s, (0, y))
            y += s.height
        all_.save(sys.argv[6])


main()
