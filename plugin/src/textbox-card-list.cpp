/*
 * textbox-card-list.cpp — Mausrad der Kartenliste (CardListWidget in textbox-dock.hpp).
 */

#include "textbox-dock.hpp"
#include "textbox-dock-logic.hpp"

#include <QEasingCurve>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimeLine>
#include <QWheelEvent>

// ── CardListWidget method implementations ──────────────────────────────────

// CardListWidget sortiert nicht selbst — Sortierung nur über SearchReorderView.

void CardListWidget::wheelEvent(QWheelEvent *event)
{
	// Der Dock-ScrollArea (OBS-Dock-Wrapper) scrollt den sichtbaren Inhalt —
	// die Liste selbst hat nur einen Mini-Scroll (sonst sprang der Scroll
	// über die Dock-Bar ans Ende). Wheel immer an die animierte Dock-Bar geben.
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
	// Auch die Viewport-Kette pruefen — der QScrollArea-viewport() ist ein Kind,
	// kein parentWidget-Vorfahre; darum zusaetzlich qobject_cast<QScrollArea *>
	// auf die viewport-Hierarchie.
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
		QListWidget::wheelEvent(event); // nichts scrollbar → normal durchreichen
		return;
	}
	const int delta = event->angleDelta().y();
	const int px = event->pixelDelta().y();
	// Touchpads/hochaufloesende Raeder liefern teils nur pixelDelta: auch dann
	// glaetten und kappen; nur ohne jede Y-Bewegung an die Basis durchreichen.
	if (delta == 0 && px == 0) {
		QListWidget::wheelEvent(event);
		return;
	}
	const int step = tb::logic::wheel_step(delta, px);
	// Ein Wheel-Tick scrollt maximal eine Zeile (Pitch-Cap) —
	// Sprünge von ersten auf letzte Karte kommen von riesigen pixelDelta-Werten.
	const int pitch = tb::logic::wheel_pitch(count() > 0 ? item(0)->sizeHint().height() : 0);
	const int capped = tb::logic::capped_step(step, pitch);
	if (capped == 0) {
		event->accept();
		return;
	}
	// Kumulierter Target: schnelle Wheel-Bursts ketten an der laufenden
	// Animation weiter (simple glide), statt aus dem Zwischenwert neu zu
	// springen — sonst wirkt jeder Burst als Sprung ans Ende.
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
	// Vorherige Verbindungen trennen und neue mit aktuellem start_v anlegen
	scroll_anim_->disconnect();
	connect(scroll_anim_, &QTimeLine::frameChanged, this, [start_v, target, bar](int frame) {
		const int v = start_v + (target - start_v) * frame / 100;
		bar->setValue(v);
	});
	connect(scroll_anim_, &QTimeLine::finished, this, [bar, target]() { bar->setValue(target); });
	scroll_anim_->start();
	event->accept();
}
