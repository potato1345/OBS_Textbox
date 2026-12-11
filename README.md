# Textbox Studio — OBS-Plugin

Text-Karten als OBS-Overlays (Browser-Sources) mit einem Dock-Panel direkt in OBS:
Karten erstellen, bearbeiten, importieren und live in die Szene senden. Reines C++/Qt-Plugin
(C++17, Qt-freier Core) — kein Server, keine externen Prozesse außer dem optionalen
MarkItDown-Aufruf (Python) für PDF/DOCX.

Typische Einsätze: Bauchbinden mit Namen und Rollen, Programmpunkte einer Veranstaltung,
Liedtitel, Spielstände oder Ansagen. Ein Beispiel ist der Ablaufplan eines Gottesdienstes:
Programmpunkte werden aus einer Tabelle, einer URL oder per AI aus einem PDF importiert und
nacheinander als Karte in die Szene gelegt.

Aktuelle Version: **1.3.0** · [Releases](https://github.com/potato1345/OBS_Textbox/releases) · [Issues](https://github.com/potato1345/OBS_Textbox/issues)

## Vorlagen-Galerie

| Template | Beschreibung | Screenshot |
|----------|-------------|------------|
| **standard** | Drei Textzeilen mit farbigen Eck-Akzenten und Regenbogen-Modus | ![Standard](assets/screenshots/standard.png) |
| **badge** | Horizontale Pill-Badge mit Akzent-Punkten an den Enden | ![Badge](assets/screenshots/badge.png) |
| **board** | Platinenform: Leiterplatten-Panel mit Kupfer-Traces, Pads und Vias, die über die Card-Grenze nach außen führen | ![Board](assets/screenshots/board.png) |
| **display** | Große Zahl mit Akzent-Balken und Meta-Label | ![Display](assets/screenshots/display.png) |
| **minimal** | Drei Textzeilen mit 4px-Eck-Dots, transparenter Hintergrund | ![Minimal](assets/screenshots/minimal.png) |

Alle Vorlagen sind im Vorlagen-Ordner des Plugins (Einstellungen › Vorlagen › Vorlagen-Ordner öffnen) einsehbar und pro Karte im Feld **VORLAGE** auswählbar. Eigene `.html`-Vorlagen im Templates-Ordner werden sofort akzeptiert.

## Features

- **Karten**: dynamische Anzahl (im Zustand gespeichert), jede als eigene Browser-Source.
- **Vorlagen (Templates)**: `standard.html`, `display.html`, `minimal.html`, `badge.html`, `board.html` — jede nutzt `{{token}}`-Platzhalter.
- **Stil pro Karte über CSS-Regeln**: Schrift, Text-/Box-Farbe und Transparenz, Ecken, Animation, Position/Skalierung, Regenbogen-Ecken.
- **Animationen**: pro Karte per Dateiauswahl an der Regel `--anim-file` (absoluter Pfad), HTTP/HTTPS-URL oder Data-URI; die mitgelieferten `sparkle.webp` und `pulse.webp` gehen auch per Dateiname.
- **Dock „Textbox Studio“**: Kartenliste mit Suche, Drag-Sortierung, CSS-Regeln pro Karte, Schnell-Profile, Undo.
- **Live-Aktualisierung**: Änderungen erreichen die Browser-Source ohne Neuladen (internes Event `textbox_card_update`).
- **Persistenz**: Karten, Schnell-Profile und Einstellungen in `textbox-state.json` (`%APPDATA%\obs-studio\plugin_config\textbox-studio\`), mit `.bak`-Vorversion.

## Datenarchiv-Dialog (Import)

Das Download-Icon unten im Dock öffnet das Datenarchiv mit drei Quellen. Jeder Import zeigt
zuerst eine Vorschau-Tabelle (auch Formular-Einreichungen) mit allen Werten je Eintrag; die
Spalten heißen wie in der Quelle (Kopfzeile, JSON-Schlüssel, Fragetitel, AI-Feld). Die Zellen
lassen sich per Doppelklick korrigieren, übernommen wird der Tabelleninhalt.

**Kein fester Karten-Aufbau.** Wie viele Zeilen eine Karte hat, wie sie heißen, welche Vorlage
und welche CSS-Regeln sie nutzt, bestimmt die Karte selbst, nicht der Import:
- Eine Spalte geht in die Kartenzeile gleichen Namens (Spalte „Titel“ → Zeile `--titel`,
  „Zeile 1“ → `--zeile-1`; Groß-/Kleinschreibung und Bindestriche zählen nicht).
- Die übrigen Werte füllen die freien Zeilen der Reihe nach; ein leerer Wert hält seinen Platz.
- Was nicht mehr passt, wird mit „ · “ an die letzte Zeile angehängt. Zeilen werden nie
  gelöscht oder umbenannt; Vorlage und CSS-Regeln bleiben unverändert.
- Fehlen Karten, werden neue angelegt; sie übernehmen den Aufbau der letzten Karte (Zeilen-Namen,
  Vorlage, CSS-Regeln, Farben). Für einen anderen Aufbau: Karte entsprechend einrichten (oder
  ein Profil laden), dann importieren.
- Die AI bekommt die Zeilen-Namen der Karten als Feldliste; ein Master-Prompt kann so jedes Feld
  gezielt befüllen.

- **Ab Karte** (1 bis Kartenzahl + 1): Karte für den ersten Eintrag. Karten davor bleiben
  unverändert; reicht die Kartenzahl nicht, werden hinten neue Karten angelegt.
- **Restliche Karten leeren** (standardmäßig aus): leert die Karten hinter den übernommenen
  Einträgen. Ohne Haken bleiben sie unverändert. Ab Karte 1 mit Haken entspricht dem früheren
  Verhalten (alle übrigen Karten geleert).
- **Rückgängig** nimmt einen Import in einem Schritt zurück, auch neu angelegte Karten.

1. **Datei-Import** — CSV, TSV, XLSX, ZIP (erste CSV im Archiv), JSON, TXT/Markdown sowie PDF/DOCX.
   Tabellen: erste Zeile = Kopfzeile, jede weitere Zeile eine Karte. Text: Blöcke durch
   Leerzeilen getrennt. PDF/DOCX werden ohne AI über MarkItDown in Text umgewandelt.
   Formular-Exporte (erste Spalte „Zeitstempel“/„Timestamp“ oder altes Block-Layout) gehen als
   Einreichungen in die Auswahl unter „Daten von URL“ (siehe *Formulare*).
2. **Daten von URL** — Quelle wählbar:
   - *Link* (Standard): beliebige `http://`-, `https://`- oder `file:///`-Adresse (max. 20 MB,
     100 Karten) mit JSON, CSV/TSV, Excel (XLSX), ZIP oder Text. JSON: Liste an der Wurzel oder im
     ersten Listenfeld (`items`, `data`, …); Titel-Felder (`title`, `name`, …) zuerst.
     Freigabelinks werden automatisch zum Download-Link:

     | Dienst | Eingefügter Link | Abgerufen wird |
     |---|---|---|
     | Google Tabellen | `…/spreadsheets/d/<id>/edit#gid=N` | CSV-Export des Blatts |
     | Google Tabellen (im Web veröffentlicht) | `…/spreadsheets/d/e/<id>/pubhtml` | `pub?output=csv` |
     | Google Docs | `…/document/d/<id>/edit` | Text-Export |
     | Google Drive | `drive.google.com/file/d/<id>/view` | Datei-Download |
     | Dropbox | `dropbox.com/…?dl=0` | `dl=1` |
     | OneDrive/SharePoint | `<firma>.sharepoint.com/:x:/…` | `download=1` |
     | GitHub | `github.com/<o>/<r>/blob/…` | `raw.githubusercontent.com/…` |
     | Nextcloud/ownCloud | `…/s/<token>` | `…/s/<token>/download` |

     Liefert ein Link eine Webseite statt Daten (Datei nicht freigegeben), nennt die Statuszeile,
     was freizugeben ist. Tabellen, deren erste Spalte „Zeitstempel“/„Timestamp“ heißt
     (Formular-Antworten), erscheinen als Einreichungen (siehe *Formulare*).
     **Zugangsschlüssel-Datei (optional)**: für Dienste mit API-Schlüssel. Die Datei enthält den
     Schlüssel (oder `NAME=wert`); er geht nur über `https://` als `Authorization: Bearer …` mit.
     Eine Zeile `Header-Name: wert` (z. B. `X-API-Key: …`) wird so gesendet. Gespeichert wird
     nur der Pfad.
   - *Erweitert: Google-Forms-API (OAuth)*: Form-ID + OAuth-Token-Datei; lädt die Antworten
     direkt über die Forms-API. Braucht ein eigenes Google-Cloud-Projekt; meist reicht der
     einfachere Weg unten.

   **Google Forms einfach importieren** (ohne Google-Cloud-Projekt, ohne OAuth):
   1. In Google Forms unter „Antworten“ → „In Tabellen verknüpfen“.
   2. Die Tabelle über „Teilen“ für „Jeder mit dem Link: Betrachter“ freigeben.
   3. Den Tabellen-Link im Datenarchiv unter „Daten von URL“ einfügen, „Daten von URL holen“.

   Sollen die Antworten nicht per Link lesbar sein, liefert ein kleines Apps Script in der
   Tabelle sie nur mit Geheimwort aus: Vorlage und Anleitung in
   `examples/google-apps-script-antworten.gs` (im Repo: `plugin/data/examples/`). Die URL lautet
   dann `<Web-App-URL>?key=<Geheimwort>`.

   **Formulare** (Google Forms per Tabellen-Link, API oder als CSV/XLSX/ZIP-Export): Jede Einreichung erscheint
   in der Auswahl „Einreichung auswählen“ mit Vorschau. Die Fragetitel sind die Felder:
   - Kopfdaten-Fragen (Zeitstempel, E-Mail-Adresse, Punktzahl, Datum, Uhrzeit, Woche, Tag,
     Verantwortlich) beschriften nur die Einreichung und landen nicht auf Karten.
   - Fragen der Form „Gruppe - Feld“ mit gleicher Gruppe ergeben zusammen eine Karte (z. B.
     „Eingangslied - Nummer“ und „Eingangslied - Titel“), jede andere Frage eine eigene Karte, in
     Formularreihenfolge. Die Feldteile („Nummer“, „Titel“) sind die Spaltennamen; sie gehen in
     gleichnamige Kartenzeilen, sonst der Reihe nach (siehe oben).
     Eine unbeantwortete Frage ergibt eine leere Karte, damit die Positionen stabil bleiben.
   - Das ältere Formular-Layout mit 12 Blöcken („Block N - Nr/Zeilen/Titel“ oder
     „N. Name - GL-Nummer/Verse/Titel“) wird erkannt und wie bisher abgebildet: 12 Karten mit
     Nummer, Zeilen und Titel.
3. **AI-Import** — PDF/DOCX → Text (MarkItDown) → LLM des gewählten Anbieters → Karten. Die
   Anweisung an die AI kommt aus der **Master-Prompt-Datei** (Einstellungen › AI-Import). Ohne Datei
   gilt eine neutrale Standardanweisung; das JSON-Ausgabeformat hängt das Plugin immer selbst an,
   damit ein eigener Prompt das Einlesen nicht brechen kann. Ohne API-Key oder wenn der Anbieter
   nicht erreichbar ist, greift die **Offline-Analyse (ungenau)**: ein heuristischer Parser, der
   Einträge anhand von Zeilenmustern rät. Die Vorschau ist dann so beschriftet; scheitert die AI,
   nennt die Statuszeile das und den Grund. Ergebnis vor dem Übernehmen prüfen.

Ein Beispiel-Prompt für Gottesdienst-Ablaufpläne liegt im Plugin-Datenordner unter
`examples/ablaufplan-master-prompt.md` (im Repo: `plugin/data/examples/`). Er ist nicht aktiv,
bis er in den Einstellungen ausgewählt wird.

### AI-Anbieter und Modelle

Unter **Einstellungen › AI-Import › AI-Anbieter** wird der Anbieter gewählt; jeder Anbieter
behält seine eigene Basis-URL, Key-Datei und sein Modell.

| Anbieter | Standard-Adresse | Key | Standard-Modell |
|----------|------------------|-----|-----------------|
| **OpenRouter** (Standard) | `https://openrouter.ai/api/v1` | `OPENROUTER_API_KEY` | `deepseek/deepseek-v4.1-flash-1017` |
| **Anthropic (Claude)** | `https://api.anthropic.com/v1` | `ANTHROPIC_API_KEY` | `claude-haiku-5-5` |
| **Google Gemini** | OpenAI-kompatibler Gemini-Endpunkt | `GEMINI_API_KEY` / `GOOGLE_API_KEY` | `gemini-3.5-flash-lite` |
| **Ollama (lokal)** | `http://127.0.0.1:11434/v1` | keiner | erstes geladenes Modell |
| **Strata (lokal)** | `http://127.0.0.1:8080/v1` | optional | das geladene Modell |
| **OpenAI-kompatibel (eigene URL)** | `http://localhost:1234/v1` (LM Studio) | optional | erstes Modell des Servers |

- **Modell**: Liste mit Vorschlägen oder freie Eingabe. **Modelle laden** fragt die Modell-Liste
  beim Anbieter ab (bei OpenRouter mit Preis pro 1M Tokens). **Verbindung testen** schickt eine
  sehr kurze Anfrage und zeigt das Ergebnis darunter.
- **DeepSeek als Standard**: OpenRouter nutzt ohne Modell-Eintrag DeepSeek V4.1 Flash, Stand
  1017 (Dezember 2026: etwa $0.05 Eingabe / $0.25 Ausgabe pro 1M Tokens; ein Ablaufplan kostet
  damit Bruchteile eines Cents). Weitere DeepSeek-Modelle stehen in der Liste;
  **Automatisch (kostenlose Modelle)** stellt die frühere Auswahl kostenloser Modelle ein.
- **Keys**: pro Anbieter eine **API-Key-Datei** (z. B. `api.env` mit der Zeile
  `OPENROUTER_API_KEY=sk-or-…`; auch eine Datei, die nur den Key enthält, geht). Ohne Datei gilt
  die Umgebungsvariable des Anbieters (siehe Tabelle; beim OpenAI-kompatiblen Anbieter
  `OPENAI_API_KEY` nur für `api.openai.com`). Der Key wird nie im Zustand gespeichert, nicht
  protokolliert und nicht in den Einstellungen angezeigt.
- **Lokale Modelle**: *Ollama* installieren, ein Modell laden (`ollama pull llama3.2`), Ollama
  läuft dann im Hintergrund. *Strata* starten (App oder `strata launch`); Strata spricht unter
  `http://127.0.0.1:8080/v1` das OpenAI-Format. *LM Studio*: im Entwickler-Tab den Server
  starten und „OpenAI-kompatibel“ wählen; ebenso llama.cpp (`llama-server`) oder vLLM.
  Lokale Modelle brauchen je nach Hardware mehrere Minuten für einen Ablaufplan.
- Fehlermeldungen nennen die Ursache: kein Key, lokaler Server läuft nicht, Key ungültig
  (HTTP 401), Modell oder Adresse nicht gefunden (HTTP 404), Rate-Limit (HTTP 429).
- Bestehende Einstellungen (OpenRouter-Key-Pfad und -Modell) gelten unverändert für den Anbieter
  OpenRouter weiter.

### MarkItDown (Text aus PDF/DOCX)

Für PDF/DOCX (Datei-Import und AI-Import) wird **Python 3.10+** mit dem Paket `markitdown` benötigt. Installation:

```bash
python -m pip install markitdown
```

Das Plugin findet Python automatisch in folgender Reihenfolge:
- `py.exe` (Windows Python Launcher, System und Microsoft Store)
- `C:\Program Files\Python3xx\python.exe` (Python 3.14 bis 3.10, absteigend)
- `%LOCALAPPDATA%\Programs\Python\Python3xx\python.exe`
- `PATH`-Umgebungsvariable

Der Pfad kann manuell unter **Einstellungen › AI-Import › MARKITDOWN-PYTHON-PFAD** überschrieben werden, falls die Auto-Erkennung nicht greift.

**Fehlerbehebung:**  
- *"MarkItDown-Python nicht gefunden"* → kein Python-Interpreter gefunden oder `markitdown` nicht installiert. Die Meldung erscheint auch, wenn der Pfad in den Einstellungen gesetzt, aber ungültig ist.  
- *"markitdown fehlt im gefundenen Python"* → Python wurde gefunden, aber das Paket `markitdown` fehlt. Im selben Python `python -m pip install markitdown` ausführen.

## Unterstützte OBS-Versionen

| Platform | OBS Versionen | Build |
|----------|-------------|-------|
| Windows x64 | 28+, 32.2.2, 33.0.1 | Per CMake-Preset gegen obs-deps |
| macOS Universal | 28+, 32.2.2, 33.0.1 | Per CMake-Preset gegen obs-deps |
| Linux x86_64 | 28+, System-libobs-dev | Gegen Ubuntu `libobs-dev`-Paket |

Windows-Assets wurden real in OBS 32.2.2 und 33.0.1 getestet; macOS- und Linux-Assets sind CI-gebaut, aber nicht auf einer echten OBS-Installation getestet. Die `obs-frontend-api` ist seit OBS 28 ABI-stabil.

## Installation

1. **Runtime-Voraussetzungen** — die Plugin-DLL linkt die Visual-C++-Laufzeitbibliotheken dynamisch (`VCRUNTIME140.dll`, `VCRUNTIME140_1.dll`, `MSVCP140.dll`):
   - **Microsoft Visual C++ 2015–2022 Redistributable (x64)**: [vc_redist.x64.exe](https://aka.ms/vc14/vc_redist.x64.exe) — installiert alle drei DLLs systemweit.
   - **Windows 10/11 x64** (UCRT ist ab Win 10 enthalten).
   - **OBS ≥ 28 x64** mit Qt6 (`Qt6Core/Qt6Gui/Qt6Widgets.dll` in `bin\64bit`).

2. OBS komplett schließen.

3. Release-ZIP in das **OBS-Installations-Wurzelverzeichnis** entpacken. Der ZIP enthält `obs-plugins/` und `data/` — **beide Ordner müssen direkt neben `bin/`** im OBS-Installationsverzeichnis liegen (z. B. `C:\Program Files\obs-studio\`). Nicht in `%APPDATA%` und nicht nur in den `obs-plugins\`-Unterordner.

4. Alte Plugin-Version vollständig entfernen (alte DLL in `obs-plugins\64bit`, alter Datenordner unter `data\obs-plugins\`).

5. OBS starten. Nach einem Absturz kann OBS im abgesicherten Modus starten — dann werden Dritt-Plugins nicht geladen. Dialog mit „Im normalen Modus starten“ beantworten.

6. Log kontrollieren: `%APPDATA%\obs-studio\logs\<datum>.txt` muss `[textbox] Plugin erfolgreich geladen` zeigen.

### Selbstcheck

Das Repo enthält ein PowerShell-Skript zur Vorprüfung der Systemvoraussetzungen:

```powershell
.\plugin\.github\scripts\check-prereq.ps1
```

Es prüft VC-Redist, DLLs, Datenordner, Qt6 und das letzte Plugin-Log.

## Erste Schritte

- Dock "Textbox Studio" öffnen (erscheint automatisch oder über Menü Docks)
- Karten mit **+** anlegen oder über das Import-Icon füllen (Datei, URL, AI)
- Pro Karte Vorlage (VORLAGE) wählen und Stil über die CSS-Regeln anpassen
- „Zu Szene“ legt die Karte als Browser-Source in die aktuelle Szene, „Leeren“ blendet den Text aus
- Karten bleiben in `textbox-state.json` erhalten; Backup/Wiederherstellen unter Einstellungen › Backup

## Templates und Template-Tokens

Eigene HTML-Vorlagen werden im Vorlagen-Ordner (Einstellungen › Vorlagen › Vorlagen-Ordner öffnen) abgelegt. Folgende Token werden beim Schreiben substituiert:

| Token | Beschreibung |
|-------|-------------|
| `{{zeile1}}`, `{{zeile2}}`, `{{zeile3}}` | Textzeilen (bei clear=1 leer) |
| `{{zeile-N}}` (N=1..8) | Dynamische Zeilen-Werte |
| `{{zeile-count}}` | Anzahl aktiver Zeilen |
| `{{feld:NAME}}` | Wert der Kartenzeile mit diesem Namen (`{{feld:titel}}` → Zeile `--titel`), unabhängig von Position und Zeilenzahl; fehlt die Zeile, leer |
| `{{text_color}}` | Textfarbe als `rgba(...)` |
| `{{box_color}}` | Box-Hintergrundfarbe als `rgba(...)` |
| `{{corner_a}}`, `{{corner_b}}` | Eckfarben als `rgba(...)` |
| `{{corner_op_a}}`, `{{corner_op_b}}` | Eck-Transparenz (0..255) |
| `{{text_opacity}}` | Text-Transparenz (0..255) |
| `{{box_opacity}}` | Box-Transparenz (0..255) |
| `{{rainbow}}` | `"1"` oder `"0"` |
| `{{anim_src}}` | Animations-Quelle (Data-URI, file:// oder URL) |
| `{{show_anim}}` | `"1"` oder `"0"` |
| `{{anim_scale}}`, `{{anim_x}}`, `{{anim_y}}` | Animations-Skalierung/-Position |
| `{{box_x}}`, `{{box_y}}` | Box-Verschiebung (px, -1200..1200) |
| `{{box_scale}}` | Box-Skalierung (1,2,3,4,6,8,10,12) |
| `{{card_id}}` | Karten-ID (z. B. `box1`) |
| `{{clear}}` | `"1"` bei clear, sonst `"0"` |

## CSS-Variablen-Referenz

Über das CSS-Regel-Panel pro Karte (▼ GENERELLE CSS-REGELN) können folgende Variablen gesetzt werden:

### Layout
- `--tb-radius` — Rahmenradius der Box (px)
- `--tb-padding`, `--tb-padding-top`, `--tb-padding-left` — Innenabstand
- `--tb-gap` — Abstand zwischen Zeilen
- `--tb-min-width`, `--tb-max-width` — Box-Breite
- `--tb-text-align` — Textausrichtung
- `--tb-font-family`, `--tb-font-first`, `--tb-font-first-weight` — Schrift (erste Zeile)
- `--tb-font-rest`, `--tb-font-rest-weight` — Schrift (restliche Zeilen)
- `--tb-corner-size` — Größe der Ecken-Dreiecke

### Farbe/Transparenz
- `--tb-color-text`, `--tb-color-box` — Text-/Box-Farbe
- `--tb-corner-color-a`, `--tb-corner-color-b` — Eckfarben
- `--tb-corner-opacity-a`, `--tb-corner-opacity-b` — Eck-Transparenz
- `--tb-text-opacity`, `--tb-box-opacity` — Text-/Box-Transparenz
- `--tb-rainbow` — Regenbogen-Ecken (0/1)

### Animation
- `--anim-show`, `--show-anim` — Animation ein/aus (0/1)
- `--anim-file` — Animations-Dateipfad
- `--anim-scale` — Animations-Skalierung (1,2,3,4,6,8,10,12)
- `--anim-x`, `--anim-y` — Animations-Verschiebung (px, -1200..1200)

### Box-Position/Skalierung
- `--box-x`, `--box-y` — Box-Verschiebung (px, -1200..1200)
- `--box-scale` — Box-Skalierung (1,2,3,4,6,8,10,12)

## Einstellungen (Zahnrad)

Das Zahnrad unten im Dock öffnet das Einstellungen-Fenster:

- **Allgemein** — Google-Form-ID und OAuth-Token-Pfad. Die Gruppe erscheint nur, wenn im
  Datenarchiv die Quelle „Erweitert: Google-Forms-API (OAuth)“ gewählt ist oder schon eine
  Form-ID eingetragen ist; sonst steht dort ein Hinweis (dieselben Felder bietet die
  Google-Seite des Datenarchivs).
- **Vorlagen** — Vorlagen-Ordner öffnen; neue Vorlage aus `index.html` kopieren.
- **AI-Import** — AI-Anbieter (Basis-URL, API-Key-Datei, Modell, Modelle laden, Verbindung
  testen), Master-Prompt-Datei, MarkItDown-Python-Pfad und die optionale **Nachschlagetabelle
  (Referenz-Index)**: eine Markdown-Tabelle, die Nummern einen Titel zuordnet (z. B. Liednummer →
  Liedtitel), Kopfzeile `| Nr | Titel |`, danach je Eintrag `| 123 | Großer Gott |`. Beim AI-Import
  (auch bei der Offline-Analyse) und beim Formular-Import bekommt der erste Wert mit bekannter Nummer
  den Titel in den Wert danach, wenn dieser leer ist oder fehlt.
- **Profile** — Schnell-Profile: komplette Karten-Konfiguration speichern, übernehmen, löschen.
- **Backup** — JSON-Backup aller Karten, Profile und Einstellungen erstellen/wiederherstellen.

Ältere Zustände mit Farbprofilen oder Animations-Ordner laden weiterhin: Farben aus Farbprofilen
werden beim Laden in die CSS-Regeln der Karten übernommen, relative Animationsdateien aus dem
alten Ordner werden zu absoluten Pfaden, und ein früher im Import-Dialog gespeicherter
AI-Prompt wird als `master-prompt.txt` im Konfigurationsordner abgelegt und ausgewählt.

## Bau

```bash
cd plugin
cmake --preset windows-x64        # Linux: ubuntu-x86_64 / macOS: macos
cmake --build build_x64 --config RelWithDebInfo
```

### Tests

```bash
ctest --test-dir build_x64 -C RelWithDebInfo
```

Die Test-Suiten decken den Qt-freien Core ab: State (inkl. Migration alter Zustände), HTML-Rendering, Vorlagen, Import (Formulare und generisch: JSON/CSV/Text/URL), AI-Hilfsfunktionen, Dock-Logik und Qt6-Render-Tests.

### Deploy nach OBS Studio

```bash
cmake --install build_x64 --config RelWithDebInfo --prefix "C:/Program Files/obs-studio"
```

Das `--prefix` muss auf das OBS-Installationsverzeichnis zeigen. Der Befehl kopiert `index.html`, Vorlagen, Animationen und Beispiel-Prompts in das Plugin-Data-Verzeichnis.

## Struktur

```
plugin/                     OBS-Plugin (Quellcode, CMake, Data, Tests)
plugin/src/                 Quellen (Dock, Overlay, HTML, Import, AI)
plugin/src/tests/           Test-Suiten + samples
plugin/templates/           Overlay-Vorlagen (standard/display/minimal/badge/board)
plugin/data/                Plugin-Data (index.html, Animationen, Beispiel-Prompts, Locale)
plugin/.github/scripts/     Hilfsskripte (check-prereq.ps1, Build/Package)
assets/screenshots/         Screenshots der Vorlagen
```

## Fehlerbehebung

### Plugin wird nicht geladen

- Log prüfen: `%APPDATA%\obs-studio\logs\<datum>.txt` — nach `[textbox]` suchen.
- Fehlt `[textbox] Plugin erfolgreich geladen` → VC-Redist nicht installiert oder DLL fehlt.
- OBS im abgesicherten Modus? → Dialog „Im normalen Modus starten".
- Alte Plugin-DLL im `obs-plugins\64bit`? → Nur eine Version darf existieren.

### Browser-Sources funktionieren nicht

- Sicherstellen, dass `events_listen` in den Browser-Quellen aktiviert ist (das Plugin setzt es automatisch).
- Bei schwarzen Boxen: `shutdown`-Setting darf nicht gesetzt sein.
- Live-Push benötigt den `javascript_event`-Proc-Handler der Browser-Source.

### OBS lässt sich nicht schließen (Close-Hang)

- Wenn das Plugin geladen ist, aber Browser-Sources in Szenen verbleiben, kann CEF den Shutdown blockieren.
- Ab Version 1.2.2 registriert das Plugin einen Shutdown-Event-Callback, der alle Karten-Sources vor dem Herunterfahren entfernt.
- Workaround: Alle Karten manuell löschen oder Szenen ohne Textbox-Sources wechseln, bevor OBS geschlossen wird.

## Lizenz

MIT — siehe `plugin/LICENSE`.