# Aufgabe: Textbox-Studio-Dock — Figma-Korrektur Runde 4 (Ground-Truth aus 2x-PNG Zoom)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox, plugin/src/textbox-dock.cpp (+hpp, textbox-palette.hpp).
Zoom-Analyse von figma/group1.png (hochauflösend) ergibt das Design-System: ALLE Felder/Zeilen sind
getrennte inset-Bars (Border mittelgrau, Füllung etwas heller als Panel, Radius ~6), Icons darin sind
randlose Glyphen; einzelne Chips (+, Rückgängig, ID-Chip, Label-Chips) sind gerahmte inset-Chips.
Runde 2/3 hat drei Stellen falsch umgesetzt — korrigiere GENAU diese:

## 1. Header wieder TWO SEPARATE inset-Bars (Runde 2 hat sie zusammengeführt — falsch)
Figma: links eine eigene umrahmte inset-Bar (Breite ~148, Höhe 27) mit Profil-Combo, darin rechtsbündig
der flache Trash-Glyphe + native Combo-Chevron; rechts separate umrahmte inset-Bar (~234) mit Such-Combo.
Gap zwischen den Bars 8. Die gemeinsame header_bar_-Box braucht selbst KEIN Border mehr (oder entferne
den Bar-Rahmen, behalte nur das Layout-Container). Beide Bars: Border+Füllung wie Eingabefelder (tbInset-
Stil), Trash bleibt flach und funktional.

## 2. Section-Header: eine umrahmte inset-Bar mit ALLEM drin
Figma: ▼/▶ + Label + „+" + Trash sitzen in EINER gerahmten inset-Bar (Icons rechtsbündig inside, flach).
Aktuell: Pill nur mit Label, Icons daneben outside. Umsetzung: Header-Zeile als eine inset-Bar (radius 6,
Border+Füllung), Label links, +/Trash als flache Glyphen ganz rechts inside der Bar. Radius/Pill-Look der
bestehenden Section-Pille auf Bar-Stil umstellen.

## 3. Regelzeilen: KEIN full-row inset-Bar mehr — Chip + Feld statt Hintergrundstreifen
Figma: jede Regelzeile = gerahmter Label-Chip links (~71 breit, radius 6, Border+inset-Füllung), daneben
eigene umrahmte inset-Value-Bar (~226), rechts flacher ≡-Glyph. Der aktuelle gemalte full-row-Bar hinter
der ganzen Zeile ist falsch — entferne die Bar-Malerei hinter den Zeilen (HandleLineGroupBox behält
Drag-Umordnen unverändert), stattdessen:
- Label-QLabel als Chip styled (Border + inset-Füllung + radius 6, ContentsMargins ~6/4),
- Value-Feld bleibt framed inset-Bar (tbInset wie bisher),
- ≡ bleibt flach.
PROFIL-Row: Label „PROFIL" outside als Chip/Label + inset-Bar mit Combo + flache +/Tag/Trash-Glyphen inside.
VORLAGE: Label outside (fett wie jetzt), darunter eine inset-Bar mit Feld + flacher Download-Glyphe inside.

## 4. tbPanel-Border subtil machen
Figma Panel-Rahmen ist sehr subtil. Aktuell zu prominent (Input-Rahmenfarbe). Setze tbPanel-Border auf die
dezente Gruppenrahmen-Farbe (wie vorher), 1px, radius 8. Karten-Border bleibt wie jetzt.

## 5. Chips „+" und „↶ Rückgängig" in der Footer-Leiste: gerahmte inset-Chips (Border+Füllung, radius ~6)
— sind laut Zoom korrekt, nur prüfen dass sie Border+Füllung haben (nicht flach). Download/Gear bleiben flach.

## Nicht ändern
- Verhalten: keine connect-/objectName-/Property-Entfernungen; Drag-Umordnen der Regelzeilen muss weiter
  funktionieren (takeAt/insertItem).
- PROFIL-Row, Scrollbar, Mehr-Karten bleiben.
- Labels/Umlaute unverändert. Keine neuen hardcodierten Hex-Farben (tb_palette-Rollen, inset_bg Rolle ok).
- Kein git commit.

## Akzeptanz
cmake --build plugin/build_x64 --config RelWithDebInfo exit 0; ctest 8/8 grün; Diff ohne neue Hex-Farben.
