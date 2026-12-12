/*
 * textbox-dock.cpp — Qt-based main control panel for Textbox in OBS Studio (v3).
 *
 * Purpose:
 *   - Implements the TextboxDock user interface for the OBS Studio QDockWidget.
 *   - Manages the card input rows, quick profiles, colors and opacity.
 *   - Drives the import workflows (Google Forms API, CSV/XLSX/ZIP upload, AI/LLM analysis).
 *   - Syncs card contents and actions with OBS scenes via textbox_scene.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-dock-helpers.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-events.hpp"
#include "textbox-html.hpp"
#include "textbox-profiles.hpp"
#include "textbox-scene.hpp"
#include "textbox-icons.hpp"
#include "textbox-palette.hpp"
#include "textbox-state.hpp"
#include "textbox-log.hpp"
#include "textbox-cancel.hpp"
#include "textbox-jobs.hpp"
#include "textbox-search-popup.hpp"
#include "widgets/tb-buttons.hpp"
#include "widgets/tb-combos.hpp"
#include "widgets/tb-panels.hpp"
#include "widgets/tb-row-sort.hpp"
#include "widgets/tb-split.hpp"
#include "textbox-i18n.hpp"

#include <obs.h>

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#include <util/config-file.h>
#endif

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDate>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDockWidget>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QStackedWidget>
#include <QStyle>
#include <QTabBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTabWidget>
#include <QtGlobal>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVariant>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <utility>
#include <sstream>
#include <thread>
#include <unordered_map>

// The extracted dock widgets and metrics live in tb::ui.
using namespace tb::ui;

namespace {

} // namespace

TextboxDock::TextboxDock(const std::string &state_path, QWidget *parent) : QFrame(parent), state_path_(state_path)
{
	setObjectName(QStringLiteral("OBSDock"));

	QVBoxLayout *root_layout = build_scroll_viewport();

	auto *content = new QFrame();
	auto *content_layout = new QVBoxLayout(content);
	content_layout->setContentsMargins(0, 0, 0, 0);
	content_layout->setSpacing(8);

	auto *save_timer = new QTimer(content);
	save_timer->setObjectName(QStringLiteral("tbSaveTimer"));
	save_timer->setSingleShot(true);
	save_timer->setInterval(150);
	save_timer_ = save_timer;
	connect(save_timer, &QTimer::timeout, this, &TextboxDock::save_state);

	/* Follow the OBS theme live: catch the application's palette changes. */
	if (qApp)
		qApp->installEventFilter(this);

	/* Write the icon glyphs from the DLL to <config>/textbox-studio/icons/. */
	if (!state_path_.empty()) {
		const std::filesystem::path icons_dir = std::filesystem::u8path(state_path_).parent_path() / "icons";
		std::string icon_err;
		if (textbox_icons::write_icons(icons_dir, false, &icon_err)) {
			const auto u8 = icons_dir.u8string();
			icon_dir_ = QString::fromUtf8(u8.data(), static_cast<int>(u8.size()));
		} else {
			blog(LOG_WARNING, "[textbox] Could not write icons: %s", icon_err.c_str());
		}
	}

	/* No QSS painting of our own — the OBS theme paints QFrame#OBSDock,
	 * QPushButton, QComboBox, QLineEdit, QListWidget, QGroupBox natively. */

	build_header_band(root_layout);
	build_card_list(content);
	const ToolbarButtons tools = build_toolbar_band(root_layout, content);
	wire_undo(tools.undo);

	connect(tools.add, &QPushButton::clicked, this, &TextboxDock::on_add_card);
	connect(tools.import, &QPushButton::clicked, this, &TextboxDock::on_open_import_dialog);
	connect(tools.settings, &QPushButton::clicked, this, &TextboxDock::on_open_settings_dialog);

	wire_header_signals();
	load_state_with_recovery();
	// Load before the first build, otherwise the sections pop open after startup.
	tb::logic::collapse_states_from_json(QString::fromStdString(tb_load_ui_string(state_path_, "cardCollapse")),
					     m_rows_collapsed, m_css_collapsed, m_style_collapsed);

	rebuild_rows();

	tb_event_log(tb_event_log_dir_from_state_path(state_path_), "dock opened/registered");

	// The startup reload (regenerate card HTML from state + templates, reload browser
	// documents) runs in ensure_card_sources() on OBS_FRONTEND_EVENT_FINISHED_LOADING —
	// here in the constructor the scene collection does not exist yet (every reload found
	// 0 browser sources).

	register_frontend_callbacks();

	setMinimumSize(tb_metrics::kDockMinW, tb_metrics::kDockMinH);

	// Hook the content into the scroll viewport (after it is fully built).
	dock_scroll_->setWidget(content);
}

QVBoxLayout *TextboxDock::build_scroll_viewport()
{
	// Own dock scroll viewport — OBS provides no ScrollArea; without it the wheel only
	// scrolls the mini list bar (0..12px) and jumps. CappedScrollArea: without the cap,
	// the content minimum set in rebuild_rows would propagate into the dock via
	// QScrollArea::minimumSizeHint and inflate the dock to the full content height.
	dock_scroll_ = new CappedScrollArea(this);
	dock_scroll_->setFrameShape(QFrame::NoFrame);
	dock_scroll_->setWidgetResizable(true);
	dock_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	// Visible scrollbar — only the boxes scroll, the bars stay fixed.
	dock_scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	dock_scroll_->verticalScrollBar()->setMaximumWidth(12);
	dock_scroll_->setAccessibleName(tbt("Misc.DockScrollArea"));

	auto *root_layout = new QVBoxLayout(this);
	root_layout->setContentsMargins(0, 0, 0, 0);
	// Root spacing 0 — the search bar -> card distance comes solely from list padding +
	// item wrapper (level 0, kSpaceDock).
	root_layout->setSpacing(0);
	// Card area between the header and toolbar bands (CardFramePanel paints fill + side
	// frame in the card alignment). The inner margin of 1 stays so the card position
	// (item edge pane x 12) stays unchanged.
	auto *panel = new CardFramePanel(this); // card area in the card alignment
	panel_ = panel;
	panel->setObjectName(QStringLiteral("tbPanel"));
	panel->setAttribute(Qt::WA_StyledBackground, true);
	auto *panel_layout = new QVBoxLayout(panel);
	// Figma Group 1 (SVG): panel = card area between the header and toolbar bands, side
	// frame only (the bands provide their frame at top/bottom). No inner margin — the
	// list starts at the dock inner edge, the dock edge -> card distance comes solely
	// from kListPadX + item spacing (level 0).
	panel_layout->setContentsMargins(0, 0, 0, 0);
	panel_layout->setSpacing(0);
	dock_scroll_->viewport()->setAutoFillBackground(false);
	panel_layout->addWidget(dock_scroll_);
	root_layout->addWidget(panel, 1);
	return root_layout;
}

void TextboxDock::build_header_band(QVBoxLayout *root_layout)
{
	// Container for the toolbar row + status row (prevents individual theme borders on
	// direct child QWidgets of the dock widget — instead only tbTopRow gets the OBS dock
	// border).
	auto *tbTopRow = new QWidget(this); // fixed top bar (outside the scroll view)
	tbTopRow->setObjectName(QStringLiteral("tbTopRow"));
	tb_top_row_ = tbTopRow;
	tbTopRow->setAttribute(Qt::WA_StyledBackground, true);

	auto *tb_layout = new QVBoxLayout(tbTopRow);
	// Figma Group 1 (SVG): header band y21..62 (h41), combos y27 (h29), margin 6.
	tb_layout->setContentsMargins(tb_metrics::kStripPadX, tb_metrics::kStripPadY, tb_metrics::kStripPadX,
				      tb_metrics::kStripPadY);
	tb_layout->setSpacing(tb_metrics::kGap);

	auto *top_row = new QHBoxLayout();
	top_row->setContentsMargins(0, 0, 0, 0); // margin comes from tb_layout
	top_row->setSpacing(tb_metrics::kGap);

	// Top row at a uniform button height like the ID row.
	const int tb_btn_sz = tb_bar_h(this); // Figma Group 1 (SVG): 29

	build_profile_combo(tbTopRow, tb_btn_sz);

	build_card_search(tbTopRow, tb_btn_sz);

	// Figma: header container WITHOUT its own frame; inside it TWO separate framed inset
	// bars (tbInsetBar): on the left the profile combo (~148, with a flat trash can
	// inside on the right), on the right the search combo (~234), gap 8. The combos
	// themselves are borderless (tbInBar) — the bar is the frame.
	header_bar_ = new QFrame(tbTopRow);
	header_bar_->setObjectName(QStringLiteral("tbHeaderBar"));
	header_bar_->setAttribute(Qt::WA_StyledBackground, true);
	header_bar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	auto *header_layout = new QHBoxLayout(header_bar_);
	header_layout->setContentsMargins(0, 0, 0, 0);
	header_layout->setSpacing(tb_metrics::kGap);
	auto make_header_inset_bar = [this](QComboBox *combo) {
		auto *bar = new QFrame(header_bar_);
		bar->setProperty("tbInsetBar", true);
		bar->setAttribute(Qt::WA_StyledBackground, true);
		bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		auto *bl = new QHBoxLayout(bar);
		bl->setContentsMargins(0, 0, 0, 0);
		bl->setSpacing(0);
		combo->setParent(bar);
		combo->setProperty("tbInBar", true);
		bl->addWidget(combo, 1);
		return bar;
	};
	// Figma: band at the card alignment (12..402) -> profile ~148, gap 7, search ~223.
	header_layout->addWidget(make_header_inset_bar(profil_select_), tb_metrics::kHeaderProfStretch);
	header_layout->addWidget(make_header_inset_bar(card_search_), tb_metrics::kHeaderSearchStretch);
	top_row->addWidget(header_bar_, 1);
	{
		const int sz = tb_inbar_h(tb_bar_h(this)); // as high as the combo in the bar
		// Overlay: the trash can sits right-aligned IN the profile combo area (before the
		// dropdown arrow); positioned via the combo's resize event.
		profil_del_btn_ = new IconSquareButton(sz, profil_select_);
	}
	profil_del_btn_->setAttribute(Qt::WA_StyledBackground, true);
	profil_del_btn_->setObjectName(QStringLiteral("tbProfilDelBtn"));
	profil_del_btn_->setIcon(palette_icon("trash.svg"));
	profil_del_btn_->setIconSize(QSize(18, 18));
	profil_del_btn_->setToolTip(tbt("Dock.DeleteSelectedQuickProfile"));
	profil_del_btn_->setAccessibleName(tbt("Dock.DeleteSelectedQuickProfile"));
	profil_del_btn_->setEnabled(false);
	profil_del_btn_->setProperty("class", "iconbtn");
	profil_del_btn_->setProperty("tbDanger", true);
	profil_del_btn_->setProperty("tbChip", true);
	profil_del_btn_->setProperty("tbFlat", true); // Figma Group 1 (SVG): glyph IN the combo, without a chip frame
	profil_del_btn_->raise();
	profil_select_->installEventFilter(this);

	tb_layout->addLayout(top_row);

	build_dock_status(tbTopRow, tb_layout);

	// Top bar fixed above the scroll view (does not scroll). Band across the full dock
	// width (SVG x1..404) — anchor layout without side margin, the band fills the dock's
	// contentsRect.
	auto *top_anchor = new QHBoxLayout();
	top_anchor->setContentsMargins(0, 0, 0, 0);
	top_anchor->setSpacing(0);
	top_anchor->addWidget(tbTopRow);
	root_layout->insertLayout(0, top_anchor);
}

