# Task: UI-Polish Runde 2 (obs-textbox Plugin) — nur diese Punkte, nichts anderes ändern

Das Haupt-Umbau (Einstellungen mit Top-Tabs wie Advanced Scene Switcher, Datenarchiv mit linker Rail wie OBS-Settings) ist live verifiziert und OK.
Vision-/Pixel-Audit fand genau diese Restmängel. Fixe NUR sie:

1. **Qt-Mnemonic frisst "&" in GroupBox-Titeln.** In `plugin/src/textbox-dock.cpp`:
   `QGroupBox("Google-Forms-API & OAuth")` und `QGroupBox("AI-Import & Animationen")` rendern als "Google-Forms-API  OAuth" / "AI-Import  Animationen" (das & wird als Mnemonic verschluckt).
   → In allen QGroupBox-/QLabel-Titeln mit "&" stattdessen `&&` verwenden (wie die Tab-Labels es schon korrekt machen). Suche systematisch nach weiteren `" & "`-Titeln in den beiden Dialogen und fixe alle.

2. **Rail-Einträge ohne Icons (OBS-Settings-Sidebar hat Icons pro Kategorie).**
   `QListWidget#tbImportRail` (Datei-Import / Daten von URL / AI-Import): pro Item ein Icon setzen
   (`item->setIcon(theme_icon(...)); rail->setIconSize(QSize(18,18));`).
   - Datei-Import → neue `file.svg` (Simple Dokument-Icon, fill #fefefe)
   - Daten von URL → neue `globe.svg` (GLOBUS/Netzwerk-Icon)
   - AI-Import → neues `spark.svg` (FUNken/Stern-Icon)
   Die neuen SVGs als Entries in `plugin/src/textbox-theme-icons.hpp` ergänzen (Same-Format wie bestehende Entries, 16x16 viewBox, fill #fefefe) und `kVersion` auf 7 bumpen.

3. **Leerer quadratischer Browse-Button am OAuth-Token-Pfeld** hat kein Icon.
   → Neues `folder.svg` (Ordner-Icon) per `setIcon(theme_icon("folder.svg"))` + `setIconSize(QSize(16,16))` + ToolTip "Datei wählen". Suche nach weiteren IconSquareButtons ohne Icon in den beiden Dialogen und give ihnen passende Icons.

4. **Build-Loop bis grün**: `cmake --build build_x64 --config RelWithDebInfo` und `ctest -C RelWithDebInfo --test-dir build_x64` müssen beide RC=0 liefern (8/8 Tests).

NICHT ändern: Tab-/Rail-QSS, Farben, Footer-Layout, Fenstergrößen, Dialogstrukturen — die sind verifiziert.
NICHT committen oder pushen — der Orchestrator macht das nach Verifikation.
