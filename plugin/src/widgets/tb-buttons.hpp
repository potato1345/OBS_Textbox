/*
 * tb-buttons.hpp — Quadrat-Buttons des Docks, Drag-Handle der Regelzeilen und
 * Hoehen-Waechter gegen Re-Polish.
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
	/* Figma: optionale feste Breite (Drag-Handle ~20 breit). */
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
	// QPointer: der Animator ist ein aelteres Geschwister-Kind des Frames und
	// wird beim Abbau der Karte vor den Handles geloescht.
	QPointer<RowSortAnimator> sorter;    // gesetzt: animierte Sortierung (commit erst beim Loslassen)
	std::function<int()> row_index_cb;   // aktueller Index der Zeile des Handles
	std::function<void(int)> drag_to_cb; // absolut: verschiebe Zeile nach target_row
	std::function<void()> drag_end_cb;   // Release -> Save + Highlight lösen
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
	void finish_drag(); // Loslassen: Umordnung committen + speichern
	void cancel_drag(); // Esc, OBS inaktiv, ausgeblendet: Zeilen zurueck, nichts committen
	void end_press();   // gemeinsamer Abbau von Filter, Cursor und Zustand

	qreal press_global_y_ = 0;
	int start_row_ = -1;
	bool pressed_ = false;
};

/* Haelt die Aussenhoehe eines Widgets fest, auch nachdem ein
 * (Re-)Polish des Stylesheets min-/max-height neu gesetzt hat (Polish /
 * StyleChange kommen NACH QStyle::polish an). Ohne das bekamen „Zu Szene"/
 * „Leeren" max < min und QLayout setzte sie im Slot 4 px tiefer. */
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
