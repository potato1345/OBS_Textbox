/*
 * tb-combos.cpp — Combo-/Completer-Popup-Helfer (siehe tb-combos.hpp).
 */

#include "tb-combos.hpp"
#include "../textbox-palette.hpp"

#include <QAbstractItemView>
#include <QCompleter>
#include <QEvent>
#include <QScreen>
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

void tb_style_completer_popup(QCompleter *c)
{
	if (c && c->popup())
		c->popup()->setStyleSheet(tb_palette::popup_qss());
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
