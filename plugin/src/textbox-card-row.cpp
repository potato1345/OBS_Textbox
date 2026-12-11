/*
 * textbox-card-row.cpp — Aufbau einer Kartenzeile des Docks (CardRowBuilder).
 * Eine Methode je Block der Karte; Handler, die nach dem Aufbau laufen, fangen
 * das Dock (dock) und den Zeilen-Zustand per Wert.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock.hpp"
#include "textbox-dock-helpers.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-html.hpp"
#include "textbox-palette.hpp"
#include "textbox-scene.hpp"
#include "textbox-state.hpp"
#include "widgets/tb-buttons.hpp"
#include "widgets/tb-combos.hpp"
#include "widgets/tb-row-sort.hpp"
#include "widgets/tb-split.hpp"

#include <obs.h>

#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSet>
#include <QSlider>
#include <QStringList>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tb::ui {

// Eine Regelzeile: Variablenname + Wert-Eingarte (Typ) + Wert-Widget.
struct CssRuleRow {
	QLineEdit *name_edit = nullptr;
	QComboBox *type_combo = nullptr;
	QWidget *value_widget = nullptr;
	QWidget *drag_bar = nullptr;
	QHBoxLayout *row_layout = nullptr;
	std::function<QString()> getter;
};

// Eine SPEZIFISCHE Regelzeile: Label-Chip, Wertfeld und Drag-Handle werden
// immer gemeinsam umsortiert, angehängt und entfernt.
struct RuleRowWidgets {
	QLineEdit *label = nullptr;
	QLineEdit *value = nullptr;
	QWidget *handle = nullptr;
};

// Split-Handles finden die Namensfelder ihrer Sektion über diese Eigenschaft
// (Wert "rows" bzw. "css") statt über den Platzhaltertext.
constexpr char kRuleLabelProp[] = "tbRuleLabel";

// Die Spaltenbreite ist dock-weit geteilt (m_split_rows_px / m_split_css_px):
// live auf die Namensfelder ALLER Karten anwenden, ohne Neuaufbau — vorher
// folgte nur die gezogene Karte, die anderen erst nach einem Rebuild.
void apply_split_width_all(QWidget *list_viewport, const QString &kind, int w)
{
	if (!list_viewport)
		return;
	QSet<QWidget *> frames;
	for (auto *e : list_viewport->findChildren<QLineEdit *>()) {
		if (e->property(kRuleLabelProp).toString() != kind)
			continue;
		if (e->minimumWidth() != w || e->maximumWidth() != w)
			e->setFixedWidth(w);
		if (QWidget *f = e->parentWidget())
			frames.insert(f);
	}
	for (QWidget *f : frames)
		f->update(); // durchgehende Handle-Linie folgt dem neuen Spaltenzentrum
}

// Gemeinsamer Zustand einer Kartenzeile: die Regelzeilen-Listen und die Lambdas,
// die Signal-Handler der Zeile spaeter aufrufen. Kind des Karten-Widgets, lebt
// also so lange wie die Zeile; die Handler halten zusaetzlich eigene Kopien der
// shared_ptr/std::function, die Lebensdauer ist damit dieselbe wie zuvor.
class CardRowContext : public QObject {
public:
	explicit CardRowContext(QObject *parent) : QObject(parent)
	{
		setObjectName(QStringLiteral("tbCardRowContext"));
	}

	std::function<void()> schedule_save;
	std::function<void()> refresh_item;
	std::shared_ptr<bool> rows_collapsed;
	std::shared_ptr<std::vector<RuleRowWidgets>> rule_rows;
	std::function<bool()> collect_rows;
	std::function<RuleRowWidgets(const QString &, const QString &)> add_row_edit;
	std::shared_ptr<bool> css_collapsed;
	std::shared_ptr<QStringList> css_var_model;
	std::function<void(QPushButton *, const QString &)> paint_color_swatch;
	std::shared_ptr<std::vector<CssRuleRow>> css_rows;
	std::function<void(CssRuleRow &, bool)> set_dragged;
	std::function<bool()> collect_css;
	std::function<std::pair<QWidget *, std::function<QString()>>(const QString &, const QString &,
								     const std::function<void()> &)>
		build_value_widget;
	std::function<DragBar *(QLineEdit *)> make_css_drag_bar;
	std::function<void(QComboBox *, QLineEdit *)> wire_css_type_change;
	std::function<void(const QString &, const QString &, const QString &)> make_rule_row;
};

// Baut das Widget einer Karte (ID-Zeile, spezifische Regeln, generelle CSS-Regeln,
// VORLAGE, Aktionen) und haengt es als Item in die Kartenliste. Lebt nur waehrend
// des Aufbaus; alles, was Handler spaeter brauchen, steckt in CardRowContext bzw.
// wird von den Lambdas per Wert gefangen. Die Schritte laufen in fester
// Reihenfolge (Widget-, Fokus- und Layout-Reihenfolge haengen daran).
class CardRowBuilder {
public:
	CardRowBuilder(TextboxDock *dock, const TextboxCard &card, int row) : dock_(dock), card_(card), row_(row) {}
	QListWidgetItem *build();

private:
	void setup_card_widget();
	void build_id_bar();
	void make_card_callbacks();
	void build_rows_section();
	void make_row_editor();
	void fill_rows();
	void build_css_section();
	void make_css_state();
	void make_css_value_widget_factory();
	void make_css_row_parts();
	void make_css_rule_row_factory();
	void fill_css_rows();
	void build_template_group();
	void build_actions();
	void wire_card_buttons();
	QListWidgetItem *finalize_item();

	TextboxDock *const dock_;
	CardRowContext *ctx_ = nullptr;
	const TextboxCard &card_;
	int row_ = 0;
	int btn_sz_ = 0;
	int fh_ = 0;
	QListWidgetItem *item_ = nullptr;
	HandleLineWidget *card_widget_ = nullptr;
	QVBoxLayout *inner_layout_ = nullptr;
	QLineEdit *id_edit_ = nullptr;
	IconSquareButton *style_toggle_btn_ = nullptr;
	IconSquareButton *dup_btn_ = nullptr;
	IconSquareButton *del_btn_ = nullptr;
	std::string card_id_;
	HandleLineGroupBox *rows_frame_ = nullptr;
	QVBoxLayout *rows_layout_ = nullptr;
	RowSortAnimator *rows_sorter_ = nullptr;
	IconSquareButton *row_add_btn_ = nullptr;
	IconSquareButton *row_del_btn_ = nullptr;
	QFrame *style_section_ = nullptr;
	QVBoxLayout *style_layout_ = nullptr;
	HandleLineGroupBox *css_frame_ = nullptr;
	QVBoxLayout *css_layout_ = nullptr;
	RowSortAnimator *css_sorter_ = nullptr;
	QToolButton *lbl_css_ = nullptr;
	IconSquareButton *css_add_btn_ = nullptr;
	IconSquareButton *css_del_btn_ = nullptr;
	QLineEdit *tpl_edit_ = nullptr;
	IconSquareButton *tpl_pick_ = nullptr;
};

QListWidgetItem *CardRowBuilder::build()
{
	setup_card_widget();
	ctx_ = new CardRowContext(card_widget_);
	build_id_bar();
	make_card_callbacks();
	build_rows_section();
	make_row_editor();
	fill_rows();
	build_css_section();
	make_css_state();
	make_css_value_widget_factory();
	make_css_row_parts();
	make_css_rule_row_factory();
	fill_css_rows();
	build_template_group();
	build_actions();
	wire_card_buttons();
	return finalize_item();
}

void CardRowBuilder::setup_card_widget()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	const int btn_sz = tb_bar_h(dock);  // Figma Group 1 (SVG): Chips/Felder 29
	const int fh = tb_bar_h(dock);      // alle Inputs/Dropdowns gleich groß wie die Icon-Buttons
	auto *item = new QListWidgetItem(); // früh deklariert: refresh_item capturen ihn
	// HandleLineWidget statt QWidget — durchgehende Idle-Linie der
	// Breite-Anfasser-Spalte (nur paintEvent, keine Layout-Metrik geaendert).
	auto *card_widget = new HandleLineWidget(dock);
	card_widget->setProperty("tbCardId", QString::fromUtf8(card.id.c_str()));
	card_widget->setMinimumWidth(
		dock->fontMetrics().averageCharWidth() *
		18); // 28*acw (~490 px) waere breiter als der Viewport -> ausgeklappte Karten liefen übers Dock
	// KEIN WA_TransparentForMouseEvents: sonst fallen alle Clicks durch die
	// Karte durch in den Viewport (QListWidget-Selektion = blau, Edit-Felder
	// und DragBars empfangen nie Mouse-Events).

	auto *inner_layout = new QVBoxLayout(card_widget);
	// Figma Group 1: Karte x=6 -> ID-Chip x=12, Actionbuttons enden 6 vor Kartenunterkante.
	inner_layout->setContentsMargins(tb_metrics::kCardPad, tb_metrics::kCardPad, tb_metrics::kCardPad,
					 tb_metrics::kCardPad);
	inner_layout->setSpacing(tb_metrics::kFrameGap); // Ebene 1 — Bloecke untereinander = Kartenrand

	btn_sz_ = btn_sz;
	fh_ = fh;
	item_ = item;
	card_widget_ = card_widget;
	inner_layout_ = inner_layout;
}

void CardRowBuilder::build_id_bar()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	const int btn_sz = btn_sz_;
	HandleLineWidget *card_widget = card_widget_;
	QVBoxLayout *inner_layout = inner_layout_;
	auto *id_bar = new QFrame(card_widget);
	id_bar->setObjectName(QStringLiteral("tbIdBar"));
	id_bar->setAttribute(Qt::WA_StyledBackground, true);
	// ID-Bar exakt auf Button-Höhe — listen-item-stretch darf sie nicht aufblähen
	// (sonst Luft oben/unten der ID-Eingabe).
	id_bar->setFixedHeight(btn_sz);
	auto *id_layout = new QHBoxLayout(id_bar);
	// Figma: ID-Zeile ohne eigene Bar-Malerei (QFrame#tbIdBar transparent):
	// „ID"-Chip + Feld-Bar (tbFieldBar) + 3 gerahmte Chips.
	id_layout->setContentsMargins(0, 0, 0, 0);
	id_layout->setSpacing(tb_metrics::kIdRowGap); // Ebene 1
	{
		/* Farben aus dem Dock-QSS (Palette-abgeleitet); hier nur Groessen fixieren. */
		id_bar->setStyleSheet(
			QStringLiteral("QPushButton { margin: 0px; padding: 0px; min-height: %1px; max-height: %1px; }")
				.arg(btn_sz));
	}

	auto *id_prefix = new QLabel(QStringLiteral("ID"), id_bar);
	id_prefix->setObjectName(QStringLiteral("tbIdPrefix"));
	id_prefix->setFixedHeight(btn_sz);
	id_prefix->setFixedWidth(tb_metrics::kIdChipW); // Figma Group 1 (SVG): „ID"-Chip 28 breit
	id_prefix->setAlignment(Qt::AlignCenter);

	auto *id_edit = new QLineEdit(QString::fromUtf8(card.id.c_str()), id_bar);
	id_edit->setObjectName(QStringLiteral("tbIdValue"));
	id_edit->setToolTip(QStringLiteral("ID umbenennen (Enter); nur Buchstaben/Zahlen/-/_"));
	id_edit->setAccessibleName(QStringLiteral("Karten-ID"));
	id_edit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	/* ID-Eingabe auf Button-Höhe begrenzen — sonst ragt das Feld über die
	 * ID-Zeile hinaus und wirkt zu hoch. */
	id_edit->setFixedHeight(btn_sz);          // exakt gleiche Höhe wie alle Buttons
	id_edit->setProperty("tbFieldBar", true); // Figma: eigene inset-Feld-Bar

	auto *style_toggle_btn = new IconSquareButton(btn_sz, id_bar);
	style_toggle_btn->setObjectName(QStringLiteral("tbStyleToggle"));
	style_toggle_btn->setFixedSize(btn_sz, btn_sz);
	style_toggle_btn->setIcon(dock->palette_icon("chevron_down.svg"));
	style_toggle_btn->setIconSize(QSize(18, 18));
	style_toggle_btn->setToolTip(QStringLiteral("Stil-Optionen einklappen"));
	style_toggle_btn->setAccessibleName(QStringLiteral("Stil-Optionen einklappen"));
	style_toggle_btn->setProperty("class", "iconbtn");
	style_toggle_btn->setProperty("tbChip", true);

	auto *dup_btn = new IconSquareButton(btn_sz, id_bar);
	dup_btn->setObjectName(QStringLiteral("tbDupBtn"));
	dup_btn->setFixedSize(btn_sz, btn_sz);
	dup_btn->setIcon(dock->palette_icon("copy.svg"));
	dup_btn->setIconSize(QSize(18, 18));
	dup_btn->setToolTip(QStringLiteral("Karte duplizieren (neue ID, gleicher Inhalt + Stil)"));
	dup_btn->setAccessibleName(QStringLiteral("Karte duplizieren (neue ID, gleicher Inhalt + Stil)"));
	dup_btn->setProperty("class", "iconbtn");
	dup_btn->setProperty("tbChip", true);

	auto *del_btn = new IconSquareButton(btn_sz, id_bar);
	del_btn->setObjectName(QStringLiteral("tbDelBtn"));
	del_btn->setFixedSize(btn_sz, btn_sz);
	del_btn->setIcon(dock->palette_icon("trash.svg"));
	del_btn->setIconSize(QSize(18, 18));
	del_btn->setToolTip(QStringLiteral("Karte löschen"));
	del_btn->setAccessibleName(QStringLiteral("Karte löschen"));
	del_btn->setProperty("tbDanger", true);
	del_btn->setProperty("tbChip", true);

	// Figma: „ID"-Chip, Feld-Bar, dann Kopieren/Duplizieren/Löschen als
	// separate gerahmte Chips außerhalb der Feld-Bar. „ID"-Chip sitzt OHNE Luecke
	// am ID-Feld, danach die drei quadratischen Icon-Chips (tb_bar_h x tb_bar_h
	// wie alle Icon-Chips im Dock).
	auto *id_pair = new QHBoxLayout();
	id_pair->setContentsMargins(0, 0, 0, 0);
	id_pair->setSpacing(0);
	id_pair->addWidget(id_prefix, 0, Qt::AlignVCenter);
	id_pair->addWidget(id_edit, 1, Qt::AlignVCenter);
	id_layout->addLayout(id_pair, 1);
	id_layout->addWidget(style_toggle_btn);
	id_layout->addWidget(dup_btn);
	id_layout->addWidget(del_btn);
	inner_layout->addWidget(id_bar);
	// ID-Zeile -> SPEZIFISCHE = Ebene-1-Abstand (kein Extra-Spacer,
	// solange kIdToFrameGap == kFrameGap).
	if constexpr (tb_metrics::kIdToFrameGap != tb_metrics::kFrameGap)
		inner_layout->addSpacing(tb_metrics::kIdToFrameGap - tb_metrics::kFrameGap);

	id_edit_ = id_edit;
	style_toggle_btn_ = style_toggle_btn;
	dup_btn_ = dup_btn;
	del_btn_ = del_btn;
}

void CardRowBuilder::make_card_callbacks()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	QListWidgetItem *item = item_;
	HandleLineWidget *card_widget = card_widget_;
	// Zeilen dynamisch (1..8) — Label + Wert, mit +/- Steuerung.
	const std::string card_id = card.id;
	auto schedule_save = [dock, card_id]() {
		if (TextboxCard *c = dock->find_card_mut(card_id)) {
			// Bearbeiten hebt ein vorheriges "Leeren" auf (Quelle zeigt wieder Text).
			c->cleared = false;
			push_card_live(*c, dock->state_.settings);
		}
		dock->mark_card_dirty_and_schedule(card_id);
	};

	auto refresh_item = [dock, card_widget, item]() {
		// Item-Höhe nach Expand/Collapse/Row-Änderung neu berechnen — sonst bleibt das
		// Listen-Item auf alter Größe stehen und stretcht den Content (Luft um die ID-Zeile).
		// Breiten-Cap: tbCardList malt Items bei sizeHint().width() und ignoriert den
		// Viewport-Clip — ausgeklappte Regeln (17 Zeilen, HEX-Buttons) blähten die Karte
		// auf 490px und der Inhalt lief übers Dock.
		// Höhe bleibt ungecappt, Breite = Viewportbreite (ScrollArea passt sie ohnehin).
		card_widget->layout()->activate();
		card_widget->updateGeometry();
		// Deterministische Breiten-Kappe auf Listenbreite-20: contentsRect blieb nach einer Expand-Aufblaehung zu breit, Collapse setzte es nie zurueck.
		const int vw = dock->tbCardList_->width() - tb_metrics::kCardWidthInset;
		QSize sh = card_widget->sizeHint();
		if (vw > 0)
			sh.setWidth(vw);
		item->setSizeHint(sh);
		dock->update_card_list_height();
		dock->tbCardList_->viewport()->update();
		// Frisch eingefuegte Widgets (neue Regelzeile) sind erst nach dem
		// naechsten Event-Loop gepolisht/sichtbar -> sizeHint war noch alt und
		// die Karte quetschte die Zeilen. Einmal nachmessen; Item ueber das
		// Widget suchen (ein Rebuild kann das Item inzwischen geloescht haben).
		// QLayout::addChildWidget zeigt neue Kinder erst per Queued-Call; deshalb
		// im naechsten Loop UND kurz danach messen.
		const auto remeasure = [dock, card_widget]() {
			for (int i = 0; i < dock->tbCardList_->count(); ++i) {
				QListWidgetItem *it = dock->tbCardList_->item(i);
				if (dock->tbCardList_->itemWidget(it) != card_widget)
					continue;
				card_widget->layout()->activate();
				card_widget->updateGeometry();
				QSize sh2 = card_widget->sizeHint();
				const int vw2 = dock->tbCardList_->width() - tb_metrics::kCardWidthInset;
				if (vw2 > 0)
					sh2.setWidth(vw2);
				if (sh2 != it->sizeHint()) {
					it->setSizeHint(sh2);
					dock->update_card_list_height();
					dock->tbCardList_->viewport()->update();
				}
				break;
			}
		};
		QTimer::singleShot(0, card_widget, remeasure);
		QTimer::singleShot(60, card_widget, remeasure);
	};

	card_id_ = card_id;
	ctx_->schedule_save = schedule_save;
	ctx_->refresh_item = refresh_item;
}

void CardRowBuilder::build_rows_section()
{
	TextboxDock *const dock = dock_;
	const int btn_sz = btn_sz_;
	HandleLineWidget *card_widget = card_widget_;
	QVBoxLayout *inner_layout = inner_layout_;
	const std::string card_id = card_id_;
	// Titel leer: der Header ist lbl_rows (mit Buttons). Der QGroupBox-Titel war ein
	// Duplikat der Zeile und blähte den Bereich unter der ID-Eingabe.
	auto *rows_frame = new HandleLineGroupBox(QString(), card_widget);
	// OBS-Theme-Shorthand-padding/margin inflationiert die Box nach unten/rechts —
	// nur padding-top:0 reichte nicht (ungleiche Abstände zwischen den Boxen).
	// Voll override: Rand = Layout-margin.
	// Figma Group 1 (SVG): Section-Frame = card_bg + chip_border, Radius 4.
	rows_frame->setStyleSheet(
		QStringLiteral(
			"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; background-color: %2; }")
			.arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg())));
	rows_frame->setProperty("tbNoHeaderBar", true); // Figma (SVG): nur die Pill, keine Kopfzeilen-Bar
	// Vertikal nie über sizeHint wachsen — Item-Stretch darf Zeilen nicht auseinanderziehen.
	rows_frame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	rows_frame->setAttribute(Qt::WA_StyledBackground, true);
	auto *rows_layout = new QVBoxLayout(rows_frame);
	// Figma Group 1 (SVG): Frame x12.5/y115 -> Pill x16.5/y119; letzte Zeile endet 5 vor Frame-Ende.
	rows_layout->setContentsMargins(tb_metrics::kFramePadL, tb_metrics::kFramePadT, tb_metrics::kFramePadR,
					tb_metrics::kFramePadB);
	rows_layout->setSpacing(tb_metrics::kRuleRowGap); // Ebene 2 — Zeilen untereinander = Frame-Rand
	// Sortier-Animation der Regelzeilen (Index 0 = Kopfbar, Zeilen ab 1).
	auto *rows_sorter = new RowSortAnimator(rows_frame, rows_layout, 1);

	auto *rows_bar = new QHBoxLayout();
	rows_bar->setContentsMargins(0, 0, 0, 0);
	rows_bar->setSpacing(tb_metrics::kChipGap); // Ebene 2
	// Collapse-Zustand pro Karte persistent — rebuild_rows
	// darf Aus-/Einklappen nicht zurücksetzen (sonst halb leere Box).
	auto rows_collapsed =
		std::make_shared<bool>(dock->m_rows_collapsed.value(QString::fromStdString(card_id), false));
	auto *lbl_rows = make_section_toolbtn(*rows_collapsed ? QStringLiteral("▶ SPEZIFISCHE CSS-REGELN")
							      : QStringLiteral("▼ SPEZIFISCHE CSS-REGELN"),
					      rows_frame);
	lbl_rows->setToolTip(QStringLiteral("Spezifische CSS-Regeln ein-/ausklappen"));
	lbl_rows->setProperty("tbPill", true); // Figma (SVG): Pill pill_bg, randlos
	auto *row_add_btn = new IconSquareButton(btn_sz, rows_frame);
	row_add_btn->setObjectName(QStringLiteral("tbRowAdd"));
	row_add_btn->setIcon(dock->palette_icon("plus.svg"));
	row_add_btn->setIconSize(QSize(18, 18));
	row_add_btn->setToolTip(QStringLiteral("Zeile hinzufügen (max 8)"));
	row_add_btn->setAccessibleName(QStringLiteral("Zeile hinzufügen (max 8)"));
	row_add_btn->setProperty("class", "iconbtn");
	row_add_btn->setProperty("tbChip", true);
	auto *row_del_btn = new IconSquareButton(btn_sz, rows_frame);
	row_del_btn->setObjectName(QStringLiteral("tbRowDel"));
	row_del_btn->setIcon(dock->palette_icon("trash.svg"));
	row_del_btn->setIconSize(QSize(18, 18));
	row_del_btn->setToolTip(QStringLiteral("Letzte Zeile entfernen (min 1)"));
	row_del_btn->setAccessibleName(QStringLiteral("Letzte Zeile entfernen (min 1)"));
	row_del_btn->setProperty("class", "iconbtn");
	row_del_btn->setProperty("tbDanger", true);
	row_del_btn->setProperty("tbChip", true);
	rows_bar->addWidget(lbl_rows);
	rows_bar->addStretch(1);
	// Figma (SVG): Pill 30 hoch (y119), Chips 29 hoch (y120) — unten buendig.
	rows_bar->addWidget(row_add_btn, 0, Qt::AlignBottom);
	rows_bar->addWidget(row_del_btn, 0, Qt::AlignBottom);
	rows_layout->addLayout(rows_bar);
	inner_layout->addWidget(rows_frame);

	// shared_ptr: die connect-Lambdas leben nach Funktionsende weiter.
	auto rule_rows = std::make_shared<std::vector<RuleRowWidgets>>();

	QObject::connect(lbl_rows, &QToolButton::clicked, rows_frame, [dock, card_id, rows_collapsed, lbl_rows]() {
		*rows_collapsed = !*rows_collapsed;
		dock->m_rows_collapsed[QString::fromStdString(card_id)] = *rows_collapsed;
		dock->save_collapse_state();
		const QString title = *rows_collapsed ? QStringLiteral("▶ SPEZIFISCHE CSS-REGELN")
						      : QStringLiteral("▼ SPEZIFISCHE CSS-REGELN");
		lbl_rows->setText(title);
		// Karte neu bauen — Item-Höhe folgt dem neuen
		// sizeHint (versteckte Zeilen allein schrumpfen die Hint nicht).
		dock->rebuild_deferred(card_id);
	});

	auto collect_rows = [dock, card_id, rule_rows]() -> bool {
		TextboxCard *c = dock->find_card_mut(card_id);
		if (!c)
			return false;
		std::vector<TextboxRow> new_rows;
		for (const RuleRowWidgets &rw : *rule_rows) {
			TextboxRow r;
			r.label = rw.label->text().toUtf8().toStdString();
			r.value = rw.value->text().toUtf8().toStdString();
			new_rows.push_back(r);
		}
		c->rows = std::move(new_rows);
		// Legacy-Mirror synchron halten (Import-Check liest zeile1).
		c->zeile1 = c->rows.size() > 0 ? c->rows[0].value : std::string();
		c->zeile2 = c->rows.size() > 1 ? c->rows[1].value : std::string();
		c->zeile3 = c->rows.size() > 2 ? c->rows[2].value : std::string();
		return true;
	};

	rows_frame_ = rows_frame;
	rows_layout_ = rows_layout;
	rows_sorter_ = rows_sorter;
	ctx_->rows_collapsed = rows_collapsed;
	row_add_btn_ = row_add_btn;
	row_del_btn_ = row_del_btn;
	ctx_->rule_rows = rule_rows;
	ctx_->collect_rows = collect_rows;
}

void CardRowBuilder::make_row_editor()
{
	TextboxDock *const dock = dock_;
	const int btn_sz = btn_sz_;
	const int fh = fh_;
	HandleLineWidget *card_widget = card_widget_;
	const std::string card_id = card_id_;
	HandleLineGroupBox *rows_frame = rows_frame_;
	QVBoxLayout *rows_layout = rows_layout_;
	RowSortAnimator *rows_sorter = rows_sorter_;
	const auto schedule_save = ctx_->schedule_save;
	const auto rows_collapsed = ctx_->rows_collapsed;
	const auto rule_rows = ctx_->rule_rows;
	const auto collect_rows = ctx_->collect_rows;
	auto add_row_edit = [dock, card_id, card_widget, rows_frame, rows_layout, rows_sorter, rows_collapsed,
			     collect_rows, rule_rows, schedule_save, fh,
			     btn_sz](const QString &label, const QString &value) -> RuleRowWidgets {
		auto *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		// Ebene 2 — Label-Chip | Trennlinie | Wertfeld | Striche, sichtbar je
		// kRuleColGap; neben dem SplitHandle per Spacer (Linie mittig im 5er-Widget).
		row->setSpacing(0);
		auto *ledit = new QLineEdit(label, card_widget);
		ledit->setPlaceholderText(QStringLiteral("--zeile-N"));
		ledit->setProperty(kRuleLabelProp, QStringLiteral("rows"));
		ledit->setToolTip(QStringLiteral(
			"CSS-Variablenname dieser Zeile (mit -- Präfix). Im gerenderten HTML als var(--…) referenzierbar; leer/ohne -- => --zeile-N."));
		ledit->setFixedWidth(dock->m_split_rows_px > 0 ? dock->m_split_rows_px : tb_metrics::kRuleLabelW);
		ledit->setFixedHeight(fh);
		// Figma: Regel-Name als gerahmter inset-Chip (dock_qss tbChip).
		ledit->setProperty("tbChip", true);
		ledit->setProperty("tbRuleChip", true); // Figma: border-Rolle als Fuellung, randlos
		auto *vedit = new QLineEdit(value, card_widget);
		vedit->setPlaceholderText(QStringLiteral("Text dieser Zeile"));
		// Figma Group 1 (SVG): Wertfeld 29 hoch wie der Label-Chip (inset_field + accent).
		vedit->setFixedHeight(fh);
		vedit->setProperty("tbFieldBar", true);
		// Senkrechter Drag-Strich zwischen Regel-Name und Wert-Box.
		auto *split = new SplitHandle(
			fh, card_widget, [ledit]() { return ledit->width(); },
			[dock, ledit, card_widget, rows_frame](int w) {
				const int cw = std::clamp(w, 24, card_widget->width() - 150);
				dock->m_split_rows_px = cw;
				apply_split_width_all(dock->tbCardList_ ? dock->tbCardList_->viewport() : card_widget,
						      QStringLiteral("rows"), cw);
				// Die Handles sitzen nach der Layout-Installation in rows_frame.
				rows_frame->update();
			});
		if (*rows_collapsed)
			split->setVisible(false);
		auto *drag_bar = new DragBar(btn_sz, card_widget);
		drag_bar->set_fixed_w(tb_metrics::kDragHandleW);
		drag_bar->sorter = rows_sorter;
		auto row_index = [rule_rows, ledit]() {
			for (size_t i = 0; i < rule_rows->size(); ++i)
				if ((*rule_rows)[i].label == ledit)
					return int(i);
			return -1;
		};
		drag_bar->row_index_cb = row_index;
		drag_bar->drag_to_cb = [rule_rows, rows_layout, row_index](int target_raw) {
			auto &rows = *rule_rows;
			const int i = row_index();
			if (i < 0)
				return;
			const int target = std::clamp(target_raw, 0, int(rows.size()) - 1);
			// Keine Flächen-Hervorhebung der gezogenen Zeile (Regel: keine Press-Farbe).
			for (const RuleRowWidgets &rw : rows) {
				rw.label->setStyleSheet(QString());
				rw.value->setStyleSheet(QString());
			}
			if (tb::logic::move_item(rows, i, target)) {
				// Zeile physisch verschieben (Index 0 = Kopfbar, Zeilen ab 1)
				QLayoutItem *it = rows_layout->takeAt(i + 1);
				rows_layout->insertItem(target + 1, it);
			}
		};
		drag_bar->drag_end_cb = [dock, card_id, rule_rows, collect_rows, schedule_save]() {
			for (const RuleRowWidgets &rw : *rule_rows) {
				rw.label->setStyleSheet(QString());
				rw.value->setStyleSheet(QString());
			}
			if (collect_rows())
				schedule_save();
			dock->update_search_entry(card_id); // Zeilen-Reihenfolge bestimmt zeile3
		};
		if (*rows_collapsed) {
			ledit->setVisible(false);
			vedit->setVisible(false);
			drag_bar->setVisible(false);
		}
		row->addWidget(ledit, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - tb_metrics::kSplitLineInset);
		row->addWidget(split, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - (tb_metrics::kSplitW - 1 - tb_metrics::kSplitLineInset));
		row->addWidget(vedit, 1, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap);
		row->addWidget(drag_bar, 0, Qt::AlignVCenter);
		rows_layout->addLayout(row);
		return RuleRowWidgets{ledit, vedit, drag_bar};
	};

	ctx_->add_row_edit = add_row_edit;
}

void CardRowBuilder::fill_rows()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	const std::string card_id = card_id_;
	QVBoxLayout *rows_layout = rows_layout_;
	IconSquareButton *row_add_btn = row_add_btn_;
	IconSquareButton *row_del_btn = row_del_btn_;
	const auto schedule_save = ctx_->schedule_save;
	const auto refresh_item = ctx_->refresh_item;
	const auto rule_rows = ctx_->rule_rows;
	const auto collect_rows = ctx_->collect_rows;
	const auto add_row_edit = ctx_->add_row_edit;
	// Sucheintrag folgt zeile3 (gleiche Regel wie refresh_top_row) — nicht dem
	// Text der zuletzt bearbeiteten Zeile.
	auto wire_row_edits = [dock, card_id, schedule_save, collect_rows](QLineEdit *ledit, QLineEdit *vedit) {
		QObject::connect(ledit, &QLineEdit::textChanged, dock, [schedule_save, collect_rows](const QString &) {
			if (collect_rows())
				schedule_save();
		});
		QObject::connect(vedit, &QLineEdit::textChanged, dock,
				 [dock, card_id, schedule_save, collect_rows](const QString &) {
					 if (!collect_rows())
						 return;
					 schedule_save();
					 dock->update_search_entry(card_id);
				 });
	};

	const auto init_rows = effective_rows(card);
	for (size_t i = 0; i < init_rows.size(); ++i) {
		const QString lbl = !init_rows[i].label.empty()
					    ? QString::fromUtf8(init_rows[i].label.c_str())
					    : QString::fromUtf8(kTextboxRowLabels[std::min(i, size_t(2))]);
		const RuleRowWidgets rw = add_row_edit(lbl, QString::fromUtf8(init_rows[i].value.c_str()));
		rule_rows->push_back(rw);
		wire_row_edits(rw.label, rw.value);
	}

	QObject::connect(row_add_btn, &QPushButton::clicked, dock,
			 [dock, card_id, rule_rows, add_row_edit, wire_row_edits, collect_rows, schedule_save,
			  refresh_item]() {
				 if (rule_rows->size() >= kMaxCardRows)
					 return;
				 const size_t idx = rule_rows->size();
				 const QString lbl = QStringLiteral("--zeile-%1").arg(idx + 1);
				 const RuleRowWidgets rw = add_row_edit(lbl, QString());
				 rule_rows->push_back(rw);
				 wire_row_edits(rw.label, rw.value);
				 if (collect_rows())
					 schedule_save();
				 dock->update_search_entry(card_id);
				 refresh_item();
			 });

	QObject::connect(row_del_btn, &QPushButton::clicked, dock,
			 [dock, card_id, rule_rows, rows_layout, collect_rows, schedule_save, refresh_item]() {
				 if (rule_rows->size() <= 1)
					 return;
				 // Letzte Zeilen-HLayout entfernen (Header-Layout bleibt index 0).
				 QLayout *row_l = rows_layout->itemAt(rows_layout->count() - 1)->layout();
				 if (row_l) {
					 for (int k = row_l->count() - 1; k >= 0; --k) {
						 auto *item = row_l->takeAt(k);
						 if (item->widget())
							 item->widget()->deleteLater();
						 delete item;
					 }
					 delete row_l;
				 }
				 rule_rows->pop_back();
				 if (collect_rows())
					 schedule_save();
				 dock->update_search_entry(card_id);
				 refresh_item();
			 });
}

