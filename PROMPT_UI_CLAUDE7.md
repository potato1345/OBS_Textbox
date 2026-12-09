# Aufgabe: Hover-/Click-Farbwechsel im Textbox-Studio-Plugin komplett entfernen (Repo OBS_Textbox, plugin/)

Johanns Regel (permanent): Es gibt im Plugin KEINE onhover- und KEINE onclick-Farbe. Farbwechsel bei Hover, Selektion, Press sind unerwünscht — auch nicht blau, auch nicht grau. Onclick darf sich die Farbe nicht verändern, onhover erst recht nicht.

Arbeitsstand: Arbeitsbaum ist zurück auf Commit 4583c9e (v1.2.71). Earlier blue-selection changes wurden verworfen.

## Zu ändern (nur das, nichts anderes!)
1. `plugin/src/textbox-palette.hpp` dock_qss: Alle Regeln, die bei hover/selected/pressed/active/focus die Hintergrund- oder Rahmenfarbe von Plugin-Widgets verändern, so anpassen, dass der Zustand identisch zum Normalzustand ist:
   - QListWidget/QListView `::item:hover`, `::item:selected`, `::item:pressed` → keine Farbdifferenz zu normal (z.B. Regeln löschen oder identische Farben setzen).
   - QComboBox-Popup `::item:hover`, `::item:selected`, `selection-background-color` → identisch zu normal.
   - Buttons/Inputs/Rail-Items: hover/pressed/focus-Farbänderungen entfernen (border/background wie normal).
2. Custom paintEvents in `plugin/src/textbox-dock.cpp`: Such-Popup und Drag-/Press-Highlights, die Reihen bei Hover/Press einfärben (item_active / it_bg bei pressed) → normalisieren: Reihen immer wie unselektiert malen. funktionale Marker (Text, Checkboxen) bleiben.
3. NICHTS anderes ändern: keine neuen Akzente, keine Layoutänderungen, keine Theme-Regelungen, keine Version-Bumps (buildspec bleibt 1.2.71), keine Commits.
4. Build: `cmake --build plugin/build_x64 --config RelWithDebInfo`; ctest alle Tests grün (falls Tests auf Hover-Farben prüfen, Tests an die neue Regel anpassen).
5. Short report am Ende: welche Regeln/paintEvents entfernt wurden, Build+Test-Output.
