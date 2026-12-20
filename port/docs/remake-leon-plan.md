# Leon aus dem Remake, 1:1 (Plan)

Entscheidung des Projektinhabers, 20.12.2026: „yo quiero que quede idéntico el remake y también su sistema de
movimiento como de apuntado, así que regresa un sistema que realmente sea 100% igual al remake“. Gewählt:
**„Leon visual del Remake“**; in Zwischensequenzen bleibt der umgewandelte GC-Leon („Usar el Leon del GC“).

Grund: Mit dem festen GC-Skelett muss jede Remake-Skin und jede Remake-Animation einzeln angepasst werden (Hals, Hände,
Proportionen), und 1:1 wird es nie. Das hybride Rig (Skelett auf die Skin gezogen) brach Zielen, Hände und
Zwischensequenzen, weil die Spiellogik die GC-Proportionen erwartet.

## Zwei Zweige von Mods (Entscheidung des Projektinhabers, 20.12.2026)

„con los modelos del remake que vengan de la herramienta no se haga conversor de huesos pero si su respectiva
optimización y así habrá 2 ramas de mods“:

- **GC-Zweig:** wie bisher `em/pl00.drs` usw., auf das GC-Skelett umgewandelt (klassische Mods, PC-Mods des Originals).
- **Remake-Zweig:** Remake-Modelle aus dem CubeEvil4 Studio **ohne Knochen-Umwandlung**, nur optimiert (nicht
  sichtbare Schichten weg, höchstens 4 Gewichte je Ecke, unbenutzte Knochen weg, Dreiecks- und Texturbudget) in
  `leon/remake.dat`; das Spiel zeichnet ihn mit „Leon visual del Remake“.
- Für Zwischensequenzen legt das Studio beim Remake-Zweig **zusätzlich die GC-Fassung** an (ein Knopf, beide Fassungen);
  die GC-Fassung wird nur in Zwischensequenzen gezeigt.

## Grundidee

Zwei Leons, die sich denselben Platz teilen:

- **Der Spiel-Leon** (GC-Skelett, 119 Teile) läuft wie bisher, aber unsichtbar: Trefferzonen, IK, Waffenlogik,
  Ereignisse, Kamera, Kollision. Nichts an der Spiellogik ändert sich.
- **Der sichtbare Leon** ist das Remake-Modell mit **seinem eigenen Skelett** (Knochen, Ruhepose, Gewichte bis 4 bzw.
  8 je Ecke) und **den Animationen des Remake ohne Umwandlung** (motlist-Clips, auf 30 Bilder abgetastet). Er steht an
  Position und Blickrichtung des Spiel-Leon.

Gezeichnet wird er **vom Spiel selbst über GX** (Plan `gx-plan.md`): Die Laufzeit ersetzt den Zeichenaufruf für Leons
Modell; statt der GC-Teile schickt sie das auf der CPU gehäutete Remake-Netz mit den Matrizen, Lichtern und dem Nebel,
die das Spiel gerade gesetzt hat. Tiefe, Licht, Schatten und Upscaling bleiben so der bestehende Weg. Die App muss
nichts Neues zeichnen.

## Schritte

- **RL1 Daten:** Konverter (Studio und Host-Werkzeug) schreibt `leon/remake.dat` in ein Mod-Paket: Netz (Positionen,
  Normalen, UV, Gewichte in Remake-Knochen), Texturen in voller Größe (CMPR bzw. RGBA8, bis 1024), Skelett (Namen,
  Eltern, Ruhepose) und die Clips aus `cha0_general` und `cha0_wpXXXXh` unverändert (Rotationen, Wurzelweg).
  Hilfsknochen (Drehung von Ober-/Unterarm, Schulter vorn, Oberschenkel) berechnet die Laufzeit wie das Remake aus
  ihren Hauptknochen.
- **RL2 Zeichnen:** Haken am Zeichnen des Spieler-Modells (Patch), CPU-Häutung, GX-Ausgabe mit Index-Listen.
  Erster Test: Remake-Leon in Ruhepose an Leons Platz, Licht und Tiefe richtig.
- **RL3 Abspielen und Zustände:** Zustandsmaschine aus dem Spielzustand (stehen, gehen/laufen in 8 Richtungen,
  Anlauf, Drehen, Anhalten), Mischen mit Überblendung; Wurzelbewegung bleibt die des Spiels (Position), der Clip
  folgt ihr im Takt.
- **RL4 Waffen:** Die Waffe des Spiels wird an der Remake-Hand (Knochen `R_Wep`/Hand) gezeichnet statt an GC-Teil 32;
  Laser und Mündung aus derselben Stelle.
- **RL5 Zielen:** Zielposen und Bewegen beim Zielen des Remake (je Waffe 8 Richtungen, Neigung oben/unten als additive
  Schicht nach dem Winkel des Spiels), Schießen, Nachladen, Ziehen, Wegstecken.
- **RL6 Rest:** Ausweichen, Nahkampf, Treffer, Tod, Leitern, Fenster. Was keinen Remake-Clip hat, wird live vom
  Spiel-Leon auf das Remake-Skelett übertragen (Rückfall, damit nie etwas fehlt).
- **RL7 Zwischensequenzen:** dort der umgewandelte GC-Leon (Skin mit festem Skelett), Umschalten am Anfang/Ende.

Jeder Schritt wird erst als erreicht eingetragen, wenn er auf dem Gerät getestet ist.

## Offene Punkte

- Speicher: Texturen in voller Größe liegen im Speicher der Laufzeit (nicht im 6-MB-Platz der Mod-Modelle).
- Leistung: ca. 26 000 Ecken CPU-Häutung pro Bild (ARM32 und ARM64 messen).
- Schatten des Spiels (Projektion des Modells): mit demselben Netz.