void CardRowBuilder::build_css_section()
{
	TextboxDock *const dock = dock_;
	const int btn_sz = btn_sz_;
	HandleLineWidget *card_widget = card_widget_;
	const std::string card_id = card_id_;
	// Zeilen-Umordnung: vertauscht Inhalte zweier Reihen und die Edit-Pointer.
	auto *style_section = new QFrame(card_widget);
	style_section->setObjectName(QStringLiteral("tbStyleSection"));
	style_section->setAttribute(Qt::WA_StyledBackground, true);
	auto *style_layout = new QVBoxLayout(style_section);
	style_layout->setContentsMargins(0, 0, 0, 0);
	style_layout->setSpacing(tb_metrics::kFrameGap); // Ebene 1 — Bloecke untereinander

	// Karten-Farbprofil wird über Schnellprofile gesetzt (Header-Combo) — die
	// Karte hat keine eigene PROFIL-Sektion. card.profile bleibt im
	// Modell (alte Karten-JSON gueltig), wird hier nur nicht editiert.

	// Generelle CSS-Regeln (--variable = wert), einklappbar im Styling-Block.
	// Titel leer: lbl_css ist der Header. Der QGroupBox-Titel war ein Duplikat
	// direkt über der Toggle-Zeile.
	// HandleLineGroupBox statt QGroupBox — durchgehende Idle-Linie
	// der Breite-Anfasser-Spalte (nur paintEvent, keine Layout-Metrik geaendert).
	auto *css_frame = new HandleLineGroupBox(QString(), style_section);
	css_frame->setObjectName(QStringLiteral("tbCssRules"));
	css_frame->setAttribute(Qt::WA_StyledBackground, true);
	// Voll-padding/margin-override wie rows_frame — einheitliche Boxabstände.
	css_frame->setStyleSheet(
		QStringLiteral(
			"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; background-color: %2; }")
			.arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg())));
	css_frame->setProperty("tbNoHeaderBar", true); // Figma (SVG): nur die Pill, keine Kopfzeilen-Bar
	auto *css_layout = new QVBoxLayout(css_frame);
	// Figma Group 1 (SVG): eingeklappt h39 (y274..313), Pill y278.5 — wie rows_frame.
	css_layout->setContentsMargins(tb_metrics::kFramePadL, tb_metrics::kFramePadT, tb_metrics::kFramePadR,
				       tb_metrics::kFramePadB);
	css_layout->setSpacing(tb_metrics::kRuleRowGap);
	// Sortier-Animation der Regelzeilen (Index 0 = Kopfbar, Zeilen ab 1).
	auto *css_sorter = new RowSortAnimator(css_frame, css_layout, 1);
	auto *css_bar = new QHBoxLayout();
	css_bar->setContentsMargins(0, 0, 0, 0);
	css_bar->setSpacing(tb_metrics::kChipGap); // Ebene 2
	auto css_collapsed = std::make_shared<bool>(dock->m_css_collapsed.value(QString::fromStdString(card_id), true));
	auto *lbl_css = make_section_toolbtn(*css_collapsed ? QStringLiteral("▶ GENERELLE CSS-REGELN")
							    : QStringLiteral("▼ GENERELLE CSS-REGELN"),
					     css_frame);
	lbl_css->setToolTip(QStringLiteral("CSS-Regeln ein-/ausklappen"));
	lbl_css->setProperty("tbPill", true); // Figma (SVG): Pill pill_bg, randlos
	auto *css_add_btn = new IconSquareButton(btn_sz, css_frame);
	css_add_btn->setObjectName(QStringLiteral("tbCssAdd"));
	css_add_btn->setIcon(dock->palette_icon("plus.svg"));
	css_add_btn->setIconSize(QSize(22, 22));
	css_add_btn->setToolTip(QStringLiteral("CSS-Regel hinzufügen (--variable = wert)"));
	css_add_btn->setAccessibleName(QStringLiteral("CSS-Regel hinzufügen (--variable = wert)"));
	css_add_btn->setProperty("class", "iconbtn");
	css_add_btn->setProperty("tbChip", true);
	auto *css_del_btn = new IconSquareButton(btn_sz, css_frame);
	css_del_btn->setObjectName(QStringLiteral("tbCssDel"));
	css_del_btn->setIcon(dock->palette_icon("trash.svg"));
	css_del_btn->setIconSize(QSize(22, 22));
	css_del_btn->setToolTip(QStringLiteral("Letzte CSS-Regel entfernen"));
	css_del_btn->setAccessibleName(QStringLiteral("Letzte CSS-Regel entfernen"));
	css_del_btn->setProperty("class", "iconbtn");
	css_del_btn->setProperty("tbDanger", true);
	css_del_btn->setProperty("tbChip", true);
	css_bar->addWidget(lbl_css);
	css_bar->addStretch(1);
	css_bar->addWidget(css_add_btn, 0, Qt::AlignBottom);
	css_bar->addWidget(css_del_btn, 0, Qt::AlignBottom);
	css_layout->addLayout(css_bar);
	style_layout->addWidget(css_frame);

	// Übliche Template-Variablen als Autovervollständigung für Regel-Namen.
	auto css_var_model = std::make_shared<QStringList>();
	for (const char *v : {"--tb-radius",
			      "--tb-padding",
			      "--tb-padding-top",
			      "--tb-padding-left",
			      "--tb-gap",
			      "--tb-min-width",
			      "--tb-max-width",
			      "--tb-text-align",
			      "--tb-font-family",
			      "--tb-font-first",
			      "--tb-font-first-weight",
			      "--tb-font-rest",
			      "--tb-font-rest-weight",
			      "--tb-corner-size",
			      "--tb-color-text",
			      "--tb-color-box",
			      "--tb-corner-color-a",
			      "--tb-corner-color-b",
			      "--tb-corner-opacity-a",
			      "--tb-corner-opacity-b",
			      "--tb-text-opacity",
			      "--tb-box-opacity",
			      "--tb-rainbow",
			      "--show-anim",
			      "--anim-file",
			      "--anim-scale",
			      "--anim-x",
			      "--anim-y",
			      "--box-x",
			      "--box-y",
			      "--box-scale"})
		css_var_model->append(QString::fromLatin1(v));

	style_section_ = style_section;
	style_layout_ = style_layout;
	css_frame_ = css_frame;
	css_layout_ = css_layout;
	css_sorter_ = css_sorter;
	ctx_->css_collapsed = css_collapsed;
	lbl_css_ = lbl_css;
	css_add_btn_ = css_add_btn;
	css_del_btn_ = css_del_btn;
	ctx_->css_var_model = css_var_model;
}

void CardRowBuilder::make_css_state()
{
	TextboxDock *const dock = dock_;
	const std::string card_id = card_id_;
	QToolButton *lbl_css = lbl_css_;
	const auto css_collapsed = ctx_->css_collapsed;
	auto paint_color_swatch = [](QPushButton *btn, const QString &hex) {
		const QColor col(hex);
		// Wahrgenommene Helligkeit (Rec. 601) statt r+g+b>160: sonst bekamen
		// z.B. #0000FF oder #505050 dunkle Schrift auf dunklem Grund.
		const bool light = (0.299 * col.red() + 0.587 * col.green() + 0.114 * col.blue()) > 140.0;
		QPalette pal = btn->palette();
		pal.setColor(QPalette::Button, col);
		pal.setColor(QPalette::ButtonText,
			     light ? QColor(Qt::black)
				   : QColor(Qt::white)); // Kontrasttext auf Kartenfarbe (Inhalt, kein UI-Theme)
		btn->setPalette(pal);
		btn->setAutoFillBackground(true);
	};

	auto css_rows = std::make_shared<std::vector<CssRuleRow>>();

	// Keine Flächen-Hervorhebung der gezogenen Zeile (Regel: keine Press-Farbe).
	auto set_dragged = [](CssRuleRow &r, bool on) {
		(void)on; // Regel: keine Press-Farbe, keine Drag-Hervorhebung
		const QString s;
		QWidget *ws[4] = {r.name_edit, r.type_combo, r.value_widget, r.drag_bar};
		for (QWidget *w : ws)
			if (w) {
				w->setStyleSheet(s);
				w->update();
			}
	};

	// Einklappen/ausklappen der CSS-Regelzeilen.
	QObject::connect(lbl_css, &QToolButton::clicked, dock, [dock, card_id, lbl_css, css_collapsed]() {
		*css_collapsed = !*css_collapsed;
		dock->m_css_collapsed[QString::fromStdString(card_id)] = *css_collapsed;
		dock->save_collapse_state();
		const QString title = *css_collapsed ? QStringLiteral("▶ GENERELLE CSS-REGELN")
						     : QStringLiteral("▼ GENERELLE CSS-REGELN");
		lbl_css->setText(title);
		// Collapse/Expand baut die Karte neu auf (sonst halb leere Box).
		dock->rebuild_deferred(card_id);
	});

	auto collect_css = [dock, card_id, css_rows]() -> bool {
		TextboxCard *c = dock->find_card_mut(card_id);
		if (!c)
			return false;
		std::vector<TextboxStyleRule> raw;
		raw.reserve(css_rows->size());
		for (auto &r : *css_rows) {
			TextboxStyleRule rule;
			rule.name = r.name_edit->text().toUtf8().toStdString();
			rule.value = textbox_html::sanitize_css_value(r.getter().toUtf8().toStdString());
			rule.type = r.type_combo->currentData().toString().toUtf8().toStdString();
			raw.push_back(std::move(rule));
		}
		// Unbenannte Zeilen (z.B. frisch per "+") kommen nicht in card.style —
		// kein CSS/JSON —, bleiben aber im Dock, bis sie benannt sind.
		tb::logic::RuleSplit split = tb::logic::split_valid_rules(raw, [](const std::string &n) {
			return textbox_html::sanitize_css_var_name(n);
		});
		const QString pend_key = QString::fromStdString(card_id);
		if (split.pending.empty())
			dock->m_css_pending.remove(pend_key);
		else
			dock->m_css_pending.insert(pend_key, split.pending);
		c->style = std::move(split.valid);
		apply_style_rules(*c); // bekannte Farb-/Deckkraft-Regeln auf Felder mappen
		return true;
	};

	ctx_->paint_color_swatch = paint_color_swatch;
	ctx_->css_rows = css_rows;
	ctx_->set_dragged = set_dragged;
	ctx_->collect_css = collect_css;
}

