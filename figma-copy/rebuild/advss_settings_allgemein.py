"""advss-settings-allgemein.svg — ADVSS-Einstellungen, Tab "Allgemein",
1:1 nach advss-settings-allgemein-obs.png (1000x630). Texte = locale de-DE.ini (inkl. upstream-Typo)."""
from kit import *
from advss_common import window, groupbox

s = Svg(1000, 630, "Erweiterter Automatischer Szenenwechsler - Allgemein", bg_id="ss-bg")
window(s, "Allgemein")


def label(y_top, txt, x=31, fill=WHITE):  # y_top = Oberkante der Grossbuchstaben im Capture
    s.text(x, y_top + 9.5, txt, fill, 13)


def combo(id, x, y, w, value, color=WHITE):  # QComboBox mit ::drop-down-Trenner
    s.g(id)
    s.rect(x, y, w, 32, BTN, r=4)
    s.rect(x + w - 24, y + 1, 1, 30, PANEL)
    s.text(x + 9, y + 20.5, value, color, 13)
    s.arrow_down(x + w - 11.5, y + 16)
    s.end()


s.g("ss-scroll")

groupbox(s, "card-status", 21, 81, 946, 308, "Status")
s.g("zeile-checkInterval")
label(133, "Teste Bedingungen alle")
s.g("spin-checkInterval")  # QSpinBox mit up/down-Buttons
s.rect(408, 122, 550, 32, BTN, r=4)
s.rect(934, 123, 1, 30, PANEL)
s.rect(934, 137.5, 23, 1, PANEL)
s.text(419, 143, "300ms", WHITE, 13)
s.path("M942.5 132l3-3 3 3", stroke=WHITE, sw=1.3, cap="butt", join="miter")
s.path("M942.5 144l3 3 3-3", stroke=WHITE, sw=1.3, cap="butt", join="miter")
s.end()
s.end()

s.g("zeile-status")
label(168, "Erweiterter Automatischer Szenenwechsler ist:")
s.rect(408, 162, 41, 22, "#292c35", WHITE, 5, sw=2, id="status-aktiv")
s.text(428.5, 177.5, "Aktiv", WHITE, 13, anchor="middle")
s.end()
s.button("btn-start-stop", 408, 192, 550, 32, "Stop", fill=BTN)

s.g("zeile-startupBehavior")
label(245, "Beim Start von OBS:")  # Capture: Versalien ab y246
combo("combo-startupBehavior", 408, 234, 550, "Aktiviere den Szenenwechsler wenn er aktiv war")
s.end()
s.g("zeile-autoStartEvent")
label(287, "Starte auotmatischen den Szenenwechsler beim:")
combo("combo-autoStartEvent", 408, 276, 550, "Niemals")
s.end()

s.g("zeile-autoStartScene")
s.checkbox(31.5, 328.5, 13, stroke="#c8ccd4")
label(329, "Automatically start the scene switcher on scene:", x=51)
combo("combo-autoStartScene", 408, 318, 176, "--Szene auswählen--", color="#969696")
s.g("btn-regex")  # Regex-Umschalter (QPushButton, checkable)
s.rect(590, 318, 22, 32, PANEL, BTN, 4)
s.path("M603.5 326v9M599.6 328.2l7.8 4.6M599.6 332.8l7.8-4.6", stroke="#d6d8de", sw=1.3, cap="butt")
s.rect(594, 337, 5, 4, "#d6d8de", r=1)
s.end()
s.end()
label(362, "Hotkeys können in den OBS Einstellungen konfiguriert werden", x=31)

groupbox(s, "card-saveload", 21, 399, 946, 130, "Speichern / Laden der Einstellungen")
s.button("btn-exportieren", 30, 440, 928, 32, "Exportieren", fill=BTN)
s.button("btn-importieren", 30, 482, 928, 32, "Importieren", fill=BTN)

groupbox(s, "card-generalbehavior", 21, 539, 946, 80, "Allgemeines Verhalten")
s.g("zeile-logLevel")
label(591, "Log level:", x=31)
combo("combo-logLevel", 91, 580, 176, "Default")
s.end()
s.end()  # ss-scroll

s.rect(12, 617, 976, 2, PANEL, id="pane-unterkante")
s.g("scrollbar")
s.rect(979, 75, 6, 224, BTN, r=3)
s.end()

print(s.save("advss-settings-allgemein.svg"))
