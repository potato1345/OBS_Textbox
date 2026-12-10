# Geshiped Animationen (Textbox Studio)

Diese Dateien werden mit dem Plugin ins OBS-Plugin-Data-Verzeichnis
(`data/obs-plugins/textbox-studio/animations/`) installiert.

- `sparkle.webp` — sanfte, transparent twinklende Lichtpunkte (loopend).
- `pulse.webp` — atmende Cyan-Ringe, transparent (loopend).

Verwendung: bei einer Karte die CSS-Regel `--anim-file` auf den Dateinamen
(`sparkle.webp` oder `pulse.webp`) oder über die Datei-Auswahl der Regel auf eine
eigene Datei (absoluter Pfad oder URL) setzen; `--show-anim` = 1 blendet sie ein.
Relative Namen werden nur in diesem mitgelieferten Ordner gesucht.
Formate: webp/gif/png/jpg/webm/mp4/mov.