void CardRowBuilder::make_css_value_widget_factory()
{
	TextboxDock *const dock = dock_;
	const int fh = fh_;
	HandleLineGroupBox *css_frame = css_frame_;
	const auto paint_color_swatch = ctx_->paint_color_swatch;
	auto build_value_widget =
		[css_frame, paint_color_swatch, dock,
		 fh](const QString &type, const QString &value,
		     const std::function<void()> &on_change) -> std::pair<QWidget *, std::function<QString()>> {
		if (type == QLatin1String("num")) {
			auto *row = new QWidget(css_frame);
			auto *hl = new QHBoxLayout(row);
			hl->setContentsMargins(0, 0, 0, 0);
			hl->setSpacing(tb_metrics::kRuleColGap); // Ebene 2 (Regler | Zahl)
			auto *slider = new QSlider(Qt::Horizontal, row);
			row->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 7); // Slider-Zeile passt ins Dock
			slider->setRange(0, 255);
			bool ok = false;
			const int v = value.toInt(&ok);
			slider->setValue(ok ? std::clamp(v, 0, 255) : 255);
			auto *val = new QLabel(QString::number(slider->value()), row);
			val->setObjectName(QStringLiteral("tbFieldLabel"));
			val->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 3);
			val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
			hl->addWidget(slider, 1);
			hl->addWidget(val);
			QObject::connect(slider, &QSlider::valueChanged, row, [val, on_change](int s) {
				val->setText(QString::number(s));
				on_change();
			});
			return {row, [slider]() {
					return QString::number(slider->value());
				}};
		}
		if (type == QLatin1String("hex")) {
			const QString hex = value.startsWith(QLatin1String("#")) ? value : QStringLiteral("#ffffff");
			auto *btn = new QPushButton(hex.toUpper(), css_frame);
			btn->setObjectName(QStringLiteral("tbTextColor"));
			// Aussenhoehe fh wie Name/Typ/Striche (die generische QPushButton-
			// QSS machte den HEX-Button 31 hoch -> Zeile 31, Zeilenabstand 11 statt 9).
			new FixedHeightGuard(btn, fh);
			btn->setMinimumWidth(dock->fontMetrics().averageCharWidth() *
					     5); // HEX-Button kleiner, kein Overflow
			paint_color_swatch(btn, hex);
			QObject::connect(btn, &QPushButton::clicked, btn, [btn, on_change, paint_color_swatch]() {
				const QColor chosen = QColorDialog::getColor(QColor(btn->text()), btn);
				if (chosen.isValid()) {
					const QString h = chosen.name(QColor::HexRgb);
					btn->setText(h.toUpper());
					paint_color_swatch(btn, h);
					on_change();
				}
			});
			return {btn, [btn]() {
					return btn->text();
				}};
		}
		if (type == QLatin1String("px")) {
			auto *combo = new QComboBox(css_frame);
			combo->setEditable(true);
			for (const char *p : {"0px", "2px", "4px", "6px", "8px", "10px", "12px", "14px", "16px", "20px",
					      "24px", "28px", "32px", "40px", "48px", "60px"})
				combo->addItem(QString::fromLatin1(p));
			if (!value.isEmpty() && combo->findText(value, Qt::MatchFixedString) < 0)
				combo->addItem(value);
			combo->setCurrentText(value.isEmpty() ? QStringLiteral("8px") : value);
			combo->setFixedHeight(fh);
			combo->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 6); // Wert-Dropdown auto-breit
			combo->setSizeAdjustPolicy(
				QComboBox::AdjustToMinimumContentsLengthWithIcon); // Begrenzung statt sizeHint-Minimum
			combo->setMinimumContentsLength(4);
			QObject::connect(combo, &QComboBox::currentTextChanged, combo,
					 [on_change](const QString &) { on_change(); });
			return {combo, [combo]() {
					return combo->currentText();
				}};
		}
		if (type == QLatin1String("bool")) {
			auto *cb = new QCheckBox(QStringLiteral("1 = an"), css_frame);
			cb->setFixedHeight(fh);
			cb->setChecked(value == QLatin1String("1"));
			QObject::connect(cb, &QCheckBox::toggled, cb, [on_change](bool) { on_change(); });
			return {cb, [cb]() {
					return cb->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
				}};
		}
		if (type == QLatin1String("enum")) {
			// Skalierungs-Dropdown: 1x..12x, Wert als nackte Zahl.
			auto *combo = new QComboBox(css_frame);
			combo->setFixedHeight(fh);
			combo->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 6); // Wert-Dropdown auto-breit
			combo->setSizeAdjustPolicy(
				QComboBox::AdjustToMinimumContentsLengthWithIcon); // Begrenzung statt sizeHint-Minimum
			combo->setMinimumContentsLength(4);
			const int kScaleValues[] = {1, 2, 3, 4, 6, 8, 10, 12};
			int sidx = 2; // Default "3x"
			for (int si = 0; si < 8; ++si) {
				combo->addItem(QStringLiteral("%1x").arg(kScaleValues[si]), kScaleValues[si]);
				if (kScaleValues[si] == value.toInt())
					sidx = si;
			}
			combo->setCurrentIndex(sidx);
			QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), combo,
					 [on_change](int) { on_change(); });
			return {combo, [combo]() {
					return QString::number(combo->currentData().toInt());
				}};
		}
		if (type == QLatin1String("file")) {
			auto *row = new QWidget(css_frame);
			auto *hl = new QHBoxLayout(row);
			hl->setContentsMargins(0, 0, 0, 0);
			hl->setSpacing(tb_metrics::kRuleColGap); // Ebene 2 (Feld | Picker)
			auto *edit = new QLineEdit(value, row);
			edit->setPlaceholderText(QStringLiteral("Dateiname, Pfad oder URL"));
			edit->setFixedHeight(fh);
			auto *pick = new IconSquareButton(fh, row);
			pick->setIcon(dock->palette_icon("download.svg"));
			pick->setIconSize(QSize(22, 22));
			pick->setToolTip(QStringLiteral("Animationsdatei auswählen"));
			pick->setAccessibleName(QStringLiteral("Animationsdatei auswählen"));
			pick->setProperty("tbChip", true);
			hl->addWidget(edit, 1);
			hl->addWidget(pick);
			QObject::connect(edit, &QLineEdit::textChanged, edit,
					 [on_change](const QString &) { on_change(); });
			QObject::connect(pick, &QPushButton::clicked, row, [dock, edit, on_change]() {
				// Start im Ordner der aktuellen Datei der Karte (kein globaler Animations-Ordner mehr).
				const QFileInfo cur_fi(edit->text().trimmed());
				const QString start_dir = cur_fi.isAbsolute() ? cur_fi.absolutePath() : QString();
				const QString chosen = QFileDialog::getOpenFileName(
					dock, QStringLiteral("Animationsdatei wählen"), start_dir,
					QStringLiteral(
						"Animationen (*.gif *.webm *.mp4 *.mov *.m4v);;Bilder (*.png *.jpg *.jpeg);;Alle Dateien (*.*)"),
					nullptr, dialog_options());
				if (!chosen.isEmpty()) {
					edit->setText(chosen);
					on_change();
				}
			});
			return {row, [edit]() {
					return edit->text();
				}};
		}
		auto *edit = new QLineEdit(value, css_frame);
		edit->setPlaceholderText(QStringLiteral("wert"));
		edit->setFixedHeight(fh);
		QObject::connect(edit, &QLineEdit::textChanged, edit, [on_change](const QString &) { on_change(); });
		return {edit, [edit]() {
				return edit->text();
			}};
	};

	ctx_->build_value_widget = build_value_widget;
}

void CardRowBuilder::make_css_row_parts()
{
	const int btn_sz = btn_sz_;
	HandleLineGroupBox *css_frame = css_frame_;
	QVBoxLayout *css_layout = css_layout_;
	RowSortAnimator *css_sorter = css_sorter_;
	const auto schedule_save = ctx_->schedule_save;
	const auto css_rows = ctx_->css_rows;
	const auto set_dragged = ctx_->set_dragged;
	const auto collect_css = ctx_->collect_css;
	const auto build_value_widget = ctx_->build_value_widget;
	// Drag-Handle einer generellen Regelzeile (Sortieren per Ziehen).
	auto make_css_drag_bar = [btn_sz, css_frame, css_sorter, css_rows, css_layout, set_dragged, collect_css,
				  schedule_save](QLineEdit *nedit) -> DragBar * {
		auto *css_drag = new DragBar(btn_sz, css_frame);
		css_drag->set_fixed_w(tb_metrics::kDragHandleW); // wie SPEZIFISCHE (Striche fuellen das Widget)
		css_drag->sorter = css_sorter;
		css_drag->setToolTip(QStringLiteral("Ziehen: CSS-Regel nach oben oder unten verschieben"));
		css_drag->row_index_cb = [css_rows, nedit]() {
			for (size_t i = 0; i < css_rows->size(); ++i)
				if ((*css_rows)[i].name_edit == nedit)
					return int(i);
			return -1;
		};
		css_drag->drag_to_cb = [css_rows, css_layout, nedit, set_dragged](int target_raw) {
			// Index immer per Widget-Zeiger suchen — er ändert sich nach jedem Move.
			size_t i = 0;
			bool found = false;
			for (; i < css_rows->size(); ++i)
				if ((*css_rows)[i].name_edit == nedit) {
					found = true;
					break;
				}
			if (!found)
				return;
			const int sz = int(css_rows->size());
			const int target = std::clamp(target_raw, 0, sz - 1);
			for (auto &r : *css_rows)
				set_dragged(r, false);
			if (tb::logic::move_item(*css_rows, int(i), target)) {
				// Layout-Zeile physisch verschieben (Index 0 = Kopfbar, Zeilen ab 1)
				QLayoutItem *it = css_layout->takeAt(int(i) + 1);
				css_layout->insertItem(target + 1, it);
			}
			set_dragged((*css_rows)[target], true);
		};
		css_drag->drag_end_cb = [css_rows, set_dragged, collect_css, schedule_save]() {
			// Save erst beim Loslassen; während des Drags nur live verschieben.
			for (auto &r : *css_rows)
				set_dragged(r, false);
			if (collect_css())
				schedule_save();
		};
		return css_drag;
	};

	auto wire_css_type_change = [css_frame, css_rows, build_value_widget, collect_css,
				     schedule_save](QComboBox *tcombo, QLineEdit *nedit) {
		// Typ-Wechsel: Wert-Widget neu aufbauen, bisherigen Wert übernehmen.
		// currentIndexChanged statt textActivated — Tastatur
		// (Down/Up im Dropdown) feuert textActivated nicht, sonst bleibt
		// das alte Wert-Widget stehen und der Typ wird nicht gespeichert.
		QObject::connect(
			tcombo, &QComboBox::currentIndexChanged, css_frame,
			[css_rows, build_value_widget, collect_css, schedule_save, nedit](int) {
				// Zeiger-Suche statt captured idx — nach Drag-Tausch ist der
				// alte Index stale und würde die falsche Zeile neu aufbauen.
				size_t k = 0;
				bool found = false;
				for (; k < css_rows->size(); ++k)
					if ((*css_rows)[k].name_edit == nedit) {
						found = true;
						break;
					}
				if (!found)
					return;
				CssRuleRow &rr = css_rows->at(k);
				const QString old = rr.getter();
				QWidget *oldw = rr.value_widget;
				QHBoxLayout *lay = rr.row_layout;
				const int pos = lay ? lay->indexOf(oldw) : -1;
				auto oc = [collect_css, schedule_save]() {
					if (collect_css())
						schedule_save();
				};
				auto built2 = build_value_widget(rr.type_combo->currentData().toString(), old, oc);
				rr.value_widget = built2.first;
				rr.getter = built2.second;
				// isHidden statt isVisible: bei ausgeblendetem Dock ist isVisible()
				// immer false -> neues Wert-Widget blieb nach Reopen versteckt.
				rr.value_widget->setVisible(!rr.name_edit->isHidden());
				if (rr.value_widget->inherits("QComboBox"))
					rr.value_widget->setAccessibleName(
						QStringLiteral("Wert der CSS-Regel %1").arg(rr.name_edit->text()));
				if (lay && pos >= 0)
					lay->insertWidget(pos, built2.first, 1, Qt::AlignVCenter);
				oldw->deleteLater();
				// Typwechsel speichern (sonst kam nach Neustart der alte Typ zurueck).
				oc();
			});
	};

	ctx_->make_css_drag_bar = make_css_drag_bar;
	ctx_->wire_css_type_change = wire_css_type_change;
}

