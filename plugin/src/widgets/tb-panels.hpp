/*
 * tb-panels.hpp — Kartenflaeche des Docks und Scroll-Seiten der Haupt-Dialoge.
 */

#pragma once

#include <QFrame>
#include <QMargins>
#include <QScrollArea>
#include <QString>

class QPaintEvent;
class QVBoxLayout;

namespace tb::ui {

// QScrollArea::minimumSizeHint() = qMax(widget-minimumSizeHint, own minimum):
// widgetResizable=true propagiert so den Content-min nach oben in den Dialog,
// der wächst dann über die Bildschirmhöhe. Subclass kappt das Minimum.
class CappedScrollArea : public QScrollArea {
public:
	explicit CappedScrollArea(QWidget *parent = nullptr) : QScrollArea(parent) { setMinimumSize(0, 0); }
	QSize minimumSizeHint() const override { return QSize(0, 0); }
};

/* Seiten der Haupt-Dialoge (Einstellungen-Tabs, Datenarchiv-Schiene)
 * liegen wie die OBS-Settings-Seiten jeweils in einer eigenen Scroll-Area.
 * Liefert die Scroll-Area; out_layout ist das Layout des Seiteninhalts. */
QScrollArea *tb_make_dialog_page(const QString &obj_name, const QMargins &margins, QVBoxLayout *&out_layout);

/* Kartenflaeche zwischen Header- und Toolbar-Band. Fuellung
 * (card_bg) in der Card-Flucht (Properties tbFluchtL/tbFluchtR = linke/rechte
 * Pixelspalte, panel-lokal, gesetzt von apply_top_row_margins). Die
 * Baender laufen ueber die volle Dock-Breite, den Seitenrahmen liefert der
 * OBS-Dock-Rahmen (SVG: innere Flaeche ohne eigene Kontur) — keine Seiten-
 * linien in der Card-Flucht. Nur paintEvent, Layout unveraendert. */
class CardFramePanel : public QFrame {
public:
	explicit CardFramePanel(QWidget *parent = nullptr) : QFrame(parent) {}

protected:
	void paintEvent(QPaintEvent *event) override;
};

} // namespace tb::ui
