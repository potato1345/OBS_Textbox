/*
 * textbox-dock-metrics.cpp — height formulas of the dock (see textbox-dock-metrics.hpp).
 */

#include "textbox-dock-metrics.hpp"

#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <QAbstractButton>
#include <QApplication>
#include <QLabel>
#include <QToolButton>
#include <QWidget>

namespace tb::ui {

int tb_inbar_h(int bar_h)
{
	return qMax(12, bar_h - 2);
}

} // namespace tb::ui

namespace {

bool is_source_ctrl_button(const QAbstractButton *b)
{
	const QString an = b->accessibleName().isEmpty() ? b->text() : b->accessibleName();
	return b->objectName() == QLatin1String("propertiesButton") ||
	       b->objectName() == QLatin1String("filterButton") || an.startsWith(QLatin1String("Eigenschaften")) ||
	       an.startsWith(QLatin1String("Properties")) || an == QLatin1String("Filter");
}

bool is_ptz_button(const QObject *o)
{
	if (!qobject_cast<const QToolButton *>(o))
		return false;
	for (const QObject *p = o->parent(); p; p = p->parent()) {
		if (qstrcmp(p->metaObject()->className(), "PTZControls") == 0)
			return true;
	}
	return false;
}

} // namespace

bool tb_is_icon_size_reference(const QObject *o)
{
	if (const auto *b = qobject_cast<const QAbstractButton *>(o))
		return is_source_ctrl_button(b) || is_ptz_button(o);
	return false;
}

int tb_icon_sz(const QWidget *w)
{
	int floor_sz = 30;
	int font_off = 8;
	if (config_t *cfg = obs_frontend_get_user_config()) {
		switch ((int)config_get_int(cfg, "Appearance", "Density")) {
		case -2:
			floor_sz = 18;
			font_off = 2;
			break; /* Classic */
		case -3:
			floor_sz = 22;
			font_off = 4;
			break; /* Compact */
		case -5:
			floor_sz = 36;
			font_off = 10;
			break; /* Comfortable */
		default:
			floor_sz = 30;
			font_off = 8;
			break; /* Normal */
		}
	}
	QLabel probe;
	// Small buttons as in OBS: take over the live geometry of the OBS-native source
	// control buttons ("Properties"/"Filters") (measured 46x46), NOT the big PTZ buttons.
	// Source order: OBS-native control button -> PTZControls QToolButton -> probe font.
	for (QWidget *t : QApplication::allWidgets()) {
		auto *b = qobject_cast<QAbstractButton *>(t);
		if (!b || !b->isVisible() || b->width() <= 0)
			continue;
		if (is_source_ctrl_button(b)) {
			// Text buttons are wide; our square buttons need their VISUAL height. OBS
			// paints propertiesButton/filterButton with a ~3px margin top/bottom
			// (measured: widget 36px, visible 30px in density Normal). So widget height
			// minus margin, never below the density floor.
			return qMax(floor_sz, b->height() - 6);
		}
	}
	for (QWidget *t : QApplication::allWidgets()) {
		if (QString(t->metaObject()->className()) != QLatin1String("PTZControls"))
			continue;
		for (const QToolButton *b : t->findChildren<QToolButton *>()) {
			if (b->isVisible() && b->width() > 0 && b->width() == b->height()) {
				// Take over the live PTZ size (no invented size of our own)
				return qMax(floor_sz, b->width());
			}
		}
		break;
	}
	probe.setFont(w->font());
	probe.setText(QStringLiteral("Ag"));
	return qMax(floor_sz, probe.sizeHint().height() + font_off);
}

int tb_bar_h(const QWidget *w)
{
	return qMax(16, tb_icon_sz(w) - 1);
}
