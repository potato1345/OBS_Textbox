/*
 * tb-buttons.hpp — square buttons of the dock, drag handle of the rule rows and
 * height guard against re-polish.
 */

#pragma once

#include <QObject>
#include <QPointer>
#include <QPushButton>

#include <functional>

class QEvent;
class QHideEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QShowEvent;
class QWidget;

namespace tb::ui {

class RowSortAnimator;

struct IconSquareButton : public QPushButton {
	explicit IconSquareButton(int sz, QWidget *parent = nullptr) : QPushButton(parent), sz_(sz) {}
	void set_square_size(int s);
	/* Figma: optional fixed width (drag handle ~20 wide). */
	void set_fixed_w(int w);
	int bw() const { return w_ > 0 ? w_ : sz_; }

protected:
	void showEvent(QShowEvent *e) override;
	void resizeEvent(QResizeEvent *) override;
	void changeEvent(QEvent *e) override;
	void paintEvent(QPaintEvent *) override;
	int sz_;
	int w_ = -1;
};

class DragBar : public IconSquareButton {
public:
	// QPointer: the animator is an older sibling child of the frame and is deleted before
	// the handles when the card is torn down.
	QPointer<RowSortAnimator> sorter;    // set: animated sorting (commit only on release)
	std::function<int()> row_index_cb;   // current index of the handle's row
	std::function<void(int)> drag_to_cb; // absolute: move row to target_row
	std::function<void()> drag_end_cb;   // release -> save + clear highlight
	explicit DragBar(int btn_sz, QWidget *parent = nullptr);
	~DragBar() override;

protected:
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	bool eventFilter(QObject *obj, QEvent *ev) override;

private:
	void finish_drag(); // release: commit the reorder + save
	void cancel_drag(); // Esc, OBS inactive, hidden: rows back, commit nothing
	void end_press();   // shared teardown of filter, cursor and state

	qreal press_global_y_ = 0;
	int start_row_ = -1;
	bool pressed_ = false;
};

/* Keeps the outer height of a widget fixed, even after a
 * (re-)polish of the stylesheet has reset min/max-height (Polish /
 * StyleChange arrive AFTER QStyle::polish). Without this, "To scene"/
 * "Clear" got max < min and QLayout placed them 4 px lower in the slot. */
class FixedHeightGuard : public QObject {
public:
	FixedHeightGuard(QWidget *w, int h);
	void set_height(QWidget *w, int h);

protected:
	bool eventFilter(QObject *obj, QEvent *ev) override;

private:
	int h_;
};

} // namespace tb::ui
