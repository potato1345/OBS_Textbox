"""Erzeugt die Figma-/HTML-Referenzen des Textbox-Studio-Docks (v1.2.69).
Koordinaten = Pixel im OBS-Screenshot (Dock-Ursprung 894/418). Aufruf: python figma/build.py"""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent
HPP = (ROOT.parent / "plugin/src/textbox-theme-icons.hpp").read_text(encoding="utf-8")
OX, OY, W, H = 894, 418, 404, 558
WHITE, LINE, FIELD, BTN, BTNBD, CARD = "#FFFFFF", "#5B6273", "#1D1F26", "#272A33", "#3C404D", "#464B59"
out = []

def rect(x, y, w, h, fill, stroke=None, r=4, name=None):
    n = f' id="{name}"' if name else ""
    if stroke:  # 1px-Rahmen auf halben Pixeln wie im Qt-Paint
        out.append(f'<rect{n} x="{x-OX+.5}" y="{y-OY+.5}" width="{w-1}" height="{h-1}" rx="{r}" fill="{fill}" stroke="{stroke}"/>')
    else:
        out.append(f'<rect{n} x="{x-OX}" y="{y-OY}" width="{w}" height="{h}" rx="{r}" fill="{fill}"/>')

def text(x, y, s, fill=WHITE, size=13, bold=False, anchor="start"):
    s = s.replace("&", "&amp;").replace("<", "&lt;")
    out.append(f'<text x="{x-OX}" y="{y-OY}" fill="{fill}" font-family="Open Sans, Segoe UI, sans-serif" font-size="{size}" '
               f'font-weight="{700 if bold else 400}" text-anchor="{anchor}">{s}</text>')

def group(name): out.append(f'<g id="{name}">')
def end(): out.append("</g>")

def icon(name, cx, cy, size=16, fill=WHITE):
    svg = re.search(r'\{"' + name + r'\.svg", R"SVGICON\((.*?)\)SVGICON"', HPP, re.S).group(1)
    vx, vy, vw, _ = map(float, re.search(r'viewBox="([^"]+)"', svg).group(1).split())
    k = size / vw
    out.append(f'<g id="icon-{name}" transform="translate({cx-OX-size/2} {cy-OY-size/2}) scale({k}) translate({-vx} {-vy})">')
    for tag in re.findall(r"<path\b[^>]*?/>", svg, re.S):
        d = re.search(r'\sd="([^"]+)"', tag).group(1)
        rule = ' fill-rule="evenodd"' if "evenodd" in tag or name == "copy" else ""
        out.append(f'<path d="{" ".join(d.split())}" fill="{fill}"{rule}/>')
    end()

def button(name, x, y, ic=None, w=30, h=30, isize=16):
    group(name); rect(x, y, w, h, BTN, BTNBD)
    if ic: icon(ic, x + w / 2, y + h / 2, isize)
    end()

def triangle(x, y):  # Dropdown-Pfeil
    out.append(f'<path d="M{x-OX-4.5} {y-OY-2}h9l-4.5 5z" fill="{WHITE}"/>')

def grip(y):
    group("griff")
    for dy in (-4, 3): rect(1234, y + dy, 22, 2, "#969696", r=0)
    end()

def field(name, x, y, w, value, fill=FIELD, bd=LINE, color=WHITE, h=30):
    group(name); rect(x, y, w, h, fill, bd); text(x + 4, y + h / 2 + 4.5, value, color); end()

def toggle(y, label, w, opened):
    group("toggle " + label); rect(919, y, w, 30, BTNBD)
    tx, ty = 928 - OX, y + 15 - OY
    pts = f"M{tx} {ty-3}h9l-4.5 6z" if opened else f"M{tx-2} {ty-4}l5 4-5 4z"
    out.append(f'<path d="{pts}" fill="{WHITE}"/>')
    text(942 if opened else 936, y + 19.5, label); end()

# ---- Dock ----
rect(894, 418, 404, 558, BTN, BTNBD, name="dock-hintergrund")
group("titelleiste"); rect(895, 419, 402, 19, "#323540", r=3); text(902, 432, "Textbox Studio", size=12, bold=True); end()

group("kopfzeile")
group("dropdown-schnellprofil"); rect(904, 446, 151, 30, BTN, BTNBD); text(914, 468, "(keines)"); triangle(1043, 461); end()
button("btn-profil-loeschen", 1067, 446, "trash")
group("dropdown-kartensuche"); rect(1109, 446, 151, 30, BTN, BTNBD); text(1119, 468, "Karte suchen...", "#969696"); triangle(1248, 461); end()
end()