void TextboxDock::build_profile_combo(QWidget *tbTopRow, int tb_btn_sz)
{
	profil_select_ = new BarAlignedCombo(tbTopRow);        // popup flush with the bar
	profil_select_->setFixedHeight(tb_inbar_h(tb_btn_sz)); // bar 29 = field 27 + frame
	profil_select_->setAttribute(Qt::WA_StyledBackground, true);
	profil_select_->setEditable(true);
	profil_select_->setInsertPolicy(QComboBox::NoInsert);
	profil_select_->setMinimumWidth(fontMetrics().averageCharWidth() * 11);
	profil_select_->setSizeAdjustPolicy(
		QComboBox::AdjustToMinimumContentsLengthWithIcon); // the combo must not push the top row beyond the viewport
	profil_select_->setSizePolicy(QSizePolicy::Expanding,
				      QSizePolicy::Fixed); // fills the top row up to the card edge
	profil_select_->setAccessibleName(tbt("Misc.QuickProfileSelection"));
	profil_select_->setToolTip(tbt("Dock.QuickProfilesSavedCardSets"));
	// Combo text in full. Popup rows and spacing stay with the OBS theme (like native
	// drop-downs); the card search popup measures them here.
	profil_select_->setStyleSheet(QStringLiteral("QComboBox { padding: 2px 8px; }"));
	if (QCompleter *c = profil_select_->completer()) {
		c->setCaseSensitivity(Qt::CaseInsensitive);
		c->setFilterMode(Qt::MatchContains);
		tb_style_completer_popup(c, profil_select_);
	}
	if (profil_select_->lineEdit()) {
		profil_select_->lineEdit()->setPlaceholderText(tbt("Dock.SearchProfilePlaceholder"));
		profil_select_->lineEdit()->setAccessibleName(tbt("Misc.QuickProfileSelection"));
		profil_select_->lineEdit()->setToolTip(tbt("Dock.QuickProfilesSavedCardSets"));
	}
}

void TextboxDock::build_card_search(QWidget *tbTopRow, int tb_btn_sz)
{
	// SearchCombo + SearchPopup for the card search
	card_search_ = new SearchCombo(tbTopRow);
	card_search_->setFixedHeight(tb_inbar_h(tb_btn_sz)); // bar 29 = field 27 + frame
	card_search_->setAttribute(Qt::WA_StyledBackground, true);
	card_search_->setEditable(true);
	card_search_->setInsertPolicy(QComboBox::NoInsert);
	card_search_->setMinimumWidth(fontMetrics().averageCharWidth() * 10);
	card_search_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // like profil_select_
	card_search_->setSizePolicy(QSizePolicy::Expanding,
				    QSizePolicy::Fixed); // fills the top row up to the card edge
	card_search_->setAccessibleName(tbt("Misc.CardSearch"));
	// Combo text in full: adjust the padding against text being cut at the bottom.
	card_search_->setStyleSheet(QStringLiteral("QComboBox { padding: 2px 8px; }"));
	if (QCompleter *c = card_search_->completer()) {
		c->setCaseSensitivity(Qt::CaseInsensitive);
		c->setFilterMode(Qt::MatchContains);
		tb_style_completer_popup(c);
	}
	if (card_search_->lineEdit()) {
		card_search_->lineEdit()->setCompleter(nullptr);
	}
	if (card_search_->lineEdit()) {
		card_search_->lineEdit()->setPlaceholderText(tbt("Dock.SearchCardPlaceholder"));
		card_search_->lineEdit()->setAccessibleName(tbt("Misc.CardSearch"));
	}
	{
		auto *order_view = new SearchReorderView();
		order_view->setUniformItemSizes(true);
		order_view->setSelectionBehavior(QAbstractItemView::SelectRows);
		order_view->setAccessibleName(tbt("Dock.CardOrderDragEntriesToReorder"));
		// Rows like in the native drop-down of the profile combo (styled by the OBS
		// theme): same height and indents in every density.
		order_view->native_row_cb = [this]() {
			return tb_native_row_metrics(profil_select_);
		};
		// The view MUST be set on the combo BEFORE it is reparented into SearchPopup, so
		// the combo model wiring stays intact.
		card_search_->setView(order_view);
		// Create the SearchPopup and put the view into it
		search_popup_ = new SearchPopup(tbTopRow);
		search_popup_->setView(order_view);
		card_search_->setSearchPopup(search_popup_);
		// The view must be able to close the popup (for hidePopup)
		order_view->hide_popup_cb = [this]() {
			card_search_->hidePopup();
		};
		// Topmost tool window: if the user switches to another program, the popup must
		// not stay above its windows. Delayed briefly and checked again, so a window
		// switch within OBS (e.g. a click into the popup itself) does not close it.
		connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
			if (st == Qt::ApplicationActive)
				return;
			QTimer::singleShot(80, this, [this]() {
				if (QGuiApplication::applicationState() != Qt::ApplicationActive)
					hide_search_popup("OBS inactive");
			});
		});
	}
}

void TextboxDock::build_dock_status(QWidget *tbTopRow, QVBoxLayout *tb_layout)
{
	// Status row inside the tbTopRow container (below the toolbar).
	dock_status_lbl_ = new QLabel(tbTopRow);
	dock_status_lbl_->setAttribute(Qt::WA_StyledBackground, true);
	dock_status_lbl_->setObjectName(QStringLiteral("tbDockStatus"));
	dock_status_lbl_->setContentsMargins(4, 0, 4, 0);
	dock_status_lbl_->setWordWrap(true);
	dock_status_lbl_->setMinimumHeight(dock_status_lbl_->fontMetrics().lineSpacing() + 4);
	dock_status_lbl_->setVisible(false);
	{
		const int sz = tb_bar_h(this); // like refreshTheme (otherwise first 30, then 29)
		dock_status_close_ = new IconSquareButton(sz, tbTopRow);
	}
	dock_status_close_->setAttribute(Qt::WA_StyledBackground, true);
	dock_status_close_->setObjectName(QStringLiteral("tbDockStatusClose"));
	dock_status_close_->setIcon(palette_icon("close.svg"));
	dock_status_close_->setIconSize(QSize(12, 12));
	dock_status_close_->setToolTip(tbt("Dock.CloseMessage"));
	dock_status_close_->setAccessibleName(tbt("Dock.CloseMessage"));
	dock_status_close_->setProperty("tbFlat", true); // Figma: borderless glyph
	dock_status_close_->setVisible(false);
	connect(dock_status_close_, &QPushButton::clicked, this, [this]() {
		if (dock_status_lbl_)
			dock_status_lbl_->setVisible(false);
		if (dock_status_close_)
			dock_status_close_->setVisible(false);
		if (dock_status_timer_)
			dock_status_timer_->stop();
	});

	auto *status_row = new QHBoxLayout();
	status_row->setContentsMargins(0, 0, 0, 0); // margin comes from tb_layout
	status_row->setSpacing(tb_metrics::kGap);
	status_row->addWidget(dock_status_lbl_, 1);
	status_row->addWidget(dock_status_close_, 0);
	tb_layout->addLayout(status_row);
}

