/*
 * textbox-palette.hpp — all UI colors of the plugin from the OBS palette.
 *
 * The plugin NO longer has its own theme selection/handling: the design
 * is chosen exclusively in the OBS settings (Appearance).
 * OBS sets the QApplication palette; all area/frame/text colors
 * of the dock and the dialogs are derived from it here (mixes between
 * palette roles, no hard-coded color values).
 *
 * Role getters inline; QSS builder and icon engine in textbox-palette.cpp.
 * Qt only (no libobs).
 */

#pragma once

#include <QApplication>
#include <QColor>
#include <QIcon>
#include <QPalette>
#include <algorithm>
#include <QString>

namespace tb_palette {

/* Current OBS palette (OBS sets it globally via QApplication::setPalette). */
inline QPalette current()
{
	return qApp ? QApplication::palette() : QPalette();
}

/* Light/dark from the lightness of the window color. */
inline bool is_dark(const QPalette &p = current())
{
	return p.color(QPalette::Window).lightnessF() < 0.5;
}

inline const char *design_name(const QPalette &p = current())
{
	return is_dark(p) ? "dark" : "hell";
}

/* Linear mix a -> b (t = 0..1). */
inline QColor mix(const QColor &a, const QColor &b, qreal t)
{
	const qreal s = 1.0 - t;
	return QColor::fromRgbF(float(a.redF() * s + b.redF() * t), float(a.greenF() * s + b.greenF() * t),
				float(a.blueF() * s + b.blueF() * t), float(a.alphaF() * s + b.alphaF() * t));
}

/* Shift role bg towards the foreground fg. */
inline QColor shade(const QPalette &p, QPalette::ColorRole bg, QPalette::ColorRole fg, qreal t,
		    QPalette::ColorGroup g = QPalette::Active)
{
	return mix(p.color(g, bg), p.color(g, fg), t);
}

/* --- Derived roles (all relative to the current palette) --- */
/* Figma (pixel boundary scan group1.png, Yami): frame role = Button
 * (Yami: border_color == button_bg == grey4). Card, section, field and chip frames. */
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
/* Figma — fill system (roles, no hex):
 *   widget_bg  = card/section fill (Yami: Base, grey6)
 *   border     = group_border (Button, Yami: grey4) — also the fill of the rule label chips */
inline QColor widget_bg(const QPalette &p = current())
{
	return p.color(QPalette::Base);
}

/* Figma Group 1 — SVG ground truth (figma/group1.svg, svg_shapes.json). Semantic
 * slots, exclusively from QPalette roles of the active OBS theme. Values in
 * brackets = result in Yami.Original (Window grey7, Base grey6, Button grey4,
 * Light grey2, disabled text white5); light/classic variants follow automatically.
 *   card_bg     card, section frames, chips, combos   = Base            (#272A33)
 *   band_bg     header/toolbar band                   = Base<->Button   (#323540)
 *   chip_border frame of card/band/frame/chip         = Button          (#3C404D)
 *   pill_bg     section pill (borderless)             = Button          (#3C404D)
 *   inset_field fields (ID, rule label/value, TEMPLATE)= Window         (#1D1F26)
 *   accent      field frame, divider, ID chip         = Light->Text 7.5% (#5B6273)
 *   inner_frame light inner card area                 = Button->accent 1/3 (#464B59)
 *   placeholder placeholders, drag bars               = Disabled Text   (#969696)
 *   hint_text   hint texts in dialogs                 = placeholder     (#969696) */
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
/* OBS does not copy the theme's disabled group into the app palette on every start
 * (live log OBS 33 Yami: disabled text sometimes #969696, sometimes #FFFFFF =
 * active text, per OBS start without a palette change event). If it is not set,
 * a disabled chip (Undo) would be painted like an active one. Then the
 * tone is derived from stable roles: text 70 % towards Shadow (Yami: #FFFFFF
 * -> #696969 gives exactly the theme's #969696). */
inline QColor placeholder(const QPalette &p = current())
{
	const QColor dis = p.color(QPalette::Disabled, QPalette::Text);
	if (dis != p.color(QPalette::Active, QPalette::Text))
		return dis;
	return mix(p.color(QPalette::Active, QPalette::Text), p.color(QPalette::Active, QPalette::Shadow), 0.7);
}
/* The same tone as OBS's own --text_muted (Yami white5 #969696), which OBS uses
 * to mute explanatory texts in its dialogs. */
inline QColor hint_text(const QPalette &p = current())
{
	return placeholder(p);
}
/* Drag bars (rule rows + card search): always the active group — the
 * disabled/inactive group of the app palette follows window activation
 * (active white, inactive gray); rule: always the normal state. */
inline QColor drag_line(const QPalette &p = current())
{
	return p.color(QPalette::Active, QPalette::Text);
}
/* Text of a selected list row (card search): as in native OBS lists. */
inline QColor selection_fg(const QPalette &p = current())
{
	return p.color(QPalette::Active, QPalette::HighlightedText);
}
/* Outer radius of the header/toolbar bands: square like the
 * native OBS dock toolbars. */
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

/* Error text: derived from the palette (a link/highlight tone towards red is not
 * available) — highlight color with maximum readability on Window. */
inline QColor error_text(const QPalette &p = current())
{
	QColor h = p.color(QPalette::Highlight).toHsl();
	/* Rotate the hue to red, keep saturation/lightness from the palette,
	 * adapt the lightness to light/dark for contrast. */
	const qreal l = is_dark(p) ? 0.68 : 0.40;
	return QColor::fromHslF(0.97f, float(std::max<qreal>(h.hslSaturationF(), 0.6)), float(l));
}

inline QString css(const QColor &c)
{
	return c.alpha() == 255 ? c.name(QColor::HexRgb) : c.name(QColor::HexArgb);
}

/* Header/toolbar band (tbTopRow / tbBottomBar): band_bg + chip_border, outer radius
 * kBandRadius (header rounded at the top, toolbar at the bottom). Is ADDITIONALLY set as
 * the own widget stylesheet of both bands: in Qt an own stylesheet takes
 * precedence over any inherited one (OBS app QSS), regardless of specificity —
 * otherwise the OBS widget fill wins live instead of band_bg (SVG #323540). */
QString band_qss(const QPalette &p = current());

/* Popups/drop-downs/completer lists of the dock (combo lists, QCompleter popups):
 * area card_bg, frame chip_border, text item_fg. The rows themselves (height,
 * padding, selection) are styled by the OBS theme as in native OBS lists; the
 * scrollbar stays the native OBS scrollbar.
 * scope = selector prefix ("QComboBox " in the dock QSS; empty for the own
 * stylesheet of a parentless completer popup, which inherits no dock QSS). */
QString popup_qss(const QString &scope = QString(), const QPalette &p = current());

/* Card search sort popup (SearchPopup, Qt::Tool window): does NOT inherit the dock QSS
 * live (live measurement: area/frame came from the OBS app QSS) — so it gets
 * this own widget stylesheet. Area card_bg + frame chip_border,
 * list transparent (SearchReorderView paints the rows itself). */
QString search_popup_qss(const QPalette &p = current());

/* Scoped dock QSS, colors entirely from the palette (rule: colors only
 * from tb_palette). Regenerated on every palette change. */
QString dock_qss(int btn_sz, const QPalette &p = current());

/* Icon from a shipped SVG glyph, tinted with the current palette color
 * on every paint (TintedIconEngine). */
QIcon tinted_icon(const QString &svg_path);

} // namespace tb_palette
