/*
 * textbox-palette.cpp — QSS builder and icon tinting from the OBS palette
 * (roles see textbox-palette.hpp).
 */

#include "textbox-palette.hpp"

#include <QIconEngine>
#include <QPainter>
#include <QPixmap>

#include <algorithm>

namespace tb_palette {

QString band_qss(const QPalette &p)
{
	return QStringLiteral("QWidget#tbTopRow { background-color: %1; border: 1px solid %2;"
			      " border-top-left-radius: %3px; border-top-right-radius: %3px;"
			      " border-bottom-left-radius: 0px; border-bottom-right-radius: 0px; }"
			      "QWidget#tbBottomBar { background-color: %1; border: 1px solid %2;"
			      " border-top-left-radius: 0px; border-top-right-radius: 0px;"
			      " border-bottom-left-radius: %3px; border-bottom-right-radius: %3px; }")
		.arg(css(band_bg(p)), css(chip_border(p)), QString::number(kBandRadius));
}

QString popup_qss(const QString &scope, const QPalette &p)
{
	// No ::item rules: row height, padding and selection come from the OBS theme, so the
	// lists look like native OBS drop-downs (any theme, any density). Only area, frame
	// and text in the dock roles.
	const QString v = scope + QStringLiteral("QAbstractItemView");
	return QStringLiteral("%1 { background-color: %2; color: %3; border: 1px solid %4; outline: 0px; }")
		.arg(v, css(card_bg(p)), css(item_fg(p)), css(chip_border(p)));
}

QString search_popup_qss(const QPalette &p)
{
	// SearchReorderView paints the rows itself; the style draws the selection with the
	// theme's ::item:selected rule, hence no ::item rule here. padding 0: the list sets
	// the distance to the edge from the native combo popup.
	return QStringLiteral(
		       "QWidget#tbSearchPopup { background-color: %1; border: 1px solid %2; }"
		       "QWidget#tbSearchPopup QListView"
		       " { background-color: transparent; color: %3; border: none; outline: 0px; padding: 0px; }")
		.arg(css(card_bg(p)), css(chip_border(p)), css(item_fg(p)));
}

QString dock_qss(int btn_sz, const QPalette &p)
{
	/* Rule: no hover/click/selection color. All states
	 * (hover/pressed/focus/selected) are identical in color to the normal state. */
	const QString btn = css(button_bg(p)), btn_fg = css(p.color(QPalette::ButtonText)),
		      btn_bd = css(button_border(p)), dis_bg = css(button_disabled_bg(p)),
		      dis_fg = css(button_disabled_fg(p)), base = css(p.color(QPalette::Base)),
		      text = css(p.color(QPalette::Text)), in_bd = css(input_border(p)), it_bg = css(item_bg(p)),
		      it_fg = css(item_fg(p)), scr_h = css(handle_idle(p));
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
	       QStringLiteral("QLineEdit { background-color: %1; color: %2; border: 1px solid %3; border-radius: 4px; }"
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
	       /* Combo drop-down lists (quick profile, card combos): dock roles. */
	       popup_qss(QStringLiteral("QComboBox "), p) +
	       QStringLiteral(
		       /* Card search sort popup: its own widget QSS, see search_popup_qss(). */
		       "QScrollBar:vertical { background-color: %1; width: 12px; margin: 0px; }"
		       "QScrollBar::handle:vertical, QScrollBar::handle:vertical:hover,"
		       " QScrollBar::handle:vertical:pressed { background-color: %2; border-radius: 4px; min-height: 30px; }"
		       "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0px; }"
		       "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: none; }")
		       .arg(base, scr_h) +
	       /* Figma Group 1 (SVG ground truth): card = card_bg + frame chip_border.
	        * Header/toolbar band = band_bg + frame (own widgets above/below the
	        * panel, anchored to the card alignment). Header band at the top, toolbar
	        * band at the bottom with outer radius kBandRadius (Figma ~2.5), inner edges square.
	        * Panel in between: CardFramePanel itself paints the fill card_bg + side frame chip_border
	        * exactly in the band alignment (no QSS border, otherwise
	        * the panel edges would sit at the pane width instead of at the card).
	        * Card item = light inner area (inner_frame, borderless). Item
	        * padding 0 — the card widget fills the item rect exactly (otherwise
	        * the theme item padding indented it by 4 px and squeezed the card vertically). */
	       QStringLiteral(
		       "QFrame#tbPanel { background: transparent; border: none; border-radius: 0px; }"
		       "QFrame#tbPanel > QScrollArea, QFrame#tbPanel > QScrollArea > QWidget#qt_scrollarea_viewport"
		       " { background: transparent; border: none; }"
		       "QFrame#tbHeaderBar { background: transparent; border: none; }"
		       "QListWidget#tbCardList::item, QListWidget#tbCardList::item:hover,"
		       " QListWidget#tbCardList::item:selected, QListWidget#tbCardList::item:pressed"
		       " { background-color: %1; border: none; border-radius: 4px; padding: 0px; margin: 0px; }")
		       .arg(css(inner_frame(p))) +
	       /* Header/toolbar band: see band_qss() (also set as its own widget QSS). */
	       band_qss(p) +
	       /* ID row: "ID" chip = solid accent fill, attached directly (gap 0) to the
	        * ID field (inset_field + accent frame). tbFlat = borderless glyph.
	        * Fields in section frames (tbInset) = inset_field + accent frame.
	        * Rule: no hover/pressed color. */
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
	       /* tbInsetBar = framed header combo bar (card_bg + chip_border); tbInBar =
	        * field INSIDE a bar (borderless, the bar is the frame); tbChip =
	        * framed action chip (card_bg + chip_border). */
	       QStringLiteral(
		       "QFrame[tbInsetBar=\"true\"] { background-color: %1; border: 1px solid %2; border-radius: 4px; }"
		       "QComboBox[tbInBar=\"true\"], QComboBox[tbInBar=\"true\"]:hover,"
		       " QComboBox[tbInBar=\"true\"]:focus, QComboBox[tbInBar=\"true\"]:on,"
		       " QLineEdit[tbInBar=\"true\"], QLineEdit[tbInBar=\"true\"]:hover,"
		       " QLineEdit[tbInBar=\"true\"]:focus"
		       " { background: transparent; border: none; }"
		       /* The header combos (quick profile + card search) show the
		        * native OBS combo arrow (theme glyph collapse.svg, dark/light variant
		        * by palette) — explicitly, so no override hides it. */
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
		       /* The generic QPushButton rule sets min/max-height =
		        * btn_sz as the CONTENT height; with a 1 px frame a text chip
		        * (Undo) would be 31 instead of 29 high (SVG y522..551). Chips: outer height
		        * = btn_sz, so content btn_sz - 2 (borderless profile trash can: 27 =
		        * combo height in the bar). */
		       "QPushButton[tbChip=\"true\"] { min-height: %8px; max-height: %8px; }"
		       "QPushButton[tbChip=\"true\"][tbFlat=\"true\"], QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:hover,"
		       " QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:pressed, QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:focus,"
		       " QPushButton[tbChip=\"true\"][tbFlat=\"true\"]:disabled"
		       " { background: transparent; border: none; }"
		       /* Rule label chip (--zeile-N) = inset_field + accent frame (like the value field). */
		       "QLineEdit[tbRuleChip=\"true\"], QLineEdit[tbRuleChip=\"true\"]:hover,"
		       " QLineEdit[tbRuleChip=\"true\"]:focus"
		       " { background-color: %5; color: %3; border: 1px solid %6; border-radius: 4px; padding: 0px 3px; }"
		       /* "To scene"/"Clear" = card_bg + chip_border. */
		       "QPushButton#tbBtnGreen, QPushButton#tbBtnGreen:hover, QPushButton#tbBtnGreen:pressed,"
		       " QPushButton#tbBtnGreen:focus, QPushButton#tbBtnRed, QPushButton#tbBtnRed:hover,"
		       " QPushButton#tbBtnRed:pressed, QPushButton#tbBtnRed:focus"
		       " { background-color: %1; color: %3; border: 1px solid %2; border-radius: 4px; }"
		       "QToolButton#tbFieldLabel, QToolButton#tbFieldLabel:hover, QToolButton#tbFieldLabel:pressed"
		       " { background: transparent; border: none; }"
		       /* tbFieldBar = standalone field (ID field, rule value, TEMPLATE):
			* inset_field + accent frame, radius 4. ID field square on the left (chip before it). */
		       "QLineEdit[tbFieldBar=\"true\"], QLineEdit[tbFieldBar=\"true\"]:hover,"
		       " QLineEdit[tbFieldBar=\"true\"]:focus"
		       " { background-color: %5; color: %3; border: 1px solid %6; border-radius: 4px; padding: 0px 4px; }"
		       "QLineEdit#tbIdValue, QLineEdit#tbIdValue:hover, QLineEdit#tbIdValue:focus"
		       " { border-top-left-radius: 0px; border-bottom-left-radius: 0px; padding: 0px 8px; }")
		       .arg(css(chip_bg(p)), css(chip_border(p)), it_fg, css(placeholder(p)), css(inset_field(p)),
			    css(accent(p)), is_dark(p) ? QStringLiteral("Dark") : QStringLiteral("Light"),
			    QString::number(std::max(0, btn_sz - 2)));
}

/* Icon engine: tints the shipped SVG glyphs on EVERY paint with the
 * current palette color (ButtonText; disabled group for disabled
 * buttons). This way icons in the dock and open dialogs follow a
 * theme change without a rebuild. */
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
		const QColor fg =
			p.color(mode == QIcon::Disabled ? QPalette::Disabled : QPalette::Active, QPalette::ButtonText);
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

QIcon tinted_icon(const QString &svg_path)
{
	return QIcon(new TintedIconEngine(svg_path));
}

} // namespace tb_palette
