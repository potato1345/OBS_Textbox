/*
 * textbox-palette.hpp — Alle UI-Farben des Plugins aus der OBS-Palette.
 *
 * Das Plugin hat KEINE eigene Theme-Auswahl/-Verarbeitung mehr: das Design
 * wird ausschliesslich in den OBS-Einstellungen (Erscheinungsbild) gewaehlt.
 * OBS setzt dabei die QApplication-Palette; alle Flaechen-/Rahmen-/Textfarben
 * des Docks und der Dialoge werden hier daraus abgeleitet (Mischungen zwischen
 * Palette-Rollen, keine festcodierten Farbwerte).
 *
 * Rollen-Getter inline; QSS-Builder und Icon-Engine in textbox-palette.cpp.
 * Nur Qt (kein libobs).
 */

#pragma once

#include <QApplication>
#include <QColor>
#include <QIcon>
#include <QPalette>
#include <algorithm>
#include <QString>

namespace tb_palette {

/* Aktuelle OBS-Palette (OBS setzt sie global per QApplication::setPalette). */
inline QPalette current()
{
	return qApp ? QApplication::palette() : QPalette();
}

/* Hell/dunkel aus der Lichtheit der Window-Farbe. */
inline bool is_dark(const QPalette &p = current())
{
	return p.color(QPalette::Window).lightnessF() < 0.5;
}

inline const char *design_name(const QPalette &p = current())
{
	return is_dark(p) ? "dark" : "hell";
}

/* Lineare Mischung a -> b (t = 0..1). */
inline QColor mix(const QColor &a, const QColor &b, qreal t)
{
	const qreal s = 1.0 - t;
	return QColor::fromRgbF(float(a.redF() * s + b.redF() * t), float(a.greenF() * s + b.greenF() * t),
				float(a.blueF() * s + b.blueF() * t), float(a.alphaF() * s + b.alphaF() * t));
}

/* Rolle bg in Richtung Vordergrund fg verschieben. */
inline QColor shade(const QPalette &p, QPalette::ColorRole bg, QPalette::ColorRole fg, qreal t,
		    QPalette::ColorGroup g = QPalette::Active)
{
	return mix(p.color(g, bg), p.color(g, fg), t);
}

/* --- Abgeleitete Rollen (alle relativ zur aktuellen Palette) --- */
/* Figma (Pixel-Boundary-Scan group1.png, Yami): Rahmen-Rolle = Button
 * (Yami: border_color == button_bg == grey4). Karten-, Section-, Feld- und Chip-Rahmen. */
inline QColor group_border(const QPalette &p = current())
{
	return p.color(QPalette::Button);
}
inline QColor handle_idle(const QPalette &p = current())
{
	return shade(p, QPalette::Window, QPalette::WindowText, 0.35);
}
inline QColor item_bg(const QPalette &p = current())
{
	return shade(p, QPalette::Window, QPalette::WindowText, 0.14);
}
inline QColor item_fg(const QPalette &p = current())
{
	return p.color(QPalette::WindowText);
}
/* Figma — Fill-System (Rollen, keine Hex):
 *   widget_bg  = Karten-/Section-Fuellung (Yami: Base, grey6)
 *   border     = group_border (Button, Yami: grey4) — auch Fuellung der Regel-Label-Chips */
inline QColor widget_bg(const QPalette &p = current())
{
	return p.color(QPalette::Base);
}

/* Figma Group 1 — SVG-Grundtruth (figma/group1.svg, svg_shapes.json). Semantische
 * Slots, ausschliesslich aus QPalette-Rollen des aktiven OBS-Themes. Werte in
 * Klammern = Ergebnis in Yami.Original (Window grey7, Base grey6, Button grey4,
 * Light grey2, Disabled-Text white5); Light-/Classic-Varianten folgen automatisch.
 *   card_bg     Karte, Section-Frames, Chips, Combos  = Base            (#272A33)
 *   band_bg     Header-/Toolbar-Band                  = Base<->Button   (#323540)
 *   chip_border Rahmen von Karte/Band/Frame/Chip      = Button          (#3C404D)
 *   pill_bg     Section-Pill (randlos)                = Button          (#3C404D)
 *   inset_field Felder (ID, Regel-Label/-Wert, VORLAGE)= Window         (#1D1F26)
 *   accent      Feldrahmen, Trennlinie, ID-Chip       = Light->Text 7.5% (#5B6273)
 *   inner_frame helle innere Kartenflaeche            = Button->accent 1/3 (#464B59)
 *   placeholder Platzhalter, Drag-Striche             = Disabled Text   (#969696)
 *   hint_text   Hinweistexte in Dialogen              = placeholder     (#969696) */
inline QColor card_bg(const QPalette &p = current())
{
	return p.color(QPalette::Base);
}
inline QColor band_bg(const QPalette &p = current())
{
	return mix(p.color(QPalette::Base), p.color(QPalette::Button), 0.5);
}
inline QColor chip_bg(const QPalette &p = current())
{
	return card_bg(p);
}
inline QColor chip_border(const QPalette &p = current())
{
	return p.color(QPalette::Button);
}
inline QColor pill_bg(const QPalette &p = current())
{
	return p.color(QPalette::Button);
}
inline QColor inset_field(const QPalette &p = current())
{
	return p.color(QPalette::Window);
}
inline QColor accent(const QPalette &p = current())
{
	return shade(p, QPalette::Light, QPalette::ButtonText, 0.075);
}
inline QColor inner_frame(const QPalette &p = current())
{
	return mix(p.color(QPalette::Button), accent(p), 1.0 / 3.0);
}
/* OBS uebernimmt die Disabled-Gruppe des Themes nicht bei jedem Start in die
 * App-Palette (Live-Log OBS 33 Yami: Disabled-Text mal #969696, mal #FFFFFF =
 * Active-Text, je OBS-Start ohne Palette-Wechsel-Event). Ist sie nicht gesetzt,
 * wuerde ein deaktivierter Chip (Rueckgaengig) wie aktiv gemalt. Dann wird der
 * Ton aus stabilen Rollen abgeleitet: Text 70 % Richtung Shadow (Yami: #FFFFFF
 * -> #696969 ergibt genau das Theme-#969696). */
inline QColor placeholder(const QPalette &p = current())
{
	const QColor dis = p.color(QPalette::Disabled, QPalette::Text);
	if (dis != p.color(QPalette::Active, QPalette::Text))
		return dis;
	return mix(p.color(QPalette::Active, QPalette::Text), p.color(QPalette::Active, QPalette::Shadow), 0.7);
}
/* Derselbe Ton wie OBS' eigenes --text_muted (Yami white5 #969696), mit dem OBS
 * Erklärtexte in seinen Dialogen dämpft. */
inline QColor hint_text(const QPalette &p = current())
{
	return placeholder(p);
}
/* Drag-Striche (Regelzeilen + Karten-Suche): immer die Active-Gruppe — die
 * Disabled-/Inactive-Gruppe der App-Palette folgt der Fensteraktivierung
 * (aktiv weiss, inaktiv grau); Regel: immer Normalzustand. */
inline QColor drag_line(const QPalette &p = current())
{
	return p.color(QPalette::Active, QPalette::Text);
}
/* Text einer markierten Listenzeile (Karten-Suche): wie in nativen OBS-Listen. */
inline QColor selection_fg(const QPalette &p = current())
{
	return p.color(QPalette::Active, QPalette::HighlightedText);
}
/* Aussenradius der Header-/Toolbar-Baender: eckig wie die
 * nativen OBS-Dock-Toolbars. */
constexpr int kBandRadius = 0;

inline QColor button_bg(const QPalette &p = current())
{
	return p.color(QPalette::Button);
}
inline QColor button_border(const QPalette &p = current())
{
	return shade(p, QPalette::Button, QPalette::ButtonText, 0.16);
}
inline QColor button_disabled_bg(const QPalette &p = current())
{
	return p.color(QPalette::Disabled, QPalette::Button);
}
inline QColor button_disabled_fg(const QPalette &p = current())
{
	return p.color(QPalette::Disabled, QPalette::ButtonText);
}

inline QColor input_border(const QPalette &p = current())
{
	return shade(p, QPalette::Base, QPalette::Text, 0.30);
}

/* Fehlertext: aus Palette abgeleitet (Link-/Highlight-Ton Richtung Rot ist nicht
 * verfuegbar) — Highlight-Farbe mit maximaler Lesbarkeit auf Window. */
inline QColor error_text(const QPalette &p = current())
{
	QColor h = p.color(QPalette::Highlight).toHsl();
	/* Farbton auf Rot drehen, Saettigung/Lichtheit aus der Palette behalten,
	 * Lichtheit an hell/dunkel anpassen fuer Kontrast. */
	const qreal l = is_dark(p) ? 0.68 : 0.40;
	return QColor::fromHslF(0.97f, float(std::max<qreal>(h.hslSaturationF(), 0.6)), float(l));
}

inline QString css(const QColor &c)
{
	return c.alpha() == 255 ? c.name(QColor::HexRgb) : c.name(QColor::HexArgb);
}

/* Header-/Toolbar-Band (tbTopRow / tbBottomBar): band_bg + chip_border, Aussenradius
 * kBandRadius (Header oben, Toolbar unten gerundet). Wird ZUSAETZLICH als eigenes
 * Widget-Stylesheet der beiden Baender gesetzt: ein eigenes Stylesheet hat in Qt
 * Vorrang vor jedem geerbten (OBS-App-QSS), unabhaengig von der Spezifitaet —
 * sonst gewinnt live die OBS-Widget-Fuellung statt band_bg (SVG #323540). */
QString band_qss(const QPalette &p = current());

/* Popups/Drop-downs/Completer-Listen des Docks (Combo-Listen, QCompleter-Popups):
 * Flaeche card_bg, Rahmen chip_border, Text item_fg. Die Zeilen selbst (Hoehe,
 * Innenabstand, Markierung) stylt das OBS-Theme wie in nativen OBS-Listen; die
 * Scrollbar bleibt die native OBS-Scrollbar.
 * scope = Selektor-Praefix ("QComboBox " im Dock-QSS; leer fuer das eigene
 * Stylesheet eines parentlosen Completer-Popups, das kein Dock-QSS erbt). */
QString popup_qss(const QString &scope = QString(), const QPalette &p = current());

/* Karten-Suche-Sortier-Popup (SearchPopup, Qt::Tool-Fenster): erbt das Dock-QSS
 * live NICHT (Live-Messung: Flaeche/Rahmen kamen aus dem OBS-App-QSS) — bekommt
 * daher dieses eigene Widget-Stylesheet. Flaeche card_bg + Rahmen chip_border,
 * Liste transparent (die Zeilen malt SearchReorderView selbst). */
QString search_popup_qss(const QPalette &p = current());

/* Scoped Dock-QSS, Farben vollstaendig aus der Palette (Regel: Farben nur
 * aus tb_palette). Wird bei jedem Palette-Wechsel neu erzeugt. */
QString dock_qss(int btn_sz, const QPalette &p = current());

/* Icon aus einer mitgelieferten SVG-Glyphe, bei jedem Zeichnen in der
 * aktuellen Palette-Farbe eingefaerbt (TintedIconEngine). */
QIcon tinted_icon(const QString &svg_path);

} // namespace tb_palette
