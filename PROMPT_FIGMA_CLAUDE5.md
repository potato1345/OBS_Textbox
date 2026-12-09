# Aufgabe: Textbox-Studio-Dock — Figma-Korrektur Runde 5 (Pixel-Messung Ground-Truth)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox, plugin/src/textbox-dock.cpp (+hpp, textbox-palette.hpp).
EXAKTE Pixel-Messung des Figma-PNGs (figma/group1.png, Maßtablelle figma/group1_regions.json) ergibt:
JEDES Icon-Element im Dock ist ein gerahmter Chip: Border (3C404D) + Füllung (272A33) + Radius, Glyph hell.
Runde 3/4 machte alle Icons randlos — das ist FALSCH. Korrigiere:

## 1. Alle Icon-Buttons wieder als gerahmte inset-Chips (Border+Füllung, radius ~6)
Copy/Trash in ID-Bar, Trash in Profil-Bar, +/Trash in Section-Bars, Download in VORLAGE-Bar,
+ und Rückgängig in Footer, Download/Gear in Footer rechts: jeder als QToolButton mit Border +
inset-Füllung (Input-Rahmen-/Füllfarbe aus Palette, NUR Rollen, keine Hex), Größe ~28×27, Glyph
Theme-Icon hell. Die Flat-Props/Flat-Styles aus Runde 3 dafür entfernen (nur für diese Buttons;
Drag-Handle „≡" bleibt randlos, das ist in Figma ebenfalls randlos gemessen? — prüfe: ≡ sitzt in
Regelzeile rechts ohne eigene Box: ja, messbar als Glyph ohne Chip-Border — ≡ bleibt flach).
Radius der Chips: ~6 (Figma-Chips 28×27 mit abgerundeten Ecken).

## 2. Footer-Leiste: KEINE gemeinsame Bar
Figma: Footer-Chips (+ 28×27 bei x=8, Rückgängig 89×27 bei x=44, Download x=328, Gear x=366) sitzen
auf Panel-Hintergrund (F5F6F8-Region ist nur die Trennlinie/Digitreste) — die Footer-Bar aus Runde 2
entfernen (Container ohne Border/Füllung), Chips haben wie oben Border+Füllung. Gap +→Rückgängig = 8.

## 3. Section-Bars: inset-Bar bleibt, aber +/Trash sind gerahmte Chips INSIDE
Figma-Messung: Section-Header-Bar 367×151-Region beginnt bei x=13 y=116; die +/Trash-Chips bei
x=310/x=344 y=121 liegen INNERHALB der Section-Frame-Füllung, als eigene Chips mit Border.
Umsetzung: Section-Header-Zeile als inset-Bar (radius 6, Border+Füllung wie Felder) mit ▼/▶+Label
links und +/Trash als gerahmte Chips (28×27) rechtsbündig inside der Bar (34px-Pitch).

## 4. ID-Bar und Profil-Bar: Felder bleiben inset-Bars; die Icon-Chips sind separate Chips
(28px, Gap 8 zueinander) außerhalb bzw. am Ende der Bar — Figma: ID-Chips x=277/314/351 mit Gap 8,
außerhalb der Feld-Bar (Feld-Bar endet ~x=270). Umsetzung: ID-Zeile = Chip „ID" + Feld-Bar + 3 Chips
mit Gap 8; Profil-Zeile analog (Combo-Bar + Chips +/Tag/Trash). Die Bar-Malerei hinter der ganzen
Zeile (Runde 3 inset full-row) nur für ID/PROFIL-Zeile entfernen, wenn Doppelframes entstehen;
Section-/VORLAGE-Bars behalten ihren Bar-Rahmen (VORLAGE-Bar 367×51 umschließt Label+Feld+Download-Chip
x=345 y=339 — Chip inside der Bar OK).

## 5. Regelzeilen-Rhythmus (Pixel-Messung der Row-Borders bei x=200):
row1 Bar-Top y≈115/Border y≈116-119 bis y≈149 → Feldhöhe ~33? Nein: Border-Bands bei y=116..149
(Feld 116→149 = Höhe 33 mit Radius), nächste Border 157/158→row2 bis 196, row3 224/225→263/264.
Pitch der Feld-Bars ≈ 38-39 px, Feldhöhe ≈ 33 px, Gap zwischen Feld-Bars ≈ 5-6 px.
Umsetzung: Regel-Feld-Höhe auf ~33 (minHeight), vertical Gap zwischen Zeilen ~6; Label-Chips Höhe ~27
links. ≡ rechts ohne Chip.
Karte (Sektions-Frame) Border: y≈115..275 für SPEZIFISCHE (367×151+), Frame-Top bei Label-Zeile —
Section-Frame umschließt Header-Zeile+Zeilen mit Padding: innerer Links-/Rechts-Padding der Karte
für Bars ~13 (Bar x=13..380). Karten-Padding aktuell 12 → 13 OK.

## 6. VORLAGE-Label: Figma zeigt „VORLAGE"-Label INSERHALB der Bar oben (Bar 367×51 y=320..371,
Label-Bands y≈351..358 inside). Aktuell Label outside darüber. Umsetzung: Label inside die Bar
(Bar enthält oben Label, darunter Feld+Download-Chip) oder Label-Zeile + Bar wie jetzt, wenn
7 px Abstand außerhalb dem visuellen Eindruck entspricht — bevorzuge inside-Bar wie Figma.

## Nicht ändern
- Verhalten: keine connect-/objectName-/Property-Entfernungen; Drag-Umordnen bleibt.
- PROFIL-Row, Scrollbar, Mehr-Karten bleiben. Labels/Umlaute unverändert.
- Keine neuen hardcodierten Hex-Farben; nur tb_palette/QPalette-Rollen.
- Kein git commit.

## Akzeptanz
cmake --build plugin/build_x64 --config RelWithDebInfo exit 0; ctest 8/8 grün; Diff ohne neue Hex-Farben.
