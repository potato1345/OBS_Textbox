"""localvocal-filterdialog.svg — OBS-Filterdialog mit LocalVocal-Eigenschaften,
1:1 nach localvocal-filterdialog-filled-obs.png (877x765). Video-Preview = Live-Bild -> nur Struktur."""
from kit import *
from advss_common import obs_logo, WIN_FONT

s = Svg(877, 765, "Filter fuer Videoaufnahmegeraet (LocalVocal)", bg="#21242b")

s.g("hintergrund-ausserhalb")  # OBS-Hauptfenster hinter dem Dialog (Capture-Raender)
s.rect(0, 0, 7, 765, "#22252d")
s.rect(869, 0, 8, 765, "#1e2027")
s.rect(0, 757, 877, 8, "#0d0e12")
s.end()

s.g("lv-bg")
s.rect(7, 0, 862, 757, BASE)
s.g("lv-titlebar")  # Windows-Titelleiste (inaktiv)
s.rect(7, 0, 862, 31, "#202020")
s.rect(7, 0, 862, 1, "#38393c", id="fensterrand-oben")
obs_logo(s, 23.5, 16)
s.text(39, 20.5, "Filter für „Videoaufnahmegerät“", "#797979", 12, family=WIN_FONT)
s.path("M849.5 10.5l9 9M858.5 10.5l-9 9", stroke="#797979", sw=1, cap="butt", id="btn-schliessen")
s.end()


def list_toolbar(y):
    s.g("filter-werkzeugleiste")
    for x in (19, 49, 79, 109):
        s.rect(x, y, 26, 28, BTN, r=4)
    s.hpp_icon("plus", 31.5, y + 14, 15)
    s.hpp_icon("trash", 61.5, y + 14, 17)
    s.path(f"M85.5 {y+17}l6-6 6 6", stroke=WHITE, sw=1.8, cap="butt", join="miter")
    s.path(f"M115.5 {y+11}l6 6 6-6", stroke=WHITE, sw=1.8, cap="butt", join="miter")
    s.end()


s.g("lv-list-audio-video")
s.text(19, 55.5, "Audio-/Videofilter", WHITE, 13)
s.rect(19, 66, 255, 285, PANEL, r=4, id="liste")
s.g("eintrag-localvocal (ausgewaehlt)")
s.rect(23, 70, 247, 30, SEL, "#476bd7", 4)
s.path("M31 85q7.5-8 15 0q-7.5 8-15 0z", fill=WHITE)  # Sichtbarkeits-Auge
s.circle(38.5, 85, 2.6, fill=SEL)
s.text(61, 90.5, "LocalVocal Transkription", WHITE, 13)
s.end()
list_toolbar(357)
s.end()
s.rect(19, 395, 255, 1, PANEL, id="trenner")

s.g("lv-list-effect")
s.text(19, 415.5, "Effektfilter", WHITE, 13)
s.rect(19, 427, 255, 282, PANEL, r=4, id="liste")
list_toolbar(716)
s.end()

s.g("preview")  # OBS-Preview (Live-Video)
s.rect(280, 42, 578, 169, "#13141a")
s.rect(419, 42, 300, 169, "#0b0c07", id="video (live, nicht nachgebildet)")
s.end()

s.g("lv-properties")  # OBSPropertiesView (QScrollArea)
s.text(291, 245.5, "Modus", WHITE, 13)


def combo(id, x, y, w, value):
    s.g(id)
    s.rect(x, y, w, 32, BTN, r=4)
    s.rect(x + w - 24, y + 1, 1, 30, PANEL)  # Capture: Drop-Down-Trenner bei x+w-24
    s.text(x + 10, y + 20.5, value, WHITE, 13)
    s.arrow_down(x + w - 11.5, y + 16)
    s.end()


combo("combo-modus", 337, 227, 500, "Einfach")


def group(id, y, h, title, x_title=294):
    s.rect(289, y, 548, h, PANEL, r=4, id=id)
    s.text(x_title, y + 18, title, WHITE, 13, bold=True)


group("gruppe-allgemein", 267, 130, "Allgemein")
s.text(298, 326.5, "Ausgabedestination", WHITE, 13)
combo("combo-ausgabe", 423, 308, 405, "Keine / Keine Ausgabe")
s.text(298, 368.5, "Eingabesprache", WHITE, 13)
combo("combo-sprache", 423, 350, 405, "English")

group("gruppe-whisper", 407, 116, "Whisper Backend Configuration")
s.text(298, 466.5, "GPU device", WHITE, 13)
combo("combo-gpu", 371, 448, 457, "CPU only")
s.checkbox(372.5, 492.5, 13, stroke="#c8ccd4")
s.text(392, 503.5, "Enable Flash Attention", WHITE, 13)
s.circle(537.5, 498.5, 6.3, stroke="#d6d8de", sw=1.3)
s.text(537.5, 502.5, "?", "#d6d8de", 10, bold=True, anchor="middle")

group("gruppe-transkription", 533, 88, "Transkription")
s.text(299, 592.5, "Modell", WHITE, 13)
combo("combo-modell", 345, 574, 483, "Whisper Tiny English (74Mb)")

s.rect(289, 631, 548, 73, PANEL, r=4, id="gruppe-local-translation")
s.checkbox(296.5, 636.5, 13, stroke="#c8ccd4")
s.text(322, 648.5, "Local Translation", WHITE, 13, bold=True)
s.rect(849, 219, 6, 195, BTN, r=3, id="scrollbar")
s.rect(846, 219, 1, 482, PANEL, id="scrollbereich-rahmen")  # Capture: 1px-Linie x846, y219-700
s.end()

s.g("lv-dialog-buttons")
s.button("btn-zuruecksetzen", 280, 712, 114, 32, "Zurücksetzen", fill=BTN)
s.button("btn-schliessen-dialog", 767, 712, 91, 32, "Schließen", fill=BTN)
s.end()
s.g("resize-grip")
for x, y in ((864, 748), (864, 751), (864, 754), (861, 751), (861, 754), (858, 754)):
    s.rect(x - 1, y - 1, 2, 2, "#bfbfbf")
s.end()
s.end()  # fenster

print(s.save("localvocal-filterdialog.svg"))
