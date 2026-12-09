# Aufgabe: Theme-Farb-Zuordnungen des Plugins gegen OBS-Yami korrekt machen (Repo OBS_Textbox, plugin/)

Johann meldet: im aktuell gewählten Yami-Theme (Original) sind die Auswahl-/Aktiv-Boxen im Plugin **grau statt blau**. Auditiere ALLE Farb-Zuordnungen in `plugin/src/textbox-palette.hpp` und `plugin/src/textbox-dock.cpp` gegen die echte OBS-Yami-Stylesheet-Semantik und korrigiere sie.

## Native OBS-Yami-Regeln (aus data/obs-studio/themes/Yami.obt, verifiziert)
- `--primary: var(--blue3)` = **#284CB8**; `--palette_highlight: var(--primary)` → Qt `QPalette::Highlight` ist der Theme-Blau-Akzent (alle Theme-Varianten overridden ihn, also IMMER QPalette::Highlight verwenden, nie feste Hex).
- `QListView/QListWidget/QMenu::item:selected` → `background-color: var(--primary); border-color: var(--primary_light)` → **BLAU**, Text bleibt Vordergrund (`--palette_highlightedText: var(--text)`).
- `QComboBox QAbstractItemView::item:selected AND ::item:hover` → `--list_item_bg_selected = var(--primary)` → im Combo-Popup ist auch HOVER blau.
- `QListWidget::item:hover` (Menüs/Listen außerhalb Combo-Popup) → `var(--grey4)` = graues Hover, OK wie jetzt.
- `QTabBar::tab:selected` → Primär-Akzent wie native Tabs; `tab:pressed` → `--tab_bg_down = var(--primary)`.
- Slider/ProgressBar sub-page/chunk → `--blue2`/`--blue3` (falls Plugin Slider hat; falls nicht, ignorieren).
- Button-Hover bleibt grau (`--input_border_hover: var(--grey1)`), Scrollbars grau — aktuell korrekt, nicht ändern.

## Zu korrigieren (textbox-palette.hpp dock_qss, Zeilen ~124-144)
1. `QComboBox QAbstractItemView` `selection-background-color` = grau → `QPalette::Highlight` (neu: `inline QColor highlight(p) { return p.color(QPalette::Highlight); }`), selection-color = `QPalette::HighlightedText`.
2. `QComboBox QAbstractItemView::item:hover, ::item:selected` → Highlight blau (aktuell `%7` grau).
3. `QListWidget#tbCardList::item:selected` und `QListWidget#tbProfileList::item:selected` → Highlight blau (aktuell grau); hover stays grau wie native.
4. `#tbSearchPopup QListView::item:selected` → Highlight blau.
5. `tbImportRail` (QListWidget in Dialog, Zeile 3965) und alle anderen QListWidget::item:selected im Plugin → native Selektion blau.
6. Prüfe `item_active()`-Nutzer: Drag-Highlight-Zeilen (Zeilen 712, 2326, 2636) sind bewusst grau wie native Drag-Highlight — BLEIBEN grau. Aber echte SELECTED-/Aktiv-Markierungen (Rail-Tabs/Aktive Kategorie/Aktiver Tab-Marker, falls in dock.cpp gemalt) müssen Highlight blau verwenden.
7. Tastatur-Fokus-Rahmen: native `QComboBox:focus` border = grey1 — ok; `QListView QLineEdit:focus` = grey1 — ok.

## Anforderungen
- Keine festen Hex-Werte; nur QPalette-Rollen (Highlight/HIGHLIGHTED Text etc.), damit alle Themes (Original/Grey/Light/Classic/Rachni/Acri) automatisch korrekt folgen.
- buildspec.json Version auf **1.2.72** bumpen.
- Build: `cmake --build plugin/build_x64 --config RelWithDebInfo` + ctest alle Tests grün.
- Nicht deployen, nicht committen — nur Code + Build + Tests.
- Am Ende short report: welche Selektions-/Aktiv-Rollen jetzt auf Highlight sitzen, welche grau bleiben und warum (native-Konvention), Build+Test-Output.
