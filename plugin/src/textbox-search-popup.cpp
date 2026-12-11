/*
 * textbox-search-popup.cpp — Karten-Suche (siehe textbox-search-popup.hpp).
 * windows.h bleibt auf diese Datei beschraenkt (Native-Filter, Topmost).
 */

#include "textbox-search-popup.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-log.hpp"
#include "textbox-palette.hpp"
#include "widgets/tb-combos.hpp"

#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QCursor>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX // windows.h min/max-Makros zerstören Qt::std::min/max
#endif
#include <windows.h> // global: inside namespace -> ambiguous HWND (C2872)
#endif

using namespace tb::ui;

// ── SearchReorderView implementation ──────────────────────────────────────

namespace {
// Zeilenhoehe wie im nativen Combo-Popup; ohne Referenz die Theme-Hoehe der Liste.
class SearchRowDelegate : public QStyledItemDelegate {
public:
	explicit SearchRowDelegate(SearchReorderView *view) : QStyledItemDelegate(view), view_(view) {}

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		QSize s = QStyledItemDelegate::sizeHint(option, index);
		if (view_ && view_->native_row_cb) {
			const int h = view_->native_row_cb().height;
			if (h > 0)
				s.setHeight(h);
		}
		return s;
	}

private:
	SearchReorderView *view_;
};
} // namespace

SearchReorderView::SearchReorderView(QWidget *parent) : QListView(parent)
{
	setItemDelegate(new SearchRowDelegate(this));
}

void SearchReorderView::apply_native_margins()
{
	if (!native_row_cb)
		return;
	// Die Liste fuellt das ganze Popup samt seinem 1-px-Rahmen (Layout-Rand 0):
	// der native Abstand (Rahmen + padding) gilt daher 1:1.
	const tb::ui::NativeRowMetrics nr = native_row_cb();
	setViewportMargins(nr.inner_x, nr.inner_y, nr.inner_x, nr.inner_y);
}

void SearchReorderView::set_hover_row(int row)
{
	if (row >= 0 && isRowHidden(row))
		row = -1;
	if (row == hover_row_)
		return;
	hover_row_ = row;
	viewport()->update();
}

void SearchReorderView::leaveEvent(QEvent *event)
{
	set_hover_row(-1);
	QListView::leaveEvent(event);
}

void SearchReorderView::showEvent(QShowEvent *event)
{
	// Filter auf den SearchPopup: dessen Hide-Event ist garantiert,
	// wenn das Popup geschlossen wird.
	if (auto *cont = parentWidget())
		cont->installEventFilter(this);
	// viewport()-Filter fängt MouseButtonRelease vor allem anderen ab.
	viewport()->installEventFilter(this);
	QListView::showEvent(event);
}

bool SearchReorderView::eventFilter(QObject *obj, QEvent *ev)
{
	// Viewport-MouseButtonRelease abfangen für Drag-Ende.
	if (ev->type() == QEvent::MouseButtonRelease && obj == viewport() && in_drag()) {
		auto *me = static_cast<QMouseEvent *>(ev);
		if (me->button() == Qt::LeftButton) {
			end_drag();
			ev->accept();
			return true;
		}
	}
	// Wheel erreicht das View des Popups normal.
	// scroll_one_row_wheel wird im eventFilter auf dem viewport
	// behandelt (Qt schickt Wheel an das View, nicht an den Container).
	if (ev->type() == QEvent::Wheel && obj == viewport()) {
		if (scroll_one_row_wheel(static_cast<QWheelEvent *>(ev)))
			return true;
	}
	if (ev->type() == QEvent::Hide && obj == parentWidget() && in_drag())
		end_drag();
	return QListView::eventFilter(obj, ev);
}

void SearchReorderView::end_drag()
{
	const bool reordered = drag_pending;
	drag_row_ = -1;
	drag_active_ = false;
	drag_pending = false;
	anim_timer_.invalidate();
	viewport()->update();
	if (reordered && end_cb)
		end_cb();
}

