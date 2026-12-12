/*
 * tb-buttons.cpp — IconSquareButton, DragBar, FixedHeightGuard (see tb-buttons.hpp).
 */

#include "tb-buttons.hpp"
#include "tb-row-sort.hpp"
#include "../textbox-palette.hpp"
#include "../textbox-i18n.hpp"

#include <QApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPen>

namespace tb::ui {

void IconSquareButton::set_square_size(int s)
{
	if (sz_ != s) {
		sz_ = s;
		setFixedSize(bw(), s);
	}
}

void IconSquareButton::set_fixed_w(int w)
{
	w_ = w;
	setFixedSize(bw(), sz_);
}

void IconSquareButton::showEvent(QShowEvent *e)
{
	QPushButton::showEvent(e);
	setFixedSize(bw(), sz_);
}

void IconSquareButton::resizeEvent(QResizeEvent *)
{
	if (width() != bw() || height() != sz_)
		setFixedSize(bw(), sz_);
}

void IconSquareButton::changeEvent(QEvent *e)
{
	QPushButton::changeEvent(e);
	// A re-polish (setStyleSheet on an ancestor, e.g. during a rule drag) resets the QSS
	// min/max-height; for chips max < min, and QLayout then placed the button 3 px lower
	// in the slot.
	if (e->type() == QEvent::StyleChange &&
	    (minimumSize() != QSize(bw(), sz_) || maximumSize() != QSize(bw(), sz_)))
		setFixedSize(bw(), sz_);
}

void IconSquareButton::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QPalette pal = tb_palette::current();
	/* All colors from the OBS palette (they follow the theme chosen in OBS).
	 * Rule: no hover/press/focus color — always the normal state. */
	const QColor bg = !isEnabled() ? tb_palette::button_disabled_bg(pal) : tb_palette::button_bg(pal);
	const QColor bd = !isEnabled() ? tb_palette::button_disabled_bg(pal) : tb_palette::button_border(pal);
	/* tbFlat = borderless glyph (no frame, no fill) — takes precedence. */
	if (property("tbFlat").toBool()) {
	} else if (property("tbChip").toBool()) {
		/* Figma Group 1 (SVG): Chip = chip_bg + chip_border, Radius 4. */
		p.setPen(QPen(tb_palette::chip_border(pal), 1));
		p.setBrush(tb_palette::chip_bg(pal));
		p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 4.0, 4.0);
	} else {
		p.setPen(QPen(bd, 1));
		p.setBrush(bg);
		p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 4.0, 4.0);
	}
	if (!icon().isNull()) {
		const QPixmap pm = icon().pixmap(iconSize());
		if (!pm.isNull()) {
			/* HiDPI: pm is in device pixels (devicePixelRatio) — center with the logical
			 * size, otherwise the icon sits top-left at 125/150 % scaling. */
			const QSizeF ls = pm.deviceIndependentSize();
			p.drawPixmap(QPointF((width() - ls.width()) / 2.0, (height() - ls.height()) / 2.0), pm);
		}
	}
}

DragBar::DragBar(int btn_sz, QWidget *parent) : IconSquareButton(btn_sz, parent)
{
	setCursor(Qt::OpenHandCursor);
	setAccessibleName(tbt("Widget.DragToMoveTheRow"));
	setToolTip(tbt("Widget.DragToMoveUpOrDown"));
}

void DragBar::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	/* Rule: no hover/press color on the drag bars — they always stay
	 * in the base color; the OpenHand cursor is the feedback. */
	/* Figma Group 1 (SVG): two placeholder-gray 23x2 bars, NO chip frame.
	 * Row y158 (h29) -> bars y169 / y176 (center distance 7). */
	/* Fixed color group: the disabled/inactive group of the app palette changes
	 * with window activation (active white, inactive gray). Rule:
	 * always the normal state — hence independent of activation. */
	const QColor line_color = tb_palette::drag_line(); // Rule: no press color
	p.setPen(Qt::NoPen);
	p.setBrush(line_color);
	const int w = width();
	const int h = height();
	const int bar_w = qMin(23, w);
	const int bar_h = 2;
	const int pitch = 7;
	const int x = (w - bar_w) / 2;
	const int y = h / 2 - 3;
	p.drawRect(x, y, bar_w, bar_h);
	p.drawRect(x, y + pitch, bar_w, bar_h);
}

DragBar::~DragBar()
{
	// Deleted mid-drag (card rebuilt): do not leave the rows offset. Do not call the
	// callbacks any more, their widgets are dying.
	if (pressed_ && sorter && sorter->active())
		sorter->cancel();
}

