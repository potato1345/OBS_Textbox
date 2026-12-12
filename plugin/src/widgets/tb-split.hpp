/*
 * tb-split.hpp — width handles of the rule rows and section frames that
 * paint the continuous handle line themselves.
 */

#pragma once

#include <QGroupBox>
#include <QWidget>

#include <functional>

class QHideEvent;
class QMouseEvent;
class QPaintEvent;

namespace tb::ui {

// SplitHandle — vertical splitter bar between the name field and the value box. Dragging
// left/right sets the width of the left field; the right field takes the rest. The width
// is shared globally per section (rows / CSS rules) so all rows stay exactly the same
// size and the fields do not rearrange on their own.
class SplitHandle : public QWidget {
public:
	SplitHandle(int h, QWidget *parent, std::function<int()> getter, std::function<void(int)> setter);

protected:
	void mousePressEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void paintEvent(QPaintEvent *) override;

private:
	std::function<int()> getter_;
	std::function<void(int)> setter_;
	bool pressed_ = false;
	qreal grab_x_ = 0;
};

/* Section frame with a continuous idle handle line. Paints the normal
 * frame background first, then the handle line; the children (edit fields, handles,
 * drag bars) paint on top afterwards. Only paintEvent is overridden — layout, spacing,
 * margins and size hints stay unchanged. */
class HandleLineWidget : public QWidget {
public:
	explicit HandleLineWidget(QWidget *parent = nullptr) : QWidget(parent) {}

protected:
	void paintEvent(QPaintEvent *event) override;
};

/* Same paint behavior for the styled CSS rule box (QGroupBox with a
 * stylesheet frame): QGroupBox::paintEvent draws frame/background, then
 * the handle line. */
class HandleLineGroupBox : public QGroupBox {
public:
	/* Figma: layout index 0 (header row) is painted as a framed inset bar
	 * (tb_paint_inset_header_bar); rule rows stay without a stripe. */
	explicit HandleLineGroupBox(const QString &title, QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;
};

} // namespace tb::ui