void TextboxDock::build_card_list(QFrame *content)
{
	auto *content_layout = static_cast<QVBoxLayout *>(content->layout());
	tbCardList_ = new CardListWidget(content);
	tbCardList_->setAttribute(Qt::WA_StyledBackground, true);
	tbCardList_->setFrameShape(QFrame::NoFrame);
	tbCardList_->setDragDropMode(QAbstractItemView::NoDragDrop);
	tbCardList_->setSelectionMode(QAbstractItemView::SingleSelection);
	tbCardList_->setFocusPolicy(Qt::StrongFocus);
	tbCardList_->setUniformItemSizes(false);
	tbCardList_->setSpacing(
		tb_metrics::kListItemSpacing); // QListView::setItemWrapper pads every card widget with +spacing (Qt ItemWidgetWrapper) — visible card gap = 2*spacing
	tbCardList_->setContentsMargins(0, 0, 0, 0);
	// Remove the style's default viewport margins (4,2): otherwise extra space above the
	// ID row.
	tbCardList_->set_viewport_margins(0, 0, 0, 0);
	// The theme QSS gives QListView padding 6 left / 2 right -> cards asymmetric. Our own scoped QSS
	// forces symmetric padding. Figma Group 1: card x=6 / y=69 in the panel (x=1 / y=63) — top
	// padding + wrapper edge = kCardPad. Level 0 — dock inner edge/band -> card = padding + item
	// spacing = kSpaceDock.
	tbCardList_->setStyleSheet(
		QStringLiteral(
			"#OBSDock QListView#tbCardList { padding-left: %1px; padding-right: %1px; padding-top: %2px;"
			" padding-bottom: %3px; }")
			.arg(tb_metrics::kListPadX)
			.arg(tb_metrics::kListPadTop)
			.arg(tb_metrics::kListPadBottom)); // otherwise theme padding-bottom 2 instead of kListPadBottom
	tbCardList_->setObjectName(QStringLiteral("tbCardList"));
	// No mini scrollbar of our own: scrolling goes through the dock ScrollArea.
	tbCardList_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

	auto reorder_cards = [this](const std::string &id, int target_row) {
		// Move the card with id from its current index to target_row
		const int sz = static_cast<int>(state_.cards.size());
		if (sz < 2)
			return;
		target_row = std::clamp(target_row, 0, sz - 1);
		int src = -1;
		for (int i = 0; i < sz; ++i) {
			if (state_.cards[i].id == id) {
				src = i;
				break;
			}
		}
		if (src < 0)
			return;
		if (src == target_row)
			return;
		TextboxCard card = std::move(state_.cards[src]);
		state_.cards.erase(state_.cards.begin() + src);
		// The target row is a row in the visible model: the item should land at the drop
		// target -> insert directly at target_row (no decrement).
		state_.cards.insert(state_.cards.begin() + target_row, std::move(card));
		// Live feedback during the drag: rebuild the popup rows in place (setItemText
		// instead of clear()+rebuild — otherwise ~seconds per hover, because every
		// reorder rebuilds the whole list + the popup).
		if (card_search_) {
			// Save the search text before manipulating the model — the user's drag index
			// must not overwrite the query.
			const QString saved_search = card_search_->lineEdit() ? card_search_->lineEdit()->text()
									      : QString();
			auto *view = static_cast<SearchReorderView *>(card_search_->view());
			// setRowHidden flags stick to row positions, and the cards are moving right
			// now. Visibility moves along per card instead of recomputing the filter from
			// the field: after a selection the field holds the card name, not the search
			// text, and the drag would filter the list by it.
			QSet<QString> hidden_ids;
			for (int i = 0; view && i < card_search_->count(); ++i)
				if (view->isRowHidden(i))
					hidden_ids.insert(card_search_->itemData(i).toString());
			const QSignalBlocker blocker(card_search_);
			// A selection (Enter with an exact match, click) leaves currentIndex set;
			// QComboBox then mirrors every setItemText of this row into the search field
			// — it would show the name of the neighboring card that moved up.
			card_search_->setCurrentIndex(-1);
			for (int i = 0; i < static_cast<int>(state_.cards.size()); ++i) {
				if (i < card_search_->count()) {
					const QString id_q = QString::fromUtf8(state_.cards[i].id.c_str());
					card_search_->setItemText(
						i, card_search_label(
							   id_q, QString::fromUtf8(
									 card_search_title(state_.cards[i]).c_str())));
					// UserRole must move along, otherwise the drag picks up the row's old
					// ID on the second move (cascading reorder).
					card_search_->setItemData(i, id_q, Qt::UserRole);
					if (view)
						view->setRowHidden(i, hidden_ids.contains(id_q));
				}
			}
			if (card_search_->lineEdit() && card_search_->lineEdit()->text() != saved_search)
				card_search_->lineEdit()->setText(saved_search);
		}
	};
	// Set the reorder_cb of the SearchReorderView
	if (auto *ov = static_cast<SearchReorderView *>(card_search_->view())) {
		ov->reorder_cb = reorder_cards;
		// Release after a drag: only now save + rebuild the card list.
		ov->end_cb = [this]() {
			const QString saved_search =
				card_search_ && card_search_->lineEdit() ? card_search_->lineEdit()->text() : QString();
			save_state();
			apply_card_order();
			if (card_search_ && card_search_->lineEdit() && !saved_search.isEmpty()) {
				const QSignalBlocker blocker(card_search_);
				card_search_->setCurrentIndex(-1);
				card_search_->lineEdit()->setText(saved_search);
			}
			// No re-filtering from the field text: reorder_cards carried the visibility
			// along per card, the field text may be a selected card name.
		};
		// select_cb: click on a row (not the handle) → selection. The same logic as the
		// activated lambda below, just direct.
		ov->select_cb = [this](int row) {
			// copy of the activated logic from ~1357
			if (row < 0)
				return;
			const QString id_q = card_search_->itemData(row).toString();
			if (!id_q.isEmpty())
				flash_row(id_q.toUtf8().toStdString());
			card_search_->setCurrentIndex(row);
		};
	}
	if (card_search_->lineEdit()) {
		QObject::connect(card_search_->lineEdit(), &QLineEdit::textEdited, card_search_,
				 [this](const QString &) {
					 apply_search_filter();
					 card_search_->showPopup();
				 });
	}

	content_layout->addWidget(tbCardList_, 1);
}

TextboxDock::ToolbarButtons TextboxDock::build_toolbar_band(QVBoxLayout *root_layout, QFrame *content)
{
	auto *bottom_toolbar = new QHBoxLayout();
	// Figma Group 1 (SVG): toolbar band h41, chips h29; band at the card alignment, "+" x18, gear ends at x396.
	bottom_toolbar->setContentsMargins(tb_metrics::kBottomPadL, tb_metrics::kStripPadY, tb_metrics::kBottomPadR,
					   tb_metrics::kStripPadY);
	bottom_toolbar->setSpacing(tb_metrics::kGap);

	auto make_tool_btn = [this, content](const QString &obj_name, const char *icon_name,
					     const QString &tooltip) -> QPushButton * {
		auto *btn = new IconSquareButton(tb_bar_h(this), content); // Figma Group 1 (SVG): Footer-Chips 29x29
		btn->setObjectName(obj_name);
		btn->setIcon(palette_icon(icon_name));
		btn->setIconSize(QSize(18, 18));
		btn->setToolTip(tooltip);
		btn->setAccessibleName(tooltip);
		btn->setProperty("class", "iconbtn");
		return btn;
	};

	auto *tool_add = make_tool_btn(QStringLiteral("tbToolAdd"), "plus.svg", tbt("Dock.NewCard"));
	// Compact button for single-step undo
	auto *tool_undo = new QPushButton(tbt("Dock.Undo"), content);
	tool_undo->setObjectName(QStringLiteral("tbToolUndo"));
	// Same height as all inputs/buttons. Guard: the QSS min/max-height (chip rule) set
	// max 22 < min 29 live — QLayout then centered the chip 3 px lower than
	// "+"/Import/gear (it touched the band's bottom edge).
	new FixedHeightGuard(tool_undo, tb_bar_h(this));
	tool_undo->setMinimumWidth(tb_metrics::kUndoW); // Figma Group 1 (SVG): 90 wide
	tool_undo->setToolTip(tbt("Dock.UndoTheLastDestructiveActionCtrl"));
	tool_undo->setEnabled(state_.undo_available());
	undo_btn_ = tool_undo;

	auto *tool_import = make_tool_btn(QStringLiteral("tbToolImport"), "download.svg", tbt("Dock.ImportTooltip"));
	/* The gear opens the settings window directly (no QMenu);
	 * quick profiles, templates and backup/restore live there as tabs. */
	auto *tool_settings = make_tool_btn(QStringLiteral("tbToolSettings"), "cogs.svg", tbt("Settings.Title"));

	// Figma (pixel measurement): ALL footer elements are framed inset chips (radius 6)
	// directly on the panel background — no shared footer bar.
	tool_add->setProperty("tbChip", true);
	tool_undo->setProperty("tbChip", true);
	tool_import->setProperty("tbChip", true);
	tool_settings->setProperty("tbChip", true);
	bottom_toolbar->addWidget(tool_add);
	bottom_toolbar->addWidget(tool_undo);
	bottom_toolbar->addStretch(1); // Import/Settings right-aligned, Add/Undo left -> symmetric margins
	bottom_toolbar->addWidget(tool_import);
	bottom_toolbar->addSpacing(tb_metrics::kBottomRightGap - tb_metrics::kGap); // Figma: Import->Zahnrad Gap 9
	bottom_toolbar->addWidget(tool_settings);
	// Bottom bar fixed below the scroll view (does not scroll).
	auto *bottom_bar = new QWidget(this);
	bottom_bar->setObjectName(QStringLiteral("tbBottomBar"));
	bottom_bar->setAttribute(Qt::WA_StyledBackground, true);
	bottom_bar->setLayout(bottom_toolbar);
	// Figma Group 1 (SVG): toolbar band with its own frame below the panel. Like the
	// header band, across the full dock width (SVG x1..404.5).
	auto *bottom_anchor = new QHBoxLayout();
	bottom_anchor->setContentsMargins(0, 0, 0, 0);
	bottom_anchor->setSpacing(0);
	bottom_anchor->addWidget(bottom_bar);
	root_layout->addLayout(bottom_anchor);
	return {tool_add, tool_undo, tool_import, tool_settings};
}

