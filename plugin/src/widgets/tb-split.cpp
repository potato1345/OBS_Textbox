/*
 * tb-split.cpp — SplitHandle and handle line frames (see tb-split.hpp).
 */

#include "tb-split.hpp"
#include "../textbox-palette.hpp"
#include "../textbox-i18n.hpp"

#include <QLayout>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>

namespace tb::ui {

/* Color of the continuous width handle line of a
 * section frame — Figma Group 1 (SVG): vertical divider = accent. */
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
	/* No opaque background fill — otherwise the handle
	 * covers the continuous idle line of the section frame. */
	setAutoFillBackground(false);
	setCursor(Qt::SizeHorCursor);
	setToolTip(tbt("Widget.DragToResizeTheLeftField"));
	setAccessibleName(tbt("Widget.LeftWidthHandle"));
	/* Marker — the section frame finds its handles via a
	 * property (findChildren<T> requires Q_OBJECT, which SplitHandle does
	 * not have). Purely a paint aid, no layout/interaction change. */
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
		pressed_ = false; // release got lost: do not keep dragging without a button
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
	pressed_ = false; // section collapsed in the middle of dragging
	QWidget::hideEvent(event);
}

void SplitHandle::paintEvent(QPaintEvent *)
{
	/* When idle the handle paints nothing — the continuous
	 * idle line of the handle column is drawn by the section frame
	 * (tb_paint_continuous_handle_column), so no gap appears between rows.
	 * The DragBar glyph (its own widget) is untouched. */
	/* Rule: no hover/press color — the handle never paints its
	 * own segment, the frame's idle line stays unchanged. */
}

/* Continuous idle line of the width handle column of a
 * section frame (card_widget / css_frame). The row handles paint nothing
 * when idle, so the frame draws ONE vertical line over its whole
 * height, centered in the handle column. The column center is recomputed
 * on every paint from the first visible handle — after a
 * width drag the line follows the new column center.
 * Only DIRECT SplitHandle children of the frame count: CardList bars and the
 * handle column of the other section are untouched. */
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
		return; // collapsed / no rows: no line
	QPainter p(frame);
	/* Antialiasing off: a strong, gap-free pixel run (harness check).
	 * Figma Group 1 (SVG): divider only from the first to the last
	 * rule row (y158..263), not over the whole frame height. */
	p.setRenderHint(QPainter::Antialiasing, false);
	p.setPen(QPen(idle, 1));
	p.drawLine(cx, y0, cx, y1);
}

/* Figma: ONLY the header row (layout index 0) of a section frame as a
 * framed inset bar (radius 6, border group_border, fill widget_bg) —
 * section header (▼ label + "+" + trash can) or TEMPLATE row
 * (field + flat glyphs). Frames with tbNoHeaderBar (rule sections, TEMPLATE)
 * paint no bar. Rule rows get NO background stripe
 * (there: label chip + their own inset value bar). Purely in paintEvent —
 * layout/drag reordering (takeAt/insertItem from index 1) stays untouched. */
static void tb_paint_inset_header_bar(QWidget *frame)
{
	if (frame && frame->property("tbNoHeaderBar").toBool())
		return; // Figma: rule sections (pill only) / TEMPLATE (box = bar)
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
	p.setBrush(tb_palette::widget_bg()); // Figma: section header bar = card fill
	p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);
}

void HandleLineWidget::paintEvent(QPaintEvent *event)
{
	QWidget::paintEvent(event);
	tb_paint_continuous_handle_column(this, tb_handle_idle_color());
}

HandleLineGroupBox::HandleLineGroupBox(const QString &title, QWidget *parent) : QGroupBox(title, parent)
{
	setProperty("tbInset", true); // fields in the bars: subtle frame (dock_qss)
}

void HandleLineGroupBox::paintEvent(QPaintEvent *event)
{
	QGroupBox::paintEvent(event);
	tb_paint_inset_header_bar(this);
	tb_paint_continuous_handle_column(this, tb_handle_idle_color());
}

} // namespace tb::ui
