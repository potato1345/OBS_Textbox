/*
 * tb-row-sort.hpp — Sortier-Animation der Regelzeilen einer Karten-Section.
 */

#pragma once

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>

#include <functional>
#include <unordered_map>
#include <vector>

class QLayout;
class QVBoxLayout;
class QWidget;

namespace tb::ui {

/* Sortier-Animation der Regelzeilen (SPEZIFISCHE / GENERELLE CSS-REGELN) —
 * gleiches Verhalten wie SearchReorderView: die gezogene Zeile folgt dem
 * Cursor, die ueberholten Zeilen gleiten per ease-out cubic (140 ms) in ihren
 * neuen Platz; beim Loslassen rastet die gezogene Zeile in ihren Slot ein.
 * Waehrend des Drags bleibt die Layout-Reihenfolge unveraendert — nur die
 * Widgets der Zeilen werden vertikal versetzt (QWidget::move relativ zur
 * Layout-Geometrie der Zeile). Erst beim Loslassen ruft commit(target) die
 * bestehende Umordnungs-Logik (Vektoren + takeAt/insertItem) genau EINMAL auf,
 * danach ist die gespeicherte Reihenfolge = die angezeigte.
 * Zeilen = Sub-Layouts des Section-Layouts ab first_row (Index 0 = Kopfbar).
 * Keine Farbaenderung — nur Positionen (Regel: keine Hover-/Press-Farbe). */
class RowSortAnimator : public QObject {
public:
	RowSortAnimator(QWidget *frame, QVBoxLayout *layout, int first_row);

	bool active() const { return active_; }

	// Drag-Start: Zeile mit `handle` finden, Basis-Geometrien erfassen.
	bool begin(QWidget *handle, double global_y);

	// Cursor-Folge + Zielslot; ueberholte Zeilen gleiten in ihre neue Reihe.
	void move(double global_y);

	// Loslassen: Umordnung genau einmal committen, dann die gezogene Zeile
	// (und noch laufende Zeilen) aus ihrer sichtbaren Position einrasten.
	void finish(const std::function<void(int)> &commit);

private:
	struct Row {
		QLayout *lay = nullptr;
		int base_top = 0;
		int h = 0;
		std::vector<QWidget *> ws;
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