void TextboxDock::wire_undo(QPushButton *tool_undo)
{
	// Shared handler for the undo button and the Ctrl+Z shortcut
	auto perform_undo = [this, tool_undo]() {
		if (!state_.undo_available())
			return;
		// Edited independently since the action (debounce possibly still pending): undo
		// expires instead of reverting this edit as well.
		if (state_.undo_invalidate_if_stale()) {
			tool_undo->setEnabled(false);
			set_dock_status(tbt("Dock.UndoNoLongerPossibleCardsWere"), true);
			return;
		}
		std::vector<std::string> prev_ids;
		prev_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			prev_ids.push_back(c.id);

		// Restores cards, settings and profiles (next_id never goes back).
		if (!state_.undo_apply())
			return;
		// Undo restores card data — the card HTMLs were deleted on clear or pruned. Mark
		// all restored cards dirty so save_state() writes the HTMLs again.
		for (const auto &c : state_.cards)
			mark_card_dirty_and_schedule(c.id);
		save_state();
		rebuild_rows_keep_scroll(); // no jump to the end of the list after undo
		sync_all_cards_live(prev_ids);
		// Undo can remove cards again — their card HTML would otherwise be an orphan in
		// cards/. After the sync, throw away the same orphan leftovers as in the startup
		// prune.
		std::vector<std::string> live_ids;
		live_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			live_ids.push_back(c.id);
		textbox_html::prune_orphan_card_html(live_ids);
		tool_undo->setEnabled(false);
		set_dock_status(tbt("Dock.PreviousStateRestored"), false);
	};

	auto *undo_shortcut = new QShortcut(QKeySequence::Undo, this);
	/* Only when the focus is in the dock: the default (WindowShortcut) collided
	 * with OBS's own Ctrl+Z (Edit > Undo) in the main window —
	 * an ambiguous shortcut, neither of them fired. */
	undo_shortcut->setContext(Qt::WidgetWithChildrenShortcut);
	connect(tool_undo, &QPushButton::clicked, this, perform_undo);
	connect(undo_shortcut, &QShortcut::activated, this, perform_undo);
}

void TextboxDock::wire_header_signals()
{
	connect(profil_select_, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
		if (idx <= 0)
			return;
		const QString prof_name = profil_select_->itemData(idx).toString();
		if (!prof_name.isEmpty())
			apply_quick_profile(prof_name.toUtf8().toStdString());
	});
	if (profil_select_->lineEdit()) {
		connect(profil_select_->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
			const QString query = profil_select_->currentText().trimmed();
			if (query.isEmpty() || query == tbt("Dock.None"))
				return;
			for (const auto &qp : state_.quick_profiles) {
				if (QString::fromUtf8(qp.name.c_str()).compare(query, Qt::CaseInsensitive) == 0) {
					apply_quick_profile(qp.name);
					return;
				}
			}
		});
	}

	sync_profil_del_state();
	connect(profil_select_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
		[this](int) { sync_profil_del_state(); });
	connect(profil_del_btn_, &QPushButton::clicked, this, [this]() {
		const int idx = profil_select_->currentIndex();
		if (idx <= 0 || idx >= profil_select_->count())
			return;
		const QString prof_name = profil_select_->itemData(idx).toString();
		if (prof_name.isEmpty())
			return;
		if (state_.remove_quick_profile(static_cast<std::size_t>(idx) - 1)) {
			if (state_.active_profile == prof_name.toUtf8().toStdString())
				state_.active_profile.clear();
			save_state();
			refresh_top_row();
			const QString msg = tbt("Dock.QuickProfileDeleted").arg(prof_name);
			set_dock_status(msg, false);
		}
	});

	connect(card_search_, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
		if (idx < 0)
			return;
		// The editable combo also reports "activated" when the search field loses focus
		// and the text matches an entry. If that comes from a mouse press on another
		// widget, flash_row would scroll the dock between press and release — the release
		// would land next to the target and the click (e.g. on a section header) would be
		// lost. No jump in that case.
		if (QGuiApplication::mouseButtons() != Qt::NoButton && !card_search_->underMouse())
			return;
		const QString id_q = card_search_->itemData(idx).toString();
		if (!id_q.isEmpty())
			flash_row(id_q.toUtf8().toStdString());
	});
	if (card_search_->lineEdit()) {
		connect(card_search_->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
			// Enter selects and closes like Esc: while typing the focus stays in the
			// field, so SearchPopup::keyPressEvent never sees the key.
			hide_search_popup("enter");
			const QString query = card_search_->currentText().trimmed();
			if (query.isEmpty())
				return;
			int match_idx = -1;
			for (int i = 0; i < card_search_->count(); ++i) {
				if (card_search_->itemData(i).toString().compare(query, Qt::CaseInsensitive) == 0 ||
				    card_search_->itemText(i).compare(query, Qt::CaseInsensitive) == 0) {
					match_idx = i;
					break;
				}
			}
			if (match_idx < 0) {
				for (int i = 0; i < card_search_->count(); ++i) {
					if (card_search_->itemText(i).contains(query, Qt::CaseInsensitive)) {
						match_idx = i;
						break;
					}
				}
			}
			if (match_idx >= 0) {
				const QString id_q = card_search_->itemData(match_idx).toString();
				flash_row(id_q.toUtf8().toStdString());
			} else {
				// Visible feedback without a match — otherwise the old status message
				// would stay.
				set_dock_status(tbt("Dock.NoCardFoundFor").arg(query), true);
			}
		});
	}
}