void SearchReorderView::paintEvent(QPaintEvent *)
{
	// Komplett eigener Render (QListView::paintEvent unterdrückt): die
	// gezogene Zeile folgt als Box dem Cursor auf der vertikalen Achse,
	// die anderen Zeilen ease-animiert in ihre neuen Reihen.
	QPainter p(viewport());
	p.setRenderHint(QPainter::Antialiasing);
	const QPalette tb_pal = tb_palette::current();
	// Zeilen flach wie in nativen OBS-Drop-downs; nur die Zeile unter dem Cursor
	// (bzw. die gezogene) traegt die Markierung. Die malt der Style mit der
	// ::item:selected-Regel des OBS-Themes, Masse vom nativen Combo-Popup.
	const QColor item_fg = tb_palette::item_fg(tb_pal);
	const QColor sel_fg = tb_palette::selection_fg(tb_pal);
	const tb::ui::NativeRowMetrics nr = native_row_cb ? native_row_cb() : tb::ui::NativeRowMetrics{};
	const int text_inset = nr.text_inset > 0 ? nr.text_inset : 6;
	p.setFont(font());
	const int handle_w = 22;
	const int handle_h = 2;
	const int gap = 6;
	const int margin_right = 10;
	const int vh = viewport()->height();
	const bool anim = anim_timer_.isValid();
	qreal ease = 1.0;
	if (anim) {
		const qreal t = qreal(anim_timer_.elapsed()) / 140.0;
		ease = t >= 1.0 ? 1.0 : 1.0 - std::pow(1.0 - t, 3.0); // ease-out cubic
	}
	const int lit_row = drag_active_ ? drag_row_ : (in_drag() ? -1 : hover_row_);
	auto paint_row = [&](int i, const QRect &r) {
		const bool lit = i == lit_row;
		if (lit) {
			QStyleOptionViewItem opt;
			initViewItemOption(&opt);
			opt.rect = r;
			opt.index = model()->index(i, 0);
			opt.state |= QStyle::State_Selected | QStyle::State_Enabled | QStyle::State_Active;
			style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &opt, &p, this);
		}
		const QString text = model()->index(i, 0).data(Qt::DisplayRole).toString();
		p.setPen(lit ? sel_fg : item_fg);
		p.drawText(r.left() + text_inset, r.top(), r.width() - text_inset - margin_right - handle_w - 8,
			   r.height(), Qt::AlignVCenter | Qt::AlignLeft, text);
		p.setPen(Qt::NoPen);
		p.setBrush(tb_palette::drag_line(tb_pal)); // wie die Regelzeilen, aktivierungsunabhaengig
		const int x = r.right() - margin_right - handle_w;
		const int cy = r.center().y();
		p.drawRect(x, cy - gap / 2 - handle_h / 2, handle_w, handle_h);
		p.drawRect(x, cy + gap / 2 - handle_h / 2, handle_w, handle_h);
	};
	QRect dragged_rect;
	for (int i = 0; i < model()->rowCount(); ++i) {
		const QRect base = visualRect(model()->index(i, 0));
		if (isRowHidden(i))
			continue; // Suchfilter: ausgeblendete Zeilen nicht rendern
		if (!base.isValid() || base.bottom() < 0 || base.top() > vh)
			continue;
		const int rh = base.height();
		int top = base.top();
		const bool is_dragged = (drag_row_ >= 0 && i == drag_row_);
		if (is_dragged && drag_active_) {
			top = int(drag_cursor_y_ - rh / 2.0);
			if (top < 0)
				top = 0;
			if (top > vh - rh)
				top = vh - rh;
			// Zuletzt malen: die gezogene Zeile liegt ueber den mitrutschenden.
			dragged_rect = QRect(base.left(), top, base.width(), rh);
			continue;
		}
		if (anim && anim_lo_ <= anim_hi_ && i >= anim_lo_ && i <= anim_hi_)
			top += int(double(anim_dir_) * double(rh) * (1.0 - ease));
		paint_row(i, QRect(base.left(), top, base.width(), rh));
	}
	if (dragged_rect.isValid())
		paint_row(drag_row_, dragged_rect);
	if (anim && ease < 1.0) {
		// Animation fortschreiben, bis die Zeilen am Ziel sind
		QTimer::singleShot(16, viewport(), [this]() {
			if (anim_timer_.isValid() && anim_timer_.elapsed() < 200)
				viewport()->update();
		});
	}
}