group("karte")
rect(904, 484, 371, 418, CARD, name="karte-flaeche")
group("id-zeile")
text(918, 511, "ID")
field("feld-id", 939, 496, 208, "w", h=30)
button("btn-einklappen", 1155, 496, "chevron_down")
button("btn-kopieren", 1193, 496, "copy")
button("btn-loeschen", 1231, 496, "trash")
end()

group("box-spezifische-css-regeln")
rect(912, 530, 355, 154, BTN, BTNBD)
rect(999, 531, 1, 152, LINE, r=0, name="handlebar-linie-durchgehend")
toggle(535, "SPEZIFISCHE CSS-REGELN", 184, True)
button("btn-regel-plus", 1192, 535, "plus", isize=18)
button("btn-regel-loeschen", 1230, 535, "trash", isize=18)
for i, (val, y) in enumerate((("107", 573), ("1-2", 611), ("t7", 649)), 1):
    group(f"zeile-{i}")
    field("name", 919, y, 70, f"--zeile-{i}")
    field("wert", 1010, y, 212, val)
    grip(y + 15)
    end()
end()

group("box-profil")
rect(912, 693, 355, 55, BTN, BTNBD)
text(917, 710, "PROFIL", bold=True)
group("dropdown-profil"); rect(915, 712, 231, 30, BTN, BTNBD); text(920, 732, "Standert"); triangle(1134, 727); end()
button("btn-profil-neu", 1154, 712, "plus", isize=18)
button("btn-profil-umbenennen", 1192, 712, "rename", isize=18)
button("btn-profil-entfernen", 1230, 712, "trash", isize=18)
end()

group("box-generelle-css-regeln")
rect(912, 755, 355, 40, BTN, BTNBD)
toggle(760, "GENERELLE CSS-REGELN", 171, False)
button("btn-css-plus", 1192, 760, "plus", isize=18)
button("btn-css-loeschen", 1230, 760, "trash", isize=18)
end()

group("box-vorlage")
rect(912, 804, 355, 49, BTN, BTNBD)
text(917, 819, "VORLAGE", bold=True)
field("feld-vorlage", 916, 818, 308, "index.html (leer = classic) oder Pfad zur Vorlage", color="#969696")
button("btn-vorlage-import", 1232, 817, "download", isize=18)
end()

for name, x, w, label in (("btn-zu-szene", 912, 174, "Zu Szene"), ("btn-leeren", 1094, 173, "Leeren")):
    group(name); rect(x, 866, w, 32, BTN, BTNBD); text(x + w / 2, 887, label, anchor="middle"); end()
end()

group("scrollbar"); rect(1285, 478, 8, 452, FIELD, r=0); rect(1288, 480, 4, 34, BTNBD, r=2); end()

group("bottom-bar")
rect(895, 930, 402, 45, BTN, r=0)
button("btn-karte-neu", 900, 937, "plus", isize=18)
group("btn-rueckgaengig"); rect(938, 937, 82, 30, "#323540", "#323540"); text(941, 957, "\u21b6 Rückgängig", "#969696", size=12); end()
button("btn-import", 1211, 937, "download")
button("btn-einstellungen", 1249, 937, "cogs", isize=18)
end()

head = f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">'
svg = "\n".join([head, '<g id="Textbox Studio Dock v1.2.69">', *out, "</g>", "</svg>"])
(ROOT / "textbox-dock.svg").write_text(svg, encoding="utf-8")
(ROOT / "textbox-dock.html").write_text(
    '<!DOCTYPE html>\n<html lang="de"><meta charset="utf-8"><title>Textbox Studio Dock v1.2.69</title>\n'
    '<body style="margin:0;padding:24px;background:#1D1F26;color:#fff;font:13px \'Open Sans\',\'Segoe UI\',sans-serif;display:flex;gap:32px;align-items:flex-start">\n'
    f'<figure style="margin:0"><figcaption>Nachbau (SVG)</figcaption>{svg}</figure>\n'
    '<figure style="margin:0"><figcaption>Original (OBS)</figcaption><img src="textbox-dock-obs.png" width="404" height="558" alt="Textbox-Dock in OBS"></figure>\n'
    '<figure style="margin:0"><figcaption>PTZ-Dock, natives OBS-Vergleichsbild</figcaption><img src="ptz-dock-obs.png" alt="PTZ-Steuerung in OBS"></figure>\n'
    '</body></html>\n', encoding="utf-8")
