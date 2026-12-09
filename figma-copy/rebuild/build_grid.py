"""all-surfaces-grid.svg — alle 15 Surfaces als Grid in einem Frame (inline, keine externen Refs).
Reihe 1: Surfaces mit OBS-Capture, Reihe 2: Textbox-Studio-UIs ohne Capture. Aufruf nach allen Buildern."""
import re
from pathlib import Path
from xml.sax.saxutils import escape

DIR = Path(__file__).resolve().parents[1]
ROWS = [
    ["textbox-dock", "ptz-dock", "advss-dock", "dk-dock", "advss-settings-allgemein", "advss-settings-makro",
     "localvocal-filterdialog"],
    ["tb-settings-menu", "tb-settings-dialog", "tb-quick-profiles-dialog", "tb-import-dialog", "tb-profile-switcher",
     "tb-card-search", "tb-css-sections", "tb-card-id-bar"],
]
GAP, LABEL, PAD = 120, 44, 60


def body(name):
    src = (DIR / f"{name}.svg").read_text(encoding="utf-8")
    src = re.sub(r"<\?xml[^>]*\?>", "", src)
    m = re.search(r'<svg[^>]*\bwidth="(\d+)"[^>]*\bheight="(\d+)"[^>]*>', src)
    w, h = int(m.group(1)), int(m.group(2))
    inner = src[m.end():src.rindex("</svg>")]
    inner = re.sub(r"<title>.*?</title>", "", inner, flags=re.S)
    return w, h, inner.strip()


out, y, total_w = [], PAD, 0
for row in ROWS:
    x, row_h = PAD, 0
    for name in row:
        w, h, inner = body(name)
        out.append(f'<text x="{x}" y="{y + 24}" fill="#98a0b0" font-family="Open Sans, Segoe UI, sans-serif" '
                   f'font-size="20" font-weight="700">{escape(name)} ({w}x{h})</text>')
        out.append(f'<g id="{name}" transform="translate({x},{y + LABEL})">')
        out.append(inner)
        out.append("</g>")
        x += w + GAP
        row_h = max(row_h, h)
    total_w = max(total_w, x - GAP + PAD)
    y += LABEL + row_h + GAP
H = y - GAP + PAD
svg = (f'<?xml version="1.0" encoding="UTF-8"?>\n<svg xmlns="http://www.w3.org/2000/svg" width="{total_w}" height="{H}" '
       f'viewBox="0 0 {total_w} {H}">\n<rect x="0" y="0" width="{total_w}" height="{H}" fill="#101218"/>\n'
       + "\n".join(out) + "\n</svg>\n")
(DIR / "all-surfaces-grid.svg").write_text(svg, encoding="utf-8", newline="\n")
print("all-surfaces-grid.svg", total_w, "x", H)