void CardRowBuilder::make_css_rule_row_factory()
{
	TextboxDock *const dock = dock_;
	const int fh = fh_;
	HandleLineGroupBox *css_frame = css_frame_;
	QVBoxLayout *css_layout = css_layout_;
	const auto schedule_save = ctx_->schedule_save;
	const auto css_collapsed = ctx_->css_collapsed;
	const auto css_var_model = ctx_->css_var_model;
	const auto css_rows = ctx_->css_rows;
	const auto collect_css = ctx_->collect_css;
	const auto build_value_widget = ctx_->build_value_widget;
	const auto make_css_drag_bar = ctx_->make_css_drag_bar;
	const auto wire_css_type_change = ctx_->wire_css_type_change;
	auto make_rule_row = [dock, fh, css_frame, css_layout, css_rows, css_var_model, build_value_widget, collect_css,
			      schedule_save, css_collapsed, make_css_drag_bar,
			      wire_css_type_change](const QString &name, const QString &type, const QString &value) {
		auto *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		// Ebene 2 wie die SPEZIFISCHEN Zeilen — Name | Linie | Wert |
		// Typ | Striche je kRuleColGap sichtbar, neben dem SplitHandle per Spacer.
		row->setSpacing(0);
		auto *nedit = new QLineEdit(name, css_frame);
		nedit->setPlaceholderText(QStringLiteral("--variable"));
		nedit->setProperty(kRuleLabelProp, QStringLiteral("css"));
		// Festes Name-Feld — bei Typwechsel (0-255 -> px -> 0-255)
		// darf sich das Feld nie mitumstellen; alle Zeilen bekommen exakt
		// dieselbe Breite.
		nedit->setFixedWidth(dock->m_split_css_px > 0 ? dock->m_split_css_px
							      : dock->fontMetrics().averageCharWidth() * 10);
		nedit->setFixedHeight(fh);
		// Namensanfang sichtbar — QLineEdit scrollt nach setText zum
		// Cursor am Ende (lange Namen zeigten nur „-color-text"). Cursor an den
		// Anfang, auch nach dem Bearbeiten; passt der Name nicht, wird rechts gekappt.
		nedit->setCursorPosition(0);
		QObject::connect(nedit, &QLineEdit::editingFinished, nedit, [nedit]() { nedit->setCursorPosition(0); });
		auto *comp = new QCompleter(*css_var_model, css_frame);
		comp->setCaseSensitivity(Qt::CaseInsensitive);
		tb_style_completer_popup(comp, dock->profil_select_);
		nedit->setCompleter(comp);
		nedit->setAccessibleName(QStringLiteral("Name der CSS-Regel %1").arg(name));
		auto *tcombo = new QComboBox(css_frame);
		tcombo->setSizeAdjustPolicy(
			QComboBox::AdjustToMinimumContentsLengthWithIcon); // AdjustToContents machte Min-Breite = sizeHint -> Overflow
		tcombo->setMinimumContentsLength(6);
		// QComboBox hat minimumSize 0 — im schmalen Dock wurde der Typ-Dropdown
		// auf 0 px gepresst und verschwand. Festes Minimum hält ihn sichtbar.
		tcombo->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 7 +
					12); // kleineres Minimum — ausgeklappte Zeilen passen ins Dock
		// Feste Breite — der Auto-Adjust auf den aktuellen Text
		// ("px" vs "0-255") verschob sonst die Nachbarfelder.
		tcombo->setFixedWidth(dock->fontMetrics().horizontalAdvance(QStringLiteral("0-255")) +
				      dock->fontMetrics().averageCharWidth() + 18);
		tcombo->setFixedHeight(fh);
		tcombo->setToolTip(QStringLiteral(
			"Wert-Eingarte: Text, Zahl 0-255 (Regler), HEX (Farbpicker), px (Dropdown), Bool, Enum (Dropdown), Datei (Picker)"));
		tcombo->setAccessibleName(QStringLiteral("Typ der CSS-Regel %1").arg(name));
		tcombo->addItem(QStringLiteral("Text"), QStringLiteral("text"));
		tcombo->addItem(QStringLiteral("0-255"), QStringLiteral("num"));
		tcombo->addItem(QStringLiteral("HEX"), QStringLiteral("hex"));
		tcombo->addItem(QStringLiteral("px"), QStringLiteral("px"));
		tcombo->addItem(QStringLiteral("Bool"), QStringLiteral("bool"));
		tcombo->addItem(QStringLiteral("Enum"), QStringLiteral("enum"));
		tcombo->addItem(QStringLiteral("Datei"), QStringLiteral("file"));
		const int ti = tcombo->findData(type);
		tcombo->setCurrentIndex(ti >= 0 ? ti : 0);
		new TbComboPopupFit(tcombo); // Popup so breit wie die Eintraege (nicht elidiert)

		CssRuleRow r;
		r.name_edit = nedit;
		r.type_combo = tcombo;
		r.row_layout = row;
		auto onchange = [collect_css, schedule_save]() {
			if (collect_css())
				schedule_save();
		};
		auto built = build_value_widget(tcombo->currentData().toString(), value, onchange);
		r.value_widget = built.first;
		if (r.value_widget && r.value_widget->inherits("QComboBox"))
			r.value_widget->setAccessibleName(QStringLiteral("Wert der CSS-Regel %1").arg(name));
		r.getter = built.second;
		if (*css_collapsed) {
			r.name_edit->hide();
			r.type_combo->hide();
			r.value_widget->hide();
		}
		// Senkrechter Drag-Strich zwischen Regel-Name und Wert-Box.
		auto *split = new SplitHandle(
			fh, css_frame, [nedit]() { return nedit->width(); },
			[dock, nedit, css_frame](int w) {
				const int cw = std::clamp(w, 24, css_frame->width() - 170);
				dock->m_split_css_px = cw;
				apply_split_width_all(dock->tbCardList_ ? dock->tbCardList_->viewport() : css_frame,
						      QStringLiteral("css"), cw);
				css_frame->update();
			});
		if (*css_collapsed)
			split->hide();
		row->addWidget(r.name_edit, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - tb_metrics::kSplitLineInset);
		row->addWidget(split, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - (tb_metrics::kSplitW - 1 - tb_metrics::kSplitLineInset));
		row->addWidget(r.value_widget, 1, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap);
		row->addWidget(r.type_combo, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap);
		// Drag-Handle für Regelzeilen (verschiebbar).
		auto *css_drag = make_css_drag_bar(nedit);
		r.drag_bar = css_drag;
		if (*css_collapsed)
			css_drag->hide();
		row->addWidget(css_drag);
		css_layout->addLayout(row);
		css_rows->push_back(r);

		QObject::connect(nedit, &QLineEdit::textChanged, css_frame,
				 [onchange](const QString &) { onchange(); });

		wire_css_type_change(tcombo, nedit);
	};

	ctx_->make_rule_row = make_rule_row;
}

void CardRowBuilder::fill_css_rows()
{
	TextboxDock *const dock = dock_;
	const std::string card_id = card_id_;
	HandleLineGroupBox *css_frame = css_frame_;
	QVBoxLayout *css_layout = css_layout_;
	IconSquareButton *css_add_btn = css_add_btn_;
	IconSquareButton *css_del_btn = css_del_btn_;
	const auto schedule_save = ctx_->schedule_save;
	const auto refresh_item = ctx_->refresh_item;
	const auto css_collapsed = ctx_->css_collapsed;
	const auto css_rows = ctx_->css_rows;
	const auto collect_css = ctx_->collect_css;
	const auto make_rule_row = ctx_->make_rule_row;
	auto rebuild_css_rows = [dock, card_id, css_layout, css_frame, css_rows, make_rule_row, css_collapsed,
				 refresh_item]() {
		while (css_layout->count() > 1) {
			QLayoutItem *it = css_layout->takeAt(1);
			// Die Regelzeilen sind SUB-LAYOUTS (QHBoxLayout) — nur die Hülle zu
			// löschen ließ alle Widgets als Waisen im Frame stapeln (ohne Abstand,
			// Elemente ineinander). Contents rekursiv entsorgen.
			if (QLayout *sub = it->layout()) {
				while (QLayoutItem *si = sub->takeAt(0)) {
					if (QWidget *w = si->widget())
						w->deleteLater();
					delete si;
				}
			} else if (QWidget *w = it->widget()) {
				w->deleteLater();
			}
			delete it;
		}
		css_rows->clear();
		TextboxCard *c = dock->find_card_mut(card_id);
		if (!c)
			return;
		for (const auto &rule : c->style) {
			QString type = QString::fromUtf8(rule.type.c_str());
			if (type.isEmpty())
				type = QString::fromUtf8(infer_style_type(rule.value).c_str());
			make_rule_row(QString::fromUtf8(rule.name.c_str()), type,
				      QString::fromUtf8(rule.value.c_str()));
		}
		// Bekannte Farb-/Deckkraft-Variablen als Regelzeilen seedieren,
		// damit Farben/Deckkraft/Rainbow immer als generelle Regeln sichtbar sind.
		auto has_var = [&](const char *n) {
			for (auto &r : *css_rows)
				if (r.name_edit->text() == QString::fromLatin1(n))
					return true;
			return false;
		};
		auto seed = [&](const char *n, const QString &type, const QString &v) {
			if (!has_var(n))
				make_rule_row(QString::fromLatin1(n), type, v);
		};
		seed("--tb-color-text", "hex",
		     QString::fromUtf8((c->text_color.empty() ? "#000000" : c->text_color).c_str()));
		seed("--tb-color-box", "hex",
		     QString::fromUtf8((c->box_color.empty() ? "#ffffff" : c->box_color).c_str()));
		seed("--tb-corner-color-a", "hex",
		     QString::fromUtf8((c->corner_color_a.empty() ? "#fce647" : c->corner_color_a).c_str()));
		seed("--tb-corner-color-b", "hex",
		     QString::fromUtf8((c->corner_color_b.empty() ? "#fce647" : c->corner_color_b).c_str()));
		seed("--tb-corner-opacity-a", "num", QString::number(c->corner_opacity_a));
		seed("--tb-corner-opacity-b", "num", QString::number(c->corner_opacity_b));
		seed("--tb-text-opacity", "num", QString::number(c->text_opacity));
		seed("--tb-box-opacity", "num", QString::number(c->box_opacity));
		seed("--tb-rainbow", "bool", c->rainbow_corners ? QStringLiteral("1") : QStringLiteral("0"));
		// Animation als generelle CSS-Regelzeilen (Template nutzt --show-anim).
		seed("--show-anim", "bool", c->show_anim ? QStringLiteral("1") : QStringLiteral("0"));
		seed("--anim-file", "file", QString::fromUtf8(c->anim_file.c_str()));
		seed("--anim-scale", "enum", QString::number(c->anim_scale));
		seed("--anim-x", "px", QString::number(c->anim_x) + QStringLiteral("px"));
		seed("--anim-y", "px", QString::number(c->anim_y) + QStringLiteral("px"));
		// Box-Position/Skalierung als generelle CSS-Regelzeilen
		seed("--box-x", "px", QString::number(c->box_x) + QStringLiteral("px"));
		seed("--box-y", "px", QString::number(c->box_y) + QStringLiteral("px"));
		seed("--box-scale", "enum", QString::number(c->box_scale));
		// Noch unbenannte Zeilen (per "+" angelegt) bleiben bis zur Benennung sichtbar.
		const auto pend = dock->m_css_pending.value(QString::fromStdString(card_id));
		for (const auto &pr : pend)
			make_rule_row(QString::fromUtf8(pr.name.c_str()),
				      QString::fromUtf8((pr.type.empty() ? std::string("text") : pr.type).c_str()),
				      QString::fromUtf8(pr.value.c_str()));
		// Default-Breite der Namensfelder (ohne gezogenen Split) = laengster
		// Name der Sektion, damit „--tb-color-text" usw. ganz lesbar sind. Alle Zeilen
		// gleich breit; gedeckelt, damit Wert/Typ/Striche weiter ins Dock passen.
		if (dock->m_split_css_px <= 0 && !css_rows->empty()) {
			const QFontMetrics nfm = css_rows->front().name_edit->fontMetrics();
			int text_w = 0;
			for (const auto &r : *css_rows)
				text_w = std::max(text_w, nfm.horizontalAdvance(r.name_edit->text()));
			QLineEdit *probe = css_rows->front().name_edit;
			probe->ensurePolished();
			const int chrome =
				std::max(0, probe->sizeHint().width() - nfm.horizontalAdvance(QLatin1Char('x')) * 17);
			const int min_w = dock->fontMetrics().averageCharWidth() * 10;
			const int list_w = dock->tbCardList_ ? dock->tbCardList_->width() : 0;
			const int frame_inner = list_w - tb_metrics::kCardWidthInset - 2 * tb_metrics::kCardPad - 2 -
						tb_metrics::kFramePadL - tb_metrics::kFramePadR;
			const int max_w = frame_inner > 0 ? std::max(min_w, frame_inner * 42 / 100)
							  : text_w + chrome + 2;
			const int w = std::clamp(text_w + chrome + 2, min_w, max_w);
			if (!dock->tbCardList_ || !dock->tbCardList_->isVisible())
				dock->m_css_width_stale.insert(QString::fromStdString(card_id));
			for (const auto &r : *css_rows) {
				r.name_edit->setFixedWidth(w);
				r.name_edit->setCursorPosition(0);
			}
		}
		refresh_item(); // Zeilen neu gebaut — Item-Höhe neu
	};

	rebuild_css_rows();

	QObject::connect(css_add_btn, &QPushButton::clicked, dock,
			 [dock, card_id, make_rule_row, collect_css, schedule_save]() {
				 make_rule_row(QStringLiteral("--"), QStringLiteral("text"), QString());
				 // collect_css merkt die unbenannte Zeile in m_css_pending vor — der
				 // Rebuild baut sie wieder auf (sonst verschwände sie sofort wieder).
				 if (collect_css())
					 schedule_save();
				 // Eingeklappt waere die neue Zeile unsichtbar: Section aufklappen.
				 dock->m_css_collapsed[QString::fromStdString(card_id)] = false;
				 dock->save_collapse_state();
				 dock->rebuild_deferred(card_id); // neue Zeile -> Box neu aufbauen
			 });

	QObject::connect(css_del_btn, &QPushButton::clicked, dock,
			 [dock, card_id, css_layout, css_frame, css_rows, collect_css, schedule_save, refresh_item]() {
				 if (css_rows->empty())
					 return;
				 QLayoutItem *it = css_layout->takeAt(css_layout->count() - 1);
				 // Regelzeilen sind SUB-LAYOUTS — nur `delete it` ließ Kinder als Waisen
				 // im Frame stapeln (zusammengequetscht/ineinander).
				 if (QLayout *sub = it->layout()) {
					 while (QLayoutItem *si = sub->takeAt(0)) {
						 if (QWidget *w = si->widget())
							 w->deleteLater();
						 delete si;
					 }
				 } else if (QWidget *w = it->widget()) {
					 w->deleteLater();
				 }
				 delete it;
				 css_rows->pop_back();
				 if (collect_css())
					 schedule_save();
				 dock->rebuild_deferred(card_id); // geloeschte Zeile -> Box neu aufbauen
			 });
}

