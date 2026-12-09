"""Erzeugt ptz-dock.svg/.html: Nachbau des PTZ-Steuerung-Docks (OBS, 404x354 px, 100 %).
Aufruf: python figma/build_ptz.py"""
from pathlib import Path

ROOT = Path(__file__).resolve().parent
W, H = 404, 354
BG, PANEL_GAP, BTN, TITLE, ICON = "#272A33", "#1D1F26", "#3C404D", "#323540", "#D2D2D2"
out = []

def rect(x, y, w, h, fill, r=0, stroke=None, name=None):
    extra = (f' id="{name}"' if name else "") + (f' stroke="{stroke}"' if stroke else "")
    out.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}"{extra}/>')

def text(x, y, s, size=13, bold=False):
    s = s.replace("&", "&amp;").replace('"', "&quot;")
    out.append(f'<text x="{x}" y="{y}" fill="#FFFFFF" font-family="Open Sans, Segoe UI, sans-serif" '
               f'font-size="{size}" font-weight="{700 if bold else 400}">{s}</text>')

def path(d, fill=ICON, stroke=None, width=1.5, transform=None):
    paint = f'fill="none" stroke="{stroke}" stroke-width="{width}"' if stroke else f'fill="{fill}"'
    t = f' transform="{transform}"' if transform else ""
    out.append(f'<path d="{d}" {paint}{t}/>')

def group(name): out.append(f'<g id="{name}">')
def end(): out.append("</g>")

def arrow(cx, cy, deg):
    path("M0 -6L6 1H2V6H-2V1H-6Z", transform=f"translate({cx} {cy}) rotate({deg})")

def home(cx, cy):
    path("M0 -6L6 0V6H2V1H-2V6H-6V0Z", transform=f"translate({cx} {cy})")

def zoom(cx, cy, plus):
    path(f"M{cx-7.5} {cy-2}a5.5 5.5 0 1 0 11 0a5.5 5.5 0 1 0 -11 0M{cx+2} {cy+2}L{cx+7.5} {cy+7.5}", stroke=ICON)
    path(f"M{cx-5} {cy-2}h6" + (f"M{cx-2} {cy-5}v6" if plus else ""), stroke=ICON)

def frame(cx, cy):  # vier Ecken der Fokus-Icons
    path(f"M{cx-7.5} {cy-5}v-2.5h2.5M{cx+5} {cy-7.5}h2.5v2.5M{cx+7.5} {cy+5}v2.5h-2.5M{cx-5} {cy+7.5}h-2.5v-2.5",
         stroke=ICON, width=1)

def button(name, x, y, h=54):
    group(name); rect(x, y, 54, h, BTN, 4)

rect(0, 0, W, H, BG, 4, name="dock-hintergrund")
group("titelleiste"); rect(0, 0, W, 20, TITLE, 4); rect(0, 19, W, 1, BTN); text(8, 15, "PTZ Steuerung", 12, True); end()

group("trenner"); rect(236, 20, 5, 305, PANEL_GAP); rect(0, 256, 236, 5, PANEL_GAP); end()

group("steuerkreuz")
cols, rows = (4, 62, 120), (24, 82, 140)
dirs = (("oben-links", -45), ("oben", 0), ("oben-rechts", 45), ("links", -90), ("home", None),
        ("rechts", 90), ("unten-links", -135), ("unten", 180), ("unten-rechts", 135))
for i, (name, deg) in enumerate(dirs):
    x, y = cols[i % 3], rows[i // 3]
    button("btn-" + name, x, y)
    home(x + 27, y + 27) if deg is None else arrow(x + 27, y + 27, deg)
    end()
button("btn-zoom-plus", 178, 24, 83); zoom(205, 65, True); end()
button("btn-zoom-minus", 178, 111, 83); zoom(205, 152, False); end()
button("btn-autofokus", 4, 198); frame(31, 225); text_x = 31
out.append(f'<text x="{text_x}" y="228.5" fill="{ICON}" font-family="Open Sans, Segoe UI, sans-serif" font-size="9" font-weight="800" text-anchor="middle">AF</text>')
end()
button("btn-fokus-nah", 62, 198); frame(89, 225)
path("M86 222q1.500 -2 3 0q1.500 -2 3 0q0 3 -3 5q-3 -2 -3 -5Z")
path("M86 228q3 3 6 0", stroke=ICON, width=1.2); end()
button("btn-fokus-fern", 120, 198); frame(147, 225); path("M140 229l5.5-7 3 4 2-2.500 4.5 5.500Z"); path("M151 220h2v2h-2z"); end()
button("btn-manuell", 178, 198)
path("M201 223a4 4 0 1 1 6 0", stroke="#9A9CA3", width=1.5)
path("M203 221q1.500-1.500 3 0v6l4 1q1.500 .5 1.500 2v3h-8l-4.500-5q1-2 4 0Z", fill="#FFFFFF"); end()
end()

group("kameraliste")
rect(3.5, 264.5, 229, 21, "#284CB8", 4, stroke="#476BD7", name="auswahl")
text(6, 280, "kamera")
end()

group("presetliste")
for i, name in enumerate(("STANDERT", "Preset 2", "Hinten +", "Haustür", "Hoftor mit Strasse", 'Trennbands"age',
                          "Tauchbecken", "Einfahrt TOR TOP", "Abbundhalle TOP", 'Kapps"age Hof mitte',
                          "Treppe Podest", "Haustür+-tor", "Preset 13", "Preset 14", "Preset 15")):
    text(248, 38 + 20 * i, name)
rect(388, 24, 1, 298, BTN, name="listenrand")
rect(391, 26, 6, 255, BTN, 2, name="scrollgriff")
end()

group("werkzeugleiste")
rect(0, 325, W, 1, BTN)
group("btn-einstellungen")
path("M10 340a4 4 0 1 0 8 0a4 4 0 1 0 -8 0", stroke="#FFFFFF", width=2.5)
path("M14 334v2M14 344v2M8.800 337l1.700 1M17.500 342l1.700 1M8.800 343l1.700-1M17.500 338l1.700-1", stroke="#FFFFFF", width=2.2)
end()
group("btn-neu"); path("M34 340h12M40 334v12", stroke="#FFFFFF", width=1.8); end()
group("btn-hoch"); rect(55, 329, 22, 22, PANEL_GAP, 4); path("M61 343l5-5 5 5", stroke="#E6E6E6", width=2); end()
group("btn-runter"); rect(81, 329, 22, 22, PANEL_GAP, 4); path("M87 338l5 5 5-5", stroke="#E6E6E6", width=2); end()
end()
rect(0.5, 0.5, W - 1, H - 1, "none", 4, stroke=BTN, name="dock-rahmen")

svg = "\n".join([f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">',
                 '<g id="PTZ Steuerung Dock">', *out, "</g>", "</svg>"])
(ROOT / "ptz-dock.svg").write_text(svg, encoding="utf-8")
(ROOT / "ptz-dock.html").write_text(
    '<!DOCTYPE html>\n<html lang="de"><meta charset="utf-8"><title>PTZ Steuerung Dock</title>\n'
    '<body style="margin:0;padding:24px;background:#1D1F26;color:#fff;font:13px \'Open Sans\',\'Segoe UI\',sans-serif;display:flex;gap:32px;align-items:flex-start">\n'
    f'<figure style="margin:0"><figcaption>Nachbau (SVG)</figcaption>{svg}</figure>\n'
    '<figure style="margin:0"><figcaption>Original (OBS)</figcaption><img src="ptz-dock-obs.png" alt="PTZ-Steuerung in OBS"></figure>\n'
    '</body></html>\n', encoding="utf-8")
