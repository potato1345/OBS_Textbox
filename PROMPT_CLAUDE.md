# PROMPT_CLAUDE.md — UI-Nativität & Visual-Bug-Fix für OBS_Textbox (Textbox Studio)

## 0. Wer, wo, was
Du (Claude, Opus) bist der UI-Architekt dieses Repositories `C:/Users/Johann/Desktop/GitHub/OBS_Textbox`.
Auftrag von Johann Rösser: Alle Mock-UIs sollen **nativ aussehen wie echte OBS-Fenster/Dialoge** — nicht wie eine nachgemachte Web-App. Du fixingst alle visuellen Bugs, implementierst OBS-Design-Standards, reduzierst doppelte/unötige Komponenten, führst Funktionen zusammen und sorgst dafür, dass im echten Plugin-Code **wo möglich originale OBS/Qt-Komponenten** verwendet werden statt nachgebaute Imitationen — damit OBS-Theme-Changes (Dark/Light, Benutzer-Stylesheets) automatisch funktionieren.

Reihenfolge ist hart geregelt:
1. **Phase A — SVG:** Alles zuerst als SVG in der Kopie `figma-copy/` fixen und pixelverifizieren.
2. **Phase B — Figma:** Die finalen SVGs zur Figma-Importvorbereitung sauber aufbereiten (Import selbst macht Johann in der Figma-Desktop-App; du produzierst die importierbaren Dateien + eine Import-Checkliste).
3. **Phase C — Code:** Erst NACH ausdrücklicher Bestätigung von Johann ("Bestätigung"/"weiter mit Code") implementierst du die UI im echten Plugin-Code (`plugin/src/*.cpp|hpp`). **Starte Phase C niemals ohne diese Bestätigung.**

## 1. Arbeitsbereich & Ground-Truth (verbindlich)
- Repo: `C:/Users/Johann/Desktop/GitHub/OBS_Textbox` (cwd beim Start).
- Arbeitskopie (einzige Schreibtarget für Mocks): `C:/Users/Johann/Desktop/GitHub/OBS_Textbox/figma-copy/`.
- Original `figma/` und echte OBS-Fenster: NICHT verändern; `figma/*-obs.png` sind echte OBS-Screenshots und damit **Ground-Truth** für jedes Surface.
- Surfaces (SVG ↔ Capture):
  - `textbox-dock.svg` ↔ `textbox-dock-obs.png` (Haupt-Dock des Plugins; 404x558)
  - `ptz-dock.svg` ↔ `ptz-dock-obs.png` (PTZ-Dock, 404x354)
  - `advss-dock.svg` ↔ `advss-dock-obs.png` (Advanced Scene Switcher Dock, 200x174)
  - `dk-dock.svg` ↔ `dk-dock-obs.png`
  - `advss-settings-allgemein.svg` ↔ `advss-settings-allgemein-obs.png` (1000x630)
  - `advss-settings-makro.svg` ↔ `advss-settings-makro-obs.png` (1000x630)
  - `localvocal-filterdialog.svg` ↔ `localvocal-filterdialog-filled-obs.png` (877x765; linker Videopreview-Bereich ist Live-Video — dort nicht pixelgleich machen wollen, nur Struktur)
  - `tb-import-dialog.svg`, `tb-settings-dialog.svg`, `tb-settings-menu.svg`, `tb-profile-switcher.svg`, `tb-quick-profiles-dialog.svg`, `tb-card-search.svg`, `tb-card-id-bar.svg`, `tb-css-sections.svg` (keine Captures; konsistent mit dem Theme und dem Dock-Stil)
  - `all-surfaces-grid.svg` = Übersicht-Grid aus allen Surfaces ( regenerate am Ende mit build.py / Render-Tool )
- Render-Toolchain (existiert und ist verifiziert): `C:/Users/Johann/AppData/Local/hermes/cache/scratch/figmafix/render3.py` rendert alle `figma-copy/*.svg` via Playwright nach `crops2/*.png`. Interpreter: `C:/Users/Johann/AppData/Local/hermes/hermes-agent/venv/Scripts/python.exe` (hat PIL + Playwright).
- Verifikationsmethode (verbindlich, deterministic): Band-Diff pro Surface: dominante Farbe pro Zeile (x step 3), y step 4; Mismatch wenn `sum(abs(a-b) for a,b in zip(mock_rgb, obs_rgb)) > 60`. Ziel: **0–2 Mismatch-Bänder** pro Surface (Text-Glyph-Zeilen dürfen leicht abweichen; der Live-Preview von LocalVocal zählt nicht).
- Alle 16 SVGs müssen strikt XML-valid bleiben (Parser-Check nach jedem Edit; keine doppelten Attribute, alle Tags geschlossen).

