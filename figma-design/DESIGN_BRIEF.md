# Design-Brief: OBS Textbox Studio — Main-Einstellungsfenster + Main-Importfenster (Session 192)

Ziel: Zwei Design-Frames als SVG (bearbeitbar in Figma), die native OBS-Dialoge (Yami Dark) darstellen.
Keine erfundenen Controls — nur die unten aufgelisteten echten Controls (Live-Captures + UIA + Code-Autorität).

## Ground-Truth-Palette (aus echten Captures + QSS in plugin/src/textbox-dock.cpp Zeilen 1920-1990)
- Dialog-/Panel-Hintergrund: #272A33
- Tiefe Hintergründe / Felder / Tab-Bar: #1D1F26
- Button-Ruhe: #272A33, Rand #3C404D; Hover: #3C404D mit Rand #5B6273; Pressed: #1D1F26; Disabled: #323540
- Feld (QLineEdit): Background #1D1F26, Rand #5B6273, Radius 4px, Fokus-Rand #8A93A8
- Text primär: #FFFFFF; Label-Grau (UPPERCASE-Kleing labels): #8A93A8; Secundär: #5B6273
- Akzent Cyan (Header-Line/Logo): #00B7C3
- Akzent Orange (AI-Aktionen): #BE7933
- Combo-Popup: Background #1D1F26, selection #464B59, Rand #5B6273
- Gruppen-Box-Rand: #3C404D, Gruppentitel #FFFFFF fett
- Fensterschatten/Rand wie native OBS-Dialoge; Titelleiste dunkelgrau mit Cyan-Akzentlinie darunter

## Frame 1: „Textbox Einstellungen – Main mit Tabs“
Native OBS-Settings-Dialog, quer: 1000x680 px. Oben eine Tab-Bar (QTabWidget-Stil, Tabs nebeneinander, wie bei anderen OBS-Plugins), darunter der Inhalt des aktiven Tabs, unten Footer mit zwei Buttons.
Tab-Bar-Stil: Hintergrund #1D1F26; inaktiver Tab: Text #8A93A8 auf #272A33; aktiver Tab: Text #FFFFFF auf #1D1F26 mit 2px Cyan-Unterlinie #00B7C3.

Tabs und deren Controls (genau diese, nichts erfinden):
1. „Allgemein“ — Gruppe „Google-Forms-API & OAuth“: Label „GOOGLE-FORM-ID“ + Textfeld (Value: 1jreAuzd-jt1x48WDmjaP7v0OusdVO2lb55Kt4JrhEgY); Label „OAUTH-TOKEN-PFAD“ + Textfeld (Value: C:/Users/Johann/AppData/Local/hermes/google_token.json) + kleiner quadratischer Browse-Button rechts.
2. „Vorlagen“ — Gruppe „Karten-Vorlagen“: Hinweis-Text ( grau): „Vorlagen sind .html-Dateien im Vorlagen-Ordner des Plugins; jede Karte wählt seine Vorlage im Feld „VORLAGE“ (leer = index.html = Standard).“; Buttons „Vorlagen-Ordner öffnen“ und „Neue Vorlage aus index.html kopieren“.
3. „AI & Animationen“ — Gruppe „AI-Import & Animationen“: Labels + Felder mit je quadratischem Browse-Button: „OPENROUTER-API-KEY-PFAD (api.env)“ (Value: C:/Users/Johann/AppData/Local/hermes/.env), „MARKITDOWN-PYTHON-PFAD“ (Value: C:/Users/Johann/Desktop/GitHub/OBS_Textbox/.venv/Scripts/python.exe), „ANIMATIONS-ORDNER“ (Value: C:/Users/Johann/AppData/Roaming/obs-studio/plugin_config/textbox-studio/animations), „REFERENZ-INDEX“ (leer).
4. „Farbprofile“ — Gruppe „Farbprofile“: Text „Dock-Theme: OBS Yami Dark“; Unter-Label „EIGENE FARBPROFILE“; Zeile „Standort — TEXT #FFFFFF · BOX #222222“ mit kleinem Trash-Icon-Button rechts; Label „YAML-EXPORT / -IMPORT“; Combobox „Karte Dunkel“ mit Dropdown-Pfeil; Buttons „YAML exportieren …“ und „YAML importieren …“.
5. „Profile“ — Gruppe „Schnell-Profile“: Label „PROFILE-NAME“ + Textfeld; Gruppe „Gespeicherte Schnell-Profile“ mit Liste (2 Beispielzeilen „Dunkel“, „Hell“) und Buttons „Speichern“ / „Löschen“.
6. „Backup“ — Gruppe „Backup“: Buttons „Backup erstellen“ und „Backup wiederherstellen …“; Hinweis „JSON-Backup im plugin_config-Ordner“.
Footer unten: links Button „Standardwerte“, rechts Button „Speichern“ (Speichern ist Default-Button, leichter Cyan-Rand optional).
Titelleiste links kleiner circular-Cyan-Logo-Punkt + Titel „Einstellungen“, rechts ✕.