void SearchReorderView::mousePressEvent(QMouseEvent *event)
{
	if (event->button() == Qt::LeftButton) {
		const int row = indexAt(event->pos()).row();
		if (row >= 0) {
			QRect r = visualRect(model()->index(row, 0));
			if (event->pos().x() >= r.right() - 34) {
				// Handle-Spalte: Drag starten, Basis nicht aufrufen.
				drag_row_ = row;
				drag_press_pos_ = event->pos();
				drag_cursor_y_ = event->pos().y();
				anim_timer_.invalidate();
				drag_active_ = false;
				event->accept();
				return;
			}
		}
	}
	QListView::mousePressEvent(event);
}

void SearchReorderView::mouseMoveEvent(QMouseEvent *event)
{
	// Bewegung ohne gedrueckte Taste mitten im Drag: das Release kam nie an.
	if (in_drag() && !(event->buttons() & Qt::LeftButton))
		end_drag();
	if (drag_row_ >= 0 && (event->buttons() & Qt::LeftButton)) {
		drag_cursor_y_ = event->pos().y();
		if ((event->pos() - drag_press_pos_).manhattanLength() > 6) {
			drag_active_ = true;
			int target = indexAt(event->pos()).row();
			if (target < 0)
				target = (event->pos().y() < 0) ? 0 : model()->rowCount() - 1;
			if (target >= 0 && target != drag_row_) {
				const QString id_str = model()->index(drag_row_, 0).data(Qt::UserRole).toString();
				const std::string id = id_str.toStdString();
				if (reorder_cb && !id.empty()) {
					anim_lo_ = std::min(drag_row_, target);
					anim_hi_ = std::max(drag_row_, target) - 1;
					anim_dir_ = (target > drag_row_) ? +1 : -1;
					if (!anim_timer_.isValid())
						anim_timer_.start();
					else
						anim_timer_.restart();
					reorder_cb(id, target);
					drag_pending = true;
				}
				drag_row_ = target;
			}
		}
		viewport()->update();
		return;
	}
	// Ohne Buttons: Cursor über Handle-Spalte = OpenHand
	if (!(event->buttons() & Qt::LeftButton)) {
		const int row = indexAt(event->pos()).row();
		set_hover_row(row);
		if (row >= 0) {
			QRect r = visualRect(model()->index(row, 0));
			if (event->pos().x() >= r.right() - 34) {
				viewport()->setCursor(Qt::OpenHandCursor);
			} else {
				viewport()->setCursor(Qt::ArrowCursor);
			}
		} else {
			viewport()->setCursor(Qt::ArrowCursor);
		}
	}
	QListView::mouseMoveEvent(event);
}

void SearchReorderView::mouseReleaseEvent(QMouseEvent *event)
{
	if (in_drag()) {
		// Auch Grip-Presse ohne Drag (Klick auf Handle): keine Selektion committen.
		end_drag();
		event->accept();
		return;
	}
	// Klick außerhalb Handle-Spalte: normale Auswahl, wenn
	// keine Drag-Aktivität in diesem Press/Release-Zyklus.
	// Prüfe dass es ein gültiger, nicht-ausgeblendeter Zeilenklick ist
	// und nicht in der Handle-Spalte
	if (event->button() == Qt::LeftButton) {
		const int row = indexAt(event->pos()).row();
		if (row >= 0 && !isRowHidden(row)) {
			QRect r = visualRect(model()->index(row, 0));
			if (r.isValid() && event->pos().x() < r.right() - 34) {
				// Nicht in der Handle-Spalte → Selektion
				if (select_cb) {
					select_cb(row);
					// Das Popup schließen
					if (hide_popup_cb)
						hide_popup_cb();
					event->accept();
					return;
				}
			}
		}
	}
	QListView::mouseReleaseEvent(event);
}

void SearchReorderView::hideEvent(QHideEvent *event)
{
	if (in_drag())
		end_drag();
	set_hover_row(-1);
	QListView::hideEvent(event);
}

