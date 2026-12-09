# Phase A — Bericht (SVG-Fixes in figma-copy/)

Erzeugung: `python figma-copy/rebuild/build_all.py`.
Das Skript baut die 7 Capture-Surfaces (`rebuild/*.py` auf dem gemeinsamen Kit `rebuild/kit.py`), dann die 8 `tb-*`
über `figma-copy/build_tb_ui.py`, normalisiert für Figma und baut zum Schluss das Grid.
`figma/` und die Captures wurden nicht verändert.

## 1. Surface | Mismatch-Bänder vorher → nachher | wichtigste Fixes

| Surface | vorher (figma / copy) | nachher | Wichtigste Fixes (jeweils „Capture zeigt …“) |
|---|---|---|---|
| textbox-dock | 50 / 3 | 1 | Streifen-Rects entfernt, alles aus der Capture-Geometrie neu: Toolbar des oberen OBS-Docks (Zahnrad, +, ▲▼), Dock-Titel #323540, Kopfzeile mit Combos (Rahmen + ▼), Karte #464B59 mit ID-Zeile, Sektionsboxen #272A33, Toggle-Pillen #3C404D, Felder #1D1F26 mit Rahmen #5B6273, Griffe, Profil-Zeile mit 3 Buttons, angeschnittene Karte 2 und Bottom-Bar. **Bugfix:** Das Label „VORLAGE“ wird im Plugin vom Feld abgeschnitten (Capture); im Mock ist es voll lesbar. |
| ptz-dock | 24 / 0 | 0 | Die alte Geometrie stimmte, war aber um (+1, +31) versetzt: Teal-Fensterrand, Lücke, Dock-Titel, Splitter, 4×4-Grid, Kameraliste, Presetliste mit Rand (x389) und Scroll-Griff. Weißer Spalt am Titel (fehlender Hintergrund) behoben. |
| advss-dock | 16 / 1 | 0 | Inaktiver Dock-Titel #202020 mit „…“-Ellipse, zweizeiliger Status-Text, Aktiv-Label mit weißem 2px-Rahmen, Stop-Button, Werkzeug-QToolButton mit Rahmenlinie. |
| dk-dock | 6 / 0 | 0 | Aktiver Tab als QTabBar-Tab (blau, Rahmen #476BD7, oben gerundet, unten eckig mit Akzentlinie y55, nicht über die volle Breite), Tab-Text 11px (Versalhöhe 8px wie Capture), 1px-Dockrahmen #3C404D an x0/x199, Zahnrad-Button x145–198, Toolbar mit 3 Trennern, Pause/Stopp-Icons. |
| advss-settings-allgemein | 64 / 0 | 0 | Layout an das Capture angepasst (gescrollter Ausschnitt): Status-Box mit Spinbox (Up/Down-Trenner), Aktiv-Label, Stop, 2 Combos mit Drop-Down-Trenner, Checkbox-Zeile mit Szene-Combo und Regex-Button, Hotkey-Hinweis, „Speichern / Laden“ mit Exportieren/Importieren, „Allgemeines Verhalten“ mit Log-Level. Titel schwarz auf Teal, Tabs als QTabBar. Label „Beim Start von OBS:“ 1px höher (Capture: Versalien ab y246). |
| advss-settings-makro | 9 / 0 | 0 | Splitter mit 2 Groupboxen; zentrierter Platzhaltertext im Umbruch wie im Capture; Kopfzeile mit Name, „Makro ausführen“ (Outline), Checkbox und 4-zeiligem Label, „Perform actions“-Combo und Zahnrad; Bedingungen-/Aktionen-Flächen #1D1F26 mit je einer Werkzeugleiste (+, Papierkorb, Trenner, ⇈ ↑ ↓ ⇊) und Layout-Umschalter. |
| localvocal-filterdialog | 36 / 7 | 0 (+4 Live-Preview) | Fensterrahmen (inaktiv), Filterlisten mit Auswahl und Auge-Icon, Toolbars, Effektfilter, Preview als Struktur, Modus-Combo, 4 gefüllte Groupboxen (Titel innen, fett), Combos mit Trenner, Flash-Attention-Checkbox mit ?-Icon, Local-Translation-Checkbox-Gruppe, Scrollbar, 1px-Rahmenlinie x846 (y219–700), Combo-Trenner bei x+w−24, Zurücksetzen/Schließen und Size-Grip. |
| tb-* (8, ohne Capture) | – | XML ok | Siehe Abschnitt 2. Dialoge im nativen OBS-Look (wie die ADVSS-/LocalVocal-Captures), Dock-Teile im Stil des Dock-Captures. |

Nachmessung 2026-12-07 (nach tmux-Neustart, deterministisch: build_all → render3 → finalcheck): Das einzige
verbleibende Band ist textbox-dock y400, ein Gleichstand 58:57, den ein einziger Antialiasing-Pixel der Pillen-Ecke
entscheidet (#3B3F4C im Capture vs. #3C404D). Laut §1 ist das zulässig. Zusätzlich im textbox-dock: 1px-Rahmenlinie #3C404D
an x0 und Pille „GENERELLE CSS-REGELN“ bis x196 (wie Capture).

Element-IDs der alten Kopien wurden übernommen, wo das Element weiter existiert, etwa `ss-bg`, `card-saveload`,
`card-generalbehavior`, `card-macros`, `card-macroedit`, `pane-conditions`, `cond-toolbar`, `lv-properties`,
`dk-tabs` und `dock-chrome`.

**Entfernte oder geänderte Texte, mit Begründung durch das Capture:**
- ADVSS Allgemein: Die Checkboxen „Benachrichtigungen…“, „Display warning…“, „Crash-…“, „Einstellungen sperren“ und
  „Rückgängig/Wiederholen…“ liegen im Capture außerhalb des sichtbaren Scrollbereichs.
- ADVSS Makro: Der Hinweis „Hinweis: Es wird empfohlen, Makros als Funktion…“ und das Suchfeld sind im Capture nicht
  sichtbar. Die Platzhaltertexte sind wie im Capture umbrochen (Wortlaut unverändert).
- textbox-dock: Die Beschriftung „↶ Rückgängig“ ist im Capture vom unteren Rand abgeschnitten.
- ptz-dock: Die Presetnamen stammen wörtlich aus dem Capture (`Trennbands"age`, `Kapps"age Hof mitte`).
  Das sind Kameradaten; die alte Kopie hatte „Trennbagger“ bzw. „Kappsäge“ geraten.
- Der Locale-Typo „auotmatischen“ bleibt erhalten.

## 2. Zusammengeführte / entfernte Komponenten (§4)

| Komponente | → zusammengeführt in | Status |
|---|---|---|
| Menü-Aktionen „Vorlagen-Ordner öffnen“ und „Vorlage aus index.html (classic) kopieren“ (`act_tpl_folder`/`act_tpl_copy`) | Einstellungen → Gruppe „Karten-Vorlagen“ (gleiche Funktionen, dort mit Erklärtext) | im Mock umgesetzt (`tb-settings-menu`) |
| Einstellungen → Gruppe „Google-Forms-API & OAuth“ (GOOGLE-FORM-ID, OAUTH-TOKEN-PFAD + Browse) | Datenarchiv → „Daten von URL“ (FORM-ID, TOKEN-PFAD + **Durchsuchen**). Beide Dialoge schrieben dieselben `state_.settings.google_form_id`/`token_path` (`textbox-dock.cpp:4043–4071` und `:5205–5215`) | im Mock umgesetzt |
| Freistehende leere Browse-Quadrate (IconSquareButton ohne Icon und Text, 4×) | Beschriftete Buttons „Durchsuchen“ neben dem jeweiligen Pfadfeld (wie die OBS-Pfad-Property) | im Mock umgesetzt |
| Freistehendes Mülleimer-Quadrat unter der Farbprofil-Liste (`del_prof_btn`) | Button „Farbprofil löschen“ mit Icon, rechtsbündig unter der Liste | im Mock umgesetzt |
| Freistehendes Tag-Icon-Quadrat (`kopf_edit_btn`) | Button „Kopfdaten-Felder auswählen …“ (= Titel des Unterdialogs) | im Mock umgesetzt |
| Leere Checkboxen im Unterdialog „Kopfdaten-Felder auswählen“ | Checkboxen mit Feldnamen (Beispieldaten „Zeitstempel“, „E-Mail-Adresse“) | im Mock umgesetzt |
| Header-Icons der CSS-Sektionen (18 bzw. 22 px gemischt) | einheitlich 18 px; Header als Toggle-Pille wie im Dock-Capture (behebt den Strich durch „SPEZIFISCHE“) | im Mock umgesetzt |
| Dock-Top-Row `profil_del_btn_` (Schnell-Profil löschen) ≡ Schnell-Profile-Dialog „Löschen“ | Vorschlag für Phase C: nur noch im Dialog. Im Mock bleibt der Button, weil das Dock-Capture ihn zeigt (Ground-Truth) | nur Phase-C-Plan |
| OPENROUTER-API-KEY-PFAD (Einstellungen) vs. API-KEY-Feld (Import) | verwandt, aber nicht gleich (Pfad vs. Schlüssel). Vorschlag für Phase C: Import zeigt den Pfad aus den Einstellungen als Hinweis | nur Phase-C-Plan |

## 3. Mapping Mock-Element → Qt-Klasse (Plan für Phase C)

Korrektur zur Annahme in §3: `plugin/src/square-tool-button.hpp` ist der native `QToolButton`-Ableger aus obs-ptz.
Er hat keine fest codierten Farben und wird vom Textbox-Code nicht benutzt; er steht nur in `CMakeLists.txt:60`.
Die eigentliche Imitation ist **`IconSquareButton`** (`textbox-dock.cpp:107`, eigener `paintEvent` mit
`#323540/#1D1F26/#3C404D/#272A33/#5B6273`, 18 Instanzen). Dazu kommen 18 `setStyleSheet`-Aufrufe und 81 Zeilen mit Hex-Farben
in `textbox-dock.cpp`.

| Mock-Element (Layer) | heute im Code | Ziel (nativ, erbt OBS-Theme) |
|---|---|---|
| `btn-*` Icon-Quadrate (Papierkorb, Kopieren, Einklappen, +, Download, Zahnrad) | `IconSquareButton` (QPushButton + paintEvent) | `QToolButton` (bzw. `QPushButton` mit `setProperty("class","icon-…")`/`toolButton`-Klasse des OBS-Themes) ohne paintEvent und ohne Hex-Farben |
| `drag_bar` / Griff | `DragBar : IconSquareButton` | `QToolButton`-Subklasse nur für das Drag-Verhalten, Zeichnung über Theme-Icon |
| `dropdown-schnellprofil`, `combo-*` | QComboBox + Dock-QSS | `QComboBox` ohne eigenes QSS |
| `dropdown-kartensuche` | `SearchCombo`/`SearchPopup`/`SearchReorderView` (eigener Render) | `QComboBox` + `QCompleter` bzw. `QListView` ohne paintEvent-Override |
| `feld-id`, `name`, `wert`, `feld-vorlage`, Pfadfelder | QLineEdit + QSS (#1D1F26/#5B6273) | `QLineEdit` ohne QSS |
| Toggle-Pillen „▼ SPEZIFISCHE/GENERELLE CSS-REGELN“ | `make_section_toolbtn` (QToolButton + QSS) | `QToolButton` (checkable, `setArrowType`) |
| Sektionsboxen, Karten-Gruppen | `HandleLineGroupBox`, `HandleLineWidget`, `SplitHandle` (paintEvent) | `QGroupBox` + `QSplitter` (nativer Handle) |
| `btn-zu-szene`, `btn-leeren`, Dialog-Buttons | QPushButton + QSS | `QPushButton`, Dialog-Buttons über `QDialogButtonBox` |
| Zahnrad-Menü | `QMenu` (ohne eigenes QSS) | `QMenu`, bleibt nativ |
| Einstellungen / Datenarchiv / Schnell-Profile | `QDialog` + geerbtes Dock-QSS | `QDialog` ohne geerbtes QSS; Gruppen als `QGroupBox`, Formularzeilen über `QFormLayout` |
| Master-Prompt | checkable `QGroupBox` + `QPlainTextEdit` | unverändert nativ |
| Farbprofil-Liste, Vorschau-Tabelle | `QListWidget`, `QTableWidget` | unverändert, nur QSS entfernen |
| Kartenliste, Scrollbereich | `CardListWidget : QListWidget`, `CappedScrollArea` | `QListWidget`/`QScrollArea` (Item-QSS #464B59 entfernen) |
| Tooltips | `QToolTip` | unverändert nativ |
| Icons | `textbox-theme-icons.hpp` (eingebettete SVGs) | OBS-Theme-Icons (`:/res/images/…`, Klassen `icon-plus`, `icon-trash`, `icon-gear` …), Rest bleibt als Fallback |

Phase C startet erst nach Johanns ausdrücklicher Bestätigung („Bestätigung“ / „weiter mit Code“).
