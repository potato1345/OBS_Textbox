# PROMPT_UI_CLAUDE3 — Dialoge native OBS-Optik statt Figma-Look (Round 3, 08.12.)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox — nur plugin/src/textbox-dock.cpp ändern.

## Befund (live verifiziert, 08.12.)
Das Einstellungen-Fenster und das Datenarchiv-Fenster (Import-Dialog) sehen wie der
Figma-Mockup aus, nicht wie native OBS-Fenster/Plugin-Dialoge (Referenz-Captures:
figma-copy/advss-settings-allgemein-obs.png = echter Adv-SS-Dialog in OBS).
Pixel-Vergleich: nativer Dialog hat viele #3C404D-Fills (gefüllte Buttons/Combos),
lebender Dialog fast none; Tabs flach mit Cyan-Unterlinie statt Theme-Tab-Fill;
Buttons transparent umrandet statt gefüllt; Section-Labels GROSSGESCHREIBEN.

Ursache: die Dialoge sind Kinder des Docks (`QDialog dlg(this)`), therefore der
dock-scoped Stylesheet (textbox-dock.cpp ~Zeile 1969–2056 dark / 2062–2074 light)
auf sie durchgreift und überschreibt den OBS-Theme. Native Plugin-Dialoge erben
den OBS-Theme (OBSBasic-stylesheet) unverändert.

## Requirement 1 — Dialoge an die OBS-Hauptwindow parenten
In `on_open_settings_dialog()` (Zeile ~5334 `QDialog dlg(this);`) und im
Datenarchiv/Import-Dialog (Zeile ~4101 `QDialog dlg(this);`):
- `QWidget *mw = static_cast<QWidget *>(obs_frontend_get_main_window());`
- `QDialog dlg(mw ? mw : this);`
- obs-frontend-api.h ist bereits included. edit_dlg (&dlg) bleibt unverändert.

## Requirement 2 — Dialog-QSS im Dock-Stylesheet löschen
Im dark-Zweig (setStyleSheet ab Zeile ~1969) ALLE Regeln entfernen, die Dialoge
stylen (Kommentarblock 2011–2051):
- QTabWidget#tbSettingsTabs::pane / ::tab-bar
- QTabBar#tbSettingsTabBar (background, ::tab, :hover, :selected — Cyan-Unterlinie!)
- QListWidget#tbImportRail (background, ::item, :hover, :selected — Cyan-Kante!)
- QStackedWidget#tbImportPages, QWidget#tbImportRight background
- QScrollArea#tbSettingsPage*, QScrollArea#tbImportPage* { background: transparent; border: none; }
- QWidget#tbSettingsPage*Content, QWidget#tbImportPage*Content { background: transparent; }
- QDialog#tbSettingsDialog QLabel#tbFieldLabel / QLabel#tbHint Farbregeln
- QDialog#tbSettingsDialog QPushButton#tbBtnAccent { border-color: #00B7C3; }
- QDialog#tbImportDialog QPushButton#tbBtnAiStart/#tbBtnAiApply Farbregeln (orange) samt hover/disabled
Im light-Zweig (ab ~2062): die tbImportRail-Regeln (2067–2171 Bereich) ebenfalls löschen.
UNVERÄNDERT lassen: alle Dock-internen Regeln (QPushButton/QComboBox/QLineEdit
Karten-Regeln, tbCardList, tbProfileList, tbSearchPopup, QScrollBar-Regeln).
Nach Requirement 1 greift das Dock-QSS ohnehin nicht mehr in die Dialoge; die
Dialog-Regeln sind damit tot und müssen weg. Die Dialoge erben dann den OBS-Theme
exakt wie andere Plugins (gefüllte Buttons, Theme-Tabs, Theme-Combos, Theme-Scrollbar).

## Requirement 3 — TabBar nativ malen
In `on_open_settings_dialog()` die drei Zeilen löschen:
- `tabs->setDocumentMode(true);`
- `tabs->tabBar()->setAttribute(Qt::WA_StyledBackground, true);`
- `tabs->tabBar()->setDrawBase(false);`
tabBar objectName, setExpanding(false), setUsesScrollButtons(true) bleiben.

## Requirement 4 — Labels sentence-case (native OBS Labels sind nicht GROSS)
Exakt diese QLabel-Texte ersetzen (nur den String, ObjectName bleibt):
- "FORM-ID" → "Form-ID"
- "TOKEN-PFAD" → "Token-Pfad"
- "EINREICHUNG AUSWÄHLEN" → "Einreichung auswählen"
- "DOKUMENT (PDF / DOCX)" → "Dokument (PDF / DOCX)"
- "API-KEY" → "API-Key"
- "NAME" → "Name"
- "GOOGLE-FORM-ID" → "Google-Form-ID"
- "OAUTH-TOKEN-PFAD" → "OAuth-Token-Pfad"
- "EIGENE FARBPROFILE" → "Eigene Farbprofile"
- "YAML-EXPORT / -IMPORT" → "YAML-Export/-Import"
Keine anderen Grossbuchstaben-Labels ändern (CSS-Section im Dock bleibt).

## Nicht ändern
- Dock-Styling, Karten-CSS, Icons (theme_icon-Dateien), Layout-Größen, Tab-Reihenfolge,
  Rail-Icons, Funktionslogik, Buildspec, Tests. Nichts committen, nichts pushen.

## Akzeptanzkriterien (grep auf textbox-dock.cpp)
1. `QDialog dlg(this);` kommt in den beiden Dialog-Funktionen nicht mehr vor;
   stattdessen obs_frontend_get_main_window()-Parent mit this-Fallback.
2. Keine QSS-Regel mehr mit tbSettingsTabs/tbSettingsTabBar/tbImportRail/tbImportPages/
   tbImportRight/tbSettingsPage/tbImportPage/tbBtnAccent/tbBtnAiStart/tbBtnAiApply in einem
   setStyleSheet-String.
3. setDocumentMode/WA_StyledBackground/setDrawBase im Settings-Dialog weg.
4. Die 10 Gross-Label-Strings ersetzen (grep '"FORM-ID"' etc. = 0 Treffer).
5. Datei noch kompilierbar (Klammern/Balance intakt).
