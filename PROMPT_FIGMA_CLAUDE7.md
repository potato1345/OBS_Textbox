# Aufgabe: Textbox-Studio-Dock — Runde 7: exaktes Fill-/Border-System (Pixel-Boundary-Scan Ground-Truth)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox, plugin/src/textbox-dock.cpp + textbox-palette.hpp.
Direkte Pixel-Boundary-Scans von figma/group1.png ergeben DAS System (Rollen aus tb_palette, keine Hex):

## Fill-/Border-System (maßgeblich)
1. Karten-/Section-Frame: Füllung = widget_bg Rolle, Border 1px = border Rolle. (OK wie jetzt.)
2. Header-Band und Footer-Toolbar-Band: eigener Band-Hintergrund = section_bg Rolle (heller als
   Karten-Füllung), KEIN Border. Der Footer-Rahmen wurde in Runde 5 entfernt — wieder als Band
   mit section_bg-Füllung ohne Border implementieren; Header-Band同理 (Header-Zeile sitzt auf
   hellerem Band, nicht auf Panel-Füllung).
3. Felder (ID-Feld, Regel-Wertfelder, VORLAGE-Bar-Feld, Profil/Suche-Combos, ID-Feld):
   Füllung = inset_bg dunkle Rolle (DUNKLER als Karten-Füllung!), Border 1px border Rolle, radius 6.
   Aktuell sind Felder heller als die Karte — invertiere die Kontrast-Richtung.
4. Icon-Chips (alle QToolButton-Chips: Trash, Copy, +, Chevron-Button, Download, Gear, Footer-Chips):
   Füllung TRANSPARENT (gleich Container), Border 1px border Rolle, radius 6, Glyph hell.
   Aktuell: Chips mit eigener hellerer Füllung — Füllung entfernen, nur Border lassen.
5. Regel-Label-Chips (--zeile-N): Füllung = border Rolle (die Border-Farbe als Füllung!), Border none,
   Text hell, radius 6. Aktuell: Chip mit inset-Füllung + Border — invertiere zu border-Farbe als Füllung.
6. ID-Label-Chip („ID"): Füllung widget_bg, Border 1px = accent/Border hellere Rolle (in Figma etwas
   heller als normale Borders), radius 6.
7. Buttons „Zu Szene"/„Leeren": Füllung widget_bg + Border border Rolle (prüfe: aktuell ok, sonst anpassen).
8. VORLAGE-Box: Bar mit inset? Messung: VORLAGE-Bar-Füllung = inset dunkel (29,31,38) mit Download-Chip
   (transparent+Border) inside; Label-Zone oben inside ebenfalls inset. Umsetzung: Bar = inset-Füllung
   + Border, Label+Feld+Chip darin.
9. Section-Header-Bars (SPEZIFISCHE/GENERELLE): Füllung widget_bg (Karten-Füllung!), Border 1px,
   +/Trash-Chips transparent+Border. Aktuell Bar mit hellerer/inset-Füllung — auf widget_bg stellen.

## Metrik bleibt wie Runde 6 (Höhen 27, Gaps wie tb_metrics) — nichts sonst ändern.
## Nicht ändern: Verhalten (keine connect-/objectName-/Property-Entfernungen), Labels, PROFIL-Row,
Scrollbar, Mehr-Karten. Keine neuen Hex-Farben — nur tb_palette-Rollen. Kein Commit.
## Akzeptanz: RelWithDebInfo exit 0, ctest 8/8.
