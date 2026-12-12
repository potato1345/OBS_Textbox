/*
 * textbox-search-popup.hpp — card search of the dock: search combo, own
 * popup (instead of the QComboBox container) and sort list with drag reorder.
 */

#pragma once

#include <QComboBox>
#include <QElapsedTimer>
#include <QListView>
#include <QPointer>
#include <QWidget>

#include "widgets/tb-combos.hpp"

#include <functional>
#include <memory>
#include <string>

class QEvent;
class QHideEvent;
class QKeyEvent;
class QMouseEvent;
class QPaintEvent;
class QShowEvent;
class QWheelEvent;

namespace tb::ui {
class PopupOutsideFilter;
#ifdef Q_OS_WIN
class PopupNativePressFilter;
#endif
} // namespace tb::ui

// SearchReorderView is global (not in the anonymous namespace) — SearchPopup/SearchCombo
// in textbox-dock.hpp reference the type; anonymous namespace + forward declaration =
// C2872. SearchReorderView — drag reorder in the card search popup. Each row has a drag
// handle on the right (two horizontal bars). A drag ONLY starts if mousePressEvent lies
// in the handle column (x >= rect.right() - 34). A click outside = normal selection.
class SearchReorderView : public QListView {
public:
	explicit SearchReorderView(QWidget *parent = nullptr);
	// Distance of the rows to the popup edge as in the native combo popup.
	void apply_native_margins();

	std::function<void(const std::string &, int)> reorder_cb; // (id, target_row)
	std::function<void()> end_cb;                             // release after an active drag → save + rebuild
	std::function<void(int)> select_cb;                       // click on a non-handle row → selection
	std::function<void()> hide_popup_cb;                      // callback to close the popup
	// Row metrics of a native combo popup (height, text indent, side distance).
	std::function<tb::ui::NativeRowMetrics()> native_row_cb;
	bool drag_pending = false; // a drag happened, save still pending
	qreal drag_cursor_y_ = 0;  // cursor Y in the view during the drag (ghost follows)
	QElapsedTimer anim_timer_; // ease animation of the rows sliding along
	int anim_lo_ = -1, anim_hi_ = -1, anim_dir_ = 0;

protected:
	void showEvent(QShowEvent *event) override;
	bool eventFilter(QObject *obj, QEvent *ev) override;
	void paintEvent(QPaintEvent *) override;
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void leaveEvent(QEvent *event) override;

	// Smooth scroll — the wheel moves exactly one visible row, does not jump over hidden
	// (search filter) rows. Returns true if scrolled + accepted, otherwise false.
	bool scroll_one_row_wheel(QWheelEvent *e);
	void wheelEvent(QWheelEvent *e) override;

private:
	// The only teardown of the drag state (release, lost release, popup hidden): if a
	// part stayed, paintEvent kept painting the dragged row at the cursor (ghost) and the
	// next click counted as a drop.
	void end_drag();
	bool in_drag() const { return drag_row_ >= 0 || drag_active_ || drag_pending; }
	// Selected row as in native drop-down lists: the row under the cursor.
	void set_hover_row(int row);

	int drag_row_ = -1;
	int hover_row_ = -1;
	int wheel_pixel_accum_ = 0; // touchpad pixelDelta up to the next row
	QPoint drag_press_pos_;
	bool drag_active_ = false;
};

/**
 * SearchPopup — the plugin's own Qt::Popup replacement for the card search popup.
 * Replaces the QComboBox-internal QComboBoxPrivateContainer, which in Qt 6.11
 * swallows mouse hover and wheel events.
 */
class SearchPopup : public QWidget {
	Q_OBJECT
public:
	explicit SearchPopup(QWidget *parent = nullptr);
	// Unregisters the outside click filters if the popup is destroyed while visible (then
	// no hideEvent runs any more -> otherwise the native filter would stay attached to
	// qApp and point to freed memory).
	~SearchPopup() override;
	void setView(SearchReorderView *view);
	SearchReorderView *view() const { return view_; }
	// Combo that opens the popup: a click on it only toggles the popup (close + discard
	// the click), every other outside click reaches its target.
	void setAnchor(QWidget *anchor) { anchor_ = anchor; }
	bool anchorContains(const QPoint &global_pos) const;

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void hideEvent(QHideEvent *event) override; // unregister the outside click filters
	void showEvent(QShowEvent *event) override; // outside click filters + topmost
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;

private:
	SearchReorderView *view_ = nullptr;
	QPointer<QWidget> anchor_;
	// The outside click filters belong to the popup (child object or unique_ptr):
	// installed only while it is visible.
	tb::ui::PopupOutsideFilter *outside_filter_ = nullptr;
#ifdef Q_OS_WIN
	std::unique_ptr<tb::ui::PopupNativePressFilter> native_press_;
#endif
};

/**
 * SearchCombo — QComboBox subclass that overrides showPopup/hidePopup
 * to open the plugin's own SearchPopup instead of the QComboBox popup container.
 */
class SearchCombo : public QComboBox {
	Q_OBJECT
public:
	explicit SearchCombo(QWidget *parent = nullptr);
	void setSearchPopup(SearchPopup *popup);

	// Qt base: showPopup/hidePopup are public slots — the override is public so the
	// textEdited lambda + hide_popup_cb can call them (otherwise MSVC C2248).
	void showPopup() override;
	void hidePopup() override;

protected:
	// Esc in the search field: the keyboard focus stays in the field while typing (the
	// popup is never activated), so SearchPopup::keyPressEvent does not see the key.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	SearchPopup *search_popup_ = nullptr;
};
