/*
 * tb-row-sort.hpp — sort animation of the rule rows of a card section.
 */

#pragma once

#include <QElapsedTimer>
#include <QLayout>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <unordered_map>
#include <vector>

class QVBoxLayout;

namespace tb::ui {

/* Sort animation of the rule rows (SPECIFIC / GENERAL CSS RULES) —
 * same behavior as SearchReorderView: the dragged row follows the
 * cursor, the overtaken rows glide into their new place with ease-out cubic
 * (140 ms); on release the dragged row snaps into its slot.
 * During the drag the layout order stays unchanged — only the
 * row widgets are offset vertically (QWidget::move relative to the
 * row's layout geometry). Only on release does commit(target) call the
 * existing reorder logic (vectors + takeAt/insertItem) exactly ONCE;
 * afterwards the stored order = the displayed one.
 * Rows = sub-layouts of the section layout from first_row (index 0 = header bar).
 * No color change — positions only (rule: no hover/press color). */
class RowSortAnimator : public QObject {
public:
	RowSortAnimator(QWidget *frame, QVBoxLayout *layout, int first_row);

	bool active() const { return active_; }

	// Drag start: find the row with `handle`, capture the base geometries.
	bool begin(QWidget *handle, double global_y);

	// Follow the cursor + target slot; overtaken rows glide into their new row.
	void move(double global_y);

	// Release: commit the reorder exactly once, then snap the dragged row (and rows still
	// moving) from their visible position.
	void finish(const std::function<void(int)> &commit);

	// Cancel (Esc, OBS inactive, handle hidden/deleted): commit nothing, all rows glide
	// back into their unchanged slots.
	void cancel();

private:
	// QPointer: a row can be deleted while snapping (rule removed, card rebuilt) — then
	// do not touch it any more.
	struct Row {
		QPointer<QLayout> lay;
		int base_top = 0;
		int h = 0;
		std::vector<QPointer<QWidget>> ws;
		double from = 0, to = 0, cur = 0;
		qint64 t0 = 0;
	};

	std::vector<int> order_for(int target) const;
	void tick();
	void snap_all();
	void apply();

	QWidget *frame_;
	QVBoxLayout *layout_;
	int first_;
	std::vector<Row> rows_;
	std::unordered_map<QWidget *, int> rel_y_;
	int drag_ = -1;
	int target_ = -1;
	int spacing_ = 0;
	double press_y_ = 0;
	bool active_ = false;
	QElapsedTimer clock_;
	QTimer timer_;
};

} // namespace tb::ui
