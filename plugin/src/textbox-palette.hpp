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
		       "QComboBox QAbstractItemView { background-color: %1; color: %2; border: 1px solid %3;"
		       " selection-background-color: %4; selection-color: %5; }"
		       "QListWidget#tbCardList::item, QListWidget#tbCardList::item:hover,"
		       " QListWidget#tbCardList::item:selected, QListWidget#tbCardList::item:pressed"
		       " { background-color: %4; color: %5; border: none; }"
		       "QListWidget#tbProfileList::item, QListWidget#tbProfileList::item:hover,"
		       " QListWidget#tbProfileList::item:selected, QListWidget#tbProfileList::item:pressed"
		       " { background-color: %4; color: %5; }"
		       "QComboBox QAbstractItemView::item, QComboBox QAbstractItemView::item:hover,"
		       " QComboBox QAbstractItemView::item:selected, QComboBox QAbstractItemView::item:pressed"
		       " { background-color: %4; color: %5; }")
		       .arg(base, text, in_bd, it_bg, it_fg) +
	       QStringLiteral(
		       "#tbSearchPopup { background-color: %1; border: 1px solid %2; }"
		       "#tbSearchPopup QListView { background-color: transparent; color: %3; border: none;"
		       " selection-background-color: %4; selection-color: %3; }"
		       "#tbSearchPopup QListView::item, #tbSearchPopup QListView::item:hover,"
		       " #tbSearchPopup QListView::item:selected, #tbSearchPopup QListView::item:pressed"
		       " { background-color: %4; color: %3; border: none; }"
		       "QScrollBar:vertical { background-color: %1; width: 12px; margin: 0px; }"
		       "QScrollBar::handle:vertical, QScrollBar::handle:vertical:hover,"
		       " QScrollBar::handle:vertical:pressed { background-color: %5; border-radius: 4px; min-height: 30px; }"
		       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
		       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
		       .arg(base, in_bd, it_fg, it_bg, scr_h) +
	       /* Figma Group 1: Panel-Rahmen (Radius 8, 1px, dezente group_border),
		* Header-Container ohne eigenen Rahmen (Runde 4: zwei getrennte inset-
		* Bars darin, siehe tbInsetBar) und
		* Karten-Radius 8 — Farben aus der Palette. */
	       QStringLiteral(
		       "QFrame#tbPanel { background-color: %1; border: 1px solid %2; border-radius: 8px; }"
		       "QFrame#tbPanel > QScrollArea, QFrame#tbPanel > QScrollArea > QWidget#qt_scrollarea_viewport"
		       " { background: transparent; border: none; }"
		       "QFrame#tbHeaderBar { background: transparent; border: none; }"
		       "QListWidget#tbCardList::item, QListWidget#tbCardList::item:hover,"
		       " QListWidget#tbCardList::item:selected, QListWidget#tbCardList::item:pressed"
		       " { background-color: %3; border: 1px solid %2; border-radius: 8px; }"
		       /* Figma Runde 7: Header-/Footer-Band = section_bg (heller als Karte), kein Rahmen. */
		       "QWidget#tbTopRow { background-color: %4; border: none; }"
		       "QWidget#tbBottomBar { background-color: %4; border: none;"
		       " border-bottom-left-radius: 7px; border-bottom-right-radius: 7px; }")
		       .arg(css(p.color(QPalette::Window)), css(group_border(p)), css(widget_bg(p)), css(section_bg(p))) +
	       /* Figma Group 1 Runde 3 (Panel-Rahmen seit Runde 4 wieder dezent,
		* group_border — siehe Block oben). Runde 5: ID-Zeile ohne eigene Bar,
		* „ID" als gerahmter Chip; tbFlat nur noch fuer die Meldungs-Schliessen-
		* Glyphe (Icon-Buttons sind tbChip). Keine Hover-/Pressed-Farbe (Johanns Regel). */
	       QStringLiteral(
		       "QFrame#tbIdBar { background: transparent; border: none; }"
		       "QLabel#tbIdPrefix { background-color: %5; color: %3; border: 1px solid %6; border-radius: 6px;"
		       " padding: 0px 6px; }"
		       "*[tbInset=\"true\"] QLineEdit, *[tbInset=\"true\"] QLineEdit:hover,"
		       " *[tbInset=\"true\"] QLineEdit:focus, *[tbInset=\"true\"] QComboBox,"
		       " *[tbInset=\"true\"] QComboBox:hover, *[tbInset=\"true\"] QComboBox:focus,"
		       " *[tbInset=\"true\"] QComboBox:on { border: 1px solid %4; border-radius: 4px; }"
		       "QPushButton[tbFlat=\"true\"], QPushButton[tbFlat=\"true\"]:hover,"
		       " QPushButton[tbFlat=\"true\"]:pressed, QPushButton[tbFlat=\"true\"]:focus,"
		       " QToolButton[tbFlat=\"true\"], QToolButton[tbFlat=\"true\"]:hover,"
		       " QToolButton[tbFlat=\"true\"]:pressed, QToolButton[tbFlat=\"true\"]:focus"
		       " { border: none; background: transparent; }")
		       .arg(css(inset_bg(p)), it_bg, it_fg, css(group_border(p)), css(widget_bg(p)), css(border_strong(p))) +
	       /* Figma Runde 4: getrennte inset-Bars/Chips (Border group_border,
		* Fuellung inset_bg, Radius 6). tbInsetBar = gerahmte Leiste (Header-
		* Profil/Suche); tbInBar = Feld INNERHALB einer Leiste (randlos, die
		* Leiste ist der Rahmen); tbChip = gerahmter Label-/Aktions-Chip. */
	       QStringLiteral(
		       "QFrame[tbInsetBar=\"true\"] { background-color: %1; border: 1px solid %2; border-radius: 6px; }"
		       "QComboBox[tbInBar=\"true\"], QComboBox[tbInBar=\"true\"]:hover,"
		       " QComboBox[tbInBar=\"true\"]:focus, QComboBox[tbInBar=\"true\"]:on,"
		       " QLineEdit[tbInBar=\"true\"], QLineEdit[tbInBar=\"true\"]:hover,"
		       " QLineEdit[tbInBar=\"true\"]:focus"
		       " { background: transparent; border: none; }"
		       "QLineEdit[tbChip=\"true\"], QLineEdit[tbChip=\"true\"]:hover,"
		       " QLineEdit[tbChip=\"true\"]:focus, QPushButton[tbChip=\"true\"],"
		       " QPushButton[tbChip=\"true\"]:hover, QPushButton[tbChip=\"true\"]:pressed,"
		       " QPushButton[tbChip=\"true\"]:focus"
		       " { background: transparent; color: %3; border: 1px solid %2; border-radius: 6px;"
		       " padding: 0px 6px; }"
		       "QPushButton[tbChip=\"true\"]:disabled { color: %4; }"
		       /* Figma Runde 7: Regel-Label-Chip (--zeile-N) = border-Rolle als Fuellung, randlos. */
		       "QLineEdit[tbRuleChip=\"true\"], QLineEdit[tbRuleChip=\"true\"]:hover,"
		       " QLineEdit[tbRuleChip=\"true\"]:focus"
		       " { background-color: %2; color: %3; border: none; border-radius: 6px; padding: 0px 6px; }"
		       /* Figma Runde 7: „Zu Szene"/„Leeren" = Kartenfuellung + Rahmen. */
		       "QPushButton#tbBtnGreen, QPushButton#tbBtnGreen:hover, QPushButton#tbBtnGreen:pressed,"
		       " QPushButton#tbBtnGreen:focus, QPushButton#tbBtnRed, QPushButton#tbBtnRed:hover,"
		       " QPushButton#tbBtnRed:pressed, QPushButton#tbBtnRed:focus"
		       " { background-color: %5; color: %3; border: 1px solid %2; }"
		       "QToolButton#tbFieldLabel, QToolButton#tbFieldLabel:hover, QToolButton#tbFieldLabel:pressed"
		       " { background: transparent; border: none; }"
		       /* Figma Runde 5: tbFieldBar = eigenstaendige inset-Feld-Bar (ID-Feld,
			* Profil-Combo, Regel-Wert) — Rahmen+Fuellung wie die Chips, Radius 6.
			* Footer ohne gemeinsame Bar: Chips liegen direkt auf dem Panel-Grund. */
		       "QLineEdit[tbFieldBar=\"true\"], QLineEdit[tbFieldBar=\"true\"]:hover,"
		       " QLineEdit[tbFieldBar=\"true\"]:focus"
		       " { background-color: %1; color: %3; border: 1px solid %2; border-radius: 6px; padding: 0px 6px; }"
		       "QComboBox[tbFieldBar=\"true\"], QComboBox[tbFieldBar=\"true\"]:hover,"
		       " QComboBox[tbFieldBar=\"true\"]:focus, QComboBox[tbFieldBar=\"true\"]:on"
		       " { background-color: %1; color: %3; border: 1px solid %2; border-radius: 6px; padding: 0px 6px; }"
		       "")
		       .arg(css(inset_bg(p)), css(group_border(p)), it_fg, css(button_disabled_fg(p)), css(widget_bg(p)));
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