void CardRowBuilder::build_template_group()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	const int btn_sz = btn_sz_;
	const int fh = fh_;
	HandleLineWidget *card_widget = card_widget_;
	QVBoxLayout *inner_layout = inner_layout_;
	IconSquareButton *style_toggle_btn = style_toggle_btn_;
	const std::string card_id = card_id_;
	QFrame *style_section = style_section_;
	QVBoxLayout *style_layout = style_layout_;
	const auto refresh_item = ctx_->refresh_item;
	// Karten-Vorlage per Pfad-Eingabe (statt Dropdown). leer =
	// klassischer Weg (template_id leer); einfacher Name = Vorlagen-Ordner;
	// voller Pfad = direkte .html-Datei anywhere. Wechsel -> write_card neu +
	// Browser-Source-Reload (Document-Neuerstellung), gequetscht per Timer.
	auto *tpl_grp = new HandleLineGroupBox(QStringLiteral("VORLAGE"), style_section);
	// Figma: die Box SELBST ist die inset-Bar (367×51): Label oben innen,
	// darunter Feld + Download-Chip — keine zusaetzliche Kopfzeilen-Bar.
	tpl_grp->setProperty("tbNoHeaderBar", true);
	tpl_grp->setToolTip(
		QStringLiteral("Pfad zur Vorlagen-HTML. Leer = index.html (classic). Einfacher Name (z.B. minimal) = "
			       "Vorlagen-Ordner; voller Pfad = direkte Datei. Ordner-Icon wählt eine .html."));
	tpl_grp->setAttribute(Qt::WA_StyledBackground, true);
	// VORLAGE-Frame = card_bg + chip_border, Radius 4. Ebene 2 — der
	// Titel ist das erste Element: Frame-Rand -> Titel-Schrift (sichtbare Ink-
	// Oberkante), Titel-Schrift -> Feld, Feld -> Rand (links/rechts/unten) und
	// Feld | Download-Chip sind alle kSpaceSection. Die Ink-Lage kommt aus den
	// Font-Metriken (Titel-Rect beginnt an der Innenkante, Text oben ausgerichtet).
	tpl_grp->ensurePolished();
	const QFontMetrics tpl_fm(tpl_grp->font());
	const QRect tpl_ink = tpl_fm.tightBoundingRect(QStringLiteral("VORLAGE"));
	const int tpl_ink_top = std::max(0, tpl_fm.ascent() + tpl_ink.top()); // Ink-Oberkante im Titel-Rect
	const int tpl_title_top = std::max(0, tb_metrics::kSpaceSection - tpl_ink_top);
	// Versalien enden auf der Zeile ueber der Baseline (Baseline = Titel-Oberkante + ascent).
	const int tpl_title_zone = tpl_title_top + tpl_fm.ascent() + tb_metrics::kSpaceSection;
	tpl_grp->setStyleSheet(
		QStringLiteral(
			"QGroupBox { padding: 0px; margin: 0px; padding-top: %3px; border: 1px solid %1; border-radius: 4px;"
			" background-color: %2; }"
			"QGroupBox::title { subcontrol-origin: padding; subcontrol-position: top left; left: %4px; top: %5px;"
			" padding: 0px; }")
			.arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg()))
			.arg(tpl_title_zone)
			.arg(tb_metrics::kGroupPadL)
			.arg(tpl_title_top));
	auto *tpl_grp_layout = new QVBoxLayout(tpl_grp);
	tpl_grp_layout->setContentsMargins(tb_metrics::kGroupPadL, 0, tb_metrics::kGroupPadR, tb_metrics::kFramePadB);
	tpl_grp_layout->setSpacing(tb_metrics::kGroupRowGap);
	auto *tpl_row = new QHBoxLayout();
	tpl_row->setContentsMargins(0, 0, 0, 0);
	tpl_row->setSpacing(tb_metrics::kGroupRowGap); // Ebene 2 — Feld | Download-Chip
	auto *tpl_edit = new QLineEdit(style_section);
	tpl_edit->setObjectName(QStringLiteral("tbTemplatePath"));
	tpl_edit->setPlaceholderText(QStringLiteral("index.html (leer = classic) oder Pfad zur Vorlage"));
	tpl_edit->setToolTip(tpl_grp->toolTip());
	tpl_edit->setFixedHeight(fh);
	tpl_edit->setProperty("tbInBar", true); // Figma: randlos in der VORLAGE-inset-Bar
	tpl_edit->setProperty(
		"tbFieldBar",
		true); // Figma Group 1 (SVG): eigenes Feld inset_field + accent (QSS-Regel nach tbInBar gewinnt)
	// Beim Laden: absoluten Pfad im Vorlagen-Ordner auf einfachen Namen normalisieren
	tpl_edit->setText(normalize_template_id(QString::fromUtf8(card.template_id.c_str())));
	tpl_edit->setCursorPosition(0);
	// ToolTip zeigt immer den vollen Pfad (unabhängig von der Anzeige)
	tpl_edit->setToolTip(QString::fromUtf8(card.template_id.c_str()));
	tpl_edit->setAccessibleName(
		QStringLiteral("Vorlagenpfad der Karte %1").arg(QString::fromUtf8(card.id.c_str())));
	auto *tpl_pick = new IconSquareButton(btn_sz, style_section);
	tpl_pick->setObjectName(QStringLiteral("tbTemplatePick"));
	tpl_pick->setIcon(dock->palette_icon("download.svg"));
	tpl_pick->setIconSize(QSize(22, 22));
	tpl_pick->setToolTip(QStringLiteral("Vorlagen-Datei (.html) auswählen"));
	tpl_pick->setAccessibleName(QStringLiteral("Vorlagen-Datei (.html) auswählen"));
	tpl_pick->setProperty("class", "iconbtn");
	tpl_pick->setProperty("tbChip", true);
	tpl_row->addWidget(tpl_edit, 1);
	tpl_row->addWidget(tpl_pick);
	tpl_grp_layout->addLayout(tpl_row);
	style_layout->addWidget(tpl_grp);
	// Für refresh_templates_ui() (State-Änderung von außen) am Row erreichbar.
	card_widget->setProperty("tbHasTemplate", true);

	// QCompleter mit allen .html-Dateien in templates_dir() zur Schnellauswahl.
	{
		const std::string tpl_dir = textbox_html::templates_dir();
		if (!tpl_dir.empty()) {
			QStringList html_files;
			std::error_code ec;
			for (const auto &entry :
			     std::filesystem::directory_iterator(std::filesystem::u8path(tpl_dir), ec)) {
				if (!entry.is_regular_file())
					continue;
				const std::string name = entry.path().filename().u8string();
				if (name.size() >= 6 && name.compare(name.size() - 5, 5, ".html") == 0) {
					html_files.append(QString::fromUtf8(name.c_str()));
				}
			}
			if (!html_files.isEmpty()) {
				html_files.sort(Qt::CaseInsensitive);
				auto *completer = new QCompleter(html_files, style_section);
				completer->setCaseSensitivity(Qt::CaseInsensitive);
				completer->setFilterMode(Qt::MatchContains);
				tb_style_completer_popup(completer, dock->profil_select_);
				tpl_edit->setCompleter(completer);
			}
		}
	}

	// Collapse-Zustand des Stil-Bereichs persistent (wie die Sections) —
	// rebuild_rows nach ▼/▶ einer Section klappte ihn sonst wieder auf.
	const bool style_collapsed = dock->m_style_collapsed.value(QString::fromStdString(card_id), false);
	style_section->setVisible(!style_collapsed);
	style_section->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	inner_layout->addWidget(style_section);
	if (style_collapsed) {
		style_toggle_btn->setIcon(dock->palette_icon("chevron_right.svg"));
		style_toggle_btn->setToolTip(QStringLiteral("Stil-Optionen ausklappen"));
	}

	QObject::connect(style_toggle_btn, &QPushButton::clicked, dock,
			 [dock, card_id, style_section, style_toggle_btn, refresh_item]() {
				 // M7-2: isHidden() statt isVisible() — isVisible() ist auch bei
				 // verstecktem Dock-Parent false und flippt das Chevron-Icon vor dem
				 // echten State-Change.
				 const bool expand = style_section->isHidden();
				 style_section->setVisible(expand);
				 dock->m_style_collapsed[QString::fromStdString(card_id)] = !expand;
				 dock->save_collapse_state();
				 style_toggle_btn->setIcon(
					 dock->palette_icon(expand ? "chevron_down.svg" : "chevron_right.svg"));
				 style_toggle_btn->setToolTip(expand ? QStringLiteral("Stil-Optionen einklappen")
								     : QStringLiteral("Stil-Optionen ausklappen"));
				 refresh_item();
			 });

	tpl_edit_ = tpl_edit;
	tpl_pick_ = tpl_pick;
}

