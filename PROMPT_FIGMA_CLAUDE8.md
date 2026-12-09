# Aufgabe: Textbox-Studio-Dock exakt auf Figma-„Group 1" bringen (SVG-Grundtruth)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox — OBS-Plugin „Textbox Studio", Dock in plugin/src/textbox-dock.cpp (+ .hpp, textbox-palette.hpp).

## Neuer Ground-Truth: figma/group1.svg (fresh exportiert, byte-identisch mit dem alten Export — das Design ist unverändert; alle bisherigen Runden haben dieimplementierung falsch getroffen). figma/svg_shapes.json enthält jede Form mit exakter fill/stroke/Bbox (1×, Koordinaten = Dock-Pixel, Dock ist 404×557 @1×). figma/group1.png ist 1× (405×559) — frühere „2×"-Messungen waren skaliert-falsch.

## VORHER (Ist-Zustand des Docks, per Pixel-Audit verifiziert) vs NACHHER (SVG-Soll)

| Element | VORHER (falsch) | NACHHER (SVG-Soll, exakt) |
|---|---|---|
| Content-Hintergrund hinter ID/Section/Generelle/Vorlage/Buttons | Kartenfüllung (dunkel) | **hellere innere Frame #464B59**, x6.5–386.5, y69–415, ohne Border, Radius ~2. Diese Frame fehlt komplett — größte sichtbare Abweichung! |
| Titelband | ohne Band | Band **#323540** x2–404, y1–21 (h 20), Titel weiß, x6–90 |
| Header-Band | Bänder/Combos falsch gefüllt | Band **#323540 + Border #3C404D**, x1–404, y21–62 (h 41). DARIN zwei Combos mit Füllung **#272A33** + Border **#3C404D**: Profil x6–155 (149×29), Suche x162–397 (235×29), Gap 7. Combos sind NICHT dunkler inset! |
| ID-Zeile (y75–104) | Chip mit Border nur | ID-Chip = **solide Füllung #5B6273** (x12–~43, 30×29); ID-Feld = **#1D1F26 mit Border #5B6273** (x44–265, ~221×29); 3 Icon-Chips **#272A33 + Border #3C404D**, 30×29, x276/314/350 |
| Section-Frame y115–268 (153h) | Pill/Chips ok-ish | Frame #272A33+Border #3C404D; darin Pill **#3C404D ohne Border** x16–204 (188×30) mit Chevron+Label weiß; Chips +/Trash #272A33+Border 30×29 x310/344 |
| Regelzeilen y158/196/234 (Pitch 38) | Label-Chips falsch, Handle als Chip | Label-Chip = **#1D1F26 + Border #5B6273**, 72×29, x16; **senkrechte Trennlinie #5B6273, 1px, x=100, y159–264** (verbindet die drei Reihen optisch); Wertfeld #1D1F26+Border #5B6273 228×29 x112; Drag-Handle = **zwei graue 23×2-Striche** (#969696) x350 y+10/+17 — OHNE Chip-Rahmen |
| Generelle-Frame y274–313 (39h) | ok | #272A33+Border; Pill #3C404D x17–197 (180×30); Chips x311/345 |
| VORLAGE-Frame y319–372 (53h) | ok | #272A33+Border; Feld #1D1F26+Border #5B6273 x20–339 (319×29); Download-Chip #272A33+Border x344–374 |
| Buttons y378–409 | ok | „Zu Szene" 178×31 x12, „Leeren" 177×31 x204, Gap 14, Füllung #272A33+Border #3C404D |
| Toolbar-Band y516–557 | ok | Band **#323540 + Border #3C404D** (x1–404, h 41); Chips #272A33+Border: x8 (29×29), „↶ Rückgängig" x44–134 (90×29), x328, x366 |
| Card | ok | #272A33 + Border #3C404D, 404×557, Radius ~2 |
| Radien überall | 6 px | **4 px** (SVG ~2.5; Qt rendert 4 stabil, visueller Eindruck erhalten) |
| Vertikale Gaps | 8 px | Frames untereinander **6 px** (268→274, 313→319, 372→378); Header→inner frame 7 px; inner frame endet y415, Toolbar startet y516 (freier Bereich zwischen innerer Frame und Toolbar bleibt Karte #272A33) |

## Farb→Theme-Mapping (Pflicht: keine neuen hardcodierten Hex)
Erweitere tb_palette::current() um semantische Slots und mappe sie auf QPalette-Rollen des aktiven OBS-Themes (Dark/Light/Yami passen sich automatisch an):
- card_bg #272A33 = Window
- band_bg #323540 = AlternateBase
- inner_frame #464B59 = Button (oder Mid, wähle die Rolle die in Yami/Dark/Light relativ heller als Window ist)
- chip_bg #272A33 = Window + border #3C404D = Mid/Border-Rolle
- inset_field #1D1F26 = Base
- field_border + divider + ID-Chip-Füllung #5B6273 = Dark/Accent-Rolle (aktuell schon als accent gemappt)
- pill #3C404D = Mid-Rolle, borderlos
- placeholder #969696 = disabled Text-Rolle
Mappe so, dass in Yami.Original die oben gemessenen Hex-Werte herauskommen; in Light/Yami.Light automatisch invertiert hell.

## Verhalten unverändert
Keine connect/setObjectName/setProperty/removeWidget entfernt, keine Labels/Umlaute geändert, keine Logik. Nur QSS/Styling/Layout-Maße/Palette-Slots.

## Nach der Implementierung
cmake --build plugin/build_x64 --config RelWithDebInfo && ctest --test-dir plugin/build_x64 -C RelWithDebInfo (8/8 grün). Keine Commit.
