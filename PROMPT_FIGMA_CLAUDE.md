# Aufgabe: Textbox-Studio-Dock-UI nach Figma-Vorlage „Group 1" anpassen

Du arbeitest im Repo `C:/Users/Johann/Desktop/Github/OBS_Textbox` (OBS-Plugin „Textbox Studio", C++/Qt).
Ziel: Die Layout-/Spacing-Struktur des Docks (`plugin/src/textbox-dock.cpp`, Dock-Klassen-UI) auf die
Figma-Vorlage „Group 1" abgleichen — ohne Verhalten, Labels oder Farben zu erfinden.

## Referenz-Artefakte (im Repo)
- `figma/group1.png` — Pixel-Referenz des gesamten Docks mit einer geöffneten Karte, 405×559 px @1x. Lies dieses Bild mit dem Read-Tool und gleiche Details an den Pixeln ab.
- `figma/group1.svg` — Vektor-Export der Gruppe (Text als Outlines).
- `figma/group1_regions.json` — per Pixel-Analyse ermittelte Rechtecke (x/y/w/h in @1x px, gruppiert nach Farbrolle). Das ist die maßgebliche Maßtabelle.

## Maßtabelle (Group 1 = Dock-Rahmen 404×557 @1x, Ursprung左上 = oben links; alle Werte auf ganze Pixel runden)
1. **Titelleiste** (y 0..21, h≈21): volle Breite, Panel-/Section-Hintergrund des Themes, grauer Titel „Textbox Studio". (Das echte Dock hat den nativen OBS-Dock-Titel; die interne Status-/Titelzeile `dock_status_lbl_` entsprechend hoch/compact halten.)
2. **Suchleiste** (Strip y 22..62, h≈40): links Profil-Combo `profil_select_` x=7 w=148 h=27 (y=28), Gap 8, rechts Suchcombo `card_search_` x=163 w=234 h=27; Rand links/rechts 7.
3. **Content-Panel** (y 63..516, h≈453): Widget-Hintergrund des Themes, 1px Border, abgerundete Ecken; Innenrand links/rechts ≈12–13.
4. **Karten-ID-Bar** (`id_bar`, y≈75..104): ID-Chip x=12 w=31 h=29 (Accent-Border), ID-Feld `id_edit` x=41 w=228 h=27 (dunkler Inset), danach 3 Icon-Buttons (▼, Duplizieren, Trash) x=277/314/351 je 28×27, Button-Gap 8.
5. **„SPEZIFISCHE CSS-REGELN"-Frame** (`rows_frame`, x=13 y=116 w=367 h=151, Border, radius): Header-Zeile y≈119 mit Label-Pill x=17 und +-/Trash-Buttons x=310/344 (28×27, y=121); Regelzeilen im Pitch 38: Label-Inset x=17 w=71 h=27, Value-Inset x=113 w=226 h=27, Drag-Handle rechts x≈350..374 (3 Bars à 2px).
6. **„GENERELLE CSS-REGELN"-Frame** (`css_frame`, x=13 y=275 w=366 h=37, collapsed Header): Buttons x=311/346 (28×27, y=280).
7. **„VORLAGE"-Frame** (`tpl_grp`, x=13 y=320 w=367 h=51): Label y≈326; Template-Feld x=21 y=339 w=318 h=27 (dark inset); Icon-Button rechts x=345 y=339 28×27.
8. **Karten-Actionbuttons** (y=379, h=29): „Zu Szene" `to_scene_btn` x=13 w=177; „Leeren" `clear_src_btn` x=204 w=176; Gap 14.
9. **Bottom-Toolbar** (`bottom_toolbar`, Strip y 517..558, h≈41, Panel-Hintergrund): „+" x=8 28×27 (y=523), „↶ Rückgängig" x=44 w=89, Download-Icon x=328 28×27 (y=525), Gear-Icon x=366 28×27.

Rhythmus: Box-zu-Box-Abstand überall 8 px; Inputhöhen 27 px; Icon-Buttons 28×27; Actionbuttons h=29.
Subpixel-Regel: alles auf ganze Pixel runden; 0.5px-Borders auf 1px; Eckenradius = nativer Theme-Radius (nicht Figma-Radius nachbauen).

## Farbregeln (hart)
- Die Figma-Farben (#272A33/#323540/#1D1F26/#3C404D/#5B6273/#969696/weiß) sind Yami-Dark-Themewerte. **Mappe sie auf Theme-Rollen** über die bestehende Palette `tb_palette::dock_qss(...)` (Zeile ~1922) bzw. OBS-Theme-Variablen — die UI muss sich automatisch an Dark/Light/Yami anpassen.
- **Keine neuen hardcodierten Hex-Farben**, keine neuen Hover-/Pressed-/Selected-Farbwechsel (Johann 07.12: alle Hover-/Click-Farbwechsel entfernt; Farben folgen nur dem OBS-Theme via Settings).
- Keine custom-painted Imitationen von OBS-Widgets; ausschließlich native Qt-Komponenten (QComboBox, QLineEdit, QPushButton, QToolButton, QGroupBox, QListView, …). Siehe Theme-Referenz `C:/Users/Johann/tools/obs-official` (--add-dir).

## Struktur-/Code-Anker (textbox-dock.cpp)
root_layout ~1351; content_layout ~1359 (spacing 8); tb_layout ~1398; top_row ~1402; profil_select_ ~1409; card_search_ ~1448; dock_status_lbl_ ~1502; status_row ~1527; tbCardList_ ~1543; bottom_toolbar ~1649; tool_undo ~1666; inner_layout ~2069; id_layout ~2079; id_bar ~2083; id_edit ~2089; rows_frame ~2166; rows_layout ~2172; rows_bar ~2176; Regelzeilen ledit/vedit ~2251/2258; style_layout ~2446; prof_grp ~2449; profile_combo ~2470; css_frame ~2528; css_layout ~2531; css_bar ~2534; tpl_grp ~3094; to_scene_btn ~3179; clear_src_btn ~3185.

## Constraints
- Verhalten/Interaktionen unverändert: objectNames, Signale, Undo, Collapse-Logik, Drag&Drop, Locale-Labels (deutsch, Umlaute exakt) bleiben.
- Group 1 zeigt das Dock mit einer geöffneten Karte — die Karten-Widgets in `tbCardList_` bekommen die interne Struktur (ID-Bar → Regel-Frame → Generelle-Frame → VORLAGE → Actionbuttons) mit den Maßtabellen-Werten; Liste-Spacing bleibt Box-zu-Box 8.
- Best Practices: keine magischen Zahlen über die Maßtabelle hinaus — konsistente Konstanten für die Spacing-Werte; keine Layout-Regierungen, keine redundanten setStyleSheet-Hacks, die das Theme überschreiben.

## Akzeptanzkriterien (selbst ausführen und im Report belegen)
1. `cmake --build plugin/build_x64 --config Release` erfolgreich (Link gegen OBS ok).
2. `ctest --test-dir plugin/build_x64 -C Release` grün (bestehende Tests unverändert).
3. `git diff` zeigt keine neuen hardcodierten Hex-Farben und keine neuen Hover-/Press-Farbregeln.
4. Alle objectNames/Verhalten erhalten (diff enthält keine Removals von Connects/objectNames).
5. **Kein `git commit`** — Änderungen nur im Working Tree.

Report am Ende: kurze Liste der geänderten Stellen (Zeile → Maß) + Build-/ctest-Output.