void CardRowBuilder::build_actions()
{
	TextboxDock *const dock = dock_;
	const int fh = fh_;
	HandleLineWidget *card_widget = card_widget_;
	QVBoxLayout *inner_layout = inner_layout_;
	const std::string card_id = card_id_;
	QFrame *style_section = style_section_;
	QLineEdit *tpl_edit = tpl_edit_;
	IconSquareButton *tpl_pick = tpl_pick_;
	auto *actions_layout = new QHBoxLayout();
	actions_layout->setContentsMargins(0, 0, 0, 0);
	actions_layout->setSpacing(tb_metrics::kActionGap); // Ebene 1 — beide Buttons 50/50

	auto *to_scene_btn = new QPushButton(QStringLiteral("Zu Szene"), card_widget);
	to_scene_btn->setObjectName(QStringLiteral("tbBtnGreen"));
	to_scene_btn->setFixedHeight(fh); // so hoch wie Felder und Chips
	to_scene_btn->setToolTip(
		QStringLiteral("Karte als Text-Quelle in die aktuelle Szene legen oder aktualisieren"));

	auto *clear_src_btn = new QPushButton(QStringLiteral("Leeren"), card_widget);
	clear_src_btn->setObjectName(QStringLiteral("tbBtnRed"));
	clear_src_btn->setFixedHeight(fh);
	clear_src_btn->setToolTip(QStringLiteral("Text der Quelle auf leer setzen — die Quelle bleibt in der Szene"));
	clear_src_btn->setProperty("tbDanger", true);
	{
		/* dock_qss begrenzt QPushButton auf die Bar-Hoehe (max-height) —
		 * die Aktions-Buttons lokal freigeben, nur Hoehe. QSS-min/max-height
		 * ist die INHALTS-Hoehe (ohne 1-px-Rahmen) — wie bei den Chips Aussenhoehe =
		 * setFixedHeight, sonst waere der Button 2 px hoeher und saesse tiefer
		 * im Layout-Slot (Karten-Unterrand nicht mehr kSpaceCard). */
		const QString h_qss = QStringLiteral("QPushButton { min-height: %1px; max-height: %1px; }").arg(fh - 2);
		to_scene_btn->setStyleSheet(h_qss);
		clear_src_btn->setStyleSheet(h_qss);
		// Nach dem Polish (QSS setzt min/max) die Aussenhoehe fest
		// machen — max < min liess QLayout den Button im Slot versetzen.
		for (QPushButton *b : {to_scene_btn, clear_src_btn})
			new FixedHeightGuard(b, fh);
	}

	// Figma Group 1: exakt gleiche Breiten (50/50) unabhaengig von der Textlaenge.
	to_scene_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	clear_src_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	actions_layout->addWidget(to_scene_btn, 1);
	actions_layout->addWidget(clear_src_btn, 1);
	inner_layout->addLayout(actions_layout);

	// Kein Spacer unter den Buttons — Item-Höhe = Content-SizeHint, damit unter
	// „Zu Szene“/„Leeren“ kein Rest-Spacing steht.

	// Pfad-Eingabe -> debounce (Tippen soll nicht jeden Character
	// reloaden), Picker -> sofort übernehmen.
	auto *tpl_timer = new QTimer(style_section);
	tpl_timer->setSingleShot(true);
	tpl_timer->setInterval(650);
	QObject::connect(tpl_edit, &QLineEdit::textChanged, tpl_timer, [tpl_timer]() { tpl_timer->start(); });
	QObject::connect(tpl_timer, &QTimer::timeout, dock,
			 [dock, card_id, tpl_guard = QPointer<QLineEdit>(tpl_edit)]() {
				 // style_section (und damit tpl_edit) kann vor dem Timeout
				 // zerstört sein — QPointer guardet den dangling Zeiger.
				 if (!tpl_guard)
					 return;
				 const QString t = tpl_guard->text().trimmed();
				 // Beim Speichern: absoluten Pfad im Vorlagen-Ordner auf einfachen Namen normalisieren
				 const QString normalized = normalize_template_id(t);
				 TextboxCard *c = dock->find_card_mut(card_id);
				 if (!c || c->template_id == normalized.toUtf8().toStdString())
					 return;
				 dock->apply_template_id(card_id, normalized.toUtf8().toStdString());
			 });
	QObject::connect(tpl_pick, &QPushButton::clicked, dock, [dock, card_id, tpl_edit]() {
		const QString start = QString::fromUtf8(textbox_html::templates_dir().c_str());
		const QString chosen = QFileDialog::getOpenFileName(
			dock, QStringLiteral("Vorlage wählen"), start,
			QStringLiteral("Vorlagen (*.html);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty()) {
			// Picker: absoluten Pfad im Vorlagen-Ordner auf einfachen Namen normalisieren
			const QString normalized = normalize_template_id(chosen);
			tpl_edit->setText(normalized);
			tpl_edit->setCursorPosition(0);
			dock->apply_template_id(card_id, normalized.toUtf8().toStdString());
		}
	});

	QObject::connect(to_scene_btn, &QPushButton::clicked, dock, [dock, card_id]() {
		if (TextboxCard *c = dock->find_card_mut(card_id)) {
			// Abgelehnt wird vor jeder Zustandsaenderung: sonst hoebe ein nicht
			// ausgefuehrtes "Zu Szene" das "Leeren" auf. Das Erfolgs-Log schreibt
			// send_to_current_scene selbst (mit Szenenname).
			if (textbox_scene::name_taken_by_foreign(card_id)) {
				blog(LOG_INFO,
				     "[textbox] Zu Szene für Karte '%s' abgelehnt: Name gehört einer fremden Quelle",
				     card_id.c_str());
				dock->set_dock_status(
					QStringLiteral("„%1“ ist eine andere OBS-Quelle – nicht verändert")
						.arg(QString::fromStdString(textbox_scene::source_name(card_id))),
					true);
				return;
			}
			// Explizites Senden hebt ein vorheriges "Leeren" auf und blendet das Item ein.
			if (c->cleared) {
				c->cleared = false;
				dock->save_state();
			}
			if (!textbox_scene::send_to_current_scene(*c, dock->state_.settings, true))
				blog(LOG_INFO, "[textbox] Karte '%s' nicht an die aktuelle Szene gesendet",
				     card_id.c_str());
			else
				dock->record_card_scenes(card_id);
		}
	});

	QObject::connect(clear_src_btn, &QPushButton::clicked, dock, [dock, card_id]() {
		if (TextboxCard *c = dock->find_card_mut(card_id)) {
			dock->capture_undo_snapshot(); // Undo stellt den Text wieder her
			// Persistent leeren: Szenenwechsel, Neustart, Reload und Heal schreiben
			// die Quelle leer, bis "Zu Szene" oder eine Bearbeitung kommt.
			c->cleared = true;
			dock->save_state();
			textbox_scene::update_everywhere(*c, true, dock->state_.settings);
		}
	});
}

void CardRowBuilder::wire_card_buttons()
{
	TextboxDock *const dock = dock_;
	QLineEdit *id_edit = id_edit_;
	IconSquareButton *dup_btn = dup_btn_;
	IconSquareButton *del_btn = del_btn_;
	const std::string card_id = card_id_;
	const auto schedule_save = ctx_->schedule_save;
	QObject::connect(del_btn, &QPushButton::clicked, dock, [dock, card_id]() {
		if (dock->state_.find(card_id))
			dock->capture_undo_snapshot();
		// Karte geloescht: ihre Quelle soll beim naechsten Laden nicht zurueckkommen.
		scene_record_forget(dock->state_, card_id);
		if (dock->state_.remove_card(card_id)) {
			dock->save_state();
		}
		// Karte weg -> HTML-Datei ebenfalls löschen, sonst bleiben Orphan-Dateien.
		std::error_code ec;
		std::filesystem::remove(std::filesystem::u8path(textbox_html::cards_dir() + "/" +
								textbox_html::sanitize_card_id(card_id) + ".html"),
					ec);
		// Platzierung sichern: Undo legt die Quelle dort wieder an, wo sie war.
		auto placements = textbox_scene::remove_everywhere(card_id);
		if (!placements.empty())
			dock->removed_placements_[card_id] = std::move(placements);
		dock->rebuild_rows_keep_scroll(); // Nachbarkarten bleiben stehen, kein Sprung ans Ende
	});

	QObject::connect(dup_btn, &QPushButton::clicked, dock, [dock, card_id]() {
		const TextboxCard *src = dock->find_card_mut(card_id);
		if (!src)
			return;
		dock->capture_undo_snapshot();
		TextboxCard copy = *src;
		TextboxCard &nc = dock->state_.add_card();
		const std::string new_id = nc.id;
		nc = copy;
		nc.id = new_id;
		nc.cleared = false; // neue Karte: mit Text senden
		dock->create_row_item(nc);
		dock->update_card_list_height();
		dock->refresh_top_row();
		dock->save_state();
		if (card_any_text_field(nc)) {
			if (textbox_scene::send_to_current_scene(nc, dock->state_.settings))
				dock->record_card_scenes(new_id);
		} else {
			textbox_scene::reload_everywhere(nc, dock->state_.settings);
		}
	});

	// ID-Umbenennung: validate, alte HTML-Datei + Sources entfernen, Widget neu bauen.
	QObject::connect(id_edit, &QLineEdit::editingFinished, dock, [dock, card_id, id_edit, schedule_save]() {
		const QString t = id_edit->text().trimmed();
		static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
		const std::string new_id = t.toStdString();
		if (new_id == card_id)
			return;
		if (!re.match(t).hasMatch() || dock->find_card_mut(new_id)) {
			id_edit->setText(QString::fromUtf8(card_id.c_str()));
			return;
		}
		// Eine fremde Quelle trägt den Zielnamen: umbenennen ginge nicht und eine
		// neu angelegte Quelle hieße "Textbox X 2" — ID daher nicht übernehmen.
		if (textbox_scene::name_taken_by_foreign(new_id)) {
			id_edit->setText(QString::fromUtf8(card_id.c_str()));
			dock->set_dock_status(QStringLiteral("„%1“ ist eine andere OBS-Quelle – ID nicht geändert")
						      .arg(QString::fromStdString(textbox_scene::source_name(new_id))),
					      true);
			return;
		}
		TextboxCard *c = dock->find_card_mut(card_id);
		if (!c)
			return;
		dock->capture_undo_snapshot();
		std::error_code ec;
		std::filesystem::remove(std::filesystem::u8path(textbox_html::cards_dir() + "/" +
								textbox_html::sanitize_card_id(card_id) + ".html"),
					ec);
		const bool had_text = card_any_text_field(*c);
		c->id = new_id;
		scene_record_rename_card(dock->state_, card_id, new_id);
		dock->rename_collapse_state(card_id, new_id);
		// Neue ID "boxN" sofort reservieren, damit sie auch im gespeicherten next_id steckt.
		dock->state_.sync_next_id();
		dock->save_state();
		// Vorhandene Quelle umbenennen (obs_source_set_name) statt löschen + neu
		// anlegen: alle Szenen-Items behalten Transform, Filter, Crop und Ebene.
		if (textbox_scene::rename_source(card_id, *c, dock->state_.settings)) {
			textbox_scene::update_everywhere(*c, false, dock->state_.settings);
		} else if (textbox_scene::source_exists(card_id)) {
			// Fallback (Zielname von einer verwaisten eigenen Quelle belegt): Platzierungen
			// mitnehmen und unter dem neuen Namen wiederherstellen — so bleibt die Quelle
			// auffindbar und behält Transform, Crop und Ebene.
			const auto placements = textbox_scene::remove_everywhere(card_id);
			if (textbox_scene::restore_source(*c, dock->state_.settings, placements, true) == 0) {
				if (had_text)
					textbox_scene::send_to_current_scene(*c, dock->state_.settings);
				else
					textbox_scene::reload_everywhere(*c, dock->state_.settings);
			}
		} else {
			// Keine Quelle vorhanden: nur HTML unter der neuen ID schreiben.
			textbox_scene::reload_everywhere(*c, dock->state_.settings);
		}
		dock->record_card_scenes(new_id);
		// Widget mit neuer ID neu aufbauen (alte Handler capturen die alte ID).
		dock->rebuild_rows();
		// Dirty-Eintrag mit der NEUEN ID (die alte ID existiert nicht mehr).
		dock->mark_card_dirty_and_schedule(new_id);
	});
}

QListWidgetItem *CardRowBuilder::finalize_item()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	const int row = row_;
	QListWidgetItem *item = item_;
	HandleLineWidget *card_widget = card_widget_;
	// Als QListWidgetItem in die Liste einfügen
	item->setData(Qt::UserRole, QString::fromUtf8(card.id.c_str()));
	QSize sh0 = card_widget->sizeHint();
	// Deterministische Breiten-Kappe wie refresh_item (contentsRect blieb nach Expand-Aufblaehung zu breit).
	const int vw0 = dock->tbCardList_->width() - tb_metrics::kCardWidthInset;
	if (vw0 > 0)
		sh0.setWidth(vw0); // Breiten-Cap wie refresh_item
	item->setSizeHint(sh0);
	if (row >= 0)
		dock->tbCardList_->insertItem(row, item);
	else
		dock->tbCardList_->addItem(item);
	dock->tbCardList_->setItemWidget(item, card_widget);
	// Item-Hoehe folgt dem Karten-Layout (LayoutRequest -> sync_item_height):
	// sh0 oben misst das noch ungepolishte Widget. Je nach Startzeitpunkt
	// (Theme-Schrift/QSS schon da oder nicht) war es live 6 px zu hoch, und
	// QBoxLayout verteilte die Luft auf die Luecken (Karte 333 statt 327).
	card_widget->installEventFilter(dock);
	return item;
}

} // namespace tb::ui

using namespace tb::ui;

QListWidgetItem *TextboxDock::create_row_item(const TextboxCard &card, int row)
{
	return CardRowBuilder(this, card, row).build();
}
