"""advss-settings-makro.svg — ADVSS-Einstellungen, Tab "Makro",
1:1 nach advss-settings-makro-obs.png (1000x630). Texte = locale de-DE.ini."""
from kit import *
from advss_common import window

s = Svg(1000, 630, "Erweiterter Automatischer Szenenwechsler - Makro", bg_id="ss-bg")
window(s, "Makro")
s.rect(11, 71, 978, 559, BASE, id="pane-flaeche")   # Makro-Tab: QSplitter direkt auf dem Pane
GREY = "#969696"


def chevron(cx, cy, up, dbl=False):
    d = f"M{cx-6} {cy+3}l6-6 6 6" if up else f"M{cx-6} {cy-3}l6 6 6-6"
    if dbl:
        d += f"M{cx-6} {cy+8}l6-6 6 6" if up else f"M{cx-6} {cy-8}l6 6 6-6"
        d = d if not up else d
    s.path(d, stroke="#d5d7de", sw=1.8, cap="butt", join="miter")


def toolbar(id, y):  # Bedingungen/Aktionen-Werkzeugleiste (QToolButtons, flat)
    s.g(id)
    s.hpp_icon("plus", 250.5, y, 15, "#d5d7de")
    s.hpp_icon("trash", 278, y, 17, "#d5d7de")
    s.rect(295, y - 14, 1, 28, BTN)
    s.path(f"M305.5 {y+1.5}l6-6 6 6M305.5 {y+6.5}l6-6 6 6", stroke="#d5d7de", sw=1.8, cap="butt", join="miter")
    chevron(338.5, y + 0.5, True)
    chevron(365.5, y - 0.5, False)
    s.path(f"M386.5 {y-6.5}l6 6 6-6M386.5 {y-1.5}l6 6 6-6", stroke="#d5d7de", sw=1.8, cap="butt", join="miter")
    s.end()


s.g("card-macros")  # linke QGroupBox "Makros"
s.rect(11, 80, 194, 535, PANEL, r=4)
s.text(17, 97.5, "Makros", WHITE, 13, bold=True)
s.g("platzhalter")
for y, line in ((267, "Mit Makros können eine"), (285, "Reihe von Aktionen in"), (303, "Abhängigkeit von mehreren"),
                (321, "Bedingungen ausgeführt"), (339, "werden."), (375, "Klicke auf das"),
                (393, "hervorgehobene Plus-"), (411, "Symbol, um ein neues Makro"), (429, "hinzuzufügen.")):
    s.text(108, y, line, WHITE, 13, anchor="middle")
s.end()
s.g("macro-toolbar")
s.rect(22, 575, 25, 25, "#404640", r=4, id="btn-makro-neu (hervorgehoben)")
s.hpp_icon("plus", 34, 586.5, 15, WHITE)
s.rect(49, 575, 25, 25, "#393e4b", r=4, id="btn-makro-entfernen")
s.hpp_icon("trash", 61, 586.5, 17, WHITE)
s.rect(78, 575, 1, 25, BTN)
s.rect(83, 575, 24, 25, "#393e4b", r=4, id="btn-makro-hoch")
chevron(94.5, 587, True)
s.rect(110, 575, 24, 25, "#393e4b", r=4, id="btn-makro-runter")
chevron(121.5, 586.5, False)
s.end()
s.end()

s.g("card-macroedit")  # rechte QGroupBox
s.rect(210, 80, 779, 535, PANEL, r=4)
s.text(216, 97.5, "Makro bearbeiten", WHITE, 13, bold=True)
s.g("macro-edit-header")
s.text(221, 159.5, "Name:", WHITE, 13)
s.rect(264, 139, 98, 32, BTN, r=4, id="feld-name")
s.g("btn-makro-ausfuehren")
s.rect(368, 139, 137, 32, PANEL, BTN, 4)
s.text(436.5, 159.5, "Makro ausführen", "#8e939f", 13, anchor="middle")
s.end()
s.checkbox(512.5, 148.5, 13, stroke="#4b505c")
for i, line in enumerate(("Parallel zu", "anderen", "Makros", "ausführen")):
    s.text(539, 132 + 18 * i, line, WHITE, 13)
s.text(615, 150, "Perform", WHITE, 13)
s.text(615, 168, "actions:", WHITE, 13)
s.g("combo-perform-actions")
s.rect(675, 139, 274, 32, BTN, r=4)
s.rect(925, 140, 1, 30, PANEL)
s.text(684, 159.5, "always", "#8e939f", 13)
s.arrow_down(937.5, 155)
s.end()
s.g("btn-makro-einstellungen")
s.rect(955, 142, 25, 25, BTN, r=4)
import math
teeth = "".join(f"M{966.5 + 4.2*math.cos(a*math.pi/4):.2f} {153.5 + 4.2*math.sin(a*math.pi/4):.2f}"
                f"L{966.5 + 6.6*math.cos(a*math.pi/4):.2f} {153.5 + 6.6*math.sin(a*math.pi/4):.2f}" for a in range(8))
s.path(teeth, stroke=WHITE, sw=2.4, cap="butt")
s.circle(966.5, 153.5, 3.5, stroke=WHITE, sw=2.2)
s.end()
s.end()

s.g("pane-conditions")
s.rect(229, 207, 741, 176, BASE)
for y, line in ((272, "In diesem Abschnitt können Bedingungen für die Makros definiert werden."),
                (308, "Wähle auf der linken Seite ein vorhandenes Makro aus oder füge ein neues hinzu."),
                (326, "Klicke dann auf die Plus-Schaltfläche unten, um eine neue Bedingung hinzuzufügen.")):
    s.text(600, y, line, GREY, 13, anchor="middle")
s.end()
toolbar("cond-toolbar", 398.5)

s.g("pane-actions")
s.rect(229, 417, 741, 143, BASE)
for y, line in ((465, "In diesem Abschnitt können Aktionen für die Makros definiert werden."),
                (501, "Wähle auf der linken Seite ein vorhandenes Makro aus oder füge ein neues hinzu."),
                (519, "Klicke dann auf die Plus-Schaltfläche unten, um eine neue Aktion hinzuzufügen.")):
    s.text(600, y, line, GREY, 13, anchor="middle")
s.end()
toolbar("action-toolbar", 576.5)
s.g("btn-layout-umschalten")  # Splitter-Ausrichtung (Bedingungen/Aktionen nebeneinander)
s.path("M951 572.5h13M951 578.5h13M955 569.5v6M960 575.5v6", stroke="#d5d7de", sw=1.8, cap="butt")
s.end()
s.end()

print(s.save("advss-settings-makro.svg"))
