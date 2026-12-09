# Aufgabe: Textbox-Studio-Dock — Figma-Feinschliff Runde 3

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox, Datei plugin/src/textbox-dock.cpp (+hpp, textbox-palette.hpp).
Runde 2 ist umgesetzt: Header-Bar ✓, Karten-Frame durchgehend ✓, Buttons 50/50 ✓, Footer-Bar ✓.
Vision-Vergleich gegen figma/group1.png zeigt nur noch diese Unterschiede — fixe GENAU diese:

## 1. ID-Zeile: „ID"-Chip INNERHALB einer abgerundeten inset-Bar
Figma: eine abgerundete Bar (Radius ~6, Füllung = dunklere inset-Farbe aus tb_palette, kein oder sehr dezenter Border) enthält links den „ID"-Chip (kleines Label), dann das ID-Feld/Combo, rechts Copy- und Trash-GLYPHEN ohne Button-Rahmen.
Aktuell: Label outside, Copy/Trash sind gerahmte Quadrat-Buttons.
Umsetzung: Row als QFrame mit inset-Füllung (bestehende Palette-Rolle wie für inset_bg verwenden — KEINE neuen Hex-Farben), ID-Label wieder als Chip inside (objectName id_prefix darf als Chip in der Bar sitzen; connect unverändert), Copy/Trash als randlose QToolButtons (Flachstil, siehe 2).

## 2. Alle Icon-Buttons im Dock: randlose Glyphen (Figma-Stil)
Copy, Trash, „+", Download, Tag/File, Gear: QToolButton ohne Border, ohne Hintergrundfüllung, nur Icon + Theme-Textfarbe. Implementiere über EINEN neuen QSS-Klassenselektor (z.B. QToolButton[flat="true"]) mit border:none; background:transparent — keine Farbvalues hardcodiert, Icons bleiben Theme-Icons. hover/pressed: nichts hinzufügen (Plugin hat bewusst keine hover/onclick-Farben; natives Qt-Verhalten lassen).
Drag-Handle „≡" ist schon randlos — unverändert.
Dropdown-Chevrons bleiben native Combos (nicht flach machen).

## 3. Regelzeilen + PROFIL-Row + GENERELLE/VORLAGE-Zeilen: abgerundete inset-Bars
Figma: jede Zeile ist eine abgerundete inset-Bar (dunklere Füllung, Radius ~6), Feld ohne starken eigenen Rahmen inside, ≡-Glyph rechts.
Aktuell: flache Streifen mit gerahmten Feldern.
Umsetzung: Zeilen-Rows als QFrame mit inset-Füllung + radius 6 (gleiche Rolle wie 1), Felder darin mit dezenterem Border (bestehende Property-Selektoren anpassen). Section-Header-Pills behalten ihren Pill-Look, ihre „+"/Trash-Buttons werden flach (2).

## 4. Footer-Toolbar: Download/Gear rechts als flache Glyphen (2), „+" und „↶ Rückgängig" bleiben als Buttons in der Bar.

## 5. tbPanel-Rahmen: Border-Farbe muss sichtbar sein (Theme-border-Rolle, 1px, radius 8) — aktuell unsichtbar. Falls er optisch mit dem Hintergrund verschmilzt, Border auf die Theme-Border-Rolle (wie Karten-Border) setzen.

## Nicht ändern
- Verhalten: keine connect/setObjectName/setProperty-Entfernungen; bestehende Namen unverändert (neue Props für Flat-Stil dürfen NEU auf neue/bestehende Widgets gesetzt werden, aber bestehende Props nicht entfernen).
- PROFIL-Row, Scrollbar, Mehr-Karten-Logik bleiben.
- Labels/Umlaute unverändert.
- Keine hardcodierten Hex-Farben; nur tb_palette/QPalette-Rollen.
- Kein git commit.

## Akzeptanz
cmake --build plugin/build_x64 --config RelWithDebInfo exit 0; ctest 8/8 grün; Diff ohne neue Hex-Farben.
