"""Gemeinsamer Fensterrahmen der ADVSS-Einstellungsdialoge (QDialog + QTabWidget), gemessen in
advss-settings-*-obs.png (1000x630)."""
from kit import *

TITLE = "Erweiterter Automatischer Szenenwechsler - 1.37.2"
WIN_FONT = "Segoe UI, sans-serif"   # Windows-Titelleiste (nicht Qt)


def obs_logo(s, cx, cy):
    s.circle(cx, cy, 6.8, fill="#000000")
    s.circle(cx, cy, 5.2, stroke=WHITE, sw=1.1)
    for dx, dy in ((0, -2.3), (-2.1, 1.3), (2.1, 1.3)):
        s.circle(cx + dx, cy + dy, 1.6, fill=WHITE)


def window(s, active_tab):
    s.g("ss-titlebar")  # Windows-Titelleiste (Akzentfarbe Teal, schwarze Schrift)
    s.rect(0, 0, 1000, 30, TEAL)
    obs_logo(s, 15.5, 13.5)
    s.text(30, 18.5, TITLE, "#000000", 12, family=WIN_FONT)
    s.path("M980.5 9.5l9 9M989.5 9.5l-9 9", stroke="#000000", sw=1, cap="butt", id="btn-schliessen")
    s.end()

    s.g("ss-tabs")  # QTabBar
    for name, x, w, txt in (("Allgemein", 11, 85, 53), ("Makro", 98, 84, 140)):
        on = name == active_tab
        s.g("tab-" + name)
        s.rect(x, 43, w, 24, SEL if on else "#262932", "#476bd7" if on else None, 4)
        s.rect(x + 0.5, 60, w - 1, 6.5, SEL if on else "#262932")
        s.text(txt, 59, name, WHITE if on else "#8e939f", 12, anchor="middle")
        s.end()
    s.end()

    s.g("ss-tabpane")  # QTabWidget::pane
    s.rect(11, 67, 978, 552, PANEL)
    s.rect(12, 72, 976, 545, BASE)
    s.end()

    s.g("resize-grip")  # QSizeGrip unten rechts
    for x, y in ((996, 621), (996, 624), (996, 627), (993, 624), (993, 627), (990, 627)):
        s.rect(x - 1, y - 1, 2, 2, "#bfbfbf")
    s.end()


def groupbox(s, id, x, y, w, h, title):
    s.g(id)
    s.rect(x, y, w, h, PANEL, r=4)
    s.text(x + 6, y + 18, title, WHITE, 13, bold=True)
    s.end()
