"""Phase B: macht alle figma-copy/*.svg Figma-importfest (PROMPT §6): nur rect/path/circle/text/g + Basis-Attribute.
<line> -> <path>, <title>/data-fmt/visibility entfernt. Danach strikter XML- und Element-Check."""
import re, glob, xml.etree.ElementTree as ET
from pathlib import Path

DIR = Path(__file__).resolve().parents[1]
ALLOWED = {"svg", "g", "rect", "path", "circle", "text"}


def line2path(m):
    a = dict(re.findall(r'(\w[\w-]*)="([^"]*)"', m.group(1)))
    keep = " ".join(f'{k}="{v}"' for k, v in a.items() if k not in ("x1", "y1", "x2", "y2"))
    return f'<path d="M{a["x1"]} {a["y1"]}L{a["x2"]} {a["y2"]}" fill="none" {keep}/>'


def run():
    bad = []
    for f in sorted(DIR.glob("*.svg")):
        s = f.read_text(encoding="utf-8")
        s = re.sub(r"<line\b([^>]*)/>", line2path, s)
        s = re.sub(r"\s*<title>.*?</title>", "", s, flags=re.S)
        s = re.sub(r'\s(data-fmt|visibility)="[^"]*"', "", s)
        f.write_text(s, encoding="utf-8", newline="\n")
        tags = {el.tag.split("}")[1] for el in ET.parse(f).iter()}
        if tags - ALLOWED or "url(" in s or "href" in s:
            bad.append((f.name, tags - ALLOWED))
    print("Figma-Check:", bad or "alle SVGs nur svg/g/rect/path/circle/text, keine externen Refs")


if __name__ == "__main__":
    run()
