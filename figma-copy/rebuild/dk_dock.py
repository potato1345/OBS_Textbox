"""dk-dock.svg — Downstream-Keyer-Dock, 1:1 nach dk-dock-obs.png (200x286)."""
import math
from kit import *

s = Svg(200, 286, "Downstream Keyer Dock", bg=PANEL, bg_id="dk-bg")

s.g("dk-chrome")  # inaktiver QDockWidget-Titel
s.rect(0, 0, 200, 30, "#202020")
s.text(9, 18.5, "Downstream Keyer", "#797979", 13)
s.end()

s.g("dk-tabs")  # QTabWidget: aktiver Tab blau mit Akzentrahmen
# Capture: Tab x1-84, y31-55, oben gerundet, unten eckig mit Akzentlinie y55
s.path("M1.5 55.5V35.5a4 4 0 0 1 4-4h75a4 4 0 0 1 4 4v20z", fill=SEL, stroke="#476bd7", sw=1, join="miter")
s.text(43, 48, "DSK 1", WHITE, 11, anchor="middle")  # Capture: Versalhoehe 8px (y40-47)
s.end()

s.g("btn-einstellungen")  # QPushButton mit Zahnrad (Tab-Corner-Widget)
s.rect(145, 32, 54, 21, BTN, r=4)  # Capture: Button x145-198
teeth = "".join(f"M{171.5 + 4.6*math.cos(a*math.pi/4):.2f} {42.5 + 4.6*math.sin(a*math.pi/4):.2f}"
                f"L{171.5 + 7*math.cos(a*math.pi/4):.2f} {42.5 + 7*math.sin(a*math.pi/4):.2f}" for a in range(8))
s.path(teeth, stroke=WHITE, sw=2.6, cap="butt")
s.circle(171.5, 42.5, 3.8, stroke=WHITE, sw=2.4)
s.end()

s.g("dk-toolbar")  # QToolBar mit Trennern
s.rect(0, 254, 200, 1, BTN)
for x in (61, 124, 159):
    s.rect(x, 256, 1, 26, BTN)
s.path("M10 269.5h12M16 263.5v12", stroke=WHITE, sw=1.8, cap="butt", id="btn-neu")
s.path("M38 269.5h12", stroke=WHITE, sw=1.8, cap="butt", id="btn-entfernen")
s.path("M73.5 272.5l5.5-5 5.5 5", stroke=WHITE, sw=1.6, id="btn-hoch")
s.path("M101.5 267l5.5 5 5.5-5", stroke=WHITE, sw=1.6, id="btn-runter")
s.g("btn-pause"); s.rect(137, 264, 4, 12, WHITE, r=1); s.rect(143, 264, 4, 12, WHITE, r=1); s.end()
s.rect(165, 262, 14, 14, "none", "#b0afb3", 2, id="btn-stopp", sw=1.4)
s.end()
s.g("dock-rand")  # Capture: 1px-Rahmen #3C404D an x0 und x199, y30-281
s.rect(0, 30, 1, 252, BTN)
s.rect(199, 30, 1, 252, BTN)
s.end()
s.rect(0, 283, 200, 3, "#2b2f39", id="dock-unterkante")
s.rect(0, 285, 200, 1, BASE)

print(s.save("dk-dock.svg"))
