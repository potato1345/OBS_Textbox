"""Gemeinsames SVG-Kit fuer die Capture-Nachbauten (Phase A).

Koordinaten = Pixel im jeweiligen OBS-Capture (figma-copy/*-obs.png).
Nur rect/path/circle/text/g mit Basis-Attributen (Figma-importierbar, keine externen Refs).
Farben = gemessene OBS-Dark-Theme-Werte (PROMPT_CLAUDE.md §2).
"""
import re
from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parents[2]
HPP = (ROOT / "plugin/src/textbox-theme-icons.hpp").read_text(encoding="utf-8")
FONT = "Open Sans, Segoe UI, sans-serif"

# OBS-Dark (gemessen)
BASE = "#1d1f26"      # Fenster-/Scrollflaeche
PANEL = "#272a33"     # Dock-/Groupbox-Flaeche, Combo/Button-Fill
BTN = "#3c404d"       # Buttons/Strips, Rahmenlinie
TOOL = "#323540"      # kleine Toolbuttons, Dock-Titel
HOVER = "#464b57"
CARD = "#464b59"      # Textbox-Karte
SEL = "#284cb8"       # Auswahl / aktiver Tab
TEAL = "#00b7c3"
WHITE = "#ffffff"
TEXT = "#d6dbe4"
SEC = "#98a0b0"
ICON = "#d2d2d2"


class Svg:
    def __init__(self, w, h, name, bg=BASE, bg_id="hintergrund"):
        self.w, self.h, self.name, self.out = w, h, name, []
        if bg:
            self.rect(0, 0, w, h, bg, id=bg_id)

    # --- Primitive -----------------------------------------------------------
    def rect(self, x, y, w, h, fill, stroke=None, r=0, id=None, sw=1):
        """x,y,w,h = aeussere Pixelbox inkl. Rahmen (wie im Capture gemessen)."""
        i = f' id="{id}"' if id else ""
        rr = f' rx="{r}"' if r else ""
        if stroke:
            self.out.append(f'<rect{i} x="{x + sw/2:g}" y="{y + sw/2:g}" width="{w - sw:g}" height="{h - sw:g}"{rr} '
                            f'fill="{fill}" stroke="{stroke}" stroke-width="{sw:g}"/>')
        else:
            self.out.append(f'<rect{i} x="{x:g}" y="{y:g}" width="{w:g}" height="{h:g}"{rr} fill="{fill}"/>')

    def line(self, x0, y0, x1, y1, color, sw=1):
        self.out.append(f'<path d="M{x0:g} {y0:g}L{x1:g} {y1:g}" stroke="{color}" stroke-width="{sw:g}" fill="none"/>')

    def path(self, d, fill="none", stroke=None, sw=1.5, cap="round", join="round", id=None):
        i = f' id="{id}"' if id else ""
        s = f' stroke="{stroke}" stroke-width="{sw:g}" stroke-linecap="{cap}" stroke-linejoin="{join}"' if stroke else ""
        self.out.append(f'<path{i} d="{d}" fill="{fill}"{s}/>')

    def circle(self, cx, cy, r, fill="none", stroke=None, sw=1.5):
        s = f' stroke="{stroke}" stroke-width="{sw:g}"' if stroke else ""
        self.out.append(f'<circle cx="{cx:g}" cy="{cy:g}" r="{r:g}" fill="{fill}"{s}/>')

    def text(self, x, y, s, fill=WHITE, size=13, bold=False, anchor="start", id=None, family=FONT):
        i = f' id="{id}"' if id else ""
        w = ' font-weight="700"' if bold else ""
        a = f' text-anchor="{anchor}"' if anchor != "start" else ""
        self.out.append(f'<text{i} x="{x:g}" y="{y:g}" fill="{fill}" font-family="{family}" font-size="{size:g}"{w}{a}>'
                        f'{escape(s)}</text>')

    def g(self, id, transform=None):
        t = f' transform="{transform}"' if transform else ""
        self.out.append(f'<g id="{escape(id)}"{t}>')

    def end(self):
        self.out.append("</g>")

    def comment(self, s):
        self.out.append(f"<!-- {s.replace('--', '- -')} -->")

    # --- Qt-Widgets (OBS-Dark) -------------------------------------------------
    def hpp_icon(self, name, cx, cy, size=16, fill=WHITE):
        """Icon aus plugin/src/textbox-theme-icons.hpp (echte Plugin-Ressource)."""
        svg = re.search(r'\{"' + name + r'\.svg", R"SVGICON\((.*?)\)SVGICON"', HPP, re.S).group(1)
        vx, vy, vw, _ = map(float, re.search(r'viewBox="([^"]+)"', svg).group(1).split())
        k = size / vw
        self.g(f"icon-{name}", f"translate({cx - size/2:g} {cy - size/2:g}) scale({k:.4f}) translate({-vx:g} {-vy:g})")
        for tag in re.findall(r"<path\b[^>]*?/>", svg, re.S):
            d = re.search(r'\sd="([^"]+)"', tag).group(1)
            rule = ' fill-rule="evenodd"' if "evenodd" in tag or name == "copy" else ""
            self.out.append(f'<path d="{" ".join(d.split())}" fill="{fill}"{rule}/>')
        self.end()

    def arrow_down(self, cx, cy, fill=WHITE, w=9):
        """QComboBox::down-arrow (gefuelltes Dreieck)."""
        self.path(f"M{cx - w/2:g} {cy - w/4:g}h{w:g}l{-w/2:g} {w/2:g}z", fill=fill)

    def combo(self, id, x, y, w, h, value, fill=PANEL, stroke=BTN, color=WHITE, r=4, arrow_x=None, size=13, sep=False):
        self.g(id)
        self.rect(x, y, w, h, fill, stroke, r)
        if sep:  # Drop-Down-Feld mit Trenner (QComboBox::drop-down)
            self.line(x + w - 23.5, y + 1, x + w - 23.5, y + h - 1, stroke)
        self.text(x + 8, y + h / 2 + 6, value, color, size)
        self.arrow_down(arrow_x if arrow_x else x + w - 13, y + h / 2, WHITE if color == WHITE else WHITE)
        self.end()

    def button(self, id, x, y, w, h, label=None, fill=BTN, stroke=None, r=4, color=WHITE, size=13, icon=None,
               isize=16):
        self.g(id)
        self.rect(x, y, w, h, fill, stroke, r)
        if label:
            self.text(x + w / 2, y + h / 2 + 4.5, label, color, size, anchor="middle")
        if icon:
            self.hpp_icon(icon, x + w / 2, y + h / 2, isize)
        self.end()

    def checkbox(self, x, y, size=13, checked=False, stroke="#8e939f", fill="none"):
        self.rect(x, y, size, size, fill, stroke, 2)
        if checked:
            self.path(f"M{x+3} {y+size/2}l{size/4} {size/4} {size/2-1} {-size/2+1}", stroke=WHITE, sw=1.6)

    def render(self):
        head = (f'<?xml version="1.0" encoding="UTF-8"?>\n<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" '
                f'height="{self.h}" viewBox="0 0 {self.w} {self.h}">')
        return "\n".join([head, f'<g id="{escape(self.name)}">', *self.out, "</g>", "</svg>", ""])

    def save(self, fname):
        p = ROOT / "figma-copy" / fname
        p.write_text(self.render(), encoding="utf-8", newline="\n")
        return p