bool SearchReorderView::scroll_one_row_wheel(QWheelEvent *e)
{
	if (e->angleDelta().y() != 0 || e->pixelDelta().y() != 0) {
		QScrollBar *vbar = verticalScrollBar();
		if (vbar && vbar->maximum() > 0) {
			const int pitch = model()->rowCount() > 0 ? sizeHintForRow(0) : 0;
			const int dir = tb::logic::wheel_row_step(e->angleDelta().y(), e->pixelDelta().y(),
								  wheel_pixel_accum_, pitch);
			// Touchpad-Teilstueck: verbrauchen, sonst scrollte QListView pixelweise weiter.
			if (dir == 0) {
				e->accept();
				return true;
			}
			const int vh = viewport()->height();
			// Ermittle die aktuell oberste sichtbare Zeile
			int top_visible = -1;
			for (int i = 0; i < model()->rowCount(); ++i) {
				if (!isRowHidden(i)) {
					const QRect r = visualRect(model()->index(i, 0));
					if (r.isValid() && r.top() >= 0 && r.top() < vh) {
						top_visible = i;
						break;
					}
				}
			}
			if (top_visible >= 0) {
				int next = top_visible + dir;
				while (next >= 0 && next < model()->rowCount() && isRowHidden(next))
					next += dir;
				if (next >= 0 && next < model()->rowCount()) {
					scrollTo(model()->index(next, 0), QAbstractItemView::PositionAtTop);
					// Unter dem ruhenden Cursor liegt jetzt eine andere Zeile.
					set_hover_row(indexAt(viewport()->mapFromGlobal(QCursor::pos())).row());
					e->accept();
					return true;
				}
			}
		}
	}
	return false;
}

void SearchReorderView::wheelEvent(QWheelEvent *e)
{
	if (!scroll_one_row_wheel(e))
		QListView::wheelEvent(e);
}

// ── SearchPopup implementation ─────────────────────────────────────────────

// Outside-Klick schließen: Qt::Tool-Popup hat keine Popup-Grab-Semantik, also
// schließen wir das Popup selbst, wenn ein Klick außerhalb stattfindet. Anders
// als ein natives Qt-Popup verwirft das Plugin den Klick NICHT: er erreicht sein
// Ziel (z. B. einen Section-Kopf), sonst wirkt der erste Klick nach dem Popup
// verschluckt. Ausnahme ist die Such-Combo selbst (Pfeil/Feld): dort schaltet
// der Klick das Popup nur zu — durchgereicht wuerde die Combo es sofort wieder
// oeffnen.
// qApp-Filter: Klicks auf Qt-Widgets. Native-Filter: Klicks auf OBS-eigene
// Child-HWNDs (Preview-GL-Window), die Qt nie als Qt-Event sieht.
namespace tb::ui {
class PopupOutsideFilter : public QObject {
public:
	explicit PopupOutsideFilter(QObject *parent) : QObject(parent) {}
	SearchPopup *popup = nullptr;
	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		Q_UNUSED(obj);
		if (popup && popup->isVisible() && ev->type() == QEvent::MouseButtonPress) {
			auto *me = static_cast<QMouseEvent *>(ev);
			const QPoint gp = me->globalPosition().toPoint();
			if (!popup->geometry().contains(gp)) {
				const bool on_anchor = popup->anchorContains(gp);
				popup->hide();
				return on_anchor; // nur der Klick auf die Combo wird verworfen
			}
		}
		return false;
	}
};

#ifdef Q_OS_WIN
class PopupNativePressFilter : public QAbstractNativeEventFilter {
public:
	SearchPopup *popup = nullptr;
	bool nativeEventFilter(const QByteArray &eventType, void *message, qint64 *result) override
	{
		Q_UNUSED(result);
		if (eventType != "windows_generic_MSG" || !popup || !popup->isVisible())
			return false;
		MSG *msg = static_cast<MSG *>(message);
		if (msg->message != WM_LBUTTONDOWN)
			return false;
		// Inhaberschaft statt Koordinaten: msg->pt ist nicht zuverlässig screen —
		// ges delivered messages (PostMessage/Harness) liefern Client-Koordinaten.
		// Klicks INSSEN des Popup-HWND (Qt child-widgets teilen das Top-Level-HWND)
		// sind innen; alles andere auf fremden HWNDs ist Outside.
		HWND popupHwnd = reinterpret_cast<HWND>(popup->winId());
		if (msg->hwnd == popupHwnd || GetAncestor(msg->hwnd, GA_ROOT) == popupHwnd)
			return false;
		// Klick auf die Such-Combo: der qApp-Filter schliesst und verwirft ihn
		// (Umschalten). Hier schon zu schliessen liesse die Combo das Popup im
		// selben Klick wieder oeffnen.
		if (popup->anchorContains(QCursor::pos()))
			return false;
		tb_log("native outside press (hwnd) -> hide");
		popup->hide();
		// Nicht konsumieren — der Klick soll sein Ziel (OBS-Preview, Dock-Widget)
		// normal erreichen.
		return false;
	}
};
#endif
} // namespace tb::ui

