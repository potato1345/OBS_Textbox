/*
 * textbox-dock-metrics.cpp — Hoehen-Formeln des Docks (siehe textbox-dock-metrics.hpp).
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
	// Kleine Buttons wie in OBS: live-Geometrie der
	// OBS-native Quelle-Kontrollknopfe ("Eigenschaften"/"Filter") uebernehmen
	// (gemessen 46x46), NICHT die grossen PTZ-Knopfe. Quellen-Reihenfolge:
	// OBS-native Kontrollknopf -> PTZControls-QToolButton -> Probe-Font.
	for (QWidget *t : QApplication::allWidgets()) {
		auto *b = qobject_cast<QAbstractButton *>(t);
		if (!b || !b->isVisible() || b->width() <= 0)
			continue;
		if (is_source_ctrl_button(b)) {
			// Text-Knoepfe sind breit; unsere Quadrat-Buttons brauchen
			// deren VISUELLE Hoehe. OBS malt propertiesButton/filterButton mit ~3px
			// Margin oben/unten (gemessen: Widget 36px, sichtbar 30px in Density
			// Normal). Also Widget-Hoehe minus Margin, nie unter dem Density-Floor.
			return qMax(floor_sz, b->height() - 6);
		}
	}
	for (QWidget *t : QApplication::allWidgets()) {
		if (QString(t->metaObject()->className()) != QLatin1String("PTZControls"))
			continue;
		for (const QToolButton *b : t->findChildren<QToolButton *>()) {
			if (b->isVisible() && b->width() > 0 && b->width() == b->height()) {
				// Live-PTZ-Groesse uebernehmen (keine eigene erfundene Groesse)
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
