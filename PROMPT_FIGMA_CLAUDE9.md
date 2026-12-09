# Runde 9 — Geometrie: Bänder an die Card-Anker, Combo-Pfeile

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox (Plugin "Textbox Studio", plugin/src/textbox-dock.cpp).
Ground Truth: figma/group1.svg + figma/svg_shapes.json (404x557 Card). Runde 8 hat das Fill-/Border-System
 korrekt getroffen (innere Panel #464B59-Dreiviertel, Felder inset+Border, Icon-Chips, Drag-Handles,
 Trash-Buttons, Buttons, Footer-Chips sind live sichtbar). Verifikation per UIA zeigt nur noch zwei echte Fehler:

## 1. Header-/Footer-Bänder verankern an der Pane-Breite statt an der Card
Gemessen (UIA, Dock-Pane = 428 px breit):
- Card (Scroll-Liste) liegt bei Pane-x 12..402 (ListItem x12, w390 + 2px Frame). Rechts daneben 12px + Scrollbar 12px.
- Header-Band (Group, y20..63) und Toolbar-Band (Group, y757..800) spans Pane x0..426 -> sie sind ~24 px breiter als die Card.
- Folge: Schnellprofil-Combo endet x163 statt Card-intern, Karten-Suche-Combo endet x419 (über die Card hinaus),
  Zahnrad-Chip endet x417 (über die Card hinaus, in Figma endet er bei x394 relativ zur Card).
Fix: Header- und Toolbar-Bänder auf die Card-Breite ankleern: linker Rand = Card-left (Pane-x 12) + Band-Inset,
 rechter Rand = Card-right (Pane-x 402) - Inset. Scrollbar- und Randbereich bleiben frei. Konkret:
- Header-Band: spans Pane-x 12..402; Combo1 (Schnellprofil) x18..166 (w~148); Gap 7; Combo2 (Karten-Suche) bis x396.
- Toolbar-Band: spans Pane-x 12..402; "+"-Chip x18; Rückgängig; Download; Gear endet <= x396.
- Titelzeile (dock_status_lbl_/top_row) ebenfalls an Card-Flucht (x18 links), damit der Titel wie in Figma
  mit den Combos bündig steht.
Nutze dafür die bestehenden tb_metrics-Konstanten (kStripPadX/kBottomPadL/kBottomPadR anpassen oder neue
 Konstante kCardAnchor=12 einführen) und setContentsMargins der Band-Layouts — NICHT feste Pixel-x per setPosition.

## 2. Dropdown-Pfeil der Karten-Suche-Combo fehlt
Figma: beide Combos haben rechts einen ▼-Glyph. Schnellprofil zeigt ihn, Karten-Suche nicht.
QComboBox::down-arrow ist durch das Plugin-QSS (tbComboInset / tbHeaderBar QSS-Overrides) verdeckt bzw.
 ausgeblendet. Sorge dafür, dass beide Header-Combos den nativen OBS-Combo-Pfeil zeigen
 (::down-arrow Sub-Control sichtbar, theme-konforme Farbe über Palette-Rollen; keine neuen Hex-Farben).
Prüfe auch ID-Chevron-/Profil-Del-Combo-Pfeile unverändert.

## Sonstiges (NICHT ändern)
- PROFIL-Sektion in der Karte ist eine bestehende Plugin-Feature, nicht Teil von Group 1 — bleibt.
- Regelwert "955959" ist echte Nutzerdaten — nicht ändern.
- Keine neuen hardcodierten Hex-Farben; alles über tb_palette::current()/Palette-Rollen.
- Keine connect/setObjectName/setProperty-Entfernungen, Labels/Umlaute unverändert.
- Kein git commit.

## Akzeptanz Criteria (Build + Selbstprüfung)
- cmake --build plugin/build_x64 --config RelWithDebInfo exit 0; ctest 8/8.
- Header-/Toolbar-Bänder und alle Chips/Combos liegen innerhalb Pane-x 12..402 (Card-Flucht).
- Beide Header-Combos rendern ▼-Pfeil.
Melde am Ende kurz die Änderungen (Datei/Zeilen) und die neuen Margin-Werte.