SearchPopup::SearchPopup(QWidget *parent)
	: QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
	setObjectName(QStringLiteral("tbSearchPopup"));
	setAttribute(Qt::WA_StyledBackground, true);
	// Qt::Popup würde bei FocusOut schließen (Qt 6.11 + RawInput: Mouse-Hover
	// erzeugt FocusOut → Popup schließt bei Hover). Qt::Tool hat
	// keine diese Auto-Close-Semantik; Outside-Klick schließen implementieren
	// wir selbst (PopupOutsideFilter).
	setAttribute(Qt::WA_ShowWithoutActivating, true);
	// Die Filter leben genau so lange wie das Popup (kein statisches QObject,
	// das erst nach QApplication zerstoert wuerde).
	outside_filter_ = new tb::ui::PopupOutsideFilter(this);
#ifdef Q_OS_WIN
	native_press_ = std::make_unique<tb::ui::PopupNativePressFilter>();
#endif
}

bool SearchPopup::anchorContains(const QPoint &global_pos) const
{
	if (!anchor_ || !anchor_->isVisible())
		return false;
	return QRect(anchor_->mapToGlobal(QPoint(0, 0)), anchor_->size()).contains(global_pos);
}

void SearchPopup::showEvent(QShowEvent *event)
{
	outside_filter_->popup = this;
	qApp->installEventFilter(outside_filter_);
#ifdef Q_OS_WIN
	native_press_->popup = this;
	qApp->installNativeEventFilter(native_press_.get());
	// WA_ShowWithoutActivating hält das Popup nie aktiviert — es bleibt unter
	// anderen Topmost-Fenstern (Rainmeter/Overlay) und Klicks/Hover laufen dort
	// ins Leere. Explizit über alle Topmost-Fenster heben.
	SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, 0, 0, 0, 0,
		     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
	QWidget::showEvent(event);
}

void SearchPopup::setView(SearchReorderView *view)
{
	view_ = view;
	if (view_) {
		view_->setParent(this);
		// Layout für den View
		auto *lay = new QVBoxLayout(this);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		lay->addWidget(view_);
	}
}

void SearchPopup::hideEvent(QHideEvent *event)
{
	outside_filter_->popup = nullptr;
	qApp->removeEventFilter(outside_filter_);
#ifdef Q_OS_WIN
	native_press_->popup = nullptr;
	qApp->removeNativeEventFilter(native_press_.get());
#endif
	QWidget::hideEvent(event);
}

SearchPopup::~SearchPopup()
{
	// Sichtbar zerstoert (Dock/OBS schliesst): ~QWidget versteckt erst nach dem
	// SearchPopup-Teil, hideEvent laeuft dann nicht mehr -> Filter hier
	// abmelden, sonst bleiben sie an qApp.
	if (outside_filter_->popup == this) {
		outside_filter_->popup = nullptr;
		if (qApp)
			qApp->removeEventFilter(outside_filter_);
	}
#ifdef Q_OS_WIN
	if (native_press_->popup == this) {
		native_press_->popup = nullptr;
		if (qApp)
			qApp->removeNativeEventFilter(native_press_.get());
	}
#endif
}

void SearchPopup::mousePressEvent(QMouseEvent *event)
{
	// Qt liefert synthetic/Popup-level-Presses ans Popup-Widget statt ans View-
	// viewport — Presse weiterleiten, damit Drag-Reorder & Auswahl funktionieren.
	if (view_) {
		QMouseEvent fwd(QEvent::MouseButtonPress, view_->viewport()->mapFromGlobal(mapToGlobal(event->pos())),
				mapToGlobal(event->pos()), event->button(), event->buttons(), event->modifiers());
		QApplication::sendEvent(view_->viewport(), &fwd);
	}
	QWidget::mousePressEvent(event);
}

