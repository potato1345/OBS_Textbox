# Aufgabe: Textbox-Studio-Dock visuell 1:1 auf Figma „Group 1" bringen

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox
Referenz: figma/group1.png (405x559, Ist-Screenshot-Vergleich: links Figma, rechts Dock).
Datei: plugin/src/textbox-dock.cpp (+ textbox-dock.hpp, ggf. neue Hilfsmethoden).
Vorherige Runde (Commit 0b3845e) hat 8px-Rhythmus gesetzt. Ein Side-by-Side-Vision-Vergleich hat aber konkrete Abweichungen gefunden. Fixe GENAU diese, ohne Verhalten zu ändern:

## 1. Header-Row: EIN gemeinsames Container-Bar (wichtigster Fix)
Figma: ein abgerundetes Bar (Breiche ~336, Höhe ~36, Radius 8, Border 1px, Füllung = Karten-Füllfarbe) das ALLE Header-Widgets enthält: Profil-Combo links (~148), darin rechts eingelegter Papierkorb-Button (28x27), Such-Combo rechts (~180). Keine separaten Borders der Combos im Bar — die Combos sitzen ohne eigenen Rahmen-Abstand im Bar (oder nur sehr dezent).
Umsetzung: QFrame „header_bar_" mit objectName + QSS-Property-Selektor (border-radius 8px, Border + Hintergrund aus Theme-Palette über tb_palette, KEINE hardcodierten Hex-Farben). Darin QHBoxLayout: profil_select_ (expandiert), profil_del_btn_ als Overlay rechtsbündig INSHALB der Combo-Fläche (Position per ResizeEvent/overlay-Layout — connect bleibt unverändert!), card_search_. Gap 8.
Der Papierkorb bleibt funktional und sichtbar.

## 2. ID-Row: separates „ID"-Label AUSSERHALB des Feldes
Figma: Text „ID" als separates Label links (x~22), dann das Eingabefeld (Combo) ~228 breit, dann Copy 28x27, Trash 28x27 mit Gap 8. Aktuell ist das ID-Prefix-Label INSIDE integriert. Ändere: ID-Label als normales QLabel links im Row-Layout (nicht im Feld), Feld darunter/combo entsprechend. connect/setObjectName unverändert lassen.

## 3. Radien: Panel, Header-Bar und Karten auf 8px
- Karten-Radius aktuell ~6 → 8px.
- Header-Bar Radius 8 (siehe 1).
- Section-Pills bleiben ~6.
QSS nur über bestehende Property-Selektoren/Theme-Palette.

## 4. Panel-Rahmen: abgerundeter Panel-Border um den Dock-Inhalt
Figma: Panel hat 1px Border + abgerundete Ecken (~8px), Füllung widget-bg. Aktuell: Dock füllt randlos. Umsetzung: äußerer Inhalt-Container (QFrame, z.B. um scrollbereich + bottom_toolbar) mit objectName + border-radius 8 + 1px Border aus Theme-Farbe + Hintergrund widget-bg; ContentsMargins ~12. Native OBS-Theme-Labels (dock title bleibt native, nicht nachbauen).

## 5. Button-Row „Zu Szene"/„Leeren": gleiche Breiten (je ~177 oder 50/50 des Frames), Gap 8, Height 29.

## 6. Bottom-Toolbar: Abstand Icons rechts auf 10px (Figma), + und „↶ Rückgängig" links; Toolbar sitzt innerhalb des Panel-Borders (nach Fix 4), nicht randlos am Fensterrand.

## 7. Feldzeilen-Breiten: Label 71, Feld 226, Drag-Handle rechts — aktuell Feld ~210; stelle Feld auf 226 wo möglich (Frames width()-20 Basis lassen).

## Nicht ändern
- PROFIL-Row bleibt (funktionale Row, Figma zeigt sie nicht, das ist OK).
- Scrollbar bleibt (funktionale Liste).
- Keine connect/setObjectName/setProperty-Änderungen, Labels/Umlaute unverändert.
- Keine hardcodierten Hex-Farben — alles über tb_palette/QPalette-Rollen wie bisher.
- Kein git commit.

## Akzeptanz
cmake --build plugin/build_x64 --config Release exit 0; ctest 8/8 grün. Diff zeigt keine neuen Hex-Farben.
