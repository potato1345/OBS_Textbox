/*
 * textbox-palette.hpp — Alle UI-Farben des Plugins aus der OBS-Palette.
 *
 * Das Plugin hat KEINE eigene Theme-Auswahl/-Verarbeitung mehr: das Design
 * wird ausschliesslich in den OBS-Einstellungen (Erscheinungsbild) gewaehlt.
 * OBS setzt dabei die QApplication-Palette; alle Flaechen-/Rahmen-/Textfarben
 * des Docks und der Dialoge werden hier daraus abgeleitet (Mischungen zwischen
 * Palette-Rollen, keine festcodierten Farbwerte).
 *
 * Header-only, nur Qt (kein libobs).
 */

#pragma once

#include <QApplication>
#include <QColor>
#include <QIcon>
#include <QIconEngine>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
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
/* Figma Runde 7 (Pixel-Boundary-Scan group1.png, Yami): Rahmen-Rolle = Button
 * (Yami: border_color == button_bg == grey4). Karten-, Section-, Feld- und Chip-Rahmen. */
inline QColor group_border(const QPalette &p = current()) { return p.color(QPalette::Button); }
inline QColor handle_idle(const QPalette &p = current()) { return shade(p, QPalette::Window, QPalette::WindowText, 0.35); }
inline QColor handle_hover(const QPalette &p = current()) { return shade(p, QPalette::Window, QPalette::WindowText, 0.55); }
inline QColor handle_pressed(const QPalette &p = current()) { return shade(p, QPalette::Window, QPalette::WindowText, 0.80); }
inline QColor item_bg(const QPalette &p = current()) { return shade(p, QPalette::Window, QPalette::WindowText, 0.14); }
inline QColor item_fg(const QPalette &p = current()) { return p.color(QPalette::WindowText); }
inline QColor item_active(const QPalette &p = current()) { return shade(p, QPalette::Window, QPalette::WindowText, 0.26); }
/* Figma Group 1/Runde 7: inset-Felder (ID-Feld, Regel-Werte, Profil/Suche, VORLAGE-Bar)
 * — dunkler als die Kartenfuellung (widget_bg). */
inline QColor inset_bg(const QPalette &p = current()) { return p.color(QPalette::Window); }
/* Figma Runde 7 — Fill-System (Rollen, keine Hex):
 *   widget_bg  = Karten-/Section-Fuellung (Yami: Base, grey6)
 *   section_bg = Header-/Footer-Band, heller als die Karte (Base -> Button, Yami: grey5)
 *   inset_bg   = Felder, DUNKLER als die Karte (Window, Yami: grey7)
 *   border     = group_border (Button, Yami: grey4) — auch Fuellung der Regel-Label-Chips
 *   border_strong = etwas hellerer Rahmen fuer den „ID"-Chip (Yami: ~grey3) */