void TextboxDock::load_state_with_recovery()
{
	bool file_exists = false;
	std::uintmax_t file_size = 0;
	if (!state_path_.empty()) {
		std::error_code ec;
		file_exists = std::filesystem::exists(std::filesystem::u8path(state_path_), ec);
		if (file_exists) {
			file_size = std::filesystem::file_size(std::filesystem::u8path(state_path_), ec);
			if (ec)
				file_size = 0;
		}
	}

	const std::string err = state_.load(state_path_);
	// Normalized for the log only (like the prompt path): obs_module_config_path mixes
	// "\" and "/". state_path_ itself stays unchanged.
	const std::string shown_path = std::filesystem::u8path(state_path_).make_preferred().u8string();
	blog(LOG_INFO, "[textbox] State loaded (%zu cards, file: %s)", state_.cards.size(), shown_path.c_str());

	// Damaged file (load error) or 0 cards from a non-empty file without a valid "cards"
	// list: back up the file unchanged as .corrupt-<time> (the following save would
	// otherwise overwrite it) and load the rotated previous version (.bak) if it contains
	// cards. With 0 cards NO orphan prune runs — with an empty ID list it would have
	// deleted all card HTMLs.
	const LoadVerdict verdict = assess_load(err, file_exists, file_size, state_.cards.empty(), [this]() {
		std::ifstream in(std::filesystem::u8path(state_path_), std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	});
	const bool load_suspect = verdict.suspect;
	const bool skip_prune = verdict.skip_prune;
	QString corrupt_copy;
	if (load_suspect && !state_path_.empty()) {
		const std::string stamp =
			QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")).toStdString();
		const std::string dst = state_path_ + ".corrupt-" + stamp;
		std::error_code ec;
		std::filesystem::copy_file(std::filesystem::u8path(state_path_), std::filesystem::u8path(dst),
					   std::filesystem::copy_options::overwrite_existing, ec);
		if (ec) {
			blog(LOG_WARNING, "[textbox] Backing up damaged state failed (%s): %s", dst.c_str(),
			     ec.message().c_str());
		} else {
			corrupt_copy = QString::fromUtf8(std::filesystem::u8path(dst).filename().u8string().c_str());
			blog(LOG_WARNING, "[textbox] State unreadable (%s); file saved as %s",
			     err.empty() ? "no card list" : err.c_str(), dst.c_str());
		}
	}

	bool recovered_from_bak = false;
	if (load_suspect && !state_path_.empty()) {
		TextboxState bak;
		const std::string bak_err = bak.load(state_path_ + ".bak");
		if (bak_err.empty() && !bak.cards.empty()) {
			state_ = std::move(bak);
			recovered_from_bak = true;
			blog(LOG_WARNING, "[textbox] Loaded previous version from %s.bak (%zu cards)",
			     state_path_.c_str(), state_.cards.size());
		}
	}

	if (!skip_prune) {
		// Clean up leftovers of deleted cards so cards/ does not fill up with orphan HTML.
		std::vector<std::string> live_ids;
		live_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			live_ids.push_back(c.id);
		const std::size_t pruned = textbox_html::prune_orphan_card_html(live_ids);
		if (pruned > 0)
			blog(LOG_INFO, "[textbox] Deleted %zu orphaned card HTML files", pruned);
	} else {
		blog(LOG_WARNING, "[textbox] Orphan cleanup skipped (state not loaded reliably)");
	}

	const QString corrupt_note = corrupt_copy.isEmpty() ? tbt("Dock.BackupFailed")
							    : tbt("Dock.SavedAs").arg(corrupt_copy);
	if (recovered_from_bak) {
		// Make the main file valid again immediately (the damaged one sits next to it as
		// .corrupt-<time>; .bak is not rotated here because the previous file is not
		// valid JSON).
		save_state();
		startup_warning_ = tbt("Dock.WarningStateDamagedBak").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (!err.empty()) {
		for (int i = 0; i < kDefaultCardCount; ++i) {
			state_.cards.push_back(make_default_card(static_cast<std::size_t>(i)));
		}
		state_.next_id = kDefaultCardCount + 1;
		startup_warning_ = tbt("Dock.WarningStateDamaged").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (load_suspect) {
		startup_warning_ = tbt("Dock.WarningStateNoCards").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (!file_exists) {
		for (int i = 0; i < kDefaultCardCount; ++i) {
			state_.add_card();
		}
		save_state();
	}

	// Prompt formerly saved in the import dialog -> prompt file (the setting lives there now).
	if (err.empty() && !load_suspect && !state_path_.empty()) {
		std::string written;
		const std::string cfg_dir = std::filesystem::u8path(state_path_).parent_path().u8string();
		if (migrate_legacy_ai_prompt(state_.settings, cfg_dir, written)) {
			blog(LOG_INFO, "[textbox] Moved previous AI prompt to %s", written.c_str());
			save_state();
		}
	}
}

void TextboxDock::refreshTheme()
{
	/* No plugin theme of our own: the design comes exclusively from the
	 * OBS settings. The OBS QSS does not fully reach the controls in tbCardList,
	 * hence a scoped stylesheet whose colors are derived entirely from
	 * the current OBS palette (recomputed on every change). */
	const QPalette pal = tb_palette::current();
	setStyleSheet(tb_palette::dock_qss(tb_bar_h(this), pal));
	/* Header/toolbar band: band_bg as its OWN widget QSS — beats the inherited
	 * OBS widget fill (otherwise #464B59 live instead of the SVG band #323540). */
	{
		const QString band = tb_palette::band_qss(pal);
		if (auto *row = findChild<QWidget *>(QStringLiteral("tbTopRow")))
			row->setStyleSheet(band);
		if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar")))
			bar->setStyleSheet(band);
	}
	/* The card search sort popup (Qt::Tool window) does not inherit the dock QSS live —
	 * dock roles (card_bg/chip_border/item_fg) as its own widget QSS. */
	if (search_popup_)
		search_popup_->setStyleSheet(tb_palette::search_popup_qss(pal));
	/* Rebuild the row items so the button icons are re-tinted */
	rebuild_rows();
	/* Parentless completer popups (header combos, card fields) do not inherit the new
	 * dock QSS — set the popup roles again from the current palette. */
	for (QCompleter *c : findChildren<QCompleter *>())
		tb_style_completer_popup(c, profil_select_);
	/* OBS sets the app font only after the dock is constructed —
	 * re-apply fixed sizes here with the theme font so buttons,
	 * combos and fields stay exactly the same size (tb_icon_sz is the only source). */
	const int sz = tb_bar_h(this); // Figma Group 1 (SVG): 29
	if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar"))) {
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolAdd")))
			b->setFixedSize(sz, sz);
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolImport")))
			b->setFixedSize(sz, sz);
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolSettings")))
			b->setFixedSize(sz, sz);
		if (auto *u = bar->findChild<QPushButton *>(QStringLiteral("tbToolUndo"))) {
			if (auto *g = u->findChild<QObject *>(QStringLiteral("tbFixedHeightGuard"),
							      Qt::FindDirectChildrenOnly))
				static_cast<FixedHeightGuard *>(g)->set_height(u, sz);
			else
				u->setFixedHeight(sz);
		}
	}
	if (findChild<QWidget *>(QStringLiteral("tbTopRow"))) {
		if (profil_select_)
			profil_select_->setFixedHeight(tb_inbar_h(sz)); // bar 29 = field 27 + frame
		if (card_search_)
			card_search_->setFixedHeight(tb_inbar_h(sz));
	}
	if (dock_status_close_)
		dock_status_close_->setFixedSize(sz, sz);
	if (profil_del_btn_)
		profil_del_btn_->setFixedSize(tb_inbar_h(sz), tb_inbar_h(sz));
	/* Bring all icon buttons/cards to the PTZ formula size for the
	 * currently polished font (showEvent path, idempotent via m_icon_sz_applied). */
	refresh_icon_sizes();
	/* Palette change at runtime: set the static icons (outside the card rows)
	 * again (icons are tinted with the palette color when painted). */
	if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar"))) {
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolAdd")))
			b->setIcon(palette_icon("plus.svg"));
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolImport")))
			b->setIcon(palette_icon("download.svg"));
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolSettings")))
			b->setIcon(palette_icon("cogs.svg"));
	}
	if (dock_status_close_)
		dock_status_close_->setIcon(palette_icon("close.svg"));
	if (profil_del_btn_)
		profil_del_btn_->setIcon(palette_icon("trash.svg"));
	/* Dialogs (parent = OBS main window) inherit the palette natively — just repaint. */
	for (QWidget *w : QApplication::topLevelWidgets()) {
		if (!w || !w->isVisible() || !w->property("tbPluginDialog").toBool())
			continue;
		w->update();
		for (QWidget *c : w->findChildren<QWidget *>())
			c->update();
	}
	update();
	/* Theme name from the OBS user config (appearance), otherwise light/dark
	 * from the lightness of the palette's window color. */
	QString design;
#ifdef ENABLE_FRONTEND_API
	if (config_t *cfg = obs_frontend_get_user_config()) {
		if (const char *id = config_get_string(cfg, "Appearance", "Theme"))
			design = QString::fromUtf8(id);
	}
#endif
	if (design.isEmpty())
		design = QString::fromLatin1(tb_palette::design_name(pal));
	blog(LOG_INFO, "[textbox] Theme refresh (%s)", design.toUtf8().constData());
}

void TextboxDock::schedule_palette_refresh()
{
	/* The OBS theme event and ApplicationPaletteChange arrive together on a change —
	 * bundle them into ONE refresh in the next event loop. */
	if (palette_refresh_pending_)
		return;
	palette_refresh_pending_ = true;
	QTimer::singleShot(0, this, [this]() {
		palette_refresh_pending_ = false;
		refreshTheme();
	});
}

bool TextboxDock::eventFilter(QObject *watched, QEvent *event)
{
	/* On a theme change (Settings -> Appearance) OBS sets the
	 * QApplication palette live; re-tint on that without a restart. */
	if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange)
		schedule_palette_refresh();
	// Dock window (OBS main window or floating dock) moved: close the popup.
	if (event->type() == QEvent::Move && search_popup_ && search_popup_->isVisible() && watched == window())
		hide_search_popup("window moved");
	// A card widget requested its layout again (polish, font, rows): update the item
	// height.
	if (event->type() == QEvent::LayoutRequest && tbCardList_ && watched->isWidgetType() &&
	    static_cast<QWidget *>(watched)->parentWidget() == tbCardList_->viewport())
		schedule_item_resync(static_cast<QWidget *>(watched));
	// OBS lays out the source buttons/PTZ only after the dock; their size determines
	// tb_icon_sz (app-wide filter, hence visible here).
	if ((event->type() == QEvent::Show || event->type() == QEvent::Resize) && watched->isWidgetType() &&
	    tb_is_icon_size_reference(watched))
		schedule_layout_pass();
	if (watched == profil_select_ && profil_select_ &&
	    (event->type() == QEvent::Resize || event->type() == QEvent::Show))
		position_profil_del_btn();
	return QFrame::eventFilter(watched, event);
}

TextboxDock::~TextboxDock()
{
	// First: from here on no worker posts to this object any more.
	gui_target_->detach();
	if (qApp)
		qApp->removeEventFilter(this);
	// Normal case: already unregistered on OBS_FRONTEND_EVENT_EXIT (no-op).
	remove_frontend_callback();
	// Save pending debounce changes BEFORE cancel_ is set (save_state() aborts when
	// cancel_ is set).
	flush_pending_save();
	// Set the cooperative cancel flag before any further cleanup.
	if (cancel_)
		cancel_->store(true);
	if (import_job_cancel_)
		import_job_cancel_->store(true);
	// From here on nothing schedules a save any more (mark_card_dirty_and_schedule checks
	// save_timer_), not even from signals while the child widgets are torn down.
	if (save_timer_ && save_timer_->isActive())
		save_timer_->stop();
	save_timer_ = nullptr;
	dirty_cards_.clear();
	// Card sources are deliberately kept (see plugin-main.cpp: browser sources belong to
	// the scene collection, removing them would be data loss).
}

TextboxCard *TextboxDock::find_card_mut(const std::string &id)
{
	for (auto &c : state_.cards) {
		if (c.id == id)
			return &c;
	}
	return nullptr;
}

QIcon TextboxDock::palette_icon(const char *name) const
{
	if (icon_dir_.isEmpty())
		return QIcon();
	/* Shipped SVG glyphs are tinted with the palette color when painted
	 * (ButtonText, or disabled ButtonText) — so they follow the theme
	 * chosen in OBS live. */
	return tb_palette::tinted_icon(icon_dir_ + QLatin1Char('/') + QLatin1String(name));
}

void TextboxDock::schedule_item_resync(QWidget *card_widget)
{
	// Bundle several LayoutRequests in the same pass into one measurement; the
	// measurement happens only afterwards, once the card layout is activated.
	if (card_widget->property("tbResyncPending").toBool())
		return;
	card_widget->setProperty("tbResyncPending", true);
	QPointer<QWidget> w(card_widget);
	QTimer::singleShot(0, this, [this, w]() {
		if (!w)
			return;
		w->setProperty("tbResyncPending", QVariant());
		sync_item_height(w);
	});
}

void TextboxDock::sync_item_height(QWidget *card_widget)
{
	for (int i = 0; i < tbCardList_->count(); ++i) {
		QListWidgetItem *it = tbCardList_->item(i);
		if (tbCardList_->itemWidget(it) != card_widget)
			continue;
		card_widget->layout()->activate();
		QSize sh = card_widget->sizeHint();
		const int vw = tbCardList_->width() - tb_metrics::kCardWidthInset;
		if (vw > 0)
			sh.setWidth(vw); // width cap like refresh_item
		if (sh != it->sizeHint()) {
			it->setSizeHint(sh);
			update_card_list_height();
			tbCardList_->viewport()->update();
		}
		break;
	}
}

void TextboxDock::rebuild_rows()
{
	tbCardList_->clear();

	for (const auto &card : state_.cards) {
		create_row_item(card);
	}
	update_card_list_height();
	refresh_top_row();
	// The scrollbar can show/hide after a rebuild -> measure the card alignment again.
	schedule_layout_pass();
}

void TextboxDock::rebuild_rows_keep_scroll()
{
	// Undo/delete rebuild all cards. If the focus was in a card (or on the undo button,
	// which gets disabled afterwards), Qt moved it to the next widget in the focus chain
	// — the last built cards — and dock_scroll_ scrolled there (jump to the end of the
	// list). Put the focus on the dock itself (Ctrl+Z stays active) and keep the scroll
	// position across the rebuild.
	if (QWidget *fw = QApplication::focusWidget(); fw && isAncestorOf(fw))
		setFocus(Qt::OtherFocusReason);
	QPointer<QScrollBar> vb = dock_scroll_ ? dock_scroll_->verticalScrollBar() : nullptr;
	const int keep = vb ? vb->value() : 0;
	rebuild_rows();
	if (!vb)
		return;
	vb->setValue(keep);
	// The new content height only arrives with the next layout pass.
	QTimer::singleShot(0, this, [vb, keep] {
		if (vb)
			vb->setValue(keep);
	});
}

/* PTZ controls its square button size via the
 * polished font of the QDockWidget (theme font size, density) and recomputes
 * it in showEvent. In the constructor the app font is not polished yet
 * (30px instead of the PTZ size). Hence the same mechanism:
 * on the first show (and on theme changes) recompute the size, resize all
 * IconSquareButtons/combos/edits/text buttons and rebuild the cards. */
void TextboxDock::refresh_icon_sizes()
{
	const int sz = tb_bar_h(tbCardList_ ? static_cast<QWidget *>(tbCardList_)
					    : static_cast<QWidget *>(this)); // Figma Group 1 (SVG): 29
	if (sz <= 0 || sz == m_icon_sz_applied)
		return;
	m_icon_sz_applied = sz;
	for (QPushButton *b : findChildren<QPushButton *>()) {
		if (auto *sb = dynamic_cast<IconSquareButton *>(b))
			sb->set_square_size(sz);
		else if (auto *g = b->findChild<QObject *>(QStringLiteral("tbFixedHeightGuard"),
							   Qt::FindDirectChildrenOnly))
			// The guard follows the new size — a plain setFixedHeight would be reset to
			// the old height by the guard on the next polish.
			static_cast<FixedHeightGuard *>(g)->set_height(b, sz);
		else
			b->setFixedHeight(sz);
	}
	// Fields IN a framed header bar (tbInBar combos) are 2 px smaller — so the bar itself
	// stays 29 high (SVG y27..56).
	for (QComboBox *c : findChildren<QComboBox *>())
		c->setFixedHeight(c->property("tbInBar").toBool() ? tb_inbar_h(sz) : sz);
	for (QLineEdit *e : findChildren<QLineEdit *>()) {
		// The edit of a header combo is placed by the combo itself; a fixed height would
		// let it stick out of the bottom of the 27 px combo.
		auto *owner = qobject_cast<QComboBox *>(e->parentWidget());
		if (owner && owner->property("tbInBar").toBool())
			continue;
		e->setFixedHeight(sz);
	}
	if (auto *del = dynamic_cast<IconSquareButton *>(profil_del_btn_))
		del->set_square_size(tb_inbar_h(sz)); // overlay as high as the combo
	position_profil_del_btn();                    // realign the overlay trash can after a size change
	rebuild_rows();                               // cards contain the buttons with the new size
}

void TextboxDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// Docking/undocking or moving the OBS dock: close the search popup (it is a window of
	// its own and would otherwise stay at the old position).
	if (!dock_signals_connected_) {
		for (QWidget *p = parentWidget(); p; p = p->parentWidget()) {
			if (auto *dw = qobject_cast<QDockWidget *>(p)) {
				connect(dw, &QDockWidget::topLevelChanged, this,
					[this](bool) { hide_search_popup("dock floating changed"); });
				connect(dw, &QDockWidget::dockLocationChanged, this,
					[this](Qt::DockWidgetArea) { hide_search_popup("dock moved"); });
				dock_signals_connected_ = true;
				break;
			}
		}
	}
	refresh_icon_sizes();
	// Later sizes (theme font, source buttons) come via the events in
	// eventFilter/changeEvent/event; here only the pass after the show layout.
	schedule_layout_pass();
}

