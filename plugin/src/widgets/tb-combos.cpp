/*
 * tb-combos.cpp — Combo-/Completer-Popup-Helfer (siehe tb-combos.hpp).
 */

#include "tb-combos.hpp"
#include "../textbox-palette.hpp"

#include <QAbstractItemView>
#include <QApplication>
#include <QPainter>
#include <QCompleter>
#include <QEvent>
#include <QScreen>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QVariant>

namespace tb::ui {

QRect tb_inset_bar_global_rect(const QWidget *combo)
{
	const QWidget *bar = combo ? combo->parentWidget() : nullptr;
	if (!bar || !bar->property("tbInsetBar").toBool())
		bar = combo;
	if (!bar)
		return QRect();
	return QRect(bar->mapToGlobal(QPoint(0, 0)), bar->size());
}

void tb_style_completer_popup(QCompleter *c, QComboBox *native_ref)
{
	if (!c || !c->popup())
		return;
	QString qss = tb_palette::popup_qss();
	if (native_ref) {
		// Nativer Abstand = Rahmen + padding; popup_qss bringt 1 px Rahmen mit.
		const NativeRowMetrics m = tb_native_row_metrics(native_ref);
		qss += QStringLiteral("QAbstractItemView { padding: %1px %2px; }")
			       .arg(qMax(0, m.inner_y - 1))
			       .arg(qMax(0, m.inner_x - 1));
		if (!dynamic_cast<NativeRowDelegate *>(c->popup()->itemDelegate()))
			c->popup()->setItemDelegate(new NativeRowDelegate(native_ref, c->popup()));
	}
	c->popup()->setStyleSheet(qss);
}

NativeRowDelegate::NativeRowDelegate(QComboBox *ref, QObject *parent) : QStyledItemDelegate(parent), ref_(ref) {}

QSize NativeRowDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	QSize s = QStyledItemDelegate::sizeHint(option, index);
	const int h = tb_native_row_metrics(ref_).height;
	if (h > 0)
		s.setHeight(h);
	return s;
}

void NativeRowDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
	QStyleOptionViewItem opt = option;
	initStyleOption(&opt, index);
	const QString text = opt.text;
	opt.text.clear();
	const QWidget *w = opt.widget;
	QStyle *st = w ? w->style() : QApplication::style();
	st->drawControl(QStyle::CE_ItemViewItem, &opt, painter, w);
	const int inset = qMax(4, tb_native_row_metrics(ref_).text_inset);
	const QRect tr = opt.rect.adjusted(inset, 0, -inset, 0);
	painter->save();
	painter->setFont(opt.font);
	painter->setPen((opt.state & QStyle::State_Selected) ? tb_palette::selection_fg() : tb_palette::item_fg());
	painter->drawText(tr, Qt::AlignVCenter | Qt::AlignLeft,
			  opt.fontMetrics.elidedText(text, Qt::ElideRight, tr.width()));
	painter->restore();
}

NativeRowMetrics tb_native_row_metrics(QComboBox *ref)
{
	NativeRowMetrics m;
	QAbstractItemView *v = ref ? ref->view() : nullptr;
	if (!v || ref->count() == 0)
		return m;
	// Ungezeigt ist die Liste noch nicht gepolisht: ohne Polish fehlen die
	// Theme-Abstaende (QSS-padding der Liste und der Zeilen).
	v->ensurePolished();
	m.height = v->sizeHintForRow(0);
	QStyleOptionViewItem opt;
	opt.initFrom(v);
	opt.rect = QRect(0, 0, 200, qMax(1, m.height));
	opt.index = ref->model()->index(0, ref->modelColumn());
	opt.features |= QStyleOptionViewItem::HasDisplay;
	opt.text = ref->itemText(0);
	const QRect text_rect = v->style()->subElementRect(QStyle::SE_ItemViewItemText, &opt, v);
	// Der Combo-Delegate (QItemDelegate) setzt den Text zusaetzlich um seinen
	// Textrand (Fokusrahmen + 1) ein.
	const int text_margin = v->style()->pixelMetric(QStyle::PM_FocusFrameHMargin, nullptr, v) + 1;
	m.text_inset = qMax(0, text_rect.left() - opt.rect.left()) + text_margin;
	// Rahmen + QSS-padding der Liste: Qt legt den Viewport um beide ein.
	if (v->viewport()) {
		m.inner_x = v->viewport()->x();
		m.inner_y = v->viewport()->y();
	}
	return m;
}

TbComboPopupFit::TbComboPopupFit(QComboBox *combo) : QObject(combo), combo_(combo)
{
	if (QWidget *container = combo->view() ? combo->view()->parentWidget() : nullptr)
		container->installEventFilter(this);
}

bool TbComboPopupFit::eventFilter(QObject *obj, QEvent *ev)
{
	if (ev->type() != QEvent::Show || !combo_)
		return false;
	auto *container = qobject_cast<QWidget *>(obj);
	QAbstractItemView *view = combo_->view();
	if (!container || !view || !view->viewport())
		return false;
	const int chrome = container->width() - view->viewport()->width();
	const int need = view->sizeHintForColumn(0) + chrome;
	if (need <= container->width())
		return false;
	QRect g = container->geometry();
	g.setWidth(need);
	if (const QScreen *scr = container->screen()) {
		const QRect avail = scr->availableGeometry();
		if (g.right() > avail.right())
			g.moveRight(avail.right());
	}
	container->setGeometry(g);
	return false;
}

void BarAlignedCombo::showPopup()
{
	QComboBox::showPopup();
	QWidget *popup = view() ? view()->window() : nullptr;
	const QRect bar = tb_inset_bar_global_rect(this);
	if (!popup || popup == window() || !bar.isValid())
		return;
	QRect g = popup->geometry();
	g.moveLeft(bar.left());
	// Nur auf Bar-Breite ziehen, wenn der Inhalt nicht breiter ist (kein Abschneiden).
	if (g.width() <= bar.width() + 2)
		g.setWidth(bar.width());
	popup->setGeometry(g);
}

} // namespace tb::ui
