/*
 * tb-combos.hpp — Combo-Popups buendig an der sichtbaren Bar und in voller
 * Eintragsbreite; Completer-Popups in den Dock-Farben.
 */

#pragma once

#include <QComboBox>
#include <QObject>
#include <QPointer>
#include <QRect>

class QCompleter;
class QEvent;
class QWidget;

namespace tb::ui {

/* Die Header-Combos sitzen randlos (tbInBar) in einer gerahmten
 * tbInsetBar, die per QSS-Rahmen 1 px eingerueckt ist. Popups richten sich an
 * der SICHTBAREN Bar aus (x/Breite), sonst stuende der Popup-Rand 1 px versetzt. */
QRect tb_inset_bar_global_rect(const QWidget *combo);

/* QCompleter-Popups sind parentlose Top-Level-Listen (Qt setzt sie in
 * setPopup auf parent = nullptr) und erben das Dock-QSS daher nicht — sie
 * bekommen dieselben Popup-Rollen als eigenes Stylesheet. */
void tb_style_completer_popup(QCompleter *c);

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
