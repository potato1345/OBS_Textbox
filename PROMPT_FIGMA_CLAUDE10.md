# Runde 10 — Final-Pass: Karten-PROFIL raus, Rand-Radien, Collapse-Leaks, Dead-Code

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox (Plugin "Textbox Studio", plugin/src/textbox-dock.cpp).
Ground Truth: figma/group1.svg + figma/svg_shapes.json (Card 404x557, Radien ~2.5, Bands = section_bg).
Das Design ist nach Runde 8/9 live verifiziert ~88% nah; Johann bestätigt das Design als fast 1:1.
Jetzt der FINAL-PASS vor Release:

## 1. Karten-PROFIL-Sektion komplett entfernen (gewünscht, bewusste Funktionsänderung)
Jede Studio-Karte zeigt aktuell eine Section "PROFIL" (GroupBox ab ~Zeile 2653: prof_grp,
profile_combo, prof_row mit + / Umbenennen / Trash-Chips, connects bei ~3459, ~3564, ~3590).
Diese Funktion soll ersatzlos raus:
- UI: prof_grp und alle Kind-Widgets aus dem Karten-Layout entfernen.
- Connects/Handler dieser Sektion entfernen.
- Danach NICHT mehr benötigte UI-Helfer wegnehmen (z.B. tb_paint_inset_header_bar-Kommentar
  für PROFIL anpassen), aber:
- MODELL BLEIBT UNVERÄNDERT: TextboxCard.profile, color_profiles, profile_apply,
  reconcile_profiles_after_delete, Schnellprofil (profil_select_ im Header, Figma: "(keines)")
  bleiben alle — Karten rendern weiter wie bisher (alte Karten-JSON bleibt gültig, Feld wird nur
  nicht mehr im Dock editiert — Kommentar im Code: "Karten-Farbprofil wird über Schnellprofile
  gesetzt"). ctest-Suiten (textbox-state etc.) dürfen nicht brechen.
- Nach dem Entfernen: Karten-Aufbau ohne PROFIL-Zeile — keine Lücke, kein Geister-Padding dort.

## 2. Rand-/Ecken-Radien oben+unten links/rechts (Johann: "Ränder noch nicht richtig angepasst")
Figma Group 1: die Card hat durchgehende abgerundete Ecken (~2.5 px Radius), Header-Band oben
und Footer-Band unten folgen der Card-Form (Band-Ecken oben bzw. unten gerundet, Seitenbündig
mit Card x12..402). Live sind die Bänderrechteckig und die Card-Ecken oben/unten nicht sauber
an die Bänder angeschlossen:
- Header-Band: oben links/rechts Radius ~3 (untere Ecken eckig), Footer-Band unten links/rechts
  Radius ~3 (obere Ecken eckig) — über Palette-Rollen (band_bg + chip_border), keine Hex.
- Card-Frame im Scrollbereich: obere Kante direkt unter Header-Band ohne Doppelborder,
  untere Kante direkt über Footer-Band ebenso (kein doppelter Rand zwischen Band und Card).
- Links/rechts: identischer Margin wie die Card (12px Flucht), keine überstehende Bandkante.

## 3. Collapse-/Open-Close-Leaks ("leckt beim Auf- und Zumachen")
Die Section-Frames (▼ SPEZIFISCHE CSS-REGELN / ▶ GENERELLE CSS-REGELN) und der Dock-Toggle:
- Beim Ein-/Ausklappen dürfen keine Rest-Lücken, versetzte Chips oder falsch hochgezogene
  Trennlinien bleiben (tb_paint_continuous_handle_column: cx<0 => keine Linie — prüfen dass
  collapsed wirklich keine Linie malt und beim Reopen die Zeilen wieder korrekt sitzen).
- Collapse-Toggle muss SizeHint/Persistenz korrekt behalten (Skill-Konvention).
- Dock ausblenden/einblenden (OBS Dock-Toggle): keine Flicker-/Layoutreste, Header+Footer
  bleiben bündig zur Card.
- QComboBox-Popup (beide Header-Combos): Popup öffnet bündig, kein überstehender Rand.

## 4. Dead-Code / unnötige Reste weg
Nach dem Raus von PROFIL: alle nur dafür lebenden Helfer/Variablen entfernen; außerdem
alt-Metriken aus Figma-Runden 2-7, die nichts mehr steuern (verwaiste constexpr-Konstanten,
unused QSS-Branches, Kommentare die tot sind). KEINE Verhaltensänderung sonst:
- keine connect()/setObjectName()/setProperty() von ANDEREN Widgets entfernen
- Labels/Umlaute unverändert, keine Hover-/Press-Farben (Johanns Regel), keine neuen Hex-Farben
  (alles über tb_palette::current()/Palette-Rollen).
- Kein git commit.

## Akzeptanz Criteria
- cmake --build plugin/build_x64 --config RelWithDebInfo exit 0; ctest --test-dir plugin/build_x64
  -C RelWithDebInfo => 8/8 Passed.
- Keine PROFIL-Section mehr im Dock (UIA: kein Group/Label "PROFIL" in einer Karte), keine
  Lücke an der Stelle wo sie war.
- Header-/Footer-Bänder mit gerundeten Außenecken, bündig zur Card (x12..402).
- Collapse ▼/▶ beider Sections: sauber zu/ohne Linie, Zeilen sitzen danach wieder korrekt.
Melde am Ende: Datei/Zeilen der Entfernung, entfernte Konstanten, neue Band-Radius-Implementierung.