## Frame 2: „Textbox Datenarchiv – Main-Import quer“
Native Import-Dialog, LANDSCAPE: 1280x760 px. Links eine vertikale Tab-Schiene (breite Tabs untereinander), rechts der Inhalt. Kontext gleich wie heute.
Schiene-Stil wie Tab-Bar, aber vertikal: Hintergrund #1D1F26; aktiver Tab #272A33 mit 2px Cyan links; Text #8A93A8 / #FFFFFF.
Tabs: „Datei-Import“, „Daten von URL“, „AI-Import“.
1. „Datei-Import“ (aktiv im Frame): Button „Datei importieren (CSV / XLSX / ZIP) …“ vollbreit; darunter Hinweis „CSV/XLSX-Tabellen oder ZIP-Archive werden als Karten importiert.“
2. „Daten von URL“ (als Referenz-Zeile nicht nötig — nur aktiver Tab zeigen): Gruppe „Daten von URL“ mit Label „FORM-ID“ + Feld „Google-Form-ID“, Label „TOKEN-PFAD“ + Feld „OAuth-Token-Pfad“, Button „Daten von URL holen“, Status-Text „Bereit.“ grau.
3. „AI-Import“: Gruppe „AI-Import (PDF/Dokument)“: Label „DOKUMENT (PDF / DOCX)“ + Feld + Button „Datei wählen …“; Label „API-KEY“ + Feld „OpenRouter API-Key“ + Button „Key zeigen“; aufklappbare Sektion „Master-Prompt“ (geschlossen, ▼-Triangle, grau); Button „Starten“ (orange Akzent #BE7933); Status „Bereit für AI-Import.“ grau.
Titelleiste: Logo-Punkt + „Datenarchiv“, rechts ✕.

## Stil-Regeln (nativ!)
- Alle Controls aussehen wie echte Qt/OBS-Komponenten im Yami-Dark-Theme: QPushButtons #272A33 mit 1px Rand #3C404D Radius 4px; QLineFields dunkler #1D1F26; GruppenBoxen mit 1px Rand #3C404D und fett weißem Titel oben links; Labels UPPERCASE 11px #8A93A8; Body-Text 13px #FFFFFF; Hinweise 12px #5B6273.
- Keine Mockup-Schatten, keinerounded oversized cards, keine erfundenen Icons. Icons nur: ✕ (Schließen), quadratische Browse-Buttons (leer), ▼ (aufklappbar), Dropdown-Pfeil (Combos), Trash-Icon (Linienzeichnung).
- Schrift: Segoe UI 13px wie Windows/OBS.
- SVG: echte <rect>/<text>/<line>, keine Bilder; jede Fläche benannt (id=), damit in Figma editierbar.

## Deliverables
- figma-design/settings_main.svg — Frame 1
- figma-design/import_main.svg — Frame 2
Exakte Größen wie oben (width/height Attribute am <svg>).
