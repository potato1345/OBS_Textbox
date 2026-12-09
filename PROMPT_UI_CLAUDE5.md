# Aufgabe: OBS_Textbox Plugin — Theme-Funktionen raus, Farben nur noch vom OBS-Theme

Repo: C:/Users/Johann/Desktop/Github/OBS_Textbox (C++/Qt OBS-Plugin, plugin/src/*.cpp|hpp).

## Kontext
- Das Plugin (textbox-dock.cpp) hat eigene Theme-Logik (Palette-Ableitung aus Theme-Namen wie
  "light"/"dark"/"com.obsproject.Light", textbox-theme-icons.hpp, ggf. textbox-palette.hpp) und
  loggt "[textbox] Theme refresh (...)".
- OBS 33 hat EINEN Theme "com.obsproject.Yami" mit Stilen: Classic (#272A33/#1D1F26/#3C404D),
  Grey (#414141/#2b2b2b/#656565), Light (#f0f0f0/#ffffff/#d0d0d0), Acri (#1c1c22), Rachni (#222927),
  Original (#2d2d2d). user.ini [Appearance] Theme= hält den Stil.
- Nutzer-Anforderung: Das Plugin soll die OBS-Theme-Farben AUTOMATISCH übernehmen — ohne
  Theme-Import, ohne eigene Theme-Funktionen. Theme-Verstellung passiert ausschließlich über die
  OBS-Einstellungen.

## Was zu tun ist
1. Alle eigenen Theme-/Palette-Funktionen aus dem Plugin entfernen (Theme-Name-Parsing,
   Palette-Maps, Theme-Import-UI falls vorhanden, Theme refresh-Logging).
2. Alle Plugin-Widgets (Dock, Dialoge, Buttons, Tabs, Combos, Labels) ohne eigenes Stylesheet
   bauen: sie sollen das OBS-Hauptfenster-Theme erben (QApplication palette des OBSBasic-Themes).
   Eltern von Dialogen ist obs_frontend_get_main_window(); keine setStyleSheet() mit Farben.
3. Wenn überhaupt Farben nötig sind (Akzente, Icon-Tint), zur Laufzeit aus der QPalette des
   OBS-Hauptfensters lesen (QPalette::Window/Base/Button/Text/Accent) — hartcodierte light/dark
   Palettes entfernen. Icons: nicht per Theme-Palette neu tinten, sondern aktuelle Palette
   zur Renderzeit lesen.
4. Tests anpassen: Theme-Icon-Test (textbox-theme-icons) ggf. entfernen oder auf
   palette-basierte Renderer umstellen; ctest muss grün sein.
5. Build: cmake --build plugin/build_x64 --config RelWithDebInfo muss erfolgreich sein.

## Qualität
- Keine Restbestände von Theme-Begriffen im Plugin-Code (grep theme im src außer OBS-API-Call).
- Dialoge und Dock erben OBS-Palette automatisch (belegbar über palette-Tests oder Code-Review).
- Keine neuen Abhängigkeiten.
