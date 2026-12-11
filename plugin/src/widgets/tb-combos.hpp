/*
 * tb-combos.hpp — Combo-Popups buendig an der sichtbaren Bar und in voller
 * Eintragsbreite; Completer-Popups in den Dock-Farben.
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

/* Die Header-Combos sitzen randlos (tbInBar) in einer gerahmten
 * tbInsetBar, die per QSS-Rahmen 1 px eingerueckt ist. Popups richten sich an
 * der SICHTBAREN Bar aus (x/Breite), sonst stuende der Popup-Rand 1 px versetzt. */
QRect tb_inset_bar_global_rect(const QWidget *combo);

struct NativeRowMetrics;
NativeRowMetrics tb_native_row_metrics(QComboBox *ref);

/* QCompleter-Popups sind parentlose Top-Level-Listen (Qt setzt sie in
 * setPopup auf parent = nullptr) und erben das Dock-QSS daher nicht — sie
 * bekommen dieselben Popup-Rollen als eigenes Stylesheet. Mit native_ref sitzen
 * ihre Zeilen wie im nativen Drop-down dieser Combo (Hoehe, Abstaende). */
void tb_style_completer_popup(QCompleter *c, QComboBox *native_ref = nullptr);

/* Zeilenmasse eines nativ (vom OBS-Theme) gestylten Combo-Popups: Zeilenhoehe,
 * Text-Einzug in der Zeile und Abstand der Zeilen zur Aussenkante der Liste
 * (Rahmen + padding). Das selbst gemalte Karten-Suche-Popup uebernimmt sie,
 * damit seine Zeilen wie native Drop-down-Zeilen sitzen (jede Dichte). Alles 0,
 * wenn ref keine Eintraege hat. */
struct NativeRowMetrics {
	int height = 0;
	int text_inset = 0;
	int inner_x = 0;
	int inner_y = 0;
};

/* Zeilen einer Completer-Liste wie im nativen Drop-down von ref: Hoehe und
 * Text-Einzug von dort, Flaeche/Markierung malt der Style mit den ::item-Regeln
 * des OBS-Themes. */
class NativeRowDelegate : public QStyledItemDelegate {
public:
	NativeRowDelegate(QComboBox *ref, QObject *parent);
	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
	void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
	QPointer<QComboBox> ref_;
};

/* Schmale Combos mit fester Breite (Typ der CSS-Regel, ~55 px): Qt bemisst die
 * Popup-Breite nach der Textbreite, ohne Item-Padding/-Margin aus Theme- und
 * Popup-QSS — die Eintraege wurden zu "T…t"/"…" elidiert. Beim Einblenden wird
 * der Popup-Container auf die tatsaechliche Item-Breite (Delegate-sizeHint inkl.
 * QSS-Box) plus Rahmen/Padding verbreitert, links buendig an der Combo und
 * innerhalb des Bildschirms. Nur Geometrie, keine Farben. */
class TbComboPopupFit : public QObject {
public:
	explicit TbComboPopupFit(QComboBox *combo);

protected:
	bool eventFilter(QObject *obj, QEvent *ev) override;

private:
	QPointer<QComboBox> combo_;
};

/* Schnellprofil-Combo: natives QComboBox-Popup, danach buendig an die Bar. */
class BarAlignedCombo : public QComboBox {
public:
	explicit BarAlignedCombo(QWidget *parent = nullptr) : QComboBox(parent) {}

	void showPopup() override;
};

} // namespace tb::ui
