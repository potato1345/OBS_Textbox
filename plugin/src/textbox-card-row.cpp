/*
 * textbox-card-row.cpp — builds one card row of the dock (CardRowBuilder).
 * One method per card block; handlers that run after building capture
 * the dock (dock) and the row state by value.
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
#include "textbox-i18n.hpp"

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

// A rule row: variable name + value input type + value widget.
struct CssRuleRow {
	QLineEdit *name_edit = nullptr;
	QComboBox *type_combo = nullptr;
	QWidget *value_widget = nullptr;
	QWidget *drag_bar = nullptr;
	QHBoxLayout *row_layout = nullptr;
	std::function<QString()> getter;
};

// A SPECIFIC rule row: label chip, value field and drag handle are always reordered,
// appended and removed together.
struct RuleRowWidgets {
	QLineEdit *label = nullptr;
	QLineEdit *value = nullptr;
	QWidget *handle = nullptr;
};

// Split handles find the name fields of their section via this property (value "rows" or
// "css") instead of via the placeholder text.
constexpr char kRuleLabelProp[] = "tbRuleLabel";

// The column width is shared across the dock (m_split_rows_px / m_split_css_px): apply it
// live to the name fields of ALL cards, without a rebuild — before, only the dragged card
// followed, the others only after a rebuild.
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
		f->update(); // the continuous handle line follows the new column center
}

// Shared state of a card row: the rule row lists and the lambdas that the row's signal
// handlers call later. Child of the card widget, so it lives as long as the row; the
// handlers additionally hold their own copies of the shared_ptr/std::function, so the
// lifetime is the same as before.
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

// Builds the widget of a card (ID row, specific rules, general CSS rules, TEMPLATE,
// actions) and appends it as an item to the card list. Lives only during building;
// everything handlers need later sits in CardRowContext or is captured by value by the
// lambdas. The steps run in a fixed order (widget, focus and layout order depend on it).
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
	void show_field_starts();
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
	show_field_starts();
	return finalize_item();
}

void CardRowBuilder::show_field_starts()
{
	// Programmatically set text (building, import, undo) puts the cursor at the end, and
	// QLineEdit scrolls there: long rows showed only their end. All fields of a card are
	// created here, so this one place is enough.
	for (QLineEdit *e : card_widget_->findChildren<QLineEdit *>())
		if (!e->hasFocus())
			e->setCursorPosition(0);
}

void CardRowBuilder::setup_card_widget()
{
	TextboxDock *const dock = dock_;
	const TextboxCard &card = card_;
	const int btn_sz = tb_bar_h(dock);  // Figma Group 1 (SVG): Chips/Felder 29
	const int fh = tb_bar_h(dock);      // all inputs/dropdowns the same size as the icon buttons
	auto *item = new QListWidgetItem(); // declared early: refresh_item captures it
	// HandleLineWidget instead of QWidget — continuous idle line of the width handle
	// column (paintEvent only, no layout metric changed).
	auto *card_widget = new HandleLineWidget(dock);
	card_widget->setProperty("tbCardId", QString::fromUtf8(card.id.c_str()));
	card_widget->setMinimumWidth(
		dock->fontMetrics().averageCharWidth() *
		18); // 28*acw (~490 px) would be wider than the viewport -> expanded cards ran past the dock
	// NO WA_TransparentForMouseEvents: otherwise all clicks fall through the card into
	// the viewport (QListWidget selection = blue, edit fields and drag bars never receive
	// mouse events).

	auto *inner_layout = new QVBoxLayout(card_widget);
	// Figma Group 1: card x=6 -> ID chip x=12, action buttons end 6 above the card's bottom
	// edge.
	inner_layout->setContentsMargins(tb_metrics::kCardPad, tb_metrics::kCardPad, tb_metrics::kCardPad,
					 tb_metrics::kCardPad);
	inner_layout->setSpacing(tb_metrics::kFrameGap); // level 1 — blocks among each other = card edge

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
	// ID bar exactly at button height — the list item stretch must not inflate it
	// (otherwise space above/below the ID input).
	id_bar->setFixedHeight(btn_sz);
	auto *id_layout = new QHBoxLayout(id_bar);
	// Figma: ID row without its own bar painting (QFrame#tbIdBar transparent): "ID" chip
	// + field bar (tbFieldBar) + 3 framed chips.
	id_layout->setContentsMargins(0, 0, 0, 0);
	id_layout->setSpacing(tb_metrics::kIdRowGap); // level 1
	{
		/* Colors come from the dock QSS (palette-derived); only fix sizes here. */
		id_bar->setStyleSheet(
			QStringLiteral("QPushButton { margin: 0px; padding: 0px; min-height: %1px; max-height: %1px; }")
				.arg(btn_sz));
	}

	auto *id_prefix = new QLabel(QStringLiteral("ID"), id_bar);
	id_prefix->setObjectName(QStringLiteral("tbIdPrefix"));
	id_prefix->setFixedHeight(btn_sz);
	id_prefix->setFixedWidth(tb_metrics::kIdChipW); // Figma Group 1 (SVG): "ID" chip 28 wide
	id_prefix->setAlignment(Qt::AlignCenter);

	auto *id_edit = new QLineEdit(QString::fromUtf8(card.id.c_str()), id_bar);
	id_edit->setObjectName(QStringLiteral("tbIdValue"));
	id_edit->setToolTip(tbt("Card.RenameIDEnterLettersDigitsAnd"));
	id_edit->setAccessibleName(tbt("Misc.CardID"));
	id_edit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	/* Limit the ID input to button height — otherwise the field sticks out of the
	 * ID row and looks too tall. */
	id_edit->setFixedHeight(btn_sz);          // exactly the same height as all buttons
	id_edit->setProperty("tbFieldBar", true); // Figma: own inset field bar

	auto *style_toggle_btn = new IconSquareButton(btn_sz, id_bar);
	style_toggle_btn->setObjectName(QStringLiteral("tbStyleToggle"));
	style_toggle_btn->setFixedSize(btn_sz, btn_sz);
	style_toggle_btn->setIcon(dock->palette_icon("chevron_down.svg"));
	style_toggle_btn->setIconSize(QSize(18, 18));
	style_toggle_btn->setToolTip(tbt("Card.CollapseStyleOptions"));
	style_toggle_btn->setAccessibleName(tbt("Card.CollapseStyleOptions"));
	style_toggle_btn->setProperty("class", "iconbtn");
	style_toggle_btn->setProperty("tbChip", true);

	auto *dup_btn = new IconSquareButton(btn_sz, id_bar);
	dup_btn->setObjectName(QStringLiteral("tbDupBtn"));
	dup_btn->setFixedSize(btn_sz, btn_sz);
	dup_btn->setIcon(dock->palette_icon("copy.svg"));
	dup_btn->setIconSize(QSize(18, 18));
	dup_btn->setToolTip(tbt("Card.DuplicateCardNewIDSameContent"));
	dup_btn->setAccessibleName(tbt("Card.DuplicateCardNewIDSameContent"));
	dup_btn->setProperty("class", "iconbtn");
	dup_btn->setProperty("tbChip", true);

	auto *del_btn = new IconSquareButton(btn_sz, id_bar);
	del_btn->setObjectName(QStringLiteral("tbDelBtn"));
	del_btn->setFixedSize(btn_sz, btn_sz);
	del_btn->setIcon(dock->palette_icon("trash.svg"));
	del_btn->setIconSize(QSize(18, 18));
	del_btn->setToolTip(tbt("Card.DeleteCard"));
	del_btn->setAccessibleName(tbt("Card.DeleteCard"));
	del_btn->setProperty("tbDanger", true);
	del_btn->setProperty("tbChip", true);

	// Figma: "ID" chip, field bar, then copy/duplicate/delete as separate framed chips
	// outside the field bar. The "ID" chip sits WITHOUT a gap next to the ID field, then
	// the three square icon chips (tb_bar_h x tb_bar_h like all icon chips in the dock).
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
	// ID row -> SPECIFIC = level-1 spacing (no extra spacer as long as kIdToFrameGap ==
	// kFrameGap).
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
	// Dynamic rows (1..8) — label + value, with +/- controls.
	const std::string card_id = card.id;
	auto schedule_save = [dock, card_id]() {
		if (TextboxCard *c = dock->find_card_mut(card_id)) {
			// Editing cancels a previous Clear (the source shows text again).
			c->cleared = false;
			push_card_live(*c, dock->state_.settings);
		}
		dock->mark_card_dirty_and_schedule(card_id);
	};

	auto refresh_item = [dock, card_widget, item]() {
		// Recompute the item height after expand/collapse/row change — otherwise the list
		// item keeps its old size and stretches the content (space around the ID row). Width
		// cap: tbCardList paints items at sizeHint().width() and ignores the viewport clip —
		// expanded rules (17 rows, HEX buttons) inflated the card to 490px and the content
		// ran past the dock. Height stays uncapped, width = viewport width (the ScrollArea
		// adjusts it anyway).
		card_widget->layout()->activate();
		card_widget->updateGeometry();
		// Deterministic width cap at list width - 20: contentsRect stayed too wide after an expand inflation,
		// collapse never reset it.
		const int vw = dock->tbCardList_->width() - tb_metrics::kCardWidthInset;
		QSize sh = card_widget->sizeHint();
		if (vw > 0)
			sh.setWidth(vw);
		item->setSizeHint(sh);
		dock->update_card_list_height();
		dock->tbCardList_->viewport()->update();
		// Freshly inserted widgets (new rule row) are only polished/visible after the
		// next event loop -> sizeHint was still old. Re-measure once, batched; later
		// changes (delayed show of the new children) report via LayoutRequest through the
		// dock filter.
		dock->schedule_item_resync(card_widget);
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
	// Empty title: the header is lbl_rows (with buttons). The QGroupBox title duplicated
	// the row and inflated the area below the ID input.
	auto *rows_frame = new HandleLineGroupBox(QString(), card_widget);
	// The OBS theme's shorthand padding/margin inflates the box downwards/rightwards —
	// padding-top:0 alone was not enough (uneven gaps between the boxes). Full override:
	// edge = layout margin. Figma Group 1 (SVG): section frame = card_bg + chip_border,
	// radius 4.
	rows_frame->setStyleSheet(
		QStringLiteral(
			"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; background-color: %2; }")
			.arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg())));
	rows_frame->setProperty("tbNoHeaderBar", true); // Figma (SVG): only the pill, no header bar
	// Never grow vertically beyond sizeHint — the item stretch must not pull rows apart.
	rows_frame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	rows_frame->setAttribute(Qt::WA_StyledBackground, true);
	auto *rows_layout = new QVBoxLayout(rows_frame);
	// Figma Group 1 (SVG): frame x12.5/y115 -> pill x16.5/y119; the last row ends 5 before the frame
	// end.
	rows_layout->setContentsMargins(tb_metrics::kFramePadL, tb_metrics::kFramePadT, tb_metrics::kFramePadR,
					tb_metrics::kFramePadB);
	rows_layout->setSpacing(tb_metrics::kRuleRowGap); // level 2 — rows among each other = frame edge
	// Sort animation of the rule rows (index 0 = header bar, rows from 1).
	auto *rows_sorter = new RowSortAnimator(rows_frame, rows_layout, 1);

	auto *rows_bar = new QHBoxLayout();
	rows_bar->setContentsMargins(0, 0, 0, 0);
	rows_bar->setSpacing(tb_metrics::kChipGap); // level 2
	// Collapse state is persistent per card — rebuild_rows must not reset collapse/expand
	// (otherwise a half-empty box).
	auto rows_collapsed =
		std::make_shared<bool>(dock->m_rows_collapsed.value(QString::fromStdString(card_id), false));
	auto *lbl_rows = make_section_toolbtn(
		*rows_collapsed ? tbt("Card.SpecificRulesCollapsed") : tbt("Card.SpecificRulesExpanded"), rows_frame);
	lbl_rows->setToolTip(tbt("Card.ShowHideSpecificRules"));
	lbl_rows->setProperty("tbPill", true); // Figma (SVG): pill pill_bg, borderless
	auto *row_add_btn = new IconSquareButton(btn_sz, rows_frame);
	row_add_btn->setObjectName(QStringLiteral("tbRowAdd"));
	row_add_btn->setIcon(dock->palette_icon("plus.svg"));
	row_add_btn->setIconSize(QSize(18, 18));
	row_add_btn->setToolTip(tbt("Card.AddRowMax8"));
	row_add_btn->setAccessibleName(tbt("Card.AddRowMax8"));
	row_add_btn->setProperty("class", "iconbtn");
	row_add_btn->setProperty("tbChip", true);
	auto *row_del_btn = new IconSquareButton(btn_sz, rows_frame);
	row_del_btn->setObjectName(QStringLiteral("tbRowDel"));
	row_del_btn->setIcon(dock->palette_icon("trash.svg"));
	row_del_btn->setIconSize(QSize(18, 18));
	row_del_btn->setToolTip(tbt("Card.RemoveLastRowMin1"));
	row_del_btn->setAccessibleName(tbt("Card.RemoveLastRowMin1"));
	row_del_btn->setProperty("class", "iconbtn");
	row_del_btn->setProperty("tbDanger", true);
	row_del_btn->setProperty("tbChip", true);
	rows_bar->addWidget(lbl_rows);
	rows_bar->addStretch(1);
	// Figma (SVG): pill 30 high (y119), chips 29 high (y120) — flush at the bottom.
	rows_bar->addWidget(row_add_btn, 0, Qt::AlignBottom);
	rows_bar->addWidget(row_del_btn, 0, Qt::AlignBottom);
	rows_layout->addLayout(rows_bar);
	inner_layout->addWidget(rows_frame);

	// shared_ptr: the connect lambdas live on after the function ends.
	auto rule_rows = std::make_shared<std::vector<RuleRowWidgets>>();

	QObject::connect(lbl_rows, &QToolButton::clicked, rows_frame, [dock, card_id, rows_collapsed, lbl_rows]() {
		*rows_collapsed = !*rows_collapsed;
		dock->m_rows_collapsed[QString::fromStdString(card_id)] = *rows_collapsed;
		dock->save_collapse_state();
		const QString title = *rows_collapsed ? tbt("Card.SpecificRulesCollapsed")
						      : tbt("Card.SpecificRulesExpanded");
		lbl_rows->setText(title);
		// Rebuild the card — the item height follows the new sizeHint (hidden rows alone
		// do not shrink the hint).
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
		// Keep the legacy mirror in sync (the import check reads zeile1).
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
		// Level 2 — label chip | divider | value field | bars, visible at kRuleColGap;
		// next to the SplitHandle via a spacer (line centered in the 5 px widget).
		row->setSpacing(0);
		auto *ledit = new QLineEdit(label, card_widget);
		ledit->setPlaceholderText(tbt("Card.RowNamePlaceholder"));
		ledit->setProperty(kRuleLabelProp, QStringLiteral("rows"));
		ledit->setToolTip(tbt("Card.CSSVariableNameOfThisRow"));
		ledit->setFixedWidth(dock->m_split_rows_px > 0 ? dock->m_split_rows_px : tb_metrics::kRuleLabelW);
		ledit->setFixedHeight(fh);
		// Figma: rule name as a framed inset chip (dock_qss tbChip).
		ledit->setProperty("tbChip", true);
		ledit->setProperty("tbRuleChip", true); // Figma: border role as the fill, borderless
		auto *vedit = new QLineEdit(value, card_widget);
		vedit->setPlaceholderText(tbt("Card.RowTextPlaceholder"));
		// Figma Group 1 (SVG): value field 29 high like the label chip (inset_field +
		// accent).
		vedit->setFixedHeight(fh);
		vedit->setProperty("tbFieldBar", true);
		// Vertical drag bar between the rule name and the value box.
		auto *split = new SplitHandle(
			fh, card_widget, [ledit]() { return ledit->width(); },
			[dock, ledit, card_widget, rows_frame](int w) {
				const int cw = std::clamp(w, 24, card_widget->width() - 150);
				dock->m_split_rows_px = cw;
				apply_split_width_all(dock->tbCardList_ ? dock->tbCardList_->viewport() : card_widget,
						      QStringLiteral("rows"), cw);
				// The handles sit in rows_frame after the layout is installed.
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
			// No area highlight of the dragged row (rule: no press color).
			for (const RuleRowWidgets &rw : rows) {
				rw.label->setStyleSheet(QString());
				rw.value->setStyleSheet(QString());
			}
			if (tb::logic::move_item(rows, i, target)) {
				// Move the row physically (index 0 = header bar, rows from 1)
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
			dock->update_search_entry(card_id); // row order determines zeile3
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
	// The search entry follows zeile3 (same rule as refresh_top_row) — not the text of
	// the last edited row.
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
				 dock->capture_undo_snapshot(); // like CSS "+": its own undo step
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
				 dock->capture_undo_snapshot();
				 // Remove the last row HLayout (the header layout stays at index 0).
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
	// Row reordering: swaps the contents of two rows and the edit pointers.
	auto *style_section = new QFrame(card_widget);
	style_section->setObjectName(QStringLiteral("tbStyleSection"));
	style_section->setAttribute(Qt::WA_StyledBackground, true);
	auto *style_layout = new QVBoxLayout(style_section);
	style_layout->setContentsMargins(0, 0, 0, 0);
	style_layout->setSpacing(tb_metrics::kFrameGap); // level 1 — blocks among each other

	// The card color profile is set via quick profiles (header combo) — the card has no
	// PROFILE section of its own. card.profile stays in the model (old card JSON stays
	// valid), it is just not edited here.

	// General CSS rules (--variable = value), collapsible in the styling block. Empty
	// title: lbl_css is the header. The QGroupBox title was a duplicate directly above
	// the toggle row. HandleLineGroupBox instead of QGroupBox — continuous idle line of
	// the width handle column (paintEvent only, no layout metric changed).
	auto *css_frame = new HandleLineGroupBox(QString(), style_section);
	css_frame->setObjectName(QStringLiteral("tbCssRules"));
	css_frame->setAttribute(Qt::WA_StyledBackground, true);
	// Full padding/margin override like rows_frame — uniform box spacing.
	css_frame->setStyleSheet(
		QStringLiteral(
			"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; background-color: %2; }")
			.arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg())));
	css_frame->setProperty("tbNoHeaderBar", true); // Figma (SVG): only the pill, no header bar
	auto *css_layout = new QVBoxLayout(css_frame);
	// Figma Group 1 (SVG): collapsed h39 (y274..313), pill y278.5 — like rows_frame.
	css_layout->setContentsMargins(tb_metrics::kFramePadL, tb_metrics::kFramePadT, tb_metrics::kFramePadR,
				       tb_metrics::kFramePadB);
	css_layout->setSpacing(tb_metrics::kRuleRowGap);
	// Sort animation of the rule rows (index 0 = header bar, rows from 1).
	auto *css_sorter = new RowSortAnimator(css_frame, css_layout, 1);
	auto *css_bar = new QHBoxLayout();
	css_bar->setContentsMargins(0, 0, 0, 0);
	css_bar->setSpacing(tb_metrics::kChipGap); // level 2
	auto css_collapsed = std::make_shared<bool>(dock->m_css_collapsed.value(QString::fromStdString(card_id), true));
	auto *lbl_css = make_section_toolbtn(
		*css_collapsed ? tbt("Card.GeneralRulesCollapsed") : tbt("Card.GeneralRulesExpanded"), css_frame);
	lbl_css->setToolTip(tbt("Card.ShowHideGeneralRules"));
	lbl_css->setProperty("tbPill", true); // Figma (SVG): pill pill_bg, borderless
	auto *css_add_btn = new IconSquareButton(btn_sz, css_frame);
	css_add_btn->setObjectName(QStringLiteral("tbCssAdd"));
	css_add_btn->setIcon(dock->palette_icon("plus.svg"));
	css_add_btn->setIconSize(QSize(22, 22));
	css_add_btn->setToolTip(tbt("Card.AddCSSRuleNameValue"));
	css_add_btn->setAccessibleName(tbt("Card.AddCSSRuleNameValue"));
	css_add_btn->setProperty("class", "iconbtn");
	css_add_btn->setProperty("tbChip", true);
	auto *css_del_btn = new IconSquareButton(btn_sz, css_frame);
	css_del_btn->setObjectName(QStringLiteral("tbCssDel"));
	css_del_btn->setIcon(dock->palette_icon("trash.svg"));
	css_del_btn->setIconSize(QSize(22, 22));
	css_del_btn->setToolTip(tbt("Card.RemoveLastCSSRule"));
	css_del_btn->setAccessibleName(tbt("Card.RemoveLastCSSRule"));
	css_del_btn->setProperty("class", "iconbtn");
	css_del_btn->setProperty("tbDanger", true);
	css_del_btn->setProperty("tbChip", true);
	css_bar->addWidget(lbl_css);
	css_bar->addStretch(1);
	css_bar->addWidget(css_add_btn, 0, Qt::AlignBottom);
	css_bar->addWidget(css_del_btn, 0, Qt::AlignBottom);
	css_layout->addLayout(css_bar);
	style_layout->addWidget(css_frame);

	// Common template variables as autocompletion for rule names.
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
		// Perceived brightness (Rec. 601) instead of r+g+b>160: otherwise e.g. #0000FF or
		// #505050 got dark text on a dark background.
		const bool light = (0.299 * col.red() + 0.587 * col.green() + 0.114 * col.blue()) > 140.0;
		QPalette pal = btn->palette();
		pal.setColor(QPalette::Button, col);
		pal.setColor(QPalette::ButtonText,
			     light ? QColor(Qt::black)
				   : QColor(Qt::white)); // contrast text on the card color (content, not the UI theme)
		btn->setPalette(pal);
		btn->setAutoFillBackground(true);
	};

	auto css_rows = std::make_shared<std::vector<CssRuleRow>>();

	// No area highlight of the dragged row (rule: no press color).
	auto set_dragged = [](CssRuleRow &r, bool on) {
		(void)on; // rule: no press color, no drag highlight
		const QString s;
		QWidget *ws[4] = {r.name_edit, r.type_combo, r.value_widget, r.drag_bar};
		for (QWidget *w : ws)
			if (w) {
				w->setStyleSheet(s);
				w->update();
			}
	};

	// Collapse/expand the CSS rule rows.
	QObject::connect(lbl_css, &QToolButton::clicked, dock, [dock, card_id, lbl_css, css_collapsed]() {
		*css_collapsed = !*css_collapsed;
		dock->m_css_collapsed[QString::fromStdString(card_id)] = *css_collapsed;
		dock->save_collapse_state();
		const QString title = *css_collapsed ? tbt("Card.GeneralRulesCollapsed")
						     : tbt("Card.GeneralRulesExpanded");
		lbl_css->setText(title);
		// Collapse/expand rebuilds the card (otherwise a half-empty box).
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
		// Unnamed rows (e.g. freshly added via "+") do not go into card.style — no
		// CSS/JSON — but stay in the dock until they are named.
		tb::logic::RuleSplit split = tb::logic::split_valid_rules(raw, [](const std::string &n) {
			return textbox_html::sanitize_css_var_name(n);
		});
		if (split.pending.empty())
			dock->state_.pending_style.erase(card_id);
		else
			dock->state_.pending_style[card_id] = split.pending;
		c->style = std::move(split.valid);
		apply_style_rules(*c); // map known color/opacity rules to fields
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
			hl->setSpacing(tb_metrics::kRuleColGap); // level 2 (slider | number)
			auto *slider = new QSlider(Qt::Horizontal, row);
			row->setMinimumWidth(dock->fontMetrics().averageCharWidth() *
					     7); // slider row fits into the dock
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
			// Outer height fh like name/type/bars (the generic QPushButton QSS made the
			// HEX button 31 high -> row 31, row spacing 11 instead of 9).
			new FixedHeightGuard(btn, fh);
			btn->setMinimumWidth(dock->fontMetrics().averageCharWidth() *
					     5); // smaller HEX button, no overflow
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
			combo->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 6); // value dropdown auto width
			combo->setSizeAdjustPolicy(
				QComboBox::AdjustToMinimumContentsLengthWithIcon); // limit instead of sizeHint minimum
			combo->setMinimumContentsLength(4);
			QObject::connect(combo, &QComboBox::currentTextChanged, combo,
					 [on_change](const QString &) { on_change(); });
			return {combo, [combo]() {
					return combo->currentText();
				}};
		}
		if (type == QLatin1String("bool")) {
			auto *cb = new QCheckBox(tbt("Card.BoolOn"), css_frame);
			cb->setFixedHeight(fh);
			cb->setChecked(value == QLatin1String("1"));
			QObject::connect(cb, &QCheckBox::toggled, cb, [on_change](bool) { on_change(); });
			return {cb, [cb]() {
					return cb->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
				}};
		}
		if (type == QLatin1String("enum")) {
			// Scale dropdown: 1x..12x, value as a plain number.
			auto *combo = new QComboBox(css_frame);
			combo->setFixedHeight(fh);
			combo->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 6); // value dropdown auto width
			combo->setSizeAdjustPolicy(
				QComboBox::AdjustToMinimumContentsLengthWithIcon); // limit instead of sizeHint minimum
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
			hl->setSpacing(tb_metrics::kRuleColGap); // level 2 (field | picker)
			auto *edit = new QLineEdit(value, row);
			edit->setPlaceholderText(tbt("Card.FilePlaceholder"));
			edit->setFixedHeight(fh);
			auto *pick = new IconSquareButton(fh, row);
			pick->setIcon(dock->palette_icon("download.svg"));
			pick->setIconSize(QSize(22, 22));
			pick->setToolTip(tbt("Card.ChooseAnimationFile"));
			pick->setAccessibleName(tbt("Card.ChooseAnimationFile"));
			pick->setProperty("tbChip", true);
			hl->addWidget(edit, 1);
			hl->addWidget(pick);
			QObject::connect(edit, &QLineEdit::textChanged, edit,
					 [on_change](const QString &) { on_change(); });
			QObject::connect(pick, &QPushButton::clicked, row, [dock, edit, on_change]() {
				// Start in the folder of the card's current file (no global animations folder any
				// more).
				const QFileInfo cur_fi(edit->text().trimmed());
				const QString start_dir = cur_fi.isAbsolute() ? cur_fi.absolutePath() : QString();
				const QString chosen = QFileDialog::getOpenFileName(
					dock, tbt("Card.ChooseAnimationFile"), start_dir,
					tbt("Card.AnimationsGifWebmMp4MovM4v"), nullptr, dialog_options());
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
		edit->setPlaceholderText(tbt("Card.RuleValuePlaceholder"));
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
	// Drag handle of a general rule row (sort by dragging).
	auto make_css_drag_bar = [btn_sz, css_frame, css_sorter, css_rows, css_layout, set_dragged, collect_css,
				  schedule_save](QLineEdit *nedit) -> DragBar * {
		auto *css_drag = new DragBar(btn_sz, css_frame);
		css_drag->set_fixed_w(tb_metrics::kDragHandleW); // like SPECIFIC (bars fill the widget)
		css_drag->sorter = css_sorter;
		css_drag->setToolTip(tbt("Card.DragToMoveTheCSSRule"));
		css_drag->row_index_cb = [css_rows, nedit]() {
			for (size_t i = 0; i < css_rows->size(); ++i)
				if ((*css_rows)[i].name_edit == nedit)
					return int(i);
			return -1;
		};
		css_drag->drag_to_cb = [css_rows, css_layout, nedit, set_dragged](int target_raw) {
			// Always look up the index by widget pointer — it changes after every move.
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
				// Move the layout row physically (index 0 = header bar, rows from 1)
				QLayoutItem *it = css_layout->takeAt(int(i) + 1);
				css_layout->insertItem(target + 1, it);
			}
			set_dragged((*css_rows)[target], true);
		};
		css_drag->drag_end_cb = [css_rows, set_dragged, collect_css, schedule_save]() {
			// Save only on release; during the drag only move live.
			for (auto &r : *css_rows)
				set_dragged(r, false);
			if (collect_css())
				schedule_save();
		};
		return css_drag;
	};

	auto wire_css_type_change = [css_frame, css_rows, build_value_widget, collect_css,
				     schedule_save](QComboBox *tcombo, QLineEdit *nedit) {
		// Type change: rebuild the value widget, keep the current value.
		// currentIndexChanged instead of textActivated — the keyboard (Down/Up in the
		// dropdown) does not fire textActivated, otherwise the old value widget stays and
		// the type is not saved.
		QObject::connect(tcombo, &QComboBox::currentIndexChanged, css_frame,
				 [css_rows, build_value_widget, collect_css, schedule_save, nedit](int) {
					 // Pointer lookup instead of a captured idx — after a drag swap the
					 // old index is stale and would rebuild the wrong row.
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
					 auto built2 =
						 build_value_widget(rr.type_combo->currentData().toString(), old, oc);
					 rr.value_widget = built2.first;
					 rr.getter = built2.second;
					 // isHidden instead of isVisible: with a hidden dock isVisible() is
					 // always false -> the new value widget stayed hidden after
					 // reopening.
					 rr.value_widget->setVisible(!rr.name_edit->isHidden());
					 if (rr.value_widget->inherits("QComboBox"))
						 rr.value_widget->setAccessibleName(
							 tbt("Card.ValueOfCSSRule").arg(rr.name_edit->text()));
					 if (lay && pos >= 0)
						 lay->insertWidget(pos, built2.first, 1, Qt::AlignVCenter);
					 oldw->deleteLater();
					 // Save the type change (otherwise the old type came back after a
					 // restart).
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
		// Level 2 like the SPECIFIC rows — name | line | value | type | bars visible at
		// kRuleColGap, next to the SplitHandle via a spacer.
		row->setSpacing(0);
		auto *nedit = new QLineEdit(name, css_frame);
		nedit->setPlaceholderText(tbt("Card.RuleNamePlaceholder"));
		nedit->setProperty(kRuleLabelProp, QStringLiteral("css"));
		// Fixed name field — on a type change (0-255 -> px -> 0-255) the field must never
		// change along; all rows get exactly the same width.
		nedit->setFixedWidth(dock->m_split_css_px > 0 ? dock->m_split_css_px
							      : dock->fontMetrics().averageCharWidth() * 10);
		nedit->setFixedHeight(fh);
		// The start of the name stays visible after editing too (long names otherwise
		// showed only "-color-text"); when building, show_field_starts takes care of
		// that.
		QObject::connect(nedit, &QLineEdit::editingFinished, nedit, [nedit]() { nedit->setCursorPosition(0); });
		auto *comp = new QCompleter(*css_var_model, css_frame);
		comp->setCaseSensitivity(Qt::CaseInsensitive);
		tb_style_completer_popup(comp, dock->profil_select_);
		nedit->setCompleter(comp);
		nedit->setAccessibleName(tbt("Card.NameOfCSSRule").arg(name));
		auto *tcombo = new QComboBox(css_frame);
		tcombo->setSizeAdjustPolicy(
			QComboBox::AdjustToMinimumContentsLengthWithIcon); // AdjustToContents made the min width = sizeHint -> overflow
		tcombo->setMinimumContentsLength(6);
		// QComboBox has minimumSize 0 — in a narrow dock the type dropdown was squeezed
		// to 0 px and disappeared. A fixed minimum keeps it visible.
		tcombo->setMinimumWidth(dock->fontMetrics().averageCharWidth() * 7 +
					12); // smaller minimum — expanded rows fit into the dock
		// Fixed width — the auto-adjust to the current text ("px" vs "0-255") otherwise
		// shifted the neighboring fields.
		tcombo->setFixedWidth(dock->fontMetrics().horizontalAdvance(QStringLiteral("0-255")) +
				      dock->fontMetrics().averageCharWidth() + 18);
		tcombo->setFixedHeight(fh);
		tcombo->setToolTip(tbt("Card.RuleTypeTooltip"));
		tcombo->setAccessibleName(tbt("Card.TypeOfCSSRule").arg(name));
		tcombo->addItem(tbt("Card.TypeText"), QStringLiteral("text"));
		tcombo->addItem(QStringLiteral("0-255"), QStringLiteral("num"));
		tcombo->addItem(QStringLiteral("HEX"), QStringLiteral("hex"));
		tcombo->addItem(QStringLiteral("px"), QStringLiteral("px"));
		tcombo->addItem(QStringLiteral("Bool"), QStringLiteral("bool"));
		tcombo->addItem(QStringLiteral("Enum"), QStringLiteral("enum"));
		tcombo->addItem(tbt("Card.File"), QStringLiteral("file"));
		const int ti = tcombo->findData(type);
		tcombo->setCurrentIndex(ti >= 0 ? ti : 0);
		new TbComboPopupFit(tcombo); // popup as wide as the entries (not elided)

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
			r.value_widget->setAccessibleName(tbt("Card.ValueOfCSSRule").arg(name));
		r.getter = built.second;
		if (*css_collapsed) {
			r.name_edit->hide();
			r.type_combo->hide();
			r.value_widget->hide();
		}
		// Vertical drag bar between the rule name and the value box.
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
		// Drag handle for rule rows (movable).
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
			// The rule rows are SUB-LAYOUTS (QHBoxLayout) — deleting only the shell left
			// all widgets stacked as orphans in the frame (no spacing, elements
			// overlapping). Dispose of the contents recursively.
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
		// Seed known color/opacity variables as rule rows so colors/opacity/rainbow are
		// always visible as general rules.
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
		// Animation as general CSS rule rows (the template uses --show-anim).
		seed("--show-anim", "bool", c->show_anim ? QStringLiteral("1") : QStringLiteral("0"));
		seed("--anim-file", "file", QString::fromUtf8(c->anim_file.c_str()));
		seed("--anim-scale", "enum", QString::number(c->anim_scale));
		seed("--anim-x", "px", QString::number(c->anim_x) + QStringLiteral("px"));
		seed("--anim-y", "px", QString::number(c->anim_y) + QStringLiteral("px"));
		// Box position/scale as general CSS rule rows
		seed("--box-x", "px", QString::number(c->box_x) + QStringLiteral("px"));
		seed("--box-y", "px", QString::number(c->box_y) + QStringLiteral("px"));
		seed("--box-scale", "enum", QString::number(c->box_scale));
		// Still unnamed rows (added via "+") stay visible until they are named.
		const auto pend_it = dock->state_.pending_style.find(card_id);
		const std::vector<TextboxStyleRule> pend =
			pend_it != dock->state_.pending_style.end() ? pend_it->second : std::vector<TextboxStyleRule>{};
		for (const auto &pr : pend)
			make_rule_row(QString::fromUtf8(pr.name.c_str()),
				      QString::fromUtf8((pr.type.empty() ? std::string("text") : pr.type).c_str()),
				      QString::fromUtf8(pr.value.c_str()));
		// Default width of the name fields (without a dragged split) = longest name of
		// the section, so "--tb-color-text" etc. are fully readable. All rows equally
		// wide; capped so value/type/bars still fit into the dock.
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
			for (const auto &r : *css_rows)
				r.name_edit->setFixedWidth(w);
		}
		refresh_item(); // rows rebuilt — new item height
	};

	rebuild_css_rows();

	QObject::connect(css_add_btn, &QPushButton::clicked, dock,
			 [dock, card_id, make_rule_row, collect_css, schedule_save]() {
				 // Adding a row is its own undo step: otherwise the undo of a later
				 // action (e.g. import) brought back a row whose creation itself could
				 // never be undone.
				 dock->capture_undo_snapshot();
				 make_rule_row(QStringLiteral("--"), QStringLiteral("text"), QString());
				 // collect_css remembers the unnamed row in state_.pending_style — the
				 // rebuild recreates it (otherwise it would disappear again immediately).
				 if (collect_css())
					 schedule_save();
				 // When collapsed the new row would be invisible: expand the section.
				 dock->m_css_collapsed[QString::fromStdString(card_id)] = false;
				 dock->save_collapse_state();
				 dock->rebuild_deferred(card_id); // new row -> rebuild the box
			 });

	QObject::connect(css_del_btn, &QPushButton::clicked, dock,
			 [dock, card_id, css_layout, css_frame, css_rows, collect_css, schedule_save, refresh_item]() {
				 if (css_rows->empty())
					 return;
				 dock->capture_undo_snapshot();
				 QLayoutItem *it = css_layout->takeAt(css_layout->count() - 1);
				 // Rule rows are SUB-LAYOUTS — a plain `delete it` left children stacked
				 // as orphans in the frame (squeezed/overlapping).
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
				 dock->rebuild_deferred(card_id); // deleted row -> rebuild the box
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
	// Card template via path input (instead of a dropdown). empty = classic path
	// (template_id empty); simple name = templates folder; full path = direct .html file
	// anywhere. Change -> write_card again + browser source reload (document recreation),
	// debounced via a timer.
	auto *tpl_grp = new HandleLineGroupBox(tbt("Card.TemplateLabel"), style_section);
	// Figma: the box ITSELF is the inset bar (367×51): label at the top inside, below it
	// field + download chip — no additional header bar.
	tpl_grp->setProperty("tbNoHeaderBar", true);
	tpl_grp->setToolTip(tbt("Card.TemplateTooltip"));
	tpl_grp->setAttribute(Qt::WA_StyledBackground, true);
	// TEMPLATE frame = card_bg + chip_border, radius 4. Level 2 — the title is the first
	// element: frame edge -> title font (visible ink top edge), title font -> field,
	// field -> edge (left/right/bottom) and field | download chip are all kSpaceSection.
	// The ink position comes from the font metrics (the title rect starts at the inner
	// edge, text aligned to the top).
	tpl_grp->ensurePolished();
	const QFontMetrics tpl_fm(tpl_grp->font());
	const QRect tpl_ink = tpl_fm.tightBoundingRect(tbt("Card.TemplateLabel"));
	const int tpl_ink_top = std::max(0, tpl_fm.ascent() + tpl_ink.top()); // ink top edge in the title rect
	const int tpl_title_top = std::max(0, tb_metrics::kSpaceSection - tpl_ink_top);
	// Capitals end on the line above the baseline (baseline = title top edge + ascent).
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
	tpl_row->setSpacing(tb_metrics::kGroupRowGap); // level 2 — field | download chip
	auto *tpl_edit = new QLineEdit(style_section);
	tpl_edit->setObjectName(QStringLiteral("tbTemplatePath"));
	tpl_edit->setPlaceholderText(tbt("Card.TemplatePlaceholder"));
	tpl_edit->setToolTip(tpl_grp->toolTip());
	tpl_edit->setFixedHeight(fh);
	tpl_edit->setProperty("tbInBar", true); // Figma: borderless in the TEMPLATE inset bar
	tpl_edit->setProperty(
		"tbFieldBar",
		true); // Figma Group 1 (SVG): own field inset_field + accent (the QSS rule after tbInBar wins)
	// On load: normalize an absolute path in the templates folder to a simple name
	tpl_edit->setText(normalize_template_id(QString::fromUtf8(card.template_id.c_str())));
	// The tooltip always shows the full path (regardless of the display)
	tpl_edit->setToolTip(QString::fromUtf8(card.template_id.c_str()));
	tpl_edit->setAccessibleName(tbt("Card.TemplatePathOfCard").arg(QString::fromUtf8(card.id.c_str())));
	auto *tpl_pick = new IconSquareButton(btn_sz, style_section);
	tpl_pick->setObjectName(QStringLiteral("tbTemplatePick"));
	tpl_pick->setIcon(dock->palette_icon("download.svg"));
	tpl_pick->setIconSize(QSize(22, 22));
	tpl_pick->setToolTip(tbt("Card.ChooseTemplateFileHtml"));
	tpl_pick->setAccessibleName(tbt("Card.ChooseTemplateFileHtml"));
	tpl_pick->setProperty("class", "iconbtn");
	tpl_pick->setProperty("tbChip", true);
	tpl_row->addWidget(tpl_edit, 1);
	tpl_row->addWidget(tpl_pick);
	tpl_grp_layout->addLayout(tpl_row);
	style_layout->addWidget(tpl_grp);
	// Reachable on the row for refresh_templates_ui() (state change from outside).
	card_widget->setProperty("tbHasTemplate", true);

	// QCompleter with all .html files in templates_dir() for quick selection.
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

	// Collapse state of the style area is persistent (like the sections) — rebuild_rows
	// after ▼/▶ of a section expanded it again otherwise.
	const bool style_collapsed = dock->m_style_collapsed.value(QString::fromStdString(card_id), false);
	style_section->setVisible(!style_collapsed);
	style_section->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	inner_layout->addWidget(style_section);
	if (style_collapsed) {
		style_toggle_btn->setIcon(dock->palette_icon("chevron_right.svg"));
		style_toggle_btn->setToolTip(tbt("Card.ExpandStyleOptions"));
	}

	QObject::connect(style_toggle_btn, &QPushButton::clicked, dock,
			 [dock, card_id, style_section, style_toggle_btn, refresh_item]() {
				 // M7-2: isHidden() instead of isVisible() — isVisible() is also false
				 // with a hidden dock parent and flips the chevron icon before the real
				 // state change.
				 const bool expand = style_section->isHidden();
				 style_section->setVisible(expand);
				 dock->m_style_collapsed[QString::fromStdString(card_id)] = !expand;
				 dock->save_collapse_state();
				 style_toggle_btn->setIcon(
					 dock->palette_icon(expand ? "chevron_down.svg" : "chevron_right.svg"));
				 style_toggle_btn->setToolTip(expand ? tbt("Card.CollapseStyleOptions")
								     : tbt("Card.ExpandStyleOptions"));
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
	actions_layout->setSpacing(tb_metrics::kActionGap); // level 1 — both buttons 50/50

	auto *to_scene_btn = new QPushButton(tbt("Card.ToScene"), card_widget);
	to_scene_btn->setObjectName(QStringLiteral("tbBtnGreen"));
	to_scene_btn->setFixedHeight(fh); // as high as fields and chips
	to_scene_btn->setToolTip(tbt("Card.AddTheCardToTheCurrent"));

	auto *clear_src_btn = new QPushButton(tbt("Card.Clear"), card_widget);
	clear_src_btn->setObjectName(QStringLiteral("tbBtnRed"));
	clear_src_btn->setFixedHeight(fh);
	clear_src_btn->setToolTip(tbt("Card.ClearTheTextTheSourceStays"));
	clear_src_btn->setProperty("tbDanger", true);
	{
		/* dock_qss limits QPushButton to the bar height (max-height) —
		 * release the action buttons locally, height only. QSS min/max-height
		 * is the CONTENT height (without the 1 px frame) — as with the chips, outer height =
		 * setFixedHeight, otherwise the button would be 2 px taller and sit lower
		 * in the layout slot (card bottom margin no longer kSpaceCard). */
		const QString h_qss = QStringLiteral("QPushButton { min-height: %1px; max-height: %1px; }").arg(fh - 2);
		to_scene_btn->setStyleSheet(h_qss);
		clear_src_btn->setStyleSheet(h_qss);
		// After polish (QSS sets min/max) fix the outer height — max < min made QLayout
		// offset the button in the slot.
		for (QPushButton *b : {to_scene_btn, clear_src_btn})
			new FixedHeightGuard(b, fh);
	}

	// Figma Group 1: exactly equal widths (50/50) regardless of the text length.
	to_scene_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	clear_src_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	actions_layout->addWidget(to_scene_btn, 1);
	actions_layout->addWidget(clear_src_btn, 1);
	inner_layout->addLayout(actions_layout);

	// No spacer below the buttons — item height = content sizeHint, so there is no
	// leftover spacing below "To scene"/"Clear".

	// Path input -> debounce (typing should not reload on every character), picker ->
	// apply immediately.
	auto *tpl_timer = new QTimer(style_section);
	tpl_timer->setSingleShot(true);
	tpl_timer->setInterval(650);
	QObject::connect(tpl_edit, &QLineEdit::textChanged, tpl_timer, [tpl_timer]() { tpl_timer->start(); });
	QObject::connect(tpl_timer, &QTimer::timeout, dock,
			 [dock, card_id, tpl_guard = QPointer<QLineEdit>(tpl_edit)]() {
				 // style_section (and so tpl_edit) can be destroyed before the timeout —
				 // the QPointer guards the dangling pointer.
				 if (!tpl_guard)
					 return;
				 const QString t = tpl_guard->text().trimmed();
				 // On save: normalize an absolute path in the templates folder to a simple name
				 const QString normalized = normalize_template_id(t);
				 TextboxCard *c = dock->find_card_mut(card_id);
				 if (!c || c->template_id == normalized.toUtf8().toStdString())
					 return;
				 dock->apply_template_id(card_id, normalized.toUtf8().toStdString());
			 });
	QObject::connect(tpl_pick, &QPushButton::clicked, dock, [dock, card_id, tpl_edit]() {
		const QString start = QString::fromUtf8(textbox_html::templates_dir().c_str());
		const QString chosen = QFileDialog::getOpenFileName(dock, tbt("Card.ChooseTemplate"), start,
								    tbt("Card.TemplatesHtmlAllFiles"), nullptr,
								    dialog_options());
		if (!chosen.isEmpty()) {
			// Picker: normalize an absolute path in the templates folder to a simple name
			const QString normalized = normalize_template_id(chosen);
			tpl_edit->setText(normalized);
			tpl_edit->setCursorPosition(0);
			dock->apply_template_id(card_id, normalized.toUtf8().toStdString());
		}
	});

	QObject::connect(to_scene_btn, &QPushButton::clicked, dock, [dock, card_id]() {
		if (TextboxCard *c = dock->find_card_mut(card_id)) {
			// Reject before any state change: otherwise a "To scene" that was not executed would cancel the
			// Clear. send_to_current_scene writes the success log itself (with the scene name).
			if (textbox_scene::name_taken_by_foreign(card_id)) {
				blog(LOG_INFO,
				     "[textbox] To scene refused for card '%s': name belongs to another source",
				     card_id.c_str());
				dock->set_dock_status(
					tbt("Card.IsAnotherOBSSourceNotChanged")
						.arg(QString::fromStdString(textbox_scene::source_name(card_id))),
					true);
				return;
			}
			// An explicit send cancels a previous Clear and shows the item.
			if (c->cleared) {
				c->cleared = false;
				dock->save_state();
			}
			if (!textbox_scene::send_to_current_scene(*c, dock->state_.settings, true))
				blog(LOG_INFO, "[textbox] Card '%s' not sent to the current scene", card_id.c_str());
			else
				dock->record_card_scenes(card_id);
		}
	});

	QObject::connect(clear_src_btn, &QPushButton::clicked, dock, [dock, card_id]() {
		if (TextboxCard *c = dock->find_card_mut(card_id)) {
			dock->capture_undo_snapshot(); // undo restores the text
			// Persistent clear: scene changes, restart, reload and heal write the source
			// empty until "To scene" or an edit comes.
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
		// Card deleted: its source should not come back on the next load.
		scene_record_forget(dock->state_, card_id);
		if (dock->state_.remove_card(card_id)) {
			dock->save_state();
		}
		// Card gone -> delete the HTML file too, otherwise orphan files remain.
		std::error_code ec;
		std::filesystem::remove(std::filesystem::u8path(textbox_html::cards_dir() + "/" +
								textbox_html::sanitize_card_id(card_id) + ".html"),
					ec);
		// Save the placement: undo recreates the source where it was.
		auto placements = textbox_scene::remove_everywhere(card_id);
		if (!placements.empty())
			dock->removed_placements_[card_id] = std::move(placements);
		dock->rebuild_rows_keep_scroll(); // neighboring cards stay in place, no jump to the end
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
		nc.cleared = false; // new card: send with text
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

	// ID rename: validate, remove the old HTML file + sources, rebuild the widget.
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
		// A foreign source has the target name: renaming would not work and a newly
		// created source would be called "Textbox X 2" — so do not accept the ID.
		if (textbox_scene::name_taken_by_foreign(new_id)) {
			id_edit->setText(QString::fromUtf8(card_id.c_str()));
			dock->set_dock_status(tbt("Card.IsAnotherOBSSourceIDNot")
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
		// Reserve the new ID "boxN" immediately so it is also part of the saved next_id.
		dock->state_.sync_next_id();
		dock->save_state();
		// Rename the existing source (obs_source_set_name) instead of deleting +
		// recreating: all scene items keep transform, filters, crop and layer.
		if (textbox_scene::rename_source(card_id, *c, dock->state_.settings)) {
			textbox_scene::update_everywhere(*c, false, dock->state_.settings);
		} else if (textbox_scene::source_exists(card_id)) {
			// Fallback (target name taken by an orphaned source of our own): take the
			// placements along and restore them under the new name — so the source stays
			// findable and keeps transform, crop and layer.
			const auto placements = textbox_scene::remove_everywhere(card_id);
			if (textbox_scene::restore_source(*c, dock->state_.settings, placements, true) == 0) {
				if (had_text)
					textbox_scene::send_to_current_scene(*c, dock->state_.settings);
				else
					textbox_scene::reload_everywhere(*c, dock->state_.settings);
			}
		} else {
			// No source exists: only write the HTML under the new ID.
			textbox_scene::reload_everywhere(*c, dock->state_.settings);
		}
		dock->record_card_scenes(new_id);
		// Rebuild the widget with the new ID (old handlers capture the old ID).
		dock->rebuild_rows();
		// Dirty entry with the NEW ID (the old ID no longer exists).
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
	// Insert into the list as a QListWidgetItem
	item->setData(Qt::UserRole, QString::fromUtf8(card.id.c_str()));
	QSize sh0 = card_widget->sizeHint();
	// Deterministic width cap like refresh_item (contentsRect stayed too wide after an expand inflation).
	const int vw0 = dock->tbCardList_->width() - tb_metrics::kCardWidthInset;
	if (vw0 > 0)
		sh0.setWidth(vw0); // width cap like refresh_item
	item->setSizeHint(sh0);
	if (row >= 0)
		dock->tbCardList_->insertItem(row, item);
	else
		dock->tbCardList_->addItem(item);
	dock->tbCardList_->setItemWidget(item, card_widget);
	// The item height follows the card layout (LayoutRequest -> sync_item_height): sh0
	// above measures the not yet polished widget. Depending on the start timing (theme
	// font/QSS already there or not) it was 6 px too tall live, and QBoxLayout
	// distributed the space over the gaps (card 333 instead of 327).
	card_widget->installEventFilter(dock);
	return item;
}

} // namespace tb::ui

using namespace tb::ui;

QListWidgetItem *TextboxDock::create_row_item(const TextboxCard &card, int row)
{
	return CardRowBuilder(this, card, row).build();
}
