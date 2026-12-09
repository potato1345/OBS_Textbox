# Runde 11 — 1:1-Audit-Pass gegen figma/group1.svg (Ground-Truth-Geometrie)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox (Plugin "Textbox Studio").
Ground Truth: figma/group1.svg + figma/svg_shapes.json (Card 404x557). Stand nach Runde 10
live verifiziert ~88% nah; Profil-Sektion raus, CardFramePanel, BarAlignedCombo sind drin
(commit f489a31, v1.2.72). Ziel dieser Runde: jede Ground-Truth-Form systematisch gegen den
Code prüfen und Abweichungen korrigieren — 88% -> 1:1.

## Arbeitsweise
1. Figma-Geometrie programmatisch extrahieren: figma/svg_shapes.json enthält alle Shapes mit
   bb (bounding box), fill, stroke. Vergleiche EACH Form mit dem, was textbox-dock.cpp +
   textbox-palette.hpp zur Laufzeit erzeugen (Layout-Margins, Bandhöhen, Radien, Border).
2. Live-Geometrie ist UIA-verifiziert: Dock tbPanel x2133..2559 (Viewport 412), Karten
   392x358 collapsed, Bands bündig zur Card — die Dock-Breite ist variabel; relative
   Proportionen aus dem SVG (404-Basis) müssen stimmen, nicht absolute Pixel.
3. Nur plugin/src/textbox-dock.cpp, textbox-dock.hpp, textbox-palette.hpp editieren.

## Prüfliste (SVG-Referenzwerte, Card = 404 breit, x von Card-linker-Kante 0.5)
- Card: bb 0.5,1.0 .. 404.5,558.0; fill #272A33; stroke #3C404D 1px; Eckenradius ~2.5.
- Header-Band: bb 1.5,1.0 .. 403.5,20.6 (Höhe ~19.6); fill #323540; untere Kante eckig,
  obere Ecken folgen Card-Radius.
- Top-Row-Bars: zwei Bars y27..56 (Höhe 29): links bb 6.5..155.5 (Profil-Combo, flacher
  Left-Margin ~5.5), rechts bb 162.5..397.5 (Such-Combo). Beide: fill #272A33, stroke #3C404D,
  Radius ~4 (tbInsetBar/tbInBar-Rollen — prüfen dass Radien/Margins exakt sitzen).
- Title-Label im Header bb 8.7..97.6, y5.9..15.2 (linksbündig ~8, vertikal zentriert im Band).
- Footer-Band: bb 1.0,516.5 .. 404.5,557.5 (Höhe ~41); fill #323540; obere Kante eckig,
  untere Ecken folgen Card-Radius.
- Section-Pillen/Trennlinien: durchgehende Idle-Linie (tb_paint_continuous_handle_column),
  keine Doppelborder zwischen Band und Card-Frame, kein 2px-Versatz links/rechts
  (Flucht tbFluchtL/tbFluchtR muss Card-Flucht sein, nicht Panel-Flucht).
- Alle Gaps: durchgehend 8 (Root-spacing 0, tbCardList spacing 4 => sichtbarer Gap 8).
- GRELL: keine Hover-/Press-Farbänderungen, keine neuen Hex-Farben — alles über
  tb_palette::current()/Palette-Rollen. Deutsche Labels/Umlaute unverändert.

## Regeln (bewährt, unverletzlich)
- Kein git commit, keine neuen Dateien außer diesem Bericht.
- Kein Verhalten außerhalb des UI: Karten-State/JSON, Profile, Macros, ctest-Suiten bleiben.
- SizeHint/Persistenz-Konventionen für alle Toggles beibehalten (Runden 3-7 Fixes).
- OBS-QSS darf nicht überschrieben werden außer über die bestehenden tbCardList-Kappen.

## Akzeptanz
- cmake --build plugin/build_x64 --config RelWithDebInfo => exit 0 (MSVC-Varianten ignorieren).
- ctest --test-dir plugin/build_x64 -C RelWithDebInfo => 8/8 Passed.
- Melde am Ende: Tabelle "SVG-Form -> Code-Stelle -> korrigiert/unverändert" mit Zeilennummern,
  sowie jede Abweichung, die du nicht korrigieren konntest (mit Grund).
