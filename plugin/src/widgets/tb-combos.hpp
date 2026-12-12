/*
 * tb-combos.hpp — combo popups flush with the visible bar and at full
 * entry width; completer popups in the dock colors.
 */

#pragma once

#include <QComboBox>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QStyledItemDelegate>

class QCompleter;
class QEvent;
class QWidget;

namespace tb::ui {

/* The header combos sit borderless (tbInBar) in a framed
 * tbInsetBar that is inset by 1 px via its QSS frame. Popups align to
 * the VISIBLE bar (x/width), otherwise the popup edge would be 1 px off. */
QRect tb_inset_bar_global_rect(const QWidget *combo);

struct NativeRowMetrics;
NativeRowMetrics tb_native_row_metrics(QComboBox *ref);

/* QCompleter popups are parentless top-level lists (Qt sets them to
 * parent = nullptr in setPopup) and therefore do not inherit the dock QSS — they
 * get the same popup roles as their own stylesheet. With native_ref their
 * rows sit like in this combo's native drop-down (height, spacing). */
void tb_style_completer_popup(QCompleter *c, QComboBox *native_ref = nullptr);

/* Row metrics of a combo popup styled natively (by the OBS theme): row height,
 * text indent within the row and distance of the rows to the outer edge of the list
 * (frame + padding). The self-painted card search popup adopts them so
 * its rows sit like native drop-down rows (any density). All 0
 * if ref has no entries. */
struct NativeRowMetrics {
	int height = 0;
	int text_inset = 0;
	int inner_x = 0;
	int inner_y = 0;
};

/* Rows of a completer list as in ref's native drop-down: height and
 * text indent from there, area/selection are painted by the style with the ::item rules
 * of the OBS theme. */
class NativeRowDelegate : public QStyledItemDelegate {
public:
	NativeRowDelegate(QComboBox *ref, QObject *parent);
	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
	QPointer<QComboBox> ref_;
};

/* Narrow combos with a fixed width (type of the CSS rule, ~55 px): Qt sizes the
 * popup width by the text width, without item padding/margin from the theme and
 * popup QSS — the entries were elided to "T…t"/"…". When shown, the
 * popup container is widened to the actual item width (delegate sizeHint incl.
 * QSS box) plus frame/padding, left-aligned with the combo and
 * within the screen. Geometry only, no colors. */
class TbComboPopupFit : public QObject {
public:
	explicit TbComboPopupFit(QComboBox *combo);

protected:
	bool eventFilter(QObject *obj, QEvent *ev) override;

private:
	QPointer<QComboBox> combo_;
};

/* Quick profile combo: native QComboBox popup, then flush with the bar. */
class BarAlignedCombo : public QComboBox {
public:
	explicit BarAlignedCombo(QWidget *parent = nullptr) : QComboBox(parent) {}

	void showPopup() override;
};

} // namespace tb::ui
