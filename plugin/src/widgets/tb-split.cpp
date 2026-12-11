/*
 * tb-split.cpp — SplitHandle und Handle-Linien-Frames (siehe tb-split.hpp).
 */

#include "tb-split.hpp"
#include "../textbox-palette.hpp"
#include "../textbox-i18n.hpp"

#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>

namespace tb::ui {

/* Farbe der durchgehenden Breite-Anfasser-Linie eines
 * Section-Frames — Figma Group 1 (SVG): senkrechte Trennlinie = accent. */
static QColor tb_handle_idle_color()
{
	return tb_palette::accent();
}

SplitHandle::SplitHandle(int h, QWidget *parent, std::function<int()> getter, std::function<void(int)> setter)
	: QWidget(parent),
	  getter_(std::move(getter)),
	  setter_(std::move(setter))
{
	setFixedWidth(5);
	setFixedHeight(h);
	/* Kein opaques Background-Fill — sonst ueberdeckt der
	 * Handle die durchgehende Idle-Linie des Section-Frames. */
	setAutoFillBackground(false);
	setCursor(Qt::SizeHorCursor);
	setToolTip(tbt("Widget.DragToResizeTheLeftField"));
	setAccessibleName(tbt("Widget.LeftWidthHandle"));
	/* Marker — der Section-Frame findet seine Handles per
	 * Property (findChildren<T> setzt Q_OBJECT voraus, das SplitHandle hat
	 * keines). Reines Paint-Mittel, keine Layout-/Interaktions-Aenderung. */
	setProperty("tbSplitHandle", true);
}

void SplitHandle::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) {
		grab_x_ = event->globalPosition().x();
		pressed_ = true;
		update();
	}
}

void SplitHandle::mouseMoveEvent(QMouseEvent *event)
{
	if (!pressed_)
		return;
	if (!(event->buttons() & Qt::LeftButton)) {
		pressed_ = false; // Release ging verloren: nicht ohne Taste weiterziehen
		return;
	}
	const int dx = int(event->globalPosition().x() - grab_x_);
	if (dx != 0) {
		setter_(getter_() + dx);
		grab_x_ = event->globalPosition().x();
	}
}

void SplitHandle::mouseReleaseEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton)
		pressed_ = false;
}

void SplitHandle::hideEvent(QHideEvent *event)
{
	pressed_ = false; // Section eingeklappt mitten im Ziehen
	QWidget::hideEvent(event);
}

void SplitHandle::paintEvent(QPaintEvent *)
{
	/* Im Idle malt der Handle nichts — die durchgehende
	 * Idle-Linie der Handle-Spalte zeichnet der Section-Frame
	 * (tb_paint_continuous_handle_column), damit keine Zeilenluecke entsteht.
	 * Der DragBar-Glyph (eigenes Widget) bleibt unberuehrt. */
	/* Regel: keine Hover-/Press-Farbe — der Handle malt nie ein
	 * eigenes Segment, die Idle-Linie des Frames bleibt unveraendert. */
}

/* Durchgehende Idle-Linie der Breite-Anfasser-Spalte eines
 * Section-Frames (card_widget / css_frame). Die Zeilen-Handles malen im Idle
 * nichts, darum zeichnet der Frame EINE vertikale Linie ueber seine ganze
 * Hoehe, mittig in der Handle-Spalte. Der Spalten-Mittelpunkt wird bei jedem
 * Paint aus dem ersten sichtbaren Handle neu berechnet — nach einem
 * Breiten-Drag folgt die Linie dem neuen Spaltenzentrum.
 * Nur DIRECTE SplitHandle-Kinder des Frames zaehlen: CardList-Striche und die
 * Handle-Spalte der jeweils anderen Section bleiben unberuehrt. */
static void tb_paint_continuous_handle_column(QWidget *frame, const QColor &idle)
{
	if (!frame)
		return;
	int cx = -1;
	int y0 = -1;
	int y1 = -1;
	for (QWidget *h : frame->findChildren<QWidget *>()) {
		if (h->parentWidget() != frame || !h->property("tbSplitHandle").toBool() || !h->isVisible())
			continue;
		const QRect g = h->geometry();
		if (cx < 0)
			cx = g.center().x();
		y0 = y0 < 0 ? g.top() : qMin(y0, g.top());
		y1 = qMax(y1, g.bottom());
	}
	if (cx < 0)
		return; // eingeklappt / keine Zeilen: keine Linie
	QPainter p(frame);
	/* Antialiasing aus: kraeftige, lueckenlose Pixel-Run (Harness-Pruefung).
	 * Figma Group 1 (SVG): Trennlinie nur von der ersten bis zur letzten
	 * Regelzeile (y158..263), nicht ueber die ganze Frame-Hoehe. */
	p.setRenderHint(QPainter::Antialiasing, false);
	p.setPen(QPen(idle, 1));
	p.drawLine(cx, y0, cx, y1);
}

/* Figma: NUR die Kopfzeile (Layout-Index 0) eines Section-Frames als
 * gerahmte inset-Bar (Radius 6, Border group_border, Fuellung widget_bg) —
 * Section-Header (▼ Label + „+" + Papierkorb) bzw. VORLAGE-Zeile
 * (Feld + flache Glyphen). Frames mit tbNoHeaderBar (Regel-Sections, VORLAGE)
 * malen keine Bar. Regelzeilen bekommen KEINEN Hintergrundstreifen
 * (dort: Label-Chip + eigene inset-Value-Bar). Rein im paintEvent —
 * Layout/Drag-Umordnung (takeAt/insertItem ab Index 1) bleiben unberuehrt. */
static void tb_paint_inset_header_bar(QWidget *frame)
{
	if (frame && frame->property("tbNoHeaderBar").toBool())
		return; // Figma: Regel-Sections (nur Pill) / VORLAGE (Box = Bar)
	QLayout *lay = frame ? frame->layout() : nullptr;
	if (!lay || lay->count() < 1)
		return;
	QLayoutItem *it = lay->itemAt(0);
	if (!it || it->isEmpty())
		return;
	const QRect r = it->geometry().adjusted(-2, -1, 2, 1);
	if (!r.isValid())
		return;
	QPainter p(frame);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(QPen(tb_palette::group_border(), 1));
	p.setBrush(tb_palette::widget_bg()); // Figma: Section-Header-Bar = Kartenfuellung
	p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);
}

void HandleLineWidget::paintEvent(QPaintEvent *event)
{
	QWidget::paintEvent(event);
	tb_paint_continuous_handle_column(this, tb_handle_idle_color());
}

HandleLineGroupBox::HandleLineGroupBox(const QString &title, QWidget *parent) : QGroupBox(title, parent)
{
	setProperty("tbInset", true); // Felder in den Bars: dezenter Rahmen (dock_qss)
}

void HandleLineGroupBox::paintEvent(QPaintEvent *event)
{
	QGroupBox::paintEvent(event);
	tb_paint_inset_header_bar(this);
	tb_paint_continuous_handle_column(this, tb_handle_idle_color());
}

} // namespace tb::ui
