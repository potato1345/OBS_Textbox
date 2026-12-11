/*
 * textbox-search-popup.hpp — Karten-Suche des Docks: Such-Combo, eigenes
 * Popup (statt des QComboBox-Containers) und Sortier-Liste mit Drag-Reorder.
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

// SearchReorderView global (nicht im anon-namespace) — SearchPopup/SearchCombo
// in textbox-dock.hpp referenzieren den Typ; anon-namespace + forward-decl = C2872.
// SearchReorderView — Drag-Reorder im Karten-Suche-Popup.
// Jede Zeile hat rechts ein Drag-Handle (zwei horizontale Striche). Drag startet
// NUR, wenn mousePressEvent in der Handle-Spalte (x >= rect.right() - 34) liegt.
// Klick außerhalb = normale Auswahl.
class SearchReorderView : public QListView {
public:
	explicit SearchReorderView(QWidget *parent = nullptr);
	// Abstand der Zeilen zur Popup-Kante wie im nativen Combo-Popup.
	void apply_native_margins();

	std::function<void(const std::string &, int)> reorder_cb; // (id, target_row)
	std::function<void()> end_cb;                             // Release nach aktivem Drag → save + Rebuild
	std::function<void(int)> select_cb;                       // Klick auf nicht-Handle-Zeile → Auswahl
	std::function<void()> hide_popup_cb;                      // Callback zum Schließen des Popups
	// Zeilenmasse eines nativen Combo-Popups (Hoehe, Text-Einzug, Seitenabstand).
	std::function<tb::ui::NativeRowMetrics()> native_row_cb;
	bool drag_pending = false; // Drag fand statt, Save noch offen
	qreal drag_cursor_y_ = 0;  // Cursor-Y im View während des Drags (Ghost-Folge)
	QElapsedTimer anim_timer_; // Ease-Animation der mitrutschenden Zeilen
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

	// Smooth Scroll — Wheel bewegt genau eine sichtbare Zeile,
	// springt nicht über ausgeblendete (Suchfilter) Zeilen hinweg.
	// Gibt true zurück wenn gescrollt + accept, sonst false.
	bool scroll_one_row_wheel(QWheelEvent *e);
	void wheelEvent(QWheelEvent *e) override;

private:
	// Einziger Abbau des Drag-Zustands (Release, verlorenes Release, Popup
	// versteckt): blieb ein Teil stehen, malte paintEvent die gezogene Zeile
	// weiter am Cursor (Ghost) und der naechste Klick galt als Drop.
	void end_drag();
	bool in_drag() const { return drag_row_ >= 0 || drag_active_ || drag_pending; }
	// Markierte Zeile wie in nativen Drop-down-Listen: die Zeile unter dem Cursor.
	void set_hover_row(int row);

	int drag_row_ = -1;
	int hover_row_ = -1;
	int wheel_pixel_accum_ = 0; // Touchpad-pixelDelta bis zur naechsten Zeile
	QPoint drag_press_pos_;
	bool drag_active_ = false;
};

/**
 * SearchPopup — plugin-eigener Qt::Popup-Ersatz für das Karten-Suche-Popup.
 * Ersetzt das QComboBox-interne QComboBoxPrivateContainer, das in Qt 6.11
 * Mouse-Hover- und Wheel-Events verschluckt.
 */
class SearchPopup : public QWidget {
	Q_OBJECT
public:
	explicit SearchPopup(QWidget *parent = nullptr);
	// Meldet die Outside-Klick-Filter ab, falls das Popup sichtbar zerstoert
	// wird (dann laeuft kein hideEvent mehr -> sonst bliebe der Native-Filter
	// an qApp haengen und zeigte auf freigegebenen Speicher).
	~SearchPopup() override;
	void setView(SearchReorderView *view);
	SearchReorderView *view() const { return view_; }
	// Combo, die das Popup oeffnet: ein Klick darauf schaltet das Popup nur um
	// (schliessen + Klick verwerfen), jeder andere Outside-Klick erreicht sein Ziel.
	void setAnchor(QWidget *anchor) { anchor_ = anchor; }
	bool anchorContains(const QPoint &global_pos) const;

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void hideEvent(QHideEvent *event) override; // Outside-Klick-Filter abmelden
	void showEvent(QShowEvent *event) override; // Outside-Klick-Filter + Topmost
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;

private:
	SearchReorderView *view_ = nullptr;
	QPointer<QWidget> anchor_;
	// Outside-Klick-Filter gehoeren dem Popup (Kind-Objekt bzw. unique_ptr):
	// installiert nur, solange es sichtbar ist.
	tb::ui::PopupOutsideFilter *outside_filter_ = nullptr;
#ifdef Q_OS_WIN
	std::unique_ptr<tb::ui::PopupNativePressFilter> native_press_;
#endif
};

/**
 * SearchCombo — QComboBox-Subklasse, die showPopup/hidePopup überschreibt,
 * um einen plugin-eigenen SearchPopup statt des QComboBox-Popup-Containers zu öffnen.
 */
class SearchCombo : public QComboBox {
	Q_OBJECT
public:
	explicit SearchCombo(QWidget *parent = nullptr);
	void setSearchPopup(SearchPopup *popup);

	// Qt-Basis: showPopup/hidePopup sind öffentliche Slots — Override öffentlich,
	// damit textEdited-Lambda + hide_popup_cb sie aufrufen können (sonst MSVC C2248).
	void showPopup() override;
	void hidePopup() override;

protected:
	// Esc im Suchfeld: Der Tastaturfokus bleibt beim Tippen im Feld (das Popup
	// wird nie aktiviert), SearchPopup::keyPressEvent sieht die Taste also nicht.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	SearchPopup *search_popup_ = nullptr;
};
