/*
 * textbox-card-list.cpp — mouse wheel of the card list (CardListWidget in textbox-dock.hpp).
 */

#include "textbox-dock.hpp"
#include "textbox-dock-logic.hpp"

#include <QEasingCurve>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimeLine>
#include <QWheelEvent>

// ── CardListWidget method implementations ──────────────────────────────────

// CardListWidget does not sort by itself — sorting only via SearchReorderView.

void CardListWidget::wheelEvent(QWheelEvent *event)
{
	// The dock ScrollArea (OBS dock wrapper) scrolls the visible content — the list
	// itself only has a mini scroll (otherwise scrolling jumped past the dock bar to the
	// end). Always pass the wheel to the animated dock bar.
	QScrollBar *bar = nullptr;
	// Walk parent chain (standard widget tree)
	QWidget *w = parentWidget();
	while (w) {
		if (auto *sa = qobject_cast<QScrollArea *>(w)) {
			QScrollBar *ab = sa->verticalScrollBar();
			if (ab->maximum() > 0) {
				bar = ab;
				break;
			}
		}
		w = w->parentWidget();
	}
	// Also check the viewport chain — the QScrollArea viewport() is a child, not a
	// parentWidget ancestor; hence the additional qobject_cast<QScrollArea *> on the
	// viewport hierarchy.
	if (!bar) {
		w = viewport();
		while (w) {
			if (auto *sa = qobject_cast<QScrollArea *>(w)) {
				QScrollBar *ab = sa->verticalScrollBar();
				if (ab->maximum() > 0) {
					bar = ab;
					break;
				}
			}
			w = w->parentWidget();
		}
	}
	if (!bar)
		bar = verticalScrollBar();
	if (bar->maximum() == 0) {
		QListWidget::wheelEvent(event); // nothing scrollable → pass through normally
		return;
	}
	const int delta = event->angleDelta().y();
	const int px = event->pixelDelta().y();
	// Touchpads/high-resolution wheels sometimes deliver only pixelDelta: smooth and cap
	// in that case too; only pass to the base without any Y movement.
	if (delta == 0 && px == 0) {
		QListWidget::wheelEvent(event);
		return;
	}
	const int step = tb::logic::wheel_step(delta, px);
	// One wheel tick scrolls at most one row (pitch cap) — jumps from the first to the
	// last card come from huge pixelDelta values.
	const int pitch = tb::logic::wheel_pitch(count() > 0 ? item(0)->sizeHint().height() : 0);
	const int capped = tb::logic::capped_step(step, pitch);
	if (capped == 0) {
		event->accept();
		return;
	}
	// Accumulated target: fast wheel bursts chain onto the running animation (simple
	// glide) instead of jumping again from the intermediate value — otherwise every burst
	// feels like a jump to the end.
	const int base = (scroll_anim_ && scroll_anim_->state() == QTimeLine::Running) ? scroll_target_ : bar->value();
	const int target = tb::logic::wheel_target(base, capped, bar->minimum(), bar->maximum());
	scroll_target_ = target;
	if (!scroll_anim_) {
		scroll_anim_ = new QTimeLine(240, this);
		scroll_anim_->setFrameRange(0, 100);
		scroll_anim_->setEasingCurve(QEasingCurve::OutCubic);
	}
	if (scroll_anim_->state() == QTimeLine::Running)
		scroll_anim_->stop();
	if (bar->value() == target)
		return;
	const int start_v = bar->value();
	// Disconnect previous connections and create new ones with the current start_v
	scroll_anim_->disconnect();
	connect(scroll_anim_, &QTimeLine::frameChanged, this, [start_v, target, bar](int frame) {
		const int v = start_v + (target - start_v) * frame / 100;
		bar->setValue(v);
	});
	connect(scroll_anim_, &QTimeLine::finished, this, [bar, target]() { bar->setValue(target); });
	scroll_anim_->start();
	event->accept();
}
