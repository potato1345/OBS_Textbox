# Aufgabe: Textbox-Studio-Dock — Fein-Tuning Runde 6 (Höhen/Padding auf Figma-Maße)

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox, plugin/src/textbox-dock.cpp (+hpp).
Struktur/Chip-System stimmt jetzt. UIA zeigt Combo-Höhe 30; Figma misst 27. Nur noch Metrik-Tuning:

## Höhen (Figma-Messung @1x)
- Alle Combos/Bars (Profil, Suche, ID-Feld, Regel-Wertfeld, VORLAGE-Feld, PROFIL-Combo): Höhe 27 px
  (setFixedHeight bzw. minHeight 27; Qt theme-min-height notieren — falls Theme 30 erzwingt, QSS-Höhe
  für die betroffenen objectNames setzen). Regel-Wertfeld bleibt Ausnahme: 33 px (27+6 wie jetzt).
- Icon-Chips (QToolButtons): 28×27 wie jetzt OK; Footer-Chips +/Rückgängig Höhe 27.
- Buttons „Zu Szene"/„Leeren": Höhe 29 (Figma 177×29 / 176×29), Gap 14 zwischen ihnen? Figma x=13..190
  und x=204..380 → Gap 14. Wenn aktuell 8, auf 14 setzen (Subpixel-Rhythmus-Deviation war bewusst 8 —
  jetzt Figma-Exakt 14 bevorzugen).

## Vertikale Gaps (Figma-Messung @1x)
- Header-Zeile → ID-Zeile: 8 (OK).
- ID-Zeile → Section-Frame(SPEZIFISCHE): ID-Feld endet y≈103, Frame-Top y≈115 → Gap ~12: auf 12 setzen.
- Section-Frames untereinander und zu VORLAGE/Buttons: 8 (OK).
- Label-Chips der Regelzeilen: Padding kompakt (Inhalt ~71 px breit wie Figma; ContentsMargins 6),
  nicht größer als Feldhöhe-6.
- Drag-Handle „≡": Breite ~20 (aktuell breiter).

## Sonst nichts
- Verhalten unverändert (keine connect-/objectName-/Property-Entfernungen), keine neuen Hex-Farben,
  kein Commit. Akzeptanz: RelWithDebInfo-Build exit 0, ctest 8/8.