inline QColor widget_bg(const QPalette &p = current()) { return p.color(QPalette::Base); }
inline QColor section_bg(const QPalette &p = current()) { return mix(p.color(QPalette::Base), p.color(QPalette::Button), 0.5); }
inline QColor border_strong(const QPalette &p = current()) { return shade(p, QPalette::Button, QPalette::ButtonText, 0.06); }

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
 *   placeholder Platzhalter, Drag-Striche             = Disabled Text   (#969696) */
inline QColor card_bg(const QPalette &p = current()) { return p.color(QPalette::Base); }
inline QColor band_bg(const QPalette &p = current()) { return mix(p.color(QPalette::Base), p.color(QPalette::Button), 0.5); }
inline QColor chip_bg(const QPalette &p = current()) { return card_bg(p); }
inline QColor chip_border(const QPalette &p = current()) { return p.color(QPalette::Button); }
inline QColor pill_bg(const QPalette &p = current()) { return p.color(QPalette::Button); }
inline QColor inset_field(const QPalette &p = current()) { return p.color(QPalette::Window); }
inline QColor accent(const QPalette &p = current()) { return shade(p, QPalette::Light, QPalette::ButtonText, 0.075); }
inline QColor inner_frame(const QPalette &p = current()) { return mix(p.color(QPalette::Button), accent(p), 1.0 / 3.0); }
inline QColor placeholder(const QPalette &p = current()) { return p.color(QPalette::Disabled, QPalette::Text); }
/* Drag-Striche (Regelzeilen + Karten-Suche): immer die Active-Gruppe — die
 * Disabled-/Inactive-Gruppe der App-Palette folgt der Fensteraktivierung
 * (aktiv weiss, inaktiv grau); Johanns Regel: immer Normalzustand. */
inline QColor drag_line(const QPalette &p = current()) { return p.color(QPalette::Active, QPalette::Text); }
/* Runde 10: Aussenradius der Header-/Toolbar-Baender (Figma Group 1: Card-Ecken ~2.5,
 * auf ganze QSS-Pixel gerundet). Header: nur oben gerundet, Toolbar: nur unten. */
constexpr int kBandRadius = 3;

inline QColor button_bg(const QPalette &p = current()) { return p.color(QPalette::Button); }
inline QColor button_hover(const QPalette &p = current()) { return shade(p, QPalette::Button, QPalette::ButtonText, 0.10); }
inline QColor button_pressed(const QPalette &p = current()) { return mix(p.color(QPalette::Button), p.color(QPalette::Shadow), 0.30); }
inline QColor button_border(const QPalette &p = current()) { return shade(p, QPalette::Button, QPalette::ButtonText, 0.16); }
inline QColor button_border_hover(const QPalette &p = current()) { return shade(p, QPalette::Button, QPalette::ButtonText, 0.32); }
inline QColor button_disabled_bg(const QPalette &p = current()) { return p.color(QPalette::Disabled, QPalette::Button); }
inline QColor button_disabled_fg(const QPalette &p = current()) { return p.color(QPalette::Disabled, QPalette::ButtonText); }
inline QColor focus_border(const QPalette &p = current()) { return p.color(QPalette::ButtonText); }

inline QColor input_border(const QPalette &p = current()) { return shade(p, QPalette::Base, QPalette::Text, 0.30); }
inline QColor input_border_focus(const QPalette &p = current()) { return shade(p, QPalette::Base, QPalette::Text, 0.55); }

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
inline QString band_qss(const QPalette &p = current())
{
	return QStringLiteral("QWidget#tbTopRow { background-color: %1; border: 1px solid %2;"
			      " border-top-left-radius: %3px; border-top-right-radius: %3px;"
			      " border-bottom-left-radius: 0px; border-bottom-right-radius: 0px; }"
			      "QWidget#tbBottomBar { background-color: %1; border: 1px solid %2;"
			      " border-top-left-radius: 0px; border-top-right-radius: 0px;"
			      " border-bottom-left-radius: %3px; border-bottom-right-radius: %3px; }")
		.arg(css(band_bg(p)), css(chip_border(p)), QString::number(kBandRadius));
}

/* Popups/Drop-downs/Completer-Listen des Docks (Combo-Listen, QCompleter-Popups;
 * das Karten-Suche-Sortier-Popup malt dieselben Rollen selbst): Flaeche card_bg,
 * Rahmen chip_border, Eintraege als band_bg-Zeilen (Radius 3, wie die Zeilen im
 * Sortier-Popup), Text item_fg. Die Scrollbar bleibt die native OBS-Scrollbar
 * (wie die Dock-Scrollbar, Spur = card_bg der Flaeche). Johanns Regel:
 * hover/pressed/selected = Normalzustand.
 * scope = Selektor-Praefix ("QComboBox " im Dock-QSS; leer fuer das eigene
 * Stylesheet eines parentlosen Completer-Popups, das kein Dock-QSS erbt). */
inline QString popup_qss(const QString &scope = QString(), const QPalette &p = current())
{
	const QString v = scope + QStringLiteral("QAbstractItemView");
	return QStringLiteral("%1 { background-color: %2; color: %3; border: 1px solid %4; outline: 0px;"
			      " selection-background-color: %5; selection-color: %3; }"
			      "%1::item, %1::item:hover, %1::item:selected, %1::item:pressed, %1::item:focus"
			      " { background-color: %5; color: %3; border: none; border-radius: 3px; margin: 1px 2px; }")
		.arg(v, css(card_bg(p)), css(item_fg(p)), css(chip_border(p)), css(band_bg(p)));
}

/* Karten-Suche-Sortier-Popup (SearchPopup, Qt::Tool-Fenster): erbt das Dock-QSS
 * live NICHT (Live-Messung: Flaeche/Rahmen kamen aus dem OBS-App-QSS) — bekommt
 * daher dieses eigene Widget-Stylesheet. Flaeche card_bg + Rahmen chip_border,
 * Liste transparent (die band_bg-Zeilen malt SearchReorderView selbst). */
inline QString search_popup_qss(const QPalette &p = current())
{
	return QStringLiteral("QWidget#tbSearchPopup { background-color: %1; border: 1px solid %2; }"
			      "QWidget#tbSearchPopup QListView"
			      " { background-color: transparent; color: %3; border: none; outline: 0px;"
			      " selection-background-color: transparent; selection-color: %3; }"
			      "QWidget#tbSearchPopup QListView::item, QWidget#tbSearchPopup QListView::item:hover,"
			      " QWidget#tbSearchPopup QListView::item:selected, QWidget#tbSearchPopup QListView::item:pressed"
			      " { background-color: transparent; color: %3; border: none; }")
		.arg(css(card_bg(p)), css(chip_border(p)), css(item_fg(p)));
}

/* Scoped Dock-QSS: identische Geometrie wie bisher, Farben vollstaendig aus der
 * Palette. Wird bei jedem Palette-Wechsel neu erzeugt. */
inline QString dock_qss(int btn_sz, const QPalette &p = current())
{
	/* Johanns Regel: keine Hover-/Click-/Selektions-Farbe. Alle Zustaende
	 * (hover/pressed/focus/selected) sind farblich identisch zum Normalzustand. */
	const QString btn = css(button_bg(p)), btn_fg = css(p.color(QPalette::ButtonText)),
		      btn_bd = css(button_border(p)), dis_bg = css(button_disabled_bg(p)),
		      dis_fg = css(button_disabled_fg(p)), base = css(p.color(QPalette::Base)),
		      text = css(p.color(QPalette::Text)), in_bd = css(input_border(p)),
		      it_bg = css(item_bg(p)), it_fg = css(item_fg(p)), scr_h = css(handle_idle(p));
	return QStringLiteral(
		       "QPushButton { margin: 0px; padding: 0px; min-height: %1px; max-height: %1px;"
		       " background-color: %2; color: %3; border: 1px solid %4; border-radius: 4px; }"
		       "QPushButton:hover, QPushButton:pressed, QPushButton:checked, QPushButton:focus"
		       " { background-color: %2; color: %3; border-color: %4; }"
		       "QPushButton:disabled { background-color: %5; color: %6; border-color: %5; }"
		       "QComboBox { margin: 0px; padding: 0px; background-color: %2; color: %3;"
		       " border: 1px solid %4; border-radius: 4px; }"
		       "QComboBox:hover, QComboBox:focus, QComboBox:on { background-color: %2; border-color: %4; }"
		       "QComboBox::drop-down { border: none; width: 22px; }")
		       .arg(QString::number(btn_sz), btn, btn_fg, btn_bd, dis_bg, dis_fg) +
	       QStringLiteral(
		       "QLineEdit { background-color: %1; color: %2; border: 1px solid %3; border-radius: 4px; }"
		       "QLineEdit:hover, QLineEdit:focus { background-color: %1; border-color: %3; }"
		       "QListWidget { background-color: transparent; border: none; }"
		       "QListWidget QLineEdit { background-color: %1; border: 1px solid %3; }"
		       "QListWidget#tbCardList::item, QListWidget#tbCardList::item:hover,"
		       " QListWidget#tbCardList::item:selected, QListWidget#tbCardList::item:pressed"
		       " { background-color: %4; color: %5; border: none; }"
		       "QListWidget#tbProfileList::item, QListWidget#tbProfileList::item:hover,"
		       " QListWidget#tbProfileList::item:selected, QListWidget#tbProfileList::item:pressed"
		       " { background-color: %4; color: %5; }")
		       .arg(base, text, in_bd, it_bg, it_fg) +
	       /* Combo-Drop-down-Listen (Schnellprofil, Karten-Combos): Dock-Rollen. */
	       popup_qss(QStringLiteral("QComboBox "), p) +
	       QStringLiteral(
		       /* Karten-Suche-Sortier-Popup: eigenes Widget-QSS, siehe search_popup_qss(). */
		       "QScrollBar:vertical { background-color: %1; width: 12px; margin: 0px; }"
		       "QScrollBar::handle:vertical, QScrollBar::handle:vertical:hover,"
		       " QScrollBar::handle:vertical:pressed { background-color: %2; border-radius: 4px; min-height: 30px; }"
		       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
		       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
		       .arg(base, scr_h) +
	       /* Figma Group 1 (SVG-Grundtruth): Karte = card_bg + Rahmen chip_border.
		* Header-/Toolbar-Band = band_bg + Rahmen (eigene Widgets ueber/unter dem
		* Panel, an der Card-Flucht verankert). Runde 10: Header-Band oben, Toolbar-
		* Band unten mit Aussenradius kBandRadius (Figma ~2.5), Innenkanten eckig.
		* Panel dazwischen: Fuellung card_bg + Seitenrahmen chip_border malt
		* CardFramePanel selbst exakt in der Band-Flucht (kein QSS-Rand, sonst
		* stuenden die Panel-Kanten an der Pane-Breite statt an der Card).
		* Karten-Item = helle innere Flaeche (inner_frame, randlos). Runde 13: Item-
		* padding 0 — das Karten-Widget fuellt das Item-Rect exakt (sonst rueckte
		* das Theme-Item-Padding es 4 px ein und quetschte die Karte vertikal). */
	       QStringLiteral(
		       "QFrame#tbPanel { background: transparent; border: none; border-radius: 0px; }"
		       "QFrame#tbPanel > QScrollArea, QFrame#tbPanel > QScrollArea > QWidget#qt_scrollarea_viewport"
		       " { background: transparent; border: none; }"
		       "QFrame#tbHeaderBar { background: transparent; border: none; }"
		       "QListWidget#tbCardList::item, QListWidget#tbCardList::item:hover,"
		       " QListWidget#tbCardList::item:selected, QListWidget#tbCardList::item:pressed"
		       " { background-color: %1; border: none; border-radius: 4px; padding: 0px; margin: 0px; }")
		       .arg(css(inner_frame(p))) +
		       /* Header-/Toolbar-Band: siehe band_qss() (auch als eigenes Widget-QSS gesetzt). */
		       band_qss(p) +
	       /* ID-Zeile: „ID"-Chip = solide accent-Fuellung, direkt (Gap 0) an das
		* ID-Feld (inset_field + accent-Rahmen) angesetzt. tbFlat = randlose Glyphe.
		* Felder in Section-Frames (tbInset) = inset_field + accent-Rahmen.
		* Keine Hover-/Pressed-Farbe (Johanns Regel). */
	       QStringLiteral(
		       "QFrame#tbIdBar { background: transparent; border: none; }"
		       "QLabel#tbIdPrefix { background-color: %1; color: %2; border: 1px solid %1;"
		       " border-top-left-radius: 4px; border-bottom-left-radius: 4px;"
		       " border-top-right-radius: 0px; border-bottom-right-radius: 0px; padding: 0px; }"
		       "*[tbInset=\"true\"] QLineEdit, *[tbInset=\"true\"] QLineEdit:hover,"
		       " *[tbInset=\"true\"] QLineEdit:focus, *[tbInset=\"true\"] QComboBox,"
		       " *[tbInset=\"true\"] QComboBox:hover, *[tbInset=\"true\"] QComboBox:focus,"
		       " *[tbInset=\"true\"] QComboBox:on { background-color: %3; border: 1px solid %1; border-radius: 4px; }"
		       "QPushButton[tbFlat=\"true\"], QPushButton[tbFlat=\"true\"]:hover,"
		       " QPushButton[tbFlat=\"true\"]:pressed, QPushButton[tbFlat=\"true\"]:focus,"
		       " QToolButton[tbFlat=\"true\"], QToolButton[tbFlat=\"true\"]:hover,"
		       " QToolButton[tbFlat=\"true\"]:pressed, QToolButton[tbFlat=\"true\"]:focus"
		       " { border: none; background: transparent; }"
		       /* Section-Pill (▼ SPEZIFISCHE/GENERELLE CSS-REGELN): pill_bg, randlos. */
		       "QToolButton#tbFieldLabel[tbPill=\"true\"], QToolButton#tbFieldLabel[tbPill=\"true\"]:hover,"
		       " QToolButton#tbFieldLabel[tbPill=\"true\"]:pressed"
		       " { background-color: %4; color: %2; border: none; border-radius: 4px;"
		       " padding: 0px 12px 0px 9px; }")
		       .arg(css(accent(p)), it_fg, css(inset_field(p)), css(pill_bg(p))) +
	       /* tbInsetBar = gerahmte Header-Combo-Bar (card_bg + chip_border); tbInBar =
		* Feld INNERHALB einer Bar (randlos, die Bar ist der Rahmen); tbChip =
		* gerahmter Aktions-Chip (card_bg + chip_border). */
	       QStringLiteral(
		       "QFrame[tbInsetBar=\"true\"] { background-color: %1; border: 1px solid %2; border-radius: 4px; }"
		       "QComboBox[tbInBar=\"true\"], QComboBox[tbInBar=\"true\"]:hover,"
		       " QComboBox[tbInBar=\"true\"]:focus, QComboBox[tbInBar=\"true\"]:on,"
		       " QLineEdit[tbInBar=\"true\"], QLineEdit[tbInBar=\"true\"]:hover,"
		       " QLineEdit[tbInBar=\"true\"]:focus"
		       " { background: transparent; border: none; }"
		       /* Runde 9: Header-Combos (Schnellprofil + Karten-Suche) zeigen den
			* nativen OBS-Combo-Pfeil (Theme-Glyph collapse.svg, Variante Dark/Light
			* nach Palette) — explizit, damit kein Override ihn verdeckt. */
		       "QComboBox[tbInBar=\"true\"]::drop-down, QComboBox[tbInBar=\"true\"]::drop-down:editable"
		       " { subcontrol-origin: padding; subcontrol-position: center right; border: none; width: 22px; }"
		       "QComboBox[tbInBar=\"true\"]::down-arrow, QComboBox[tbInBar=\"true\"]::down-arrow:editable,"
		       " QComboBox[tbInBar=\"true\"]::down-arrow:on"
		       " { image: url(theme:%7/collapse.svg); width: 16px; height: 16px; }"
		       "QLineEdit[tbChip=\"true\"], QLineEdit[tbChip=\"true\"]:hover,"
		       " QLineEdit[tbChip=\"true\"]:focus, QPushButton[tbChip=\"true\"],"
		       " QPushButton[tbChip=\"true\"]:hover, QPushButton[tbChip=\"true\"]:pressed,"
		       " QPushButton[tbChip=\"true\"]:focus, QPushButton[tbChip=\"true\"]:disabled"
		       " { background-color: %1; color: %3; border: 1px solid %2; border-radius: 4px;"
		       " padding: 0px 6px; }"
		       "QPushButton[tbChip=\"true\"]:disabled { color: %4; }"
		       /* Runde 11: die generische QPushButton-Regel setzt min-/max-height =
			* btn_sz als INHALTS-Hoehe; mit 1 px Rahmen wuerde ein Text-Chip
			* (Rueckgaengig) 31 statt 29 hoch (SVG y522..551). Chips: Aussenhoehe
			* = btn_sz, also Inhalt btn_sz - 2 (randloser Profil-Papierkorb: 27 =
			* Combo-Hoehe in der Bar). */
		       "QPushButton[tbChip=\"true\"] { min-height: %8px; max-height: %8px; }"
		       "QPushButton[tbChip=\"true\"][tbFlat=\"true\"], QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:hover,"
		       " QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:pressed, QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:focus,"
		       " QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:disabled"
		       " { background: transparent; border: none; }"
		       /* Regel-Label-Chip (--zeile-N) = inset_field + accent-Rahmen (wie Wertfeld). */
		       "QLineEdit[tbRuleChip=\"true\"], QLineEdit[tbRuleChip=\"true\"]:hover,"
		       " QLineEdit[tbRuleChip=\"true\"]:focus"
		       " { background-color: %5; color: %3; border: 1px solid %6; border-radius: 4px; padding: 0px 3px; }"
		       /* „Zu Szene"/„Leeren" = card_bg + chip_border. */
		       "QPushButton#tbBtnGreen, QPushButton#tbBtnGreen:hover, QPushButton#tbBtnGreen:pressed,"
		       " QPushButton#tbBtnGreen:focus, QPushButton#tbBtnRed, QPushButton#tbBtnRed:hover,"
		       " QPushButton#tbBtnRed:pressed, QPushButton#tbBtnRed:focus"
		       " { background-color: %1; color: %3; border: 1px solid %2; border-radius: 4px; }"
		       "QToolButton#tbFieldLabel, QToolButton#tbFieldLabel:hover, QToolButton#tbFieldLabel:pressed"
		       " { background: transparent; border: none; }"
		       /* tbFieldBar = eigenstaendiges Feld (ID-Feld, Regel-Wert, VORLAGE):
			* inset_field + accent-Rahmen, Radius 4. ID-Feld links eckig (Chip davor). */
		       "QLineEdit[tbFieldBar=\"true\"], QLineEdit[tbFieldBar=\"true\"]:hover,"
		       " QLineEdit[tbFieldBar=\"true\"]:focus"
		       " { background-color: %5; color: %3; border: 1px solid %6; border-radius: 4px; padding: 0px 4px; }"
		       "QLineEdit#tbIdValue, QLineEdit#tbIdValue:hover, QLineEdit#tbIdValue:focus"
		       " { border-top-left-radius: 0px; border-bottom-left-radius: 0px; padding: 0px 8px; }")
		       .arg(css(chip_bg(p)), css(chip_border(p)), it_fg, css(placeholder(p)), css(inset_field(p)),
			    css(accent(p)), is_dark(p) ? QStringLiteral("Dark") : QStringLiteral("Light"),
			    QString::number(std::max(0, btn_sz - 2)));
}

/* Icon-Engine: faerbt die mitgelieferten SVG-Glyphen bei JEDEM Zeichnen in der
 * aktuellen Palette-Farbe (ButtonText; Disabled-Gruppe fuer deaktivierte
 * Buttons). Dadurch folgen Icons in Dock und offenen Dialogen einem
 * Theme-Wechsel ohne Neuaufbau. */
class TintedIconEngine : public QIconEngine {
public:
	explicit TintedIconEngine(const QString &path) : path_(path), src_(path) {}

	void paint(QPainter *painter, const QRect &rect, QIcon::Mode mode, QIcon::State state) override
	{
		const qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : 1.0;
		QPixmap pm = scaledPixmap(rect.size(), mode, state, dpr);
		painter->drawPixmap(rect, pm);
	}

	QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
	{
		return scaledPixmap(size, mode, state, 1.0);
	}

	QPixmap scaledPixmap(const QSize &size, QIcon::Mode mode, QIcon::State, qreal scale) override
	{
		const QSize phys = size * scale;
		QPixmap pm = src_.pixmap(phys, 1.0);
		if (pm.isNull())
			return pm;
		const QPalette p = current();
		const QColor fg = p.color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active,
					  QPalette::ButtonText);
		QPainter tp(&pm);
		tp.setCompositionMode(QPainter::CompositionMode_SourceIn);
		tp.fillRect(pm.rect(), fg);
		tp.end();
		pm.setDevicePixelRatio(scale);
		return pm;
	}

	QSize actualSize(const QSize &size, QIcon::Mode, QIcon::State) override { return size; }
	QString key() const override { return QStringLiteral("tb_tinted"); }
	QIconEngine *clone() const override { return new TintedIconEngine(path_); }

private:
	QString path_;
	QIcon src_;
};

inline QIcon tinted_icon(const QString &svg_path)
{
	return QIcon(new TintedIconEngine(svg_path));
}

} // namespace tb_palette
