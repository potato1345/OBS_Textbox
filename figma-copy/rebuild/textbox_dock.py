"""textbox-dock.svg — Textbox-Studio-Dock, 1:1 nach textbox-dock-obs.png (404x558)."""
from kit import *

s = Svg(404, 558, "Textbox Studio Dock v1.2.69")

s.comment("Oberkante: Toolbar des darueberliegenden OBS-Docks (abgeschnitten, wie im Capture)")
s.g("obs-dock-oben")
s.rect(0, 0, 404, 25, PANEL)
import math
teeth = "".join(f"M{12+4.5*math.cos(a*math.pi/4):.2f} {11+4.5*math.sin(a*math.pi/4):.2f}L{12+7*math.cos(a*math.pi/4):.2f} {11+7*math.sin(a*math.pi/4):.2f}" for a in range(8))
s.path(teeth, stroke=WHITE, sw=2.6, cap="butt")  # OBS-Zahnrad (Dock-Eigenschaften)
s.circle(12, 11, 3.6, stroke=WHITE, sw=2.4)
s.path("M35 11h12M41 5v12", stroke=WHITE, sw=2, cap="butt")
s.rect(56, 0, 22, 22, BASE, r=3)
s.path("M61 13l6-5 6 5", stroke=WHITE, sw=1.6)
s.rect(82, 0, 22, 22, BASE, r=3)
s.path("M87 8l6 5 6-5", stroke=WHITE, sw=1.6)
s.rect(0, 25, 404, 1, BTN)
s.rect(0, 26, 404, 4, BASE)
s.end()

s.g("titelleiste")  # QDockWidget-Titel
s.rect(0, 30, 404, 21, TOOL)
s.rect(0, 50, 404, 1, BTN)
s.text(9, 44, "Textbox Studio", size=12, bold=True)
s.end()

s.g("kopfzeile")
s.rect(0, 51, 404, 38, PANEL)
s.combo("dropdown-schnellprofil", 11, 59, 150, 30, "(keines)", fill=PANEL, stroke="#3a3d48", arrow_x=150)
s.button("btn-profil-loeschen", 174, 59, 30, 30, fill=TOOL, icon="trash", isize=18)
s.combo("dropdown-kartensuche", 216, 59, 150, 30, "Karte suchen...", fill=PANEL, stroke="#3a3d48",
        color="#939599", arrow_x=355)
s.end()

s.g("scrollbereich")
s.rect(0, 89, 404, 453, BASE)
s.g("scrollbar")
s.rect(396, 92, 4, 33, "#5b6273", r=2)
s.end()


def id_row(y, value, tag=""):
    s.g("id-zeile" + tag)
    s.text(30, y + 19, "ID")
    s.rect(46, y, 208, 30, BASE, "#5b6273", 4, id="feld-id" + tag)
    s.text(50, y + 19, value)
    s.button("btn-einklappen" + tag, 262, y, 30, 30, fill=PANEL, stroke="#3a3d48", icon="chevron_down", isize=14)
    s.button("btn-kopieren" + tag, 300, y, 30, 30, fill=PANEL, stroke="#3a3d48", icon="copy", isize=16)
    s.button("btn-loeschen" + tag, 338, y, 30, 30, fill=PANEL, stroke="#3a3d48", icon="trash", isize=20)
    s.end()


def section_box(id, y, h):
    s.rect(19, y, 355, h, PANEL, "#2c2f39", 4, id=id)


def toggle(y, w, label, opened):
    s.g("toggle " + label)
    s.rect(26, y, w, 30, BTN, r=4)
    if opened:
        s.text(36, y + 19.5, "▼ " + label, size=13)
    else:
        s.path(f"M35 {y + 11}l5 4-5 4z", fill=WHITE)
        s.text(46, y + 19.5, label, size=13)
    s.end()


def tool_pair(y, a, b, ia="plus", ib="trash"):
    s.button(a, 299, y, 30, 30, fill=PANEL, stroke="#30333e", icon=ia, isize=18)
    s.button(b, 337, y, 30, 30, fill=PANEL, stroke="#30333e", icon=ib, isize=20)


