"""ptz-dock.svg — PTZ-Steuerung-Dock (obs-ptz), 1:1 nach ptz-dock-obs.png (404x354).
Icon-Pfade aus figma-copy/build_ptz.py uebernommen; Geometrie per Spalten-/Zeilen-Scan gemessen."""
from kit import *

s = Svg(404, 354, "PTZ Steuerung Dock")


def arrow(cx, cy, deg):
    s.out.append(f'<path d="M0 -6L6 1H2V6H-2V1H-6Z" fill="{ICON}" transform="translate({cx} {cy}) rotate({deg})"/>')


def home(cx, cy):
    s.out.append(f'<path d="M0 -6L6 0V6H2V1H-2V6H-6V0Z" fill="{ICON}" transform="translate({cx} {cy})"/>')


def zoom(cx, cy, plus):
    s.path(f"M{cx-7.5} {cy-2}a5.5 5.5 0 1 0 11 0a5.5 5.5 0 1 0 -11 0M{cx+2} {cy+2}L{cx+7.5} {cy+7.5}", stroke=ICON)
    s.path(f"M{cx-5} {cy-2}h6" + (f"M{cx-2} {cy-5}v6" if plus else ""), stroke=ICON)


def frame(cx, cy):  # vier Ecken der Fokus-Icons
    s.path(f"M{cx-7.5} {cy-5}v-2.5h2.5M{cx+5} {cy-7.5}h2.5v2.5M{cx+7.5} {cy+5}v2.5h-2.5M{cx-5} {cy+7.5}h-2.5v-2.5",
           stroke=ICON, sw=1, cap="butt", join="miter")


s.g("obs-fenster-oben")
s.rect(0, 0, 404, 3, TEAL)          # OBS-Hauptfenster-Rahmen (Capture: Teal y0-2)
s.rect(0, 3, 404, 27, BASE)
s.end()

s.g("titelleiste")                   # QDockWidget-Titel
s.rect(1, 30, 402, 21, TOOL, "#393e4b", 4)
s.rect(0, 50, 404, 1, BTN)
s.text(10, 44, "PTZ Steuerung", size=12, bold=True)
s.end()

s.rect(0, 51, 404, 303, PANEL, id="dock-hintergrund")
s.g("trenner")                       # QSplitter-Handles
s.rect(237, 51, 5, 303, BASE)
s.rect(0, 287, 237, 5, BASE)
s.end()

s.g("steuerkreuz")
cols, rows = (5, 63, 121), (55, 113, 171)
dirs = (("oben-links", -45), ("oben", 0), ("oben-rechts", 45), ("links", -90), ("home", None),
        ("rechts", 90), ("unten-links", -135), ("unten", 180), ("unten-rechts", 135))
for i, (name, deg) in enumerate(dirs):
    x, y = cols[i % 3], rows[i // 3]
    s.g("btn-" + name)
    s.rect(x, y, 54, 54, BTN, r=4)
    home(x + 27, y + 27) if deg is None else arrow(x + 27, y + 27, deg)
    s.end()
s.g("btn-zoom-plus"); s.rect(179, 55, 54, 83, BTN, r=4); zoom(206, 96, True); s.end()
s.g("btn-zoom-minus"); s.rect(179, 142, 54, 83, BTN, r=4); zoom(206, 183, False); s.end()
s.g("btn-autofokus"); s.rect(5, 229, 54, 54, BTN, r=4); frame(32, 256)
s.text(32, 259.5, "AF", ICON, 9, bold=True, anchor="middle"); s.end()
s.g("btn-fokus-nah"); s.rect(63, 229, 54, 54, BTN, r=4); frame(90, 256)
s.path("M87 253q1.5 -2 3 0q1.5 -2 3 0q0 3 -3 5q-3 -2 -3 -5Z", fill=ICON)
s.path("M87 259q3 3 6 0", stroke=ICON, sw=1.2); s.end()
s.g("btn-fokus-fern"); s.rect(121, 229, 54, 54, BTN, r=4); frame(148, 256)
s.path("M141 260l5.5-7 3 4 2-2.5 4.5 5.5Z", fill=ICON); s.path("M152 251h2v2h-2z", fill=ICON); s.end()
s.g("btn-manuell"); s.rect(179, 229, 54, 54, BTN, r=4)
s.path("M202 254a4 4 0 1 1 6 0", stroke="#9a9ca3", sw=1.5)
s.path("M204 252q1.5-1.5 3 0v6l4 1q1.5 .5 1.5 2v3h-8l-4.5-5q1-2 4 0Z", fill=WHITE); s.end()
s.end()

s.g("kameraliste")                   # QListWidget, Auswahl im OBS-Stil
s.rect(5, 295, 228, 22, SEL, "#476bd7", 4, id="auswahl")
s.text(8, 310, "kamera")
s.end()

s.g("presetliste")
for i, name in enumerate(("STANDERT", "Preset 2", "Hinten +", "Haustür", "Hoftor mit Strasse", 'Trennbands"age',
                          "Tauchbecken", "Einfahrt TOR TOP", "Abbundhalle TOP", 'Kapps"age Hof mitte',
                          "Treppe Podest", "Haustür+-tor", "Preset 13", "Preset 14", "Preset 15")):
    s.text(250, 69 + 20 * i, name)
s.rect(389, 55, 1, 298, BTN, id="listenrand")
s.rect(392, 57, 6, 255, BTN, r=3, id="scrollgriff")
s.end()

print(s.save("ptz-dock.svg"))