void DragBar::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) {
		if (pressed_)
			cancel_drag();
		setCursor(Qt::ClosedHandCursor);
		pressed_ = true;
		update();
		press_global_y_ = event->globalPosition().y();
		start_row_ = row_index_cb ? row_index_cb() : -1;
		if (sorter) {
			// Animated sorting: the layout stays put until release.
			if (start_row_ >= 0 && !sorter->begin(this, press_global_y_))
				start_row_ = -1;
		}
		// Move/release arrive here via Qt's implicit mouse grab, even when the cursor
		// leaves the handle. The qApp filter only watches for cancel signals and swallows
		// no mouse events: a release swallowed at window level left Qt's grab in place —
		// the hand cursor stayed, clicks went nowhere.
		qApp->installEventFilter(this);
		event->accept();
		return;
	}
	IconSquareButton::mousePressEvent(event);
}

void DragBar::mouseMoveEvent(QMouseEvent *event)
{
	if (!pressed_) {
		IconSquareButton::mouseMoveEvent(event);
		return;
	}
	if (!(event->buttons() & Qt::LeftButton)) {
		finish_drag(); // release got lost
		return;
	}
	if (sorter && start_row_ >= 0)
		sorter->move(event->globalPosition().y());
	event->accept();
}

void DragBar::mouseReleaseEvent(QMouseEvent *event)
{
	if (pressed_ && event->button() == Qt::LeftButton) {
		event->accept();
		finish_drag();
		return;
	}
	IconSquareButton::mouseReleaseEvent(event);
}

void DragBar::hideEvent(QHideEvent *event)
{
	cancel_drag(); // section collapsed / dock hidden in the middle of the drag
	IconSquareButton::hideEvent(event);
}

bool DragBar::eventFilter(QObject *obj, QEvent *ev)
{
	if (pressed_) {
		switch (ev->type()) {
		case QEvent::KeyPress:
			if (static_cast<QKeyEvent *>(ev)->key() == Qt::Key_Escape) {
				cancel_drag();
				return true; // Esc only ends the drag, not the focus widget as well
			}
			break;
		case QEvent::ApplicationStateChange:
			if (QGuiApplication::applicationState() != Qt::ApplicationActive)
				cancel_drag();
			break;
		case QEvent::MouseMove:
			// Release went to a foreign window (capture lost): without a pressed button
			// the drag is over.
			if (!(static_cast<QMouseEvent *>(ev)->buttons() & Qt::LeftButton))
				finish_drag();
			break;
		default:
			break;
		}
	}
	return IconSquareButton::eventFilter(obj, ev);
}

void DragBar::end_press()
{
	qApp->removeEventFilter(this);
	pressed_ = false;
	start_row_ = -1;
	setCursor(Qt::OpenHandCursor);
	update();
}

void DragBar::cancel_drag()
{
	if (!pressed_)
		return;
	end_press();
	if (sorter && sorter->active())
		sorter->cancel();
}

void DragBar::finish_drag()
{
	if (!pressed_)
		return;
	end_press();
	// The callbacks can rebuild the card and so delete this handle: call copies and
	// continue only via the QPointer afterwards.
	const QPointer<DragBar> self(this);
	const auto drag_to = drag_to_cb;
	const auto drag_end = drag_end_cb;
	if (sorter && sorter->active())
		sorter->finish([drag_to](int target) {
			if (drag_to)
				drag_to(target); // existing reorder (vectors + layout), exactly once
		});
	// Save only on release — during the drag only move live.
	if (self && drag_end)
		drag_end();
}

FixedHeightGuard::FixedHeightGuard(QWidget *w, int h) : QObject(w), h_(h)
{
	setObjectName(QStringLiteral("tbFixedHeightGuard"));
	w->installEventFilter(this);
	w->setFixedHeight(h_);
}

void FixedHeightGuard::set_height(QWidget *w, int h)
{
	h_ = h;
	w->setFixedHeight(h_);
}

bool FixedHeightGuard::eventFilter(QObject *obj, QEvent *ev)
{
	if (ev->type() == QEvent::Polish || ev->type() == QEvent::StyleChange) {
		if (auto *w = qobject_cast<QWidget *>(obj)) {
			if (w->minimumHeight() != h_ || w->maximumHeight() != h_)
				w->setFixedHeight(h_);
		}
	}
	return QObject::eventFilter(obj, ev);
}

} // namespace tb::ui