s.g("karte")
s.rect(11, 97, 371, 418, CARD, r=5, id="karte-flaeche")
id_row(104, "w")

s.g("box-spezifische-css-regeln")
section_box("spezifisch-flaeche", 144, 152)
s.line(106.5, 145, 106.5, 295, "#3d414f")
toggle(148, 183, "SPEZIFISCHE CSS-REGELN", True)
tool_pair(148, "btn-regel-plus", "btn-regel-loeschen")
for i, (val, y) in enumerate((("107", 186), ("1-2", 224), ("t7", 262)), 1):
    s.g(f"zeile-{i}")
    s.rect(26, y, 70, 30, BASE, "#5b6273", 4, id="name")
    s.text(30, y + 19, f"--zeile-{i}")
    s.rect(117, y, 212, 30, BASE, "#5b6273", 4, id="wert")
    s.text(122, y + 19, val)
    s.g("griff")
    s.rect(341, y + 11, 22, 2, "#969696")
    s.rect(341, y + 17, 22, 2, "#969696")
    s.end()
    s.end()
s.end()

s.g("box-profil")
section_box("profil-flaeche", 307, 52)
s.text(25, 323, "PROFIL", bold=True)
s.combo("dropdown-profil", 26, 325, 226, 29, "Standert", fill=PANEL, stroke="#3a3d48", arrow_x=241)
s.button("btn-profil-neu", 261, 325, 30, 30, fill=PANEL, stroke="#30333e", icon="plus", isize=18)
s.button("btn-profil-umbenennen", 299, 325, 30, 30, fill=PANEL, stroke="#30333e", icon="rename", isize=18)
s.button("btn-profil-entfernen", 337, 325, 30, 30, fill=PANEL, stroke="#30333e", icon="trash", isize=22)
s.end()

s.g("box-generelle-css-regeln")
section_box("generell-flaeche", 369, 38)
toggle(373, 171, "GENERELLE CSS-REGELN", False)  # Capture: Pille x26-196
tool_pair(373, "btn-css-plus", "btn-css-loeschen")
s.end()

s.g("box-vorlage")
section_box("vorlage-flaeche", 417, 48)
s.text(24, 430, "VORLAGE", bold=True)
s.rect(24, 431, 307, 30, BASE, "#5b6273", 4, id="feld-vorlage")
s.text(33, 451, "index.html (leer = classic) oder Pfad zur Vorlage", "#939599")
s.button("btn-vorlage-import", 338, 431, 31, 30, fill=PANEL, stroke="#30333e", icon="download", isize=22)
s.end()

s.button("btn-zu-szene", 19, 479, 174, 32, "Zu Szene", fill=PANEL)
s.button("btn-leeren", 201, 479, 173, 32, "Leeren", fill=PANEL)
s.end()  # karte

s.g("karte-2 (angeschnitten)")
s.rect(11, 523, 371, 19, CARD, r=5)

s.rect(46, 531, 208, 11, BASE, "#5b6273", 4)
for x in (262, 300, 338):
    s.rect(x, 531, 30, 11, PANEL, "#3a3d48", 4)
s.end()
s.end()  # scrollbereich

s.g("bottom-bar")
s.rect(0, 542, 404, 16, PANEL)
s.rect(7, 550, 30, 8, PANEL, "#2f333e", 4, id="btn-karte-neu")
s.rect(46, 550, 80, 8, TOOL, r=4, id="btn-rueckgaengig")
s.rect(318, 550, 30, 8, PANEL, "#2f333e", 4, id="btn-import")
s.rect(356, 550, 30, 8, PANEL, "#2f333e", 4, id="btn-einstellungen")
s.end()

s.g("dock-rand-links")  # Capture: 1px-Rahmenlinie #3C404D an x0 (Unterbrechung y22-33)
s.rect(0, 0, 1, 22, BTN)
s.rect(0, 33, 1, 525, BTN)
s.end()

print(s.save("textbox-dock.svg"))
