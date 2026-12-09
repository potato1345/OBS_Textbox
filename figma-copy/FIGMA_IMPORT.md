# FIGMA_IMPORT.md — Import-Checkliste (Phase B)

Den Import führt Johann selbst in der **Figma-Desktop-App** aus: Die SVGs per Drag & Drop auf **Seite 1** ziehen.
Jedes SVG wird zu einem Frame. Den Frame danach wie in der Spalte „Figma-Frame-Name“ benennen; Figma übernimmt
sonst den Dateinamen.

## Vorbereitung (bereits erledigt und geprüft)

- Alle 16 SVGs werden mit `python figma-copy/rebuild/build_all.py` neu erzeugt (deterministisch).
  Danach läuft `figma_normalize.py` automatisch mit.
- Nur `svg / g / rect / path / circle / text` mit Basis-Attributen. `<line>` wurde in `<path>` umgewandelt,
  `<title>`, `data-fmt` und `visibility` sind entfernt.
- Keine externen Referenzen (`href`, `url(...)`), keine Filter, Masken, Gradienten oder eingebetteten Bilder.
- `width`/`height` entsprechen genau der `viewBox` (Ursprung 0 0), für alle 16 Dateien geprüft.
- Attribute nur: `id x y width height rx d cx cy r fill stroke stroke-width stroke-linecap stroke-linejoin
  font-family font-size font-weight text-anchor transform`, dazu `fill-rule`/`fill-opacity` bei einigen Icon-Pfaden
  (beides importiert Figma nativ). Alle Dateien sind strikt XML-valide (Parser-Check).
- Schrift: `Open Sans, Segoe UI, sans-serif`. Ist Open Sans in Figma nicht installiert, ersetzt Figma die Schrift.
  Dann einmal *Missing fonts → Open Sans* zuordnen. Die Fenstertitel der Windows-Titelleisten nutzen `Segoe UI`.

## Checkliste

| ☐ | Datei | Figma-Frame-Name | Größe (px) |
|---|---|---|---|
| ☐ | `textbox-dock.svg` | Textbox Studio Dock v1.2.69 | 404 × 558 |
| ☐ | `ptz-dock.svg` | PTZ Steuerung Dock | 404 × 354 |
| ☐ | `advss-dock.svg` | Advanced Scene Switcher Dock | 200 × 174 |
| ☐ | `dk-dock.svg` | Downstream Keyer Dock | 200 × 286 |
| ☐ | `advss-settings-allgemein.svg` | ADVSS Einstellungen – Allgemein | 1000 × 630 |
| ☐ | `advss-settings-makro.svg` | ADVSS Einstellungen – Makro | 1000 × 630 |
| ☐ | `localvocal-filterdialog.svg` | Filter – LocalVocal | 877 × 765 |
| ☐ | `tb-settings-menu.svg` | TB – Zahnrad-Menü | 420 × 206 |
| ☐ | `tb-settings-dialog.svg` | TB – Einstellungen | 520 × 967 |
| ☐ | `tb-quick-profiles-dialog.svg` | TB – Schnell-Profile | 420 × 311 |
| ☐ | `tb-import-dialog.svg` | TB – Datenarchiv (A Start / B geladen / C Kopfdaten) | 1500 × 1284 |
| ☐ | `tb-profile-switcher.svg` | TB – Schnellprofil-Wahl | 346 × 235 |
| ☐ | `tb-card-search.svg` | TB – Karten-Suche | 346 × 351 |
| ☐ | `tb-css-sections.svg` | TB – CSS-Sektionen | 366 × 602 |
| ☐ | `tb-card-id-bar.svg` | TB – Karten-ID-Leiste | 366 × 234 |
| ☐ | `all-surfaces-grid.svg` | Alle Surfaces (Grid) | 5244 × 2377 |

Hinweise:
- `all-surfaces-grid.svg` enthält alle 15 Surfaces noch einmal inline (Reihe 1 mit Capture, Reihe 2 `tb-*`).
  Für reine Übersicht nur das Grid importieren, zum Bearbeiten die Einzeldateien.
- Die Gruppen-IDs (`<g id="…">`) werden in Figma zu Layer-Namen, etwa `card-saveload`, `btn-stop` oder `lv-properties`.
- Im LocalVocal-Dialog ist die Video-Preview bewusst eine dunkle Platzhalterfläche (`video (live, nicht nachgebildet)`).

## Verifikation (Stand der Übergabe, neu gemessen am 2026-12-07)

Band-Diff gegen die OBS-Captures (PROMPT §1: dominante Zeilenfarbe, x-Schritt 3, y-Schritt 4, Schwelle > 60).

| Surface | Bänder `figma/` Original | Bänder `figma-copy` vorher* | Bänder jetzt |
|---|---|---|---|
| textbox-dock | 50 | 3 | **1** (y400: Gleichstand 58:57, AA-Pixel der Pillen-Ecke #3B3F4C vs. #3C404D) |
| ptz-dock | 24 | 0 | **0** |
| advss-dock | 16 | 1 | **0** |
| dk-dock | 6 | 0 | **0** |
| advss-settings-allgemein | 64 | 0 | **0** |
| advss-settings-makro | 9 | 0 | **0** |
| localvocal-filterdialog | 36 | 7 | **0** strukturell (4 Bänder y44–64 liegen in der Live-Preview y42–210 und zählen nicht) |

\* Die niedrigen „vorher“-Werte in `figma-copy` kamen von ganzflächigen Farbstreifen-Rects. Die haben die
Metrik bedient, aber die Widgets übermalt (z. B. fehlende Feldflächen und ein weißer Balken im textbox-dock).
Diese Kopien wurden deshalb nicht geflickt, sondern aus der Capture-Geometrie neu aufgebaut.
Vergleichs-Renders: `C:/Users/Johann/AppData/Local/hermes/cache/scratch/figmafix/crops2/*.png`.
