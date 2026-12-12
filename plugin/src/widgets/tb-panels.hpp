/*
 * tb-panels.hpp — card area of the dock and scroll pages of the main dialogs.
 */

#pragma once

#include <QFrame>
#include <QMargins>
#include <QScrollArea>
#include <QString>

class QPaintEvent;
class QVBoxLayout;

namespace tb::ui {

// QScrollArea::minimumSizeHint() = qMax(widget minimumSizeHint, own minimum): with
// widgetResizable=true this propagates the content minimum up into the dialog, which then
// grows beyond the screen height. The subclass caps the minimum.
class CappedScrollArea : public QScrollArea {
public:
	explicit CappedScrollArea(QWidget *parent = nullptr) : QScrollArea(parent) { setMinimumSize(0, 0); }
	QSize minimumSizeHint() const override { return QSize(0, 0); }
};

/* Pages of the main dialogs (settings tabs, data archive rail)
 * each sit in their own scroll area, like the OBS settings pages.
 * Returns the scroll area; out_layout is the layout of the page content. */
QScrollArea *tb_make_dialog_page(const QString &obj_name, const QMargins &margins, QVBoxLayout *&out_layout);

/* Card area between the header and toolbar bands. Fill
 * (card_bg) in the card alignment (properties tbFluchtL/tbFluchtR = left/right
 * pixel column, panel-local, set by apply_top_row_margins). The
 * bands span the full dock width, the side frame comes from the
 * OBS dock frame (SVG: inner area without its own outline) — no side
 * lines in the card alignment. paintEvent only, layout unchanged. */
class CardFramePanel : public QFrame {
public:
	explicit CardFramePanel(QWidget *parent = nullptr) : QFrame(parent) {}

protected:
	void paintEvent(QPaintEvent *event) override;
};

} // namespace tb::ui