void TextboxDock::schedule_layout_pass()
{
	if (layout_pass_pending_)
		return;
	layout_pass_pending_ = true;
	QTimer::singleShot(0, this, [this] {
		layout_pass_pending_ = false;
		refresh_icon_sizes();
		apply_top_row_margins();
		refresh_stale_css_widths();
	});
}

void TextboxDock::changeEvent(QEvent *event)
{
	QFrame::changeEvent(event);
	// A theme/density change changes the dock's font and style -> new sizes.
	if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
		schedule_layout_pass();
}

bool TextboxDock::event(QEvent *event)
{
	// Re-polish (stylesheet) or move to a screen with a different scaling: same
	// re-measurement as for font/style.
	if (event->type() == QEvent::PolishRequest || event->type() == QEvent::ScreenChangeInternal)
		schedule_layout_pass();
	return QFrame::event(event);
}

void TextboxDock::apply_top_row_margins()
{
	// Update the card alignment for the panel's card area and the position of the profile
	// trash can. Called deferred so the final widget size after resize propagation is
	// used. The bands have no side margin (full dock width, anchor layouts with 0
	// margins).
	if (!tb_top_row_ || !tbCardList_)
		return;
	// Card alignment (measured card item edge, pane x 12..402 for a 428 px pane; without
	// a card the tb_metrics fallbacks) — now only for the card area.
	int anchor_l = tb_metrics::kCardAnchorL;
	int anchor_r = tb_metrics::kCardAnchorR;
	if (tbCardList_->count() > 0 && tbCardList_->viewport()) {
		const QRect ir = tbCardList_->visualItemRect(tbCardList_->item(0));
		if (ir.isValid() && ir.width() > 0) {
			const QPoint tl = tbCardList_->viewport()->mapTo(this, ir.topLeft());
			const int l = tl.x();
			const int r = width() - (tl.x() + ir.width());
			if (l >= 0 && r >= 0 && l + r < width()) {
				anchor_l = l;
				anchor_r = r;
			}
		}
	}
	// Card area of the panel in the card alignment (pixel columns, panel-local).
	if (panel_) {
		const int off = panel_->mapTo(this, QPoint(0, 0)).x();
		panel_->setProperty("tbFluchtL", anchor_l - off);
		panel_->setProperty("tbFluchtR", width() - anchor_r - 1 - off);
		panel_->update();
	}
	// Combo widths from the stretch factors 149:235 in the header bar; the trash can sits
	// as an overlay in the profile combo.
	position_profil_del_btn();
}

void TextboxDock::position_profil_del_btn()
{
	if (!profil_select_ || !profil_del_btn_)
		return;
	QLineEdit *le = profil_select_->lineEdit();
	const int bw = profil_del_btn_->width();
	const int bh = profil_del_btn_->height();
	// Right-aligned at the edit area (= before the dropdown arrow), vertically centered.
	const int right = le ? le->geometry().right() + 1 : profil_select_->width() - 22;
	profil_del_btn_->move(qMax(0, right - bw), qMax(0, (profil_select_->height() - bh) / 2));
	profil_del_btn_->raise();
	if (le)
		le->setTextMargins(0, 0, bw, 0); // text does not run under the trash can
}

void TextboxDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	refresh_icon_sizes(); // idempotent via m_icon_sz_applied
	schedule_layout_pass();
}

void TextboxDock::refresh_stale_css_widths()
{
	if (m_css_width_stale.isEmpty() || !tbCardList_ || !tbCardList_->isVisible())
		return;
	const QSet<QString> ids = std::exchange(m_css_width_stale, {});
	for (const QString &id : ids)
		rebuild_card(id.toStdString());
}

void TextboxDock::update_card_list_height()
{
	if (!tbCardList_)
		return;
	// Qt 6.8 computes the scroll range of a QListWidget with item widgets wrongly (only
	// ~12px instead of the full content — scrolling jumped from the first to the last card).
	// The list therefore gets its full content height as minimum; the real scrolling goes
	// through dock_scroll_ (QScrollArea), whose range thereby becomes >0. Every path that
	// adds items or changes their height (add, duplicate, reorder, section/style toggle,
	// rule rows) must come here. QListView puts spacing() above AND below every item (item
	// rect = sizeHint + 2*spacing); with only +spacing*(n-1), ~4px per card were missing and
	// the last card was clipped.
	const int n = tbCardList_->count();
	std::vector<int> heights;
	heights.reserve(static_cast<std::size_t>(n));
	for (int i = 0; i < n; ++i)
		heights.push_back(tbCardList_->item(i)->sizeHint().height());
	// Inner distance list->viewport (QSS padding-top, frame) measured once laid out. QSS
	// padding top AND bottom (kListPadTop/-Bottom) — last card -> toolbar band = item
	// spacing + kListPadBottom = kSpaceDock.
	std::optional<int> measured;
	if (tbCardList_->isVisible() && tbCardList_->viewport())
		measured = tbCardList_->height() - tbCardList_->viewport()->height();
	tbCardList_->setMinimumHeight(tb::logic::card_list_min_height(
		heights, tbCardList_->spacing(), tb_metrics::kListPadTop, tb_metrics::kListPadBottom, measured));
}

