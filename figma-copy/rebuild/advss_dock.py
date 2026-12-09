"""advss-dock.svg — Advanced-Scene-Switcher-Dock, 1:1 nach advss-dock-obs.png (200x174)."""
from kit import *

s = Svg(200, 174, "Advanced Scene Switcher Dock", bg=PANEL, bg_id="dock-bg")

s.g("dock-chrome")  # inaktiver QDockWidget-Titel (abgeschnitten mit Ellipse wie Qt)
s.rect(0, 0, 200, 30, "#202020")
s.text(9, 18, "Erweiterter Automatischer Szenen…", "#797979", 12)
s.end()

s.g("status-label")
s.text(100, 63, "Erweiterter Automatischer", WHITE, 13, anchor="middle")
s.text(100, 81, "Szenenwechsler ist:", WHITE, 13, anchor="middle")
s.g("status-aktiv")  # QLabel mit weissem Rahmen (ADVSS-Statusanzeige)
s.rect(10, 100, 180, 22, "none", WHITE, 6, sw=2)
s.text(100, 116, "Aktiv", WHITE, 13, anchor="middle")
s.end()
s.end()

s.button("btn-stop", 10, 130, 146, 32, "Stop", fill=BTN, r=4)

s.g("toolbar")  # QToolButton (flat) mit Werkzeug-Icon, oben Rahmenlinie wie Capture
s.rect(162, 128, 28, 1, BTN)
s.path("M171 151l9.5-9.5", stroke=WHITE, sw=2.4, cap="round")          # Schraubenschluessel-Schaft
s.path("M178.2 139.6a3.6 3.6 0 1 0 4.2 4.2l-2.4 .6-2.4-2.4z", fill=WHITE)  # Maulschluessel-Kopf
s.path("M171.5 140.5l5 5", stroke=WHITE, sw=1.6, cap="round")          # Schraubendreher-Klinge
s.path("M177 146l5 5", stroke=WHITE, sw=3, cap="round")                 # Griff
s.end()

s.rect(0, 172, 200, 2, BASE, id="dock-unterkante")
print(s.save("advss-dock.svg"))
