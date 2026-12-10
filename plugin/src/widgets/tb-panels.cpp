/*
 * tb-panels.cpp — CardFramePanel und Dialog-Seiten (siehe tb-panels.hpp).
 */

#include "tb-panels.hpp"
#include "../textbox-dock-metrics.hpp"
#include "../textbox-palette.hpp"

#include <QPainter>
#include <QVBoxLayout>
#include <QVariant>

namespace tb::ui {

QScrollArea *tb_make_dialog_page(const QString &obj_name, const QMargins &margins, QVBoxLayout *&out_layout)
{
	auto *scroll = new CappedScrollArea();
	scroll->setObjectName(obj_name);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget();
	content->setObjectName(obj_name + QStringLiteral("Content"));
	out_layout = new QVBoxLayout(content);
	out_layout->setContentsMargins(margins);
	out_layout->setSpacing(tb_dialog_metrics::kPageSpacing);
	scroll->setWidget(content);
	return scroll;
}

void CardFramePanel::paintEvent(QPaintEvent *event)
{
	QFrame::paintEvent(event);
	bool ok_l = false;
	bool ok_r = false;
	int l = property("tbFluchtL").toInt(&ok_l);
	int r = property("tbFluchtR").toInt(&ok_r);
	if (!ok_l || !ok_r || l < 0 || r >= width() || r <= l) {
		l = tb_metrics::kCardAnchorL;
		r = width() - tb_metrics::kCardAnchorR - 1;
	}
	if (r <= l)
		return;
	QPainter p(this);
	p.setRenderHint(QPainter::Antialiasing, false);
	p.fillRect(QRect(l, 0, r - l + 1, height()), tb_palette::card_bg());
}

} // namespace tb::ui