void TextboxDock::apply_search_filter()
{
	if (!card_search_)
		return;
	auto *v = static_cast<SearchReorderView *>(card_search_->view());
	if (!v)
		return;
	const QString q = card_search_->lineEdit() ? card_search_->lineEdit()->text().trimmed() : QString();
	for (int i = 0; i < card_search_->count(); ++i) {
		const bool match =
			tb::logic::search_matches(q, card_search_->itemText(i), card_search_->itemData(i).toString());
		v->setRowHidden(i, !match);
	}
}

void TextboxDock::update_search_entry(const std::string &card_id)
{
	if (!card_search_)
		return;
	const TextboxCard *c = state_.find(card_id);
	if (!c)
		return;
	const QString id_q = QString::fromUtf8(card_id.c_str());
	// Same rule as refresh_top_row/reorder: id + row --zeile-3.
	const QString label = card_search_label(id_q, QString::fromUtf8(card_search_title(*c).c_str()));
	const QSignalBlocker blocker(card_search_);
	const QString prev_text = card_search_->lineEdit() ? card_search_->lineEdit()->text() : QString();
	for (int j = 0; j < card_search_->count(); ++j) {
		if (card_search_->itemData(j).toString() == id_q) {
			if (card_search_->itemText(j) != label)
				card_search_->setItemText(j, label);
			break;
		}
	}
	if (card_search_->lineEdit() && card_search_->lineEdit()->text() != prev_text)
		card_search_->lineEdit()->setText(prev_text);
	apply_search_filter();
}

void TextboxDock::hide_search_popup(const char *why)
{
	if (search_popup_ && search_popup_->isVisible()) {
		tb_log(std::string("SearchPopup closed: ") + why);
		search_popup_->hide();
	}
}

void TextboxDock::hideEvent(QHideEvent *event)
{
	// Dock hidden/closed/undocked: the topmost popup (a tool window of its own) must not
	// be left standing alone.
	hide_search_popup("dock hidden");
	QFrame::hideEvent(event);
}

void TextboxDock::rebuild_deferred(const std::string &card_id)
{
	// Card layout changes (collapse/expand, rule add/delete) rebuild the affected card in
	// the next event loop — hide/show + refresh_item left items with an old sizeHint
	// (half-empty box). Only this ONE card: rebuilding all cards cost 5-6 s live (UI
	// frozen). Deferred so signal handlers do not delete their own widgets in the middle
	// of execution.
	QTimer::singleShot(0, this, [this, card_id]() { rebuild_card(card_id); });
}

void TextboxDock::rebuild_card(const std::string &card_id)
{
	QElapsedTimer t;
	t.start();
	const TextboxCard *card = state_.find(card_id);
	const QString id_q = QString::fromUtf8(card_id.c_str());
	int row = -1;
	for (int i = 0; i < tbCardList_->count(); ++i) {
		QWidget *w = tbCardList_->itemWidget(tbCardList_->item(i));
		if (w && w->property("tbCardId").toString() == id_q) {
			row = i;
			break;
		}
	}
	if (!card || row < 0) {
		rebuild_rows_keep_scroll(); // card not (or no longer) unique: everything, as before
		return;
	}
	QListWidgetItem *old_item = tbCardList_->item(row);
	QWidget *old_widget = tbCardList_->itemWidget(old_item);
	// Focus in the old card: put it on the dock, otherwise Qt moved it into the next card
	// on delete and dock_scroll_ jumped there.
	if (QWidget *fw = QApplication::focusWidget(); fw && old_widget && old_widget->isAncestorOf(fw))
		setFocus(Qt::OtherFocusReason);
	QPointer<QScrollBar> vb = dock_scroll_ ? dock_scroll_->verticalScrollBar() : nullptr;
	const int keep = vb ? vb->value() : 0;
	tbCardList_->removeItemWidget(old_item); // deletes the old card widget
	delete tbCardList_->takeItem(row);
	create_row_item(*card, row);
	update_card_list_height();
	schedule_layout_pass();
	if (vb) {
		vb->setValue(keep);
		// The new content height only arrives with the next layout pass.
		QTimer::singleShot(0, this, [vb, keep] {
			if (vb)
				vb->setValue(keep);
		});
	}
	tb_log("rebuild_card " + card_id + ": " + std::to_string(t.elapsed()) + " ms");
}

void TextboxDock::apply_card_order()
{
	std::vector<std::string> shown;
	for (int i = 0; i < tbCardList_->count(); ++i)
		shown.push_back(tbCardList_->item(i)->data(Qt::UserRole).toString().toStdString());
	std::vector<std::string> wanted;
	for (const auto &c : state_.cards)
		wanted.push_back(c.id);
	const auto moves = tb::logic::cards_to_reinsert(shown, wanted);
	if (!moves) {
		rebuild_rows_keep_scroll();
		return;
	}
	if (moves->empty())
		return;
	if (QWidget *fw = QApplication::focusWidget(); fw && tbCardList_->isAncestorOf(fw))
		setFocus(Qt::OtherFocusReason); // otherwise the focus (and the scroll) jumps into a neighboring card
	QPointer<QScrollBar> vb = dock_scroll_ ? dock_scroll_->verticalScrollBar() : nullptr;
	const int keep = vb ? vb->value() : 0;
	for (int idx : *moves) {
		const QString id_q = QString::fromUtf8(wanted[static_cast<std::size_t>(idx)].c_str());
		for (int i = 0; i < tbCardList_->count(); ++i) {
			QListWidgetItem *it = tbCardList_->item(i);
			if (it->data(Qt::UserRole).toString() == id_q) {
				tbCardList_->removeItemWidget(it);
				delete tbCardList_->takeItem(i);
				break;
			}
		}
	}
	// Insert in ascending order: all targets before it are then already in place.
	for (int idx : *moves)
		create_row_item(state_.cards[static_cast<std::size_t>(idx)], idx);
	update_card_list_height();
	schedule_layout_pass();
	if (vb) {
		vb->setValue(keep);
		QTimer::singleShot(0, this, [vb, keep] {
			if (vb)
				vb->setValue(keep);
		});
	}
}

void TextboxDock::sync_profil_del_state()
{
	if (!profil_del_btn_ || !profil_select_)
		return;
	const int idx = profil_select_->currentIndex();
	const bool valid = idx > 0 && idx < profil_select_->count() &&
			   !profil_select_->itemData(idx).toString().isEmpty();
	profil_del_btn_->setEnabled(valid);
}

void TextboxDock::apply_template_id(const std::string &card_id, const std::string &template_id)
{
	TextboxCard *c = find_card_mut(card_id);
	if (!c)
		return;
	c->template_id = template_id;

	// Template change = document recreation -> reload the browser sources (color live
	// pushes run via the CSS vars in the template).
	save_state();
	textbox_scene::reload_everywhere(*c, state_.settings);
	refresh_templates_ui();

	if (template_id.empty()) {
		set_dock_status(tbt("Dock.CardTemplateIndexHtml").arg(QString::fromUtf8(card_id.c_str())), false);
	} else if (textbox_html::render_template_html(*c, template_id, true).empty()) {
		// Does the path exist/is it readable? Otherwise write_card silently falls back to
		// classic — without a hint this would be invisible to the user.
		set_dock_status(tbt("Dock.TemplateNotFoundCardUsesIndex")
					.arg(QString::fromUtf8(template_id.c_str()),
					     QString::fromUtf8(card_id.c_str())),
				true);
	} else {
		set_dock_status(tbt("Dock.TemplateAppliedToCard")
					.arg(QString::fromUtf8(template_id.c_str()),
					     QString::fromUtf8(card_id.c_str())),
				false);
	}
}

void TextboxDock::refresh_templates_ui()
{
	// Templates are path inputs — only mirror the state value into the fields (no folder
	// discovery; the path is the truth).
	for (int i = 0; i < tbCardList_->count(); ++i) {
		QListWidgetItem *item = tbCardList_->item(i);
		if (!item)
			continue;
		QWidget *w = tbCardList_->itemWidget(item);
		if (!w || !w->property("tbHasTemplate").toBool())
			continue;
		QLineEdit *edit = w->findChild<QLineEdit *>(QStringLiteral("tbTemplatePath"));
		if (!edit)
			continue;
		const std::string card_id = w->property("tbCardId").toString().toUtf8().toStdString();
		const TextboxCard *card = find_card_mut(card_id);
		const QString cur = card ? QString::fromUtf8(card->template_id.c_str()) : QString();
		const QSignalBlocker blocker(edit);
		const QString display = normalize_template_id(cur);
		if (edit->text() != display) {
			edit->setText(display);
			edit->setCursorPosition(0);
		}
		// Always update the tooltip with the full path
		edit->setToolTip(cur);
	}
}