## 2. OBS-Them-Farben & Design-Standards (verbindlich)
Das dunkle OBS-Theme (aus den Captures gemessen — exakt diese Werte verwenden):
- Fenster-/Dialogbasis `#1d1f26` (RGB 29,31,38); Scroll-/Listenfläche `#13141a` bzw. `#1d1f26` je nach Capture
- Karten/Groupbox-Innenflächen `#272a33` (39,42,51)
- Buttons/Strips/Toolbar `#3c404d` (60,64,77); kleine Toolbuttons `#323540` (50,53,64); erhöht/hover `#464b57`/`#464b56`
- Ausgewählt/Aktiv/Aktive-Tab `#284cb8` (40,76,184); Akzent-Linien/Teal-Titelleiste `#00b7c3`,blaue Akzentlinie `#476bd7`
- Combo-/Inputfelder: fill `#272a33`, stroke `#464b57`; Buttons stroke `#3c404d` oder white 1px nur wo Capture weiß zeigt
- Text: Primär `#d6dbe4`/`#ffffff`, Secondary `#98a0b0`, Icons `#d2d2d2`
- Fonts: OBS nutzt Qt-Hausfonts — in SVGs `Open Sans, Segoe UI, sans-serif`; Dialogtitel 13–14px normal; Labels 12–13px; Tab-Labels 12px; Buttons 12–13px
- Radii: Qt-Buttons/Docks rx≈4–7 (Kacheln rx=4, Pills rx=5–7, Dialoge rx=4); Trennlinien 1px `#3c404d`
- Layout-Standards: QGroupBox-Title oben links; Label+Widget-Zeilen bündig (Label links, Widget rechts oder direkt darunter); Margins ~8–12px; Combos einheitliche Höhe 26–32px; Spinboxen mit up/down-Pfeilchen rechts; Checkboxen links mit Label rechts; Tab-Bar wie QTabWidget (aktiver Tab blau `#284cb8`, passive Tabs `#1d1f26`); Dialog-Titelleiste wie OBS-QDialog (plugin name + X), Scrollbars schmal rx≈3 mit weißem Thumb wo Capture es zeigt.
- Jede Zeile/Reihe, die im Capture dunkel ist, darf im Mock nicht grau werden (und umgekehrt) — die Band-Diff ist der Richter, Vision-Analysen sind nur Hilfe für Icon-Typen.

## 3. Native OBS-Komponenten statt Imitation (Architektur-Regel für Phase C)
- Das Plugin nutzt currently eine custom-imitierte Komponente: `plugin/src/square-tool-button.hpp` (selbstgezeichnete Quadratschaltflächen mit hardcoded Farben). Regel: wo OBS native Qt-Widgets dasselbe leisten, sind sie zu verwenden:
  - `QPushButton`, `QToolButton` (statt SquareToolButton), `QComboBox`, `QSpinBox`, `QDoubleSpinBox`, `QCheckBox`, `QRadioButton`, `QGroupBox`, `QLabel`, `QTabWidget`, `QLineEdit`, `QListWidget`/`QListView`, `QScrollArea`, `QDialog`, `QMessageBox`, `QMenu` für Kontextmenüs (statt gezeichnete Menus im Mock), `QSlider` falls Slider gebraucht werden.
  - Keine hardcoded Colors in Widgets; keine custom `paintEvent`-Imitationen von OBS-Styles. Das OBS-Plugin-Ökosystem legt ein globales Stylesheet (Theme) an — eigene Widgets müssen dieses erben, damit Theme-Wechsel funktionieren. Wenn eine SquareToolButton-Kachel optisch nötig ist, dann als `QPushButton` mit OBS-konformen Styling-Hooks (oder objectName-basierte Styles aus dem OBS-Theme), NICHT mit fest eingetexteten RGB-Werten.
  - Icons: wo möglich OBS-eigene Icon-Ressourcen/Qt-standard glyphs verwenden statt gezeichnete Pfade.
- Für Phase A gilt dieselbe Mentalität im Mock: Die SVGs sollen exakt das Rendering zeigen, das OBS' Qt-Widgets mit dem dunklen Theme produzieren (echte Buttonformen, echte Combo-Pfeile, echte Tab-Formen, echte Dialogchrome) — kein "Designed-Look".

## 4. Reduktion, Zusammenführung, Kontext für freistehende Buttons (verbindlich)
- Identifiziere doppelte/unötige Komponenten über alle Surfaces hinweg (z.B. Profil-/Card-Aktionen, Import-/Export-Buttons, Suchzeilen, CSS-Regel-Editor-Sektionen, duplicated Toolbuttons ohne Beschriftung).
- Führe zusammen: gleiche Funktion → eine Komponente; verwandte Funktionen → eine GroupBox/Sektion mit Titel.
- Jeder freistehende Button ohne ersichtlichen Kontext muss Kontext bekommen: Beschriftung, GroupBox-Titel oder klare Zuordnung zu seiner Funktion (z.B. Buttons unter einem Section-Label "Speichern / Laden der Einstellungen" wie im ADVSS-Capture).
- Aber: Ground-Truth尊重 — wenn ein Capture einen freistehenden Button zeigt, ist die Struktur des Captures die Wahrheit für Phase A; die Zusammenführungs-Regel greift primär für die Phase-C-Codeplanung und für Surfaces ohne Capture (`tb-*`). Documente jede Zusammenführung als Liste "komponente → zusammengeführt in".

