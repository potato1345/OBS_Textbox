/*
 * tb-split.hpp — Breite-Anfasser der Regelzeilen und Section-Frames, die die
 * durchgehende Anfasser-Linie selbst malen.
 */

#pragma once

#include <QGroupBox>
#include <QWidget>

#include <functional>

class QHideEvent;
class QMouseEvent;
class QPaintEvent;

namespace tb::ui {

// SplitHandle — senkrechter Splitter-Strich zwischen Name-Feld und Wert-Box.
// Ziehen nach links/rechts stellt die Breite des linken Feldes ein; das rechte
// Feld nimmt den Rest. Die Breite wird pro Abschnitt (Zeilen / CSS-Regeln)
// global geteilt, damit alle Zeilen exakt gleich groß bleiben und sich die
// Felder nicht von alleine umstellen.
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

/* Section-Frame mit durchgehender Idle-Handle-Linie. Malt erst den normalen
 * Frame-Hintergrund, dann die Handle-Linie; die Kinder (Edit-Felder, Handles,
 * DragBars) malen danach darueber. Nur paintEvent overridden — Layout, Spacing,
 * Margins und Groessen-Hints bleiben unveraendert. */
class HandleLineWidget : public QWidget {
public:
	explicit HandleLineWidget(QWidget *parent = nullptr) : QWidget(parent) {}

protected:
	void paintEvent(QPaintEvent *event) override;
};

/* Gleiches Paint-Verhalten fuer die gestylte CSS-Regel-Box (QGroupBox mit
 * Stylesheet-Rahmen): QGroupBox::paintEvent zeichnet Rahmen/Hintergrund, dann
 * die Handle-Linie. */
class HandleLineGroupBox : public QGroupBox {
public:
	/* Figma: Layout-Index 0 (Kopfzeile) wird als gerahmte inset-Bar
	 * gemalt (tb_paint_inset_header_bar); Regelzeilen bleiben ohne Streifen. */
	explicit HandleLineGroupBox(const QString &title, QWidget *parent = nullptr);

protected:
	void paintEvent(QPaintEvent *event) override;
};

} // namespace tb::ui