void TextboxDock::refresh_top_row()
{
	if (profil_select_) {
		const QSignalBlocker blocker(profil_select_);
		profil_select_->clear();
		profil_select_->addItem(tbt("Dock.None"), QString());
		int active_idx = 0;
		for (std::size_t i = 0; i < state_.quick_profiles.size(); ++i) {
			const QString qname = QString::fromUtf8(state_.quick_profiles[i].name.c_str());
			profil_select_->addItem(qname, qname);
			if (state_.quick_profiles[i].name == state_.active_profile)
				active_idx = static_cast<int>(i) + 1;
		}
		profil_select_->setCurrentIndex(active_idx);
		sync_profil_del_state();
	}

	if (card_search_) {
		const QSignalBlocker blocker(card_search_);
		const QString prev_text = card_search_->currentText();
		card_search_->clear();
		for (const auto &card : state_.cards) {
			const QString id_q = QString::fromUtf8(card.id.c_str());
			card_search_->addItem(
				card_search_label(id_q, QString::fromUtf8(card_search_title(card).c_str())), id_q);
		}
		card_search_->setCurrentIndex(-1);
		if (card_search_->lineEdit())
			card_search_->lineEdit()->setText(prev_text);
		// clear() discarded the row hidden flags -> apply the filter again.
		apply_search_filter();
	}
}

void TextboxDock::apply_quick_profile(const std::string &name)
{
	if (name.empty())
		return;

	std::vector<std::string> prev_ids;
	prev_ids.reserve(state_.cards.size());
	for (const auto &c : state_.cards)
		prev_ids.push_back(c.id);

	const bool exists = std::any_of(state_.quick_profiles.begin(), state_.quick_profiles.end(),
					[&name](const TextboxQuickProfile &qp) { return qp.name == name; });
	if (!exists)
		return;
	// Undo snapshot before applying: covers cards AND active_profile.
	capture_undo_snapshot();
	if (state_.apply_quick_profile(name)) {
		state_.active_profile = name;
		save_state();
		sync_all_cards_live(prev_ids);
		rebuild_rows();
		set_dock_status(tbt("Dock.ProfileLoaded").arg(QString::fromStdString(name)), false);
	}
}

void TextboxDock::flash_row(const std::string &card_id)
{
	if (card_id.empty() || !tbCardList_)
		return;
	const QString target_id = QString::fromUtf8(card_id.c_str());
	for (int i = 0; i < tbCardList_->count(); ++i) {
		QListWidgetItem *item = tbCardList_->item(i);
		if (!item)
			continue;
		QWidget *w = tbCardList_->itemWidget(item);
		if (!w || w->property("tbCardId").toString() != target_id)
			continue;
		// The list has no scroll area of its own (full content height,
		// update_card_list_height) — dock_scroll_ is what scrolls. Card centered, or if
		// taller than the viewport: card top edge kSpaceDock below the header band.
		if (dock_scroll_ && dock_scroll_->widget() && tbCardList_->viewport()) {
			if (QLayout *cl = dock_scroll_->widget()->layout())
				cl->activate();
			const QRect r = tbCardList_->visualItemRect(item);
			const QPoint top = tbCardList_->viewport()->mapTo(dock_scroll_->widget(), r.topLeft());
			QScrollBar *vb = dock_scroll_->verticalScrollBar();
			const int vh = dock_scroll_->viewport()->height();
			const int target = (r.height() + 2 * tb_metrics::kSpaceDock <= vh)
						   ? top.y() - (vh - r.height()) / 2
						   : top.y() - tb_metrics::kSpaceDock;
			vb->setValue(std::clamp(target, vb->minimum(), vb->maximum()));
		}
		w->setProperty("tbFlash", QStringLiteral("true"));
		if (QStyle *st = w->style()) {
			st->unpolish(w);
			st->polish(w);
		}
		w->update();
		QPointer<QWidget> w_ptr(w);
		QTimer::singleShot(1200, this, [w_ptr]() {
			if (!w_ptr)
				return;
			w_ptr->setProperty("tbFlash", QVariant());
			if (QStyle *st = w_ptr->style()) {
				st->unpolish(w_ptr.data());
				st->polish(w_ptr.data());
			}
			w_ptr->update();
		});
		break;
	}
}

void TextboxDock::on_add_card()
{
	const TextboxCard &card = state_.add_card();
	create_row_item(card);
	update_card_list_height();
	refresh_top_row();
	save_state();
}

void TextboxDock::set_dock_status(const QString &msg, bool is_error)
{
	if (!msg.isEmpty()) {
		tb_event_log(tb_event_log_dir_from_state_path(state_path_), msg.toUtf8().toStdString());
	}
	if (!dock_status_lbl_)
		return;
	dock_status_lbl_->setText(msg);
	{
		QPalette pal = dock_status_lbl_->palette();
		if (is_error) {
			pal.setColor(QPalette::WindowText, tb_palette::error_text());
		} else {
			pal.setColor(QPalette::WindowText, palette().color(QPalette::Mid));
		}
		dock_status_lbl_->setPalette(pal);
	}
	dock_status_lbl_->setVisible(!msg.isEmpty());
	if (dock_status_close_)
		dock_status_close_->setVisible(!msg.isEmpty());
	// Auto-dismiss — errors stay visible for 15 s, info for 6 s.
	if (!dock_status_timer_) {
		dock_status_timer_ = new QTimer(this);
		dock_status_timer_->setSingleShot(true);
		connect(dock_status_timer_, &QTimer::timeout, this, [this]() {
			if (dock_status_lbl_)
				dock_status_lbl_->setVisible(false);
			if (dock_status_close_)
				dock_status_close_->setVisible(false);
		});
	}
	dock_status_timer_->stop();
	dock_status_timer_->start(is_error ? 15000 : 6000);
}

// Bring the undo button in line with the undo state.
void TextboxDock::sync_undo_button()
{
	if (undo_btn_)
		undo_btn_->setEnabled(state_.undo_available());
}

// Saves the current state (cards, settings, profiles) for single-step undo and enables
// the undo button. The after state is recorded on the first save_state() afterwards (the
// action saves itself).
void TextboxDock::capture_undo_snapshot()
{
	state_.undo_capture();
	sync_undo_button();
}

// Marks a card as "dirty" (HTML must be rewritten) and starts a debounce timer (150 ms). The
// timer collects several changes before save_state() runs.
void TextboxDock::mark_card_dirty_and_schedule(const std::string &card_id)
{
	if (!save_timer_)
		return;
	if (!card_id.empty() && std::find(dirty_cards_.begin(), dirty_cards_.end(), card_id) == dirty_cards_.end())
		dirty_cards_.push_back(card_id);
	save_timer_->start(150);
}

void TextboxDock::save_state()
{
	// Check for cancellation before all writes — otherwise a cancel in the middle of the
	// loop leaves a partially written state (HTML without state.json).
	if (cancel_ && *cancel_)
		return;
	// Undo: the first save after capture_undo_snapshot() is that of the action itself
	// (record the after state); every later deviation from it is an unrelated edit ->
	// undo expires, button off.
	if (state_.undo_note_save())
		sync_undo_button();
	if (save_timer_ && save_timer_->isActive())
		save_timer_->stop();
	std::vector<std::string> ids;
	ids.swap(dirty_cards_);
	for (const std::string &id : ids) {
		if (const TextboxCard *c = find_card_mut(id)) {
			std::string html_path;
			if (textbox_html::write_card(*c, html_path, state_.settings)) {
				tb_log("HTML written: " + html_path);
				// Push live text/color into all scenes without a reload.
				textbox_scene::push_all_scenes(*c, state_.settings);
			}
		}
	}
	if (!state_path_.empty()) {
		const std::string err = state_.save(state_path_);
		if (err.empty()) {
			tb_log("State saved (" + std::to_string(state_.cards.size()) + " cards)");
			if (!last_save_error_.empty()) {
				last_save_error_.clear();
				blog(LOG_INFO, "[textbox] Saving works again");
				set_dock_status(tbt("Dock.SavingWorksAgain"), false);
			}
		} else {
			// Never swallow errors silently: log (once per error text) + dock status.
			if (err != last_save_error_)
				blog(LOG_WARNING, "[textbox] Saving failed: %s", err.c_str());
			last_save_error_ = err;
			set_dock_status(tbt("Dock.SavingFailed").arg(QString::fromUtf8(err.c_str())), true);
			// Try again (e.g. file briefly locked) — otherwise the state would stay
			// unsaved until the next edit.
			if (save_timer_)
				save_timer_->start(3000);
		}
	}
}

void TextboxDock::show_startup_warning()
{
	// Show warnings from the constructor (damaged state) again when OBS has finished
	// loading — startup takes longer than the 15 s display.
	if (startup_warning_.isEmpty())
		return;
	set_dock_status(startup_warning_, true);
	startup_warning_.clear();
}

void TextboxDock::flush_pending_save()
{
	if (cancel_ && *cancel_)
		return;
	const bool pending = (save_timer_ && save_timer_->isActive()) || !dirty_cards_.empty() ||
			     !last_save_error_.empty();
	if (pending) {
		blog(LOG_INFO, "[textbox] Saved pending changes before exit");
		save_state();
	}
}

void TextboxDock::save_collapse_state()
{
	std::vector<std::string> ids;
	ids.reserve(state_.cards.size());
	for (const auto &c : state_.cards)
		ids.push_back(c.id);
	// Deleted cards drop out here; the hashes themselves stay untouched.
	tb_save_ui_string(state_path_, "cardCollapse",
			  tb::logic::collapse_states_to_json(m_rows_collapsed, m_css_collapsed, m_style_collapsed, ids)
				  .toStdString());
}

void TextboxDock::rename_collapse_state(const std::string &old_id, const std::string &new_id)
{
	const QString from = QString::fromStdString(old_id);
	const QString to = QString::fromStdString(new_id);
	for (QHash<QString, bool> *h : {&m_rows_collapsed, &m_css_collapsed, &m_style_collapsed}) {
		if (h->contains(from))
			h->insert(to, h->take(from));
	}
	save_collapse_state();
}