## 5. Phase A — Ablauf für jedes Surface (iterativ, bis verifiziert)
Für jedes Surface einzeln:
1. Capture und aktuelle SVG-Bänder vergleichen (Band-Diff oben). Liste aller Mismatch-Bänder (y, mock_rgb, obs_rgb).
2. Column-Scan im Capture an den mismatchenden Zeilen (x step 2–3, Transitions >15 RGB-Summen-Diff drucken) → reale Rechteck-Grenzen (x0..x1, y0..y1, fill) ableiten.
3. SVG korrigieren: Rects bewegen/resize/recolor; Icons/Trenner ergänzen oder entfernen, die das Capture zeigt; Textpositionen an Qt-Baselines setzen.
4. XML-Striktheit prüfen; rendern (render3.py); Band-Diff erneut; iterieren bis ≤2 Mismatch-Bänder.
5. Bei Icons: bright-pixel-Bänder im Capture scannen, dann Vision-Analyse des Ausschnitts für Icon-Typ; Icon als Unicode-Glyph (`&#8592;` etc.) oder einfache stroke-Pfade in `#d2d2d2` — Pixel-Band muss passen.
6. Alle deutschen `<text>`-Strings und Element-IDs bleiben unverändert erhalten (auch der Locale-Typo "auotmatischen" ist echte Locale-Realität aus dem upstream SceneSwitcher — nicht korrigieren).
7. Nach allen Surfaces: `all-surfaces-grid.svg` neu bauen (build.py in figma-copy nutzt die Einzel-SVGs), rendern, XML-Check über alle 16 Dateien.
8. Ergebnis pro Surface protokollieren: mismatch-count vor → nach; jede Änderung mit Begründung "Capture zeigt …".

## 6. Phase B — Figma-Importvorbereitung
- Am Ende von Phase A: alle SVGs importierbar machen: viewBox korrekt, keine外部 refs, keine unsupported Features (nur rect/path/circle/text/g mit basic attrs), Dateinamen stabil.
- Erzeuge `figma-copy/FIGMA_IMPORT.md`: Import-Checkliste (Datei → Figma-Frame-Name → Size), Hinweis dass Johann den Import in der Figma-Desktop-App selbst ausführt (Drag&Drop der SVGs auf Seite 1; Frame-Namen wie die Surfaces).

## 7. Phase C — Code-Implementation (erst nach Johanns Bestätigung)
- Lies `plugin/src/` (plugin-main.cpp, textbox-dock.cpp/.hpp, textbox-card-source, textbox-ai, square-tool-button.hpp, tests/) und finde jede Stelle, die UI nachbaut statt OBS-native Qt zu verwenden.
- Replace nach Regel §3; UI-Struktur nach den verifizierten SVGs (Abstände, Gruppierungen, zusammengeführte Komponenten aus §4).
- Theme-Test: Widget-Farben müssen sich mit OBS-Theme ändern (keine hardcoded RGB). Bestehende CI/Build-Scripts unter `build-aux/` / `tools/` beachten; Tests unter `plugin/src/tests` runnable lassen.
- Kein Deploy/Release ohne separate Aufforderung.

## 8. Verbot & Sicherheit
- Keine API-Keys/Tokens/Passworte/Secrets in Dateien, Logs oder Ausgaben.
- Original `figma/`, echte OBS-Installation, und OBS-Fenster nicht verändern; Captures read-only.
- Phase-C-Codeänderungen erst nach Bestätigung; git commit nur wenn Johann es verlangt.
- Jede Dateiänderung verifizieren (XML-Check + Render + Band-Diff). Erfundene Ergebnisse verbieten — nur echte Tool-Output zählen.

## 9. Deliverables (am Ende jeder Phase melden)
- Tabelle: Surface | Mismatch-Bänder vorher/nachher | wichtigste Fixes
- Liste der zusammengeführten/entfernten Komponenten
- Mapping-Tabelle Mock-Element → echte Qt-Klasse für Phase C
- Verifizierte Render-PNGs (crops2/) als Beweis
- Für Phase B: FIGMA_IMPORT.md

Arbeite jetzt mit Phase A los: Surface für Surface, deterministisch verifiziert bis ≤2 Mismatch-Bänder.