void SearchPopup::mouseReleaseEvent(QMouseEvent *event)
{
	if (view_) {
		QMouseEvent fwd(QEvent::MouseButtonRelease, view_->viewport()->mapFromGlobal(mapToGlobal(event->pos())),
				mapToGlobal(event->pos()), event->button(), event->buttons(), event->modifiers());
		QApplication::sendEvent(view_->viewport(), &fwd);
	}
	QWidget::mouseReleaseEvent(event);
}

void SearchPopup::mouseMoveEvent(QMouseEvent *event)
{
	if (view_) {
		QMouseEvent fwd(QEvent::MouseMove, view_->viewport()->mapFromGlobal(mapToGlobal(event->pos())),
				mapToGlobal(event->pos()), event->button(), event->buttons(), event->modifiers());
		QApplication::sendEvent(view_->viewport(), &fwd);
	}
	QWidget::mouseMoveEvent(event);
}

void SearchPopup::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) {
		hide();
		event->accept();
		return;
	}
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
		// Enter: erste sichtbare Zeile auswählen
		if (view_ && view_->model()) {
			for (int i = 0; i < view_->model()->rowCount(); ++i) {
				if (!view_->isRowHidden(i)) {
					if (view_->select_cb)
						view_->select_cb(i);
					break;
				}
			}
		}
		hide();
		event->accept();
		return;
	}
	QWidget::keyPressEvent(event);
}

// ── SearchCombo implementation ────────────────────────────────────────────

SearchCombo::SearchCombo(QWidget *parent) : QComboBox(parent) {}

void SearchCombo::setSearchPopup(SearchPopup *popup)
{
	search_popup_ = popup;
	if (search_popup_)
		search_popup_->setAnchor(this);
	// Editierbare Combo: der Fokus liegt auf der Combo (Fokus-Proxy), die Tasten
	// erreichen das Feld ueber sie — beide beobachten.
	installEventFilter(this);
	if (lineEdit())
		lineEdit()->installEventFilter(this);
}

bool SearchCombo::eventFilter(QObject *watched, QEvent *event)
{
	// Esc im Suchfeld schliesst das offene Popup wie Esc im Popup selbst; der
	// getippte Filtertext bleibt stehen. ShortcutOverride annehmen, damit kein
	// Fenster-Shortcut die Taste vorher abfaengt.
	if ((watched == this || watched == lineEdit()) && search_popup_ && search_popup_->isVisible() &&
	    (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
	    static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape &&
	    static_cast<QKeyEvent *>(event)->modifiers() == Qt::NoModifier) {
		event->accept();
		if (event->type() == QEvent::KeyPress)
			hidePopup();
		return true;
	}
	return QComboBox::eventFilter(watched, event);
}

void SearchCombo::showPopup()
{
	if (!search_popup_)
		return;
	// Popup buendig unter der sichtbaren inset-Bar (x/Breite der Bar);
	// die obere Popup-Kante liegt auf der Bar-Unterkante (kein Doppelrand).
	const QRect bar_rect = tb_inset_bar_global_rect(this);
	const QPoint top_left(bar_rect.left(), bar_rect.bottom());
	const int popup_w = bar_rect.width();
	// Höhe: sizeHint des Views, max 300px
	SearchReorderView *view = search_popup_->view();
	// Qt fuehrt verzoegerte Layouts nur fuer sichtbare Views aus. Das versteckte
	// View hat zuletzt QComboBox::changeEvent (FontChange) mitten im Theme-
	// Re-Polish vermessen, als die Zeilen-QSS noch nicht griff (19 statt 26 px).
	// Vor dem Oeffnen mit dem fertigen Style neu vermessen.
	if (view) {
		view->apply_native_margins();
		view->doItemsLayout();
	}
	int popup_h = 200;
	if (view && view->sizeHint().isValid())
		popup_h = qMin(view->sizeHint().height(), 300);
	else if (view && view->model())
		popup_h = qMin(view->model()->rowCount() * tb_icon_sz(this), 300);

	search_popup_->setGeometry(top_left.x(), top_left.y(), popup_w, popup_h);
	search_popup_->show();
	search_popup_->raise();
	search_popup_->setFocus();
}

void SearchCombo::hidePopup()
{
	if (search_popup_)
		search_popup_->hide();
}
