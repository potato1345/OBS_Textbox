# Aufgabe: Theme-Funktionen aus dem Plugin entfernen, Farben folgen automatisch dem OBS-Theme

Repo: C:\Users\Johann\Desktop\Github\OBS_Textbox (Qt/C++ OBS-Plugin "Textbox Studio", Quellordner plugin/src, Build: plugin/build_x64 mit cmake --build build_x64 --config RelWithDebInfo)

## Kontext
Das Plugin hat einen Dock-Panel (textbox-dock.cpp/.hpp) mit Dialogen (Einstellungen, Datenarchiv, AI-Seite). Seit v1.2.70 erben Dialoge das native OBS-Theme (Parent = obs_frontend_get_main_window(), kein eigenes QSS). Das Plugin enthält aber noch eigene Theme-Funktionen (Theme-Auswahl/Theme-Import und Theme-Verarbeitung, z. B. themeComboBox-artige Logik, .ovt-Import, Theme-Refresh-Code, ggf. textbox-theme-icons.hpp-Theme-Sonderbehandlung).

## Ziel (genau so umsetzen)
1. Alle Theme-Funktionen aus dem Plugin entfernen: keine Theme-Auswahl, kein Theme-Import, kein plugin-eigenes Theme-Loading/Theme-QSS mehr. Das Theme wird ausschließlich über die OBS-Einstellungen (Erscheinungsbild: Design/Stil) verstellt. UI-Elemente, die dafür im Plugin existieren (Theme-Combo/-Button/-Import-Zeile), ersatzlos entfernen und Layout sauber anpassen.
2. Alle Farben des Plugins (Dock, alle Dialoge, Tabs, Buttons, Combos, Inputs, Rail, Akzentfarbe, Icons) kommen direkt aus dem OBS-Global-Palette (QApplication::palette() bzw. Palette des Parent-Widgets obs_frontend_get_main_window()). Keine festcodierten Farbwerte für UI-Flächen/Rahmen/Text; Kontrast-/Akzentableitungen aus Palette-Colors sind ok (z. B. Highlight, ButtonText, Window, Base, Border via colorGroup).
3. Live-Folge ohne Restart: Wenn der Nutzer in den OBS-Einstellungen das Theme wechselt (Design/Stil), wechselt OBS die QApplication-Palette live. Das Plugin muss darauf reagieren und Dock + alle offenen Dialoge sofort neu einfärben (EventFilter auf qApp für QEvent::ApplicationPaletteChange und/oder QEvent::Polish; Palette auf alle Widgets re-resolvieren, repaint). Kein Neustart, kein manuelles Importieren nötig.
4. Logzeile bei Theme-Wechsel behalten: "[textbox] Theme refresh (<design>)", wobei <design> aus der Palette automatisch erkannt wird (hell/dark anhand BasicPalette::Window Lichtheit; wenn OBS den Design-Namen accessible macht, sonst hell/dark).
5. Version: plugin/buildspec.json auf 1.2.71 bumpen.
6. Alles andere bleibt unverändert (deutsche UI-Labels, Funktionalität der Seiten, OAuth/Google-Forms-Checkbox, Rail-Icons).

##验收 / Abschluss
- cmake --build build_x64 --config RelWithDebInfo in plugin/ endet RC=0.
- ctest --test-dir build_x64 -C RelWithDebInfo endet RC=0 (alle Tests grün).
- Keine Theme-Import-/Theme-Auswahl-Restbestände in plugin/src (grep 'theme' liefert nur Palette-/Theme-Refresh-Folgelogik, kein Import, keine Auswahl, keine festcodierten Flächenfarben).
- Ausgabe am Ende: liste der geänderten Dateien + Build-RC + Test-RC.
