/*
 * tb-buttons.cpp — IconSquareButton, DragBar, FixedHeightGuard (siehe tb-buttons.hpp).
 */

#include "tb-buttons.hpp"
#include "tb-row-sort.hpp"
#include "../textbox-palette.hpp"

#include <QApplication>
#include <QEvent>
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
	// Ein Re-Polish (setStyleSheet an einem Vorfahren, z. B. beim Regel-Drag)
	// setzt die QSS-min/max-height neu; bei Chips ist max < min, und QLayout
	// setzte den Button dann 3 px tiefer in den Slot.
	if (e->type() == QEvent::StyleChange &&
	    (minimumSize() != QSize(bw(), sz_) || maximumSize() != QSize(bw(), sz_)))
		setFixedSize(bw(), sz_);
}

void IconSquareButton::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing);
	const QPalette pal = tb_palette::current();
	/* Alle Farben aus der OBS-Palette (folgen dem in OBS gewaehlten Design).
	 * Regel: keine Hover-/Press-/Fokus-Farbe — immer Normalzustand. */
	const QColor bg = !isEnabled() ? tb_palette::button_disabled_bg(pal) : tb_palette::button_bg(pal);
	const QColor bd = !isEnabled() ? tb_palette::button_disabled_bg(pal) : tb_palette::button_border(pal);
	/* tbFlat = randlose Glyphe (kein Rahmen, keine Fuellung) — hat Vorrang. */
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
			/* HiDPI: pm ist in Geraete-Pixeln (devicePixelRatio) — mit logischer Groesse
			 * zentrieren, sonst sitzt das Icon bei 125/150 % Skalierung links oben. */
			const QSizeF ls = pm.deviceIndependentSize();
			p.drawPixmap(QPointF((width() - ls.width()) / 2.0, (height() - ls.height()) / 2.0), pm);
		}
	}
}

DragBar::DragBar(int btn_sz, QWidget *parent) : IconSquareButton(btn_sz, parent)
{
	setCursor(Qt::OpenHandCursor);
	setAccessibleName(QStringLiteral("Zeile per Drag verschieben"));
	setToolTip(QStringLiteral("Ziehen: nach oben oder unten verschieben"));
}

void DragBar::paintEvent(QPaintEvent *)
{
	QPainter p(this);
	/* Regel: keine Hover-/Press-Farbe auf den Drag-Strichen — sie bleiben
	 * immer in der Basisfarbe; der OpenHand-Cursor ist die Rückmeldung. */
	/* Figma Group 1 (SVG): zwei placeholder-graue 23x2-Striche, KEIN Chip-Rahmen.
	 * Zeile y158 (h29) -> Striche y169 / y176 (Mittelpunkt-Abstand 7). */
	/* Feste Farbgruppe: die Disabled-/Inactive-Gruppe der App-Palette wechselt
	 * mit der Fensteraktivierung (aktiv weiss, inaktiv grau). Regel:
	 * immer Normalzustand — darum unabhaengig von der Aktivierung. */
	const QColor line_color = tb_palette::drag_line(); // Regel: keine Press-Farbe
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

void DragBar::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) {
		setCursor(Qt::ClosedHandCursor);
		pressed_ = true;
		update();
		press_global_y_ = event->globalPosition().y();
		start_row_ = row_index_cb ? row_index_cb() : -1;
		if (sorter) {
			// Animierte Sortierung: Layout bleibt bis zum Loslassen stehen.
			if (start_row_ >= 0 && !sorter->begin(this, press_global_y_))
				start_row_ = -1;
		}
		// qApp-Filter: der Drag läuft auch weiter, wenn der Cursor den
		// kleinen Handle verlässt -> Verschieben über mehrere Zeilen
		// (sonst nur eine Zeile weit verschiebbar).
		qApp->installEventFilter(this);
		event->accept();
		return;
	}
	IconSquareButton::mousePressEvent(event);
}

bool DragBar::eventFilter(QObject *obj, QEvent *ev)
{
	if (pressed_) {
		if (ev->type() == QEvent::MouseMove) {
			auto *me = static_cast<QMouseEvent *>(ev);
			if (me->buttons() & Qt::LeftButton) {
				if (sorter && start_row_ >= 0)
					sorter->move(me->globalPosition().y());
				return true; // schluckt Hover-Logik während des Drags
			}
		} else if (ev->type() == QEvent::MouseButtonRelease) {
			finish_drag();
			return true;
		}
	}
	return IconSquareButton::eventFilter(obj, ev);
}

void DragBar::mouseReleaseEvent(QMouseEvent *event)
{
	finish_drag();
	IconSquareButton::mouseReleaseEvent(event);
}

void DragBar::finish_drag()
{
	if (!pressed_)
		return;
	qApp->removeEventFilter(this);
	setCursor(Qt::OpenHandCursor);
	pressed_ = false;
	start_row_ = -1;
	update();
	if (sorter && sorter->active())
		sorter->finish([this](int target) {
			if (drag_to_cb)
				drag_to_cb(target); // bestehende Umordnung (Vektoren + Layout), genau einmal
		});
	// Save erst beim Loslassen — während des Drags nur live verschieben.
	if (drag_end_cb)
		drag_end_cb();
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
