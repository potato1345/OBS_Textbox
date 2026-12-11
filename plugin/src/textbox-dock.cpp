/*
 * textbox-dock.cpp — Qt-basiertes Hauptbedienpanel für Textbox in OBS Studio (v3).
 *
 * Zweck:
 *   - Implementiert die Benutzeroberfläche TextboxDock für das OBS Studio QDockWidget.
 *   - Verwaltet die Karten-Eingabezeilen, Schnell-Profile, Farben und Deckkraft.
 *   - Steuert Import-Workflows (Google Forms API, CSV/XLSX/ZIP-Upload, AI/LLM-Analyse).
 *   - Synchronisiert Karteninhalte und Aktionen mit OBS-Szenen via textbox_scene.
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

// Die ausgelagerten Dock-Widgets und Metriken liegen in tb::ui.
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

	/* Live-Folge des OBS-Designs: Palette-Wechsel der Anwendung abfangen. */
	if (qApp)
		qApp->installEventFilter(this);

	/* Icon-Glyphen aus der DLL nach <config>/textbox-studio/icons/ schreiben. */
	if (!state_path_.empty()) {
		const std::filesystem::path icons_dir = std::filesystem::u8path(state_path_).parent_path() / "icons";
		std::string icon_err;
		if (textbox_icons::write_icons(icons_dir, false, &icon_err)) {
			const auto u8 = icons_dir.u8string();
			icon_dir_ = QString::fromUtf8(u8.data(), static_cast<int>(u8.size()));
		} else {
			blog(LOG_WARNING, "[textbox] Icons konnten nicht geschrieben werden: %s", icon_err.c_str());
		}
	}

	/* Keine eigene QSS-Malerei — das OBS-Theme malt QFrame#OBSDock,
	 * QPushButton, QComboBox, QLineEdit, QListWidget, QGroupBox nativ. */

	build_header_band(root_layout);
	build_card_list(content);
	const ToolbarButtons tools = build_toolbar_band(root_layout, content);
	wire_undo(tools.undo);

	connect(tools.add, &QPushButton::clicked, this, &TextboxDock::on_add_card);
	connect(tools.import, &QPushButton::clicked, this, &TextboxDock::on_open_import_dialog);
	connect(tools.settings, &QPushButton::clicked, this, &TextboxDock::on_open_settings_dialog);

	wire_header_signals();
	load_state_with_recovery();
	// Vor dem ersten Aufbau laden, sonst springen die Abschnitte nach dem Start auf.
	tb::logic::collapse_states_from_json(QString::fromStdString(tb_load_ui_string(state_path_, "cardCollapse")),
					     m_rows_collapsed, m_css_collapsed, m_style_collapsed);

	rebuild_rows();

	tb_event_log(tb_event_log_dir_from_state_path(state_path_), "Dock geöffnet/registriert");

	// Der Start-Reload (Karten-HTML aus Zustand + Vorlagen neu erzeugen,
	// Browser-Dokumente neu laden) läuft in ensure_card_sources() bei
	// OBS_FRONTEND_EVENT_FINISHED_LOADING — hier im Konstruktor existiert die
	// Szenensammlung noch nicht (jeder Reload fand 0 Browser-Quellen).

	register_frontend_callbacks();

	setMinimumSize(tb_metrics::kDockMinW, tb_metrics::kDockMinH);

	// Content in den Scroll-Viewport einhängen (nachdem er vollständig aufgebaut ist).
	dock_scroll_->setWidget(content);
}

QVBoxLayout *TextboxDock::build_scroll_viewport()
{
	// Eigener Dock-Scroll-Viewport — OBS liefert keine ScrollArea;
	// ohne diese scrollt das Wheel nur die Mini-Listbar (0..12px) und springt.
	// CappedScrollArea: ohne Kappe würde das in rebuild_rows gesetzte
	// Content-Minimum via QScrollArea::minimumSizeHint ins Dock propagieren
	// und das Dock auf volle Content-Höhe aufblähen.
	dock_scroll_ = new CappedScrollArea(this);
	dock_scroll_->setFrameShape(QFrame::NoFrame);
	dock_scroll_->setWidgetResizable(true);
	dock_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	// Sichtbare Scrollbar — nur die Boxen scrollen, Leisten fest.
	dock_scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	dock_scroll_->verticalScrollBar()->setMaximumWidth(12);
	dock_scroll_->setAccessibleName(QStringLiteral("Dock-Scrollbereich"));

	auto *root_layout = new QVBoxLayout(this);
	root_layout->setContentsMargins(0, 0, 0, 0);
	// Root-spacing 0 — der Suchleisten->Karten-Abstand kommt allein aus
	// List-Padding + Item-Wrapper (Ebene 0, kSpaceDock).
	root_layout->setSpacing(0);
	// Kartenflaeche zwischen Header- und Toolbar-Band (Fuellung + Seitenrahmen
	// malt CardFramePanel in der Card-Flucht). Innenrand 1 bleibt, damit die
	// Karten-Position (Item-Kante Pane-x 12) unveraendert gilt.
	auto *panel = new CardFramePanel(this); // Kartenflaeche in der Card-Flucht
	panel_ = panel;
	panel->setObjectName(QStringLiteral("tbPanel"));
	panel->setAttribute(Qt::WA_StyledBackground, true);
	auto *panel_layout = new QVBoxLayout(panel);
	// Figma Group 1 (SVG): Panel = Kartenflaeche zwischen Header- und Toolbar-Band,
	// nur Seitenrahmen (oben/unten liefern die Baender ihren Rahmen).
	// Kein Innenrand — die Liste beginnt an der Dock-Innenkante, der
	// Abstand Dock-Kante -> Karte kommt allein aus kListPadX + Item-Spacing (Ebene 0).
	panel_layout->setContentsMargins(0, 0, 0, 0);
	panel_layout->setSpacing(0);
	dock_scroll_->viewport()->setAutoFillBackground(false);
	panel_layout->addWidget(dock_scroll_);
	root_layout->addWidget(panel, 1);
	return root_layout;
}

void TextboxDock::build_header_band(QVBoxLayout *root_layout)
{
	// Container für die Toolbar-Zeile + Statuszeile (unterbindet Theme-Einzel-Border
	// für direkte Kind-QWidgets des Dock-Widgets — stattdessen kriegt nur tbTopRow
	// den OBS-Dock-Border ab).
	auto *tbTopRow = new QWidget(this); // feste obere Leiste (außerhalb des Scroll-Views)
	tbTopRow->setObjectName(QStringLiteral("tbTopRow"));
	tb_top_row_ = tbTopRow;
	tbTopRow->setAttribute(Qt::WA_StyledBackground, true);

	auto *tb_layout = new QVBoxLayout(tbTopRow);
	// Figma Group 1 (SVG): Header-Band y21..62 (h41), Combos y27 (h29), Rand 6.
	tb_layout->setContentsMargins(tb_metrics::kStripPadX, tb_metrics::kStripPadY, tb_metrics::kStripPadX,
				      tb_metrics::kStripPadY);
	tb_layout->setSpacing(tb_metrics::kGap);

	auto *top_row = new QHBoxLayout();
	top_row->setContentsMargins(0, 0, 0, 0); // Rand kommt aus tb_layout
	top_row->setSpacing(tb_metrics::kGap);

	// Top-Zeile auf einheitliche Button-Höhe wie die ID-Zeile.
	const int tb_btn_sz = tb_bar_h(this); // Figma Group 1 (SVG): 29

	build_profile_combo(tbTopRow, tb_btn_sz);

	build_card_search(tbTopRow, tb_btn_sz);

	// Figma: Header-Container OHNE eigenen Rahmen; darin ZWEI getrennte
	// gerahmte inset-Bars (tbInsetBar): links Profil-Combo (~148, mit flachem
	// Papierkorb rechts innen), rechts Such-Combo (~234), Gap 8. Die Combos
	// selbst sind randlos (tbInBar) — die Bar ist der Rahmen.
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
	// Figma: Band an Card-Flucht (12..402) -> Profil ~148, Gap 7, Suche ~223.
	header_layout->addWidget(make_header_inset_bar(profil_select_), tb_metrics::kHeaderProfStretch);
	header_layout->addWidget(make_header_inset_bar(card_search_), tb_metrics::kHeaderSearchStretch);
	top_row->addWidget(header_bar_, 1);
	{
		const int sz = tb_inbar_h(tb_bar_h(this)); // so hoch wie die Combo in der Bar
		// Overlay: Papierkorb liegt rechtsbuendig IN der Profil-Combo-Flaeche
		// (vor dem Dropdown-Pfeil); Position per Resize-Event der Combo.
		profil_del_btn_ = new IconSquareButton(sz, profil_select_);
	}
	profil_del_btn_->setAttribute(Qt::WA_StyledBackground, true);
	profil_del_btn_->setObjectName(QStringLiteral("tbProfilDelBtn"));
	profil_del_btn_->setIcon(palette_icon("trash.svg"));
	profil_del_btn_->setIconSize(QSize(18, 18));
	profil_del_btn_->setToolTip(QStringLiteral("Gewähltes Schnell-Profil löschen"));
	profil_del_btn_->setAccessibleName(QStringLiteral("Gewähltes Schnell-Profil löschen"));
	profil_del_btn_->setEnabled(false);
	profil_del_btn_->setProperty("class", "iconbtn");
	profil_del_btn_->setProperty("tbDanger", true);
	profil_del_btn_->setProperty("tbChip", true);
	profil_del_btn_->setProperty("tbFlat", true); // Figma Group 1 (SVG): Glyphe IN der Combo, ohne Chip-Rahmen
	profil_del_btn_->raise();
	profil_select_->installEventFilter(this);

	tb_layout->addLayout(top_row);

	build_dock_status(tbTopRow, tb_layout);

	// Obere Leiste fest über dem Scroll-View (nicht mitscrollend).
	// Band ueber die volle Dock-Breite (SVG x1..404) — Anker-Layout ohne
	// Seitenrand, das Band fuellt das contentsRect des Docks.
	auto *top_anchor = new QHBoxLayout();
	top_anchor->setContentsMargins(0, 0, 0, 0);
	top_anchor->setSpacing(0);
	top_anchor->addWidget(tbTopRow);
	root_layout->insertLayout(0, top_anchor);
}

void TextboxDock::build_profile_combo(QWidget *tbTopRow, int tb_btn_sz)
{
	profil_select_ = new BarAlignedCombo(tbTopRow);        // Popup buendig an der Bar
	profil_select_->setFixedHeight(tb_inbar_h(tb_btn_sz)); // Bar 29 = Feld 27 + Rahmen
	profil_select_->setAttribute(Qt::WA_StyledBackground, true);
	profil_select_->setEditable(true);
	profil_select_->setInsertPolicy(QComboBox::NoInsert);
	profil_select_->setMinimumWidth(fontMetrics().averageCharWidth() * 11);
	profil_select_->setSizeAdjustPolicy(
		QComboBox::AdjustToMinimumContentsLengthWithIcon); // Combo darf die Top-Row nicht ueber den Viewport druecken
	profil_select_->setSizePolicy(QSizePolicy::Expanding,
				      QSizePolicy::Fixed); // füllt die Top-Row bis zum Karten-Rand
	profil_select_->setAccessibleName(QStringLiteral("Schnellprofil-Wahl"));
	profil_select_->setToolTip(
		QStringLiteral("Schnellprofile-Liste (gespeicherte Karten-Sets, nicht Kartenfarben)"));
	// Combo-Text vollständig. Popup-Zeilen und -Abstaende bleiben beim OBS-Theme
	// (wie native Drop-downs); das Karten-Suche-Popup misst sie hier ab.
	profil_select_->setStyleSheet(QStringLiteral("QComboBox { padding: 2px 8px; }"));
	if (QCompleter *c = profil_select_->completer()) {
		c->setCaseSensitivity(Qt::CaseInsensitive);
		c->setFilterMode(Qt::MatchContains);
		tb_style_completer_popup(c, profil_select_);
	}
	if (profil_select_->lineEdit()) {
		profil_select_->lineEdit()->setPlaceholderText(QStringLiteral("Schnellprofil suchen…"));
		profil_select_->lineEdit()->setAccessibleName(QStringLiteral("Schnellprofil-Wahl"));
		profil_select_->lineEdit()->setToolTip(
			QStringLiteral("Schnellprofile-Liste (gespeicherte Karten-Sets, nicht Kartenfarben)"));
	}
}

void TextboxDock::build_card_search(QWidget *tbTopRow, int tb_btn_sz)
{
	// SearchCombo + SearchPopup für Karten-Suche
	card_search_ = new SearchCombo(tbTopRow);
	card_search_->setFixedHeight(tb_inbar_h(tb_btn_sz)); // Bar 29 = Feld 27 + Rahmen
	card_search_->setAttribute(Qt::WA_StyledBackground, true);
	card_search_->setEditable(true);
	card_search_->setInsertPolicy(QComboBox::NoInsert);
	card_search_->setMinimumWidth(fontMetrics().averageCharWidth() * 10);
	card_search_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // wie profil_select_
	card_search_->setSizePolicy(QSizePolicy::Expanding,
				    QSizePolicy::Fixed); // füllt die Top-Row bis zum Karten-Rand
	card_search_->setAccessibleName(QStringLiteral("Karten-Suche"));
	// Combo-Text vollständig: Padding anpassen gegen Text-Cut unten.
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
		card_search_->lineEdit()->setPlaceholderText(QStringLiteral("Karte suchen…"));
		card_search_->lineEdit()->setAccessibleName(QStringLiteral("Karten-Suche"));
	}
	{
		auto *order_view = new SearchReorderView();
		order_view->setUniformItemSizes(true);
		order_view->setSelectionBehavior(QAbstractItemView::SelectRows);
		order_view->setAccessibleName(
			QStringLiteral("Kartenreihenfolge — Listeneinträge ziehen zum Verschieben"));
		// Zeilen wie im nativen Drop-down der Profil-Combo (vom OBS-Theme gestylt):
		// gleiche Hoehe und Einzuege in jeder Dichte.
		order_view->native_row_cb = [this]() {
			return tb_native_row_metrics(profil_select_);
		};
		// View MUSS dem Combo gesetzt werden, BEVOR er in SearchPopup reparentet wird,
		// damit das Combo-Model-Wiring intakt bleibt.
		card_search_->setView(order_view);
		// SearchPopup erstellen und View hineinsetzen
		search_popup_ = new SearchPopup(tbTopRow);
		search_popup_->setView(order_view);
		card_search_->setSearchPopup(search_popup_);
		// View muss Popup schließen können (für hidePopup)
		order_view->hide_popup_cb = [this]() {
			card_search_->hidePopup();
		};
		// Topmost-Tool-Fenster: wechselt der User in ein anderes Programm, darf
		// das Popup nicht ueber dessen Fenstern stehen bleiben. Kurz verzoegert
		// und erneut geprueft, damit ein Fensterwechsel innerhalb von OBS
		// (z. B. Klick ins Popup selbst) es nicht schliesst.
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
	// Statuszeile innerhalb des tbTopRow-Containers (unter der Toolbar).
	dock_status_lbl_ = new QLabel(tbTopRow);
	dock_status_lbl_->setAttribute(Qt::WA_StyledBackground, true);
	dock_status_lbl_->setObjectName(QStringLiteral("tbDockStatus"));
	dock_status_lbl_->setContentsMargins(4, 0, 4, 0);
	dock_status_lbl_->setWordWrap(true);
	dock_status_lbl_->setMinimumHeight(dock_status_lbl_->fontMetrics().lineSpacing() + 4);
	dock_status_lbl_->setVisible(false);
	{
		const int sz = tb_bar_h(this); // wie refreshTheme (sonst erst 30, dann 29)
		dock_status_close_ = new IconSquareButton(sz, tbTopRow);
	}
	dock_status_close_->setAttribute(Qt::WA_StyledBackground, true);
	dock_status_close_->setObjectName(QStringLiteral("tbDockStatusClose"));
	dock_status_close_->setIcon(palette_icon("close.svg"));
	dock_status_close_->setIconSize(QSize(12, 12));
	dock_status_close_->setToolTip(QStringLiteral("Meldung schließen"));
	dock_status_close_->setAccessibleName(QStringLiteral("Meldung schließen"));
	dock_status_close_->setProperty("tbFlat", true); // Figma: randlose Glyphe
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
	status_row->setContentsMargins(0, 0, 0, 0); // Rand kommt aus tb_layout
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
		tb_metrics::kListItemSpacing); // QListView::setItemWrapper randet jedes Karten-Widget mit +spacing (Qt ItemWidgetWrapper) — sichtbare Kartenlücke = 2*spacing
	tbCardList_->setContentsMargins(0, 0, 0, 0);
	// Style-Default-Viewport-Margins (4,2) weg: sonst extra Luft über der ID-Zeile.
	tbCardList_->set_viewport_margins(0, 0, 0, 0);
	// Theme-QSS gibt QListView padding 6 links / 2 rechts -> Karten
	// asymmetrisch. Eigene Scoped-QSS erzwingt ein symmetrisches Padding.
	// Figma Group 1: Karte x=6 / y=69 im Panel (x=1 / y=63) — oben Padding + Wrapper-Rand = kCardPad.
	// Ebene 0 — Dock-Innenkante/Band -> Karte = Padding + Item-Spacing = kSpaceDock.
	tbCardList_->setStyleSheet(
		QStringLiteral(
			"#OBSDock QListView#tbCardList { padding-left: %1px; padding-right: %1px; padding-top: %2px;"
			" padding-bottom: %3px; }")
			.arg(tb_metrics::kListPadX)
			.arg(tb_metrics::kListPadTop)
			.arg(tb_metrics::kListPadBottom)); // sonst Theme-padding-bottom 2 statt kListPadBottom
	tbCardList_->setObjectName(QStringLiteral("tbCardList"));
	// Keine eigene Mini-Scrollbar: scrollen läuft über die Dock-ScrollArea.
	tbCardList_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

	auto reorder_cards = [this](const std::string &id, int target_row) {
		// Karte mit id von ihrem aktuellen Index nach target_row verschieben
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
		// Zielreihe ist eine Zeile im sichtbaren Modell: das Item soll am
		// Drop-Ziel landen -> direkt an target_row einfügen (kein Dekrement).
		state_.cards.insert(state_.cards.begin() + target_row, std::move(card));
		// Live-Feedback während des Drags: Popup-Zeilen inplace umbauen
		// (setItemText statt clear()+rebuild — sonst ~Sekunden pro Hover,
		// weil jedes Reorder die ganze Liste + das Popup neu baut).
		if (card_search_) {
			// Suchtext sichern vor Modell-Manipulation — der
			// Drag-Index des Users darf den Query nicht überschreiben.
			const QString saved_search = card_search_->lineEdit() ? card_search_->lineEdit()->text()
									      : QString();
			auto *view = static_cast<SearchReorderView *>(card_search_->view());
			// setRowHidden-Flags haften an Zeilenpositionen, die Karten wandern
			// gerade. Die Sichtbarkeit zieht je Karte mit, statt den Filter aus dem
			// Feld neu zu berechnen: nach einer Auswahl steht dort der Kartenname,
			// nicht der Suchtext, und der Drag wuerde die Liste darauf filtern.
			QSet<QString> hidden_ids;
			for (int i = 0; view && i < card_search_->count(); ++i)
				if (view->isRowHidden(i))
					hidden_ids.insert(card_search_->itemData(i).toString());
			const QSignalBlocker blocker(card_search_);
			// Eine Auswahl (Enter mit exaktem Treffer, Klick) laesst currentIndex
			// stehen; QComboBox spiegelt dann jedes setItemText dieser Zeile ins
			// Suchfeld — es stuende der Name der nachgerueckten Nachbarkarte darin.
			card_search_->setCurrentIndex(-1);
			for (int i = 0; i < static_cast<int>(state_.cards.size()); ++i) {
				if (i < card_search_->count()) {
					const QString id_q = QString::fromUtf8(state_.cards[i].id.c_str());
					card_search_->setItemText(
						i, card_search_label(
							   id_q, QString::fromUtf8(
									 card_search_title(state_.cards[i]).c_str())));
					// UserRole muss mitziehen, sonst greift der Drag beim
					// zweiten Move die alte ID der Zeile (Kaskaden-Reorder).
					card_search_->setItemData(i, id_q, Qt::UserRole);
					if (view)
						view->setRowHidden(i, hidden_ids.contains(id_q));
				}
			}
			if (card_search_->lineEdit() && card_search_->lineEdit()->text() != saved_search)
				card_search_->lineEdit()->setText(saved_search);
		}
	};
	// reorder_cb der SearchReorderView setzen
	if (auto *ov = static_cast<SearchReorderView *>(card_search_->view())) {
		ov->reorder_cb = reorder_cards;
		// Release nach Drag: jetzt erst speichern + Kartenliste neu bauen.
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
			// Kein Neu-Filtern aus dem Feldtext: reorder_cards hat die Sichtbarkeit
			// je Karte mitgenommen, der Feldtext kann ein ausgewaehlter Kartenname sein.
		};
		// select_cb: Klick auf eine Zeile (nicht Handle) → Auswahl
		// Die gleiche Logik wie der activated-Lambda unten, nur direkt.
		ov->select_cb = [this](int row) {
			// Kopie der activated-Logik von ~1357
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
	// Figma Group 1 (SVG): Toolbar-Band h41, Chips h29; Band an Card-Flucht, „+" x18, Zahnrad endet x396.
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

	auto *tool_add = make_tool_btn(QStringLiteral("tbToolAdd"), "plus.svg", QStringLiteral("Neue Karte"));
	// Kompakter Button für einstufiges Rückgängig (Undo)
	auto *tool_undo = new QPushButton(QStringLiteral("↶ Rückgängig"), content);
	tool_undo->setObjectName(QStringLiteral("tbToolUndo"));
	// Gleiche Höhe wie alle Inputs/Buttons. Guard: die QSS-min/max-height
	// (Chip-Regel) setzte live max 22 < min 29 — QLayout zentrierte den Chip dann
	// 3 px tiefer als „+"/Import/Zahnrad (beruehrte die Band-Unterkante).
	new FixedHeightGuard(tool_undo, tb_bar_h(this));
	tool_undo->setMinimumWidth(tb_metrics::kUndoW); // Figma Group 1 (SVG): 90 breit
	tool_undo->setToolTip(QStringLiteral("Letzte destruktive Aktion rückgängig machen (Strg+Z)"));
	tool_undo->setEnabled(state_.undo_available());
	undo_btn_ = tool_undo;

	auto *tool_import = make_tool_btn(QStringLiteral("tbToolImport"), "download.svg",
					  QStringLiteral("AI-Import / Datei-Import (CSV, XLSX, ZIP, Google)"));
	/* Zahnrad öffnet direkt das Einstellungen-Fenster (kein QMenu);
	 * Schnell-Profile, Vorlagen und Backup/Restore liegen dort als Tabs. */
	auto *tool_settings =
		make_tool_btn(QStringLiteral("tbToolSettings"), "cogs.svg",
			      QStringLiteral("Einstellungen (Vorlagen, Farbprofile, Schnell-Profile, Backup)"));

	// Figma (Pixel-Messung): ALLE Footer-Elemente sind gerahmte inset-
	// Chips (Radius 6) direkt auf dem Panel-Grund — keine gemeinsame Footer-Bar.
	tool_add->setProperty("tbChip", true);
	tool_undo->setProperty("tbChip", true);
	tool_import->setProperty("tbChip", true);
	tool_settings->setProperty("tbChip", true);
	bottom_toolbar->addWidget(tool_add);
	bottom_toolbar->addWidget(tool_undo);
	bottom_toolbar->addStretch(1); // Import/Settings rechtsbuendig, Add/Undo links -> Rand symmetrisch
	bottom_toolbar->addWidget(tool_import);
	bottom_toolbar->addSpacing(tb_metrics::kBottomRightGap - tb_metrics::kGap); // Figma: Import->Zahnrad Gap 9
	bottom_toolbar->addWidget(tool_settings);
	// Untere Leiste fest unter dem Scroll-View (nicht mitscrollend).
	auto *bottom_bar = new QWidget(this);
	bottom_bar->setObjectName(QStringLiteral("tbBottomBar"));
	bottom_bar->setAttribute(Qt::WA_StyledBackground, true);
	bottom_bar->setLayout(bottom_toolbar);
	// Figma Group 1 (SVG): Toolbar-Band mit eigenem Rahmen unter dem Panel.
	// Wie das Header-Band ueber die volle Dock-Breite (SVG x1..404.5).
	auto *bottom_anchor = new QHBoxLayout();
	bottom_anchor->setContentsMargins(0, 0, 0, 0);
	bottom_anchor->setSpacing(0);
	bottom_anchor->addWidget(bottom_bar);
	root_layout->addLayout(bottom_anchor);
	return {tool_add, tool_undo, tool_import, tool_settings};
}

void TextboxDock::wire_undo(QPushButton *tool_undo)
{
	// Gemeinsamer Handler für den Undo-Button und das Tastenkürzel Strg+Z
	auto perform_undo = [this, tool_undo]() {
		if (!state_.undo_available())
			return;
		// Seit der Aktion unabhängig weiterbearbeitet (Debounce evtl. noch offen):
		// Undo verfällt, statt diese Bearbeitung mit zurückzudrehen.
		if (state_.undo_invalidate_if_stale()) {
			tool_undo->setEnabled(false);
			set_dock_status(
				QStringLiteral("Rückgängig nicht mehr möglich: seitdem wurde weiter bearbeitet"), true);
			return;
		}
		std::vector<std::string> prev_ids;
		prev_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			prev_ids.push_back(c.id);

		// Stellt Karten, Einstellungen und Profile her (next_id läuft nie zurück).
		if (!state_.undo_apply())
			return;
		// Undo stellt Karten-Daten wieder her — die Karten-HTMLs wurden
		// beim Leeren gelöscht bzw. weggepruned. Alle wiederhergestellten Karten
		// als dirty markieren, damit save_state() die HTMLs neu schreibt.
		for (const auto &c : state_.cards)
			mark_card_dirty_and_schedule(c.id);
		save_state();
		rebuild_rows_keep_scroll(); // kein Sprung ans Listenende nach Undo
		sync_all_cards_live(prev_ids);
		// Undo kann Karten wieder entfernen — deren Karten-HTML wäre
		// sonst ein Orphan in cards/. Nach dem Sync dieselben Orphan-Reste
		// wegwerfen wie beim Startup-Prune.
		std::vector<std::string> live_ids;
		live_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			live_ids.push_back(c.id);
		textbox_html::prune_orphan_card_html(live_ids);
		tool_undo->setEnabled(false);
		set_dock_status(QStringLiteral("Vorheriger Zustand wiederhergestellt"), false);
	};

	auto *undo_shortcut = new QShortcut(QKeySequence::Undo, this);
	/* Nur wenn der Fokus im Dock liegt: der Default (WindowShortcut) kollidierte
	 * mit OBS' eigenem Strg+Z (Bearbeiten > Rueckgaengig) im Hauptfenster —
	 * mehrdeutiger Shortcut, keiner der beiden feuerte. */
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
			if (query.isEmpty() || query == QStringLiteral("(keines)"))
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
			const QString msg = QStringLiteral("Schnell-Profil gelöscht: %1").arg(prof_name);
			set_dock_status(msg, false);
		}
	});

	connect(card_search_, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
		if (idx < 0)
			return;
		// Die editierbare Combo meldet "activated" auch, wenn das Suchfeld den
		// Fokus verliert und der Text einem Eintrag entspricht. Kommt das vom
		// Mausdruck auf ein anderes Widget, wuerde flash_row das Dock zwischen
		// Press und Release scrollen — der Release laege neben dem Ziel und der
		// Klick (z. B. auf einen Section-Kopf) waere verloren. Dann kein Sprung.
		if (QGuiApplication::mouseButtons() != Qt::NoButton && !card_search_->underMouse())
			return;
		const QString id_q = card_search_->itemData(idx).toString();
		if (!id_q.isEmpty())
			flash_row(id_q.toUtf8().toStdString());
	});
	if (card_search_->lineEdit()) {
		connect(card_search_->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
			// Enter waehlt und schliesst wie Esc: beim Tippen bleibt der Fokus im
			// Feld, SearchPopup::keyPressEvent sieht die Taste also nie.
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
				// Ohne Treffer sichtbares Feedback — sonst bliebe die
				// alte Statusmeldung stehen.
				set_dock_status(QStringLiteral("Keine Karte gefunden für „%1“").arg(query), true);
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
	// Nur fürs Log vereinheitlicht (wie der Prompt-Pfad): obs_module_config_path
	// mischt "\" und "/". state_path_ selbst bleibt unverändert.
	const std::string shown_path = std::filesystem::u8path(state_path_).make_preferred().u8string();
	blog(LOG_INFO, "[textbox] Zustand geladen (%zu Karten, Datei: %s)", state_.cards.size(), shown_path.c_str());

	// Beschädigte Datei (Ladefehler) oder 0 Karten aus einer nicht-leeren Datei
	// ohne gültige "cards"-Liste: Datei unverändert als .corrupt-<Zeit> sichern
	// (der folgende Speichervorgang würde sie sonst überschreiben) und die
	// rotierte Vorversion (.bak) laden, falls sie Karten enthält. Bei 0 Karten
	// läuft KEIN Orphan-Prune — mit leerer ID-Liste hätte er sämtliche
	// Karten-HTMLs gelöscht.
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
			blog(LOG_WARNING, "[textbox] Beschädigten Zustand sichern fehlgeschlagen (%s): %s", dst.c_str(),
			     ec.message().c_str());
		} else {
			corrupt_copy = QString::fromUtf8(std::filesystem::u8path(dst).filename().u8string().c_str());
			blog(LOG_WARNING, "[textbox] Zustand nicht lesbar (%s) — Datei gesichert als %s",
			     err.empty() ? "keine Kartenliste" : err.c_str(), dst.c_str());
		}
	}

	bool recovered_from_bak = false;
	if (load_suspect && !state_path_.empty()) {
		TextboxState bak;
		const std::string bak_err = bak.load(state_path_ + ".bak");
		if (bak_err.empty() && !bak.cards.empty()) {
			state_ = std::move(bak);
			recovered_from_bak = true;
			blog(LOG_WARNING, "[textbox] Vorversion aus %s.bak geladen (%zu Karten)", state_path_.c_str(),
			     state_.cards.size());
		}
	}

	if (!skip_prune) {
		// Reste gelöschter Karten aufräumen, damit cards/ nicht mit Orphan-HTML vollläuft.
		std::vector<std::string> live_ids;
		live_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			live_ids.push_back(c.id);
		const std::size_t pruned = textbox_html::prune_orphan_card_html(live_ids);
		if (pruned > 0)
			blog(LOG_INFO, "[textbox] %zu Orphan-Karten-HTML gelöscht", pruned);
	} else {
		blog(LOG_WARNING, "[textbox] Orphan-Prune übersprungen (Zustand nicht zuverlässig geladen)");
	}

	const QString corrupt_note = corrupt_copy.isEmpty() ? QStringLiteral("Sicherung fehlgeschlagen")
							    : QStringLiteral("gesichert als %1").arg(corrupt_copy);
	if (recovered_from_bak) {
		// Hauptdatei sofort wieder gültig machen (die beschädigte liegt als
		// .corrupt-<Zeit> daneben; .bak wird dabei nicht rotiert, da die
		// Vorgängerdatei kein gültiges JSON ist).
		save_state();
		startup_warning_ = QStringLiteral("Warnung: textbox-state.json war beschädigt (%1) — Vorversion aus "
						  "textbox-state.json.bak geladen")
					   .arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (!err.empty()) {
		for (int i = 0; i < kDefaultCardCount; ++i) {
			state_.cards.push_back(make_default_card(static_cast<std::size_t>(i)));
		}
		state_.next_id = kDefaultCardCount + 1;
		startup_warning_ = QStringLiteral("Warnung: textbox-state.json war beschädigt (%1)").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (load_suspect) {
		startup_warning_ =
			QStringLiteral("Warnung: textbox-state.json enthielt keine Karten (%1)").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (!file_exists) {
		for (int i = 0; i < kDefaultCardCount; ++i) {
			state_.add_card();
		}
		save_state();
	}

	// Früher im Import-Dialog gespeicherter Prompt -> Prompt-Datei (die Einstellung lebt jetzt dort).
	if (err.empty() && !load_suspect && !state_path_.empty()) {
		std::string written;
		const std::string cfg_dir = std::filesystem::u8path(state_path_).parent_path().u8string();
		if (migrate_legacy_ai_prompt(state_.settings, cfg_dir, written)) {
			blog(LOG_INFO, "[textbox] Bisherigen AI-Prompt nach %s übernommen", written.c_str());
			save_state();
		}
	}
}

void TextboxDock::refreshTheme()
{
	/* Kein plugin-eigenes Theme: das Design kommt ausschliesslich aus den
	 * OBS-Einstellungen. Controls in tbCardList erreicht das OBS-QSS nicht
	 * vollstaendig, daher ein scoped Stylesheet, dessen Farben komplett aus
	 * der aktuellen OBS-Palette abgeleitet werden (bei jedem Wechsel neu). */
	const QPalette pal = tb_palette::current();
	setStyleSheet(tb_palette::dock_qss(tb_bar_h(this), pal));
	/* Header-/Toolbar-Band: band_bg als EIGENES Widget-QSS — schlaegt die geerbte
	 * OBS-Widget-Fuellung (sonst live #464B59 statt SVG-Band #323540). */
	{
		const QString band = tb_palette::band_qss(pal);
		if (auto *row = findChild<QWidget *>(QStringLiteral("tbTopRow")))
			row->setStyleSheet(band);
		if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar")))
			bar->setStyleSheet(band);
	}
	/* Karten-Suche-Sortier-Popup (Qt::Tool-Fenster) erbt das Dock-QSS live nicht —
	 * Dock-Rollen (card_bg/chip_border/item_fg) als eigenes Widget-QSS. */
	if (search_popup_)
		search_popup_->setStyleSheet(tb_palette::search_popup_qss(pal));
	/* Zeilen-Items neu bauen, damit die Button-Icons neu getönt werden */
	rebuild_rows();
	/* Parentlose Completer-Popups (Header-Combos, Karten-Felder) erben das neue
	 * Dock-QSS nicht — Popup-Rollen aus der aktuellen Palette neu setzen. */
	for (QCompleter *c : findChildren<QCompleter *>())
		tb_style_completer_popup(c, profil_select_);
	/* OBS setzt die App-Schrift erst nach Dock-Konstruktion —
	 * feste Größen hier mit dem Theme-Font neu anwenden, damit Buttons,
	 * Combos und Felder exakt gleich groß bleiben (tb_icon_sz ist die einzige Quelle). */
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
			profil_select_->setFixedHeight(tb_inbar_h(sz)); // Bar 29 = Feld 27 + Rahmen
		if (card_search_)
			card_search_->setFixedHeight(tb_inbar_h(sz));
	}
	if (dock_status_close_)
		dock_status_close_->setFixedSize(sz, sz);
	if (profil_del_btn_)
		profil_del_btn_->setFixedSize(tb_inbar_h(sz), tb_inbar_h(sz));
	/* Alle Icon-Buttons/Karten auf die PTZ-Formel-Groesse am
	 * aktuell gebpolishten Font bringen (showEvent-Pfad, Idempotenz uber m_icon_sz_applied). */
	refresh_icon_sizes();
	/* Palette-Wechsel zur Laufzeit: statische Icons (ausserhalb der Karten-Rows)
	 * neu setzen (Icons faerben sich beim Zeichnen in der Palette-Farbe). */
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
	/* Dialoge (Parent = OBS-Main-Window) erben die Palette nativ — nur neu zeichnen. */
	for (QWidget *w : QApplication::topLevelWidgets()) {
		if (!w || !w->isVisible() || !w->property("tbPluginDialog").toBool())
			continue;
		w->update();
		for (QWidget *c : w->findChildren<QWidget *>())
			c->update();
	}
	update();
	/* Design-Name aus der OBS-User-Config (Erscheinungsbild), sonst hell/dark
	 * aus der Lichtheit der Palette-Window-Farbe. */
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
	/* OBS-Theme-Event und ApplicationPaletteChange kommen beim Wechsel
	 * zusammen — zu EINEM Refresh im naechsten Event-Loop buendeln. */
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
	/* OBS setzt beim Design-Wechsel (Einstellungen -> Erscheinungsbild) die
	 * QApplication-Palette live; darauf ohne Neustart neu einfaerben. */
	if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange)
		schedule_palette_refresh();
	// Dock-Fenster (OBS-Hauptfenster oder schwebendes Dock) bewegt: Popup zu.
	if (event->type() == QEvent::Move && search_popup_ && search_popup_->isVisible() && watched == window())
		hide_search_popup("window moved");
	// Karten-Widget hat sein Layout neu angefordert (Polish, Schrift, Zeilen):
	// Item-Hoehe nachziehen.
	if (event->type() == QEvent::LayoutRequest && tbCardList_ && watched->isWidgetType() &&
	    static_cast<QWidget *>(watched)->parentWidget() == tbCardList_->viewport())
		schedule_item_resync(static_cast<QWidget *>(watched));
	// OBS legt die Quellen-Knoepfe/PTZ erst nach dem Dock fertig aus; ihre
	// Groesse bestimmt tb_icon_sz (App-weiter Filter, daher hier sichtbar).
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
	// Zuerst: ab hier postet kein Worker mehr an dieses Objekt.
	gui_target_->detach();
	if (qApp)
		qApp->removeEventFilter(this);
	// Normalfall: bei OBS_FRONTEND_EVENT_EXIT schon abgemeldet (No-Op).
	remove_frontend_callback();
	// Offene Debounce-Änderungen speichern, BEVOR cancel_ gesetzt wird
	// (save_state() bricht bei gesetztem cancel_ ab).
	flush_pending_save();
	// Kooperatives Abbruch-Flag vor sämtlichen weiteren Aufräumarbeiten setzen.
	if (cancel_)
		cancel_->store(true);
	if (import_job_cancel_)
		import_job_cancel_->store(true);
	// Ab hier plant nichts mehr ein Speichern ein (mark_card_dirty_and_schedule
	// prueft save_timer_), auch nicht aus Signalen beim Abbau der Kind-Widgets.
	if (save_timer_ && save_timer_->isActive())
		save_timer_->stop();
	save_timer_ = nullptr;
	dirty_cards_.clear();
	// Karten-Quellen bleiben bewusst erhalten (siehe plugin-main.cpp: Browser-
	// Quellen gehören zur Szenensammlung, Entfernen wäre Data-Loss).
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
	/* Mitgelieferte SVG-Glyphen werden beim Zeichnen in der Palette-Farbe
	 * (ButtonText, bzw. Disabled-ButtonText) eingefaerbt — folgt damit live
	 * dem in OBS gewaehlten Design. */
	return tb_palette::tinted_icon(icon_dir_ + QLatin1Char('/') + QLatin1String(name));
}

void TextboxDock::schedule_item_resync(QWidget *card_widget)
{
	// Mehrere LayoutRequests im selben Durchlauf zu einer Messung buendeln;
	// gemessen wird erst danach, wenn das Karten-Layout aktiviert ist.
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
			sh.setWidth(vw); // Breiten-Kappe wie refresh_item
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
	// Scrollbar kann nach Rebuild ein-/ausblenden -> Card-Flucht neu messen.
	schedule_layout_pass();
}

void TextboxDock::rebuild_rows_keep_scroll()
{
	// Undo/Loeschen bauen alle Karten neu. Lag der Fokus in einer Karte (oder auf
	// dem Undo-Button, der danach deaktiviert wird), schob Qt ihn zum naechsten
	// Widget der Fokuskette — den zuletzt gebauten Karten — und dock_scroll_
	// scrollte dorthin (Sprung ans Listenende). Fokus aufs Dock selbst (Strg+Z
	// bleibt aktiv) und die Scroll-Position ueber den Rebuild halten.
	if (QWidget *fw = QApplication::focusWidget(); fw && isAncestorOf(fw))
		setFocus(Qt::OtherFocusReason);
	QPointer<QScrollBar> vb = dock_scroll_ ? dock_scroll_->verticalScrollBar() : nullptr;
	const int keep = vb ? vb->value() : 0;
	rebuild_rows();
	if (!vb)
		return;
	vb->setValue(keep);
	// Die neue Content-Hoehe kommt erst mit dem naechsten Layout-Durchlauf an.
	QTimer::singleShot(0, this, [vb, keep] {
		if (vb)
			vb->setValue(keep);
	});
}

/* PTZ steuert seine quadratische Button-Groesse ueber den
 * gebpolishten Font des QDockWidget (Theme font-size, Density) und rechnet
 * sie im showEvent neu. Im Konstruktor ist der App-Font noch ungepolisht
 * (30px statt der PTZ-Groesse). Darum derselbe Mechanismus:
 * bei erstem Show (und Theme-Wechsel) Groesse neu rechnen, alle
 * IconSquareButtons/Combos/Edits/Textbuttons resize und Karten neu bauen. */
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
			// Guard folgt der neuen Groesse — ein blosses setFixedHeight wuerde der
			// Guard beim naechsten Polish wieder auf die alte Hoehe zuruecksetzen.
			static_cast<FixedHeightGuard *>(g)->set_height(b, sz);
		else
			b->setFixedHeight(sz);
	}
	// Felder IN einer gerahmten Header-Bar (tbInBar-Combos) 2 px
	// kleiner — die Bar selbst bleibt so 29 hoch (SVG y27..56).
	for (QComboBox *c : findChildren<QComboBox *>())
		c->setFixedHeight(c->property("tbInBar").toBool() ? tb_inbar_h(sz) : sz);
	for (QLineEdit *e : findChildren<QLineEdit *>()) {
		// Der Edit einer Header-Combo wird von der Combo selbst platziert;
		// eine feste Hoehe liesse ihn unten aus der 27er-Combo ragen.
		auto *owner = qobject_cast<QComboBox *>(e->parentWidget());
		if (owner && owner->property("tbInBar").toBool())
			continue;
		e->setFixedHeight(sz);
	}
	if (auto *del = dynamic_cast<IconSquareButton *>(profil_del_btn_))
		del->set_square_size(tb_inbar_h(sz)); // Overlay so hoch wie die Combo
	position_profil_del_btn();                    // Overlay-Papierkorb nach Groessenwechsel neu ausrichten
	rebuild_rows();                               // Karten enthalten die Buttons mit neuer Groesse
}

void TextboxDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// Ab-/Andocken oder Verschieben des OBS-Docks: Such-Popup schliessen (es ist
	// ein eigenes Fenster und wuerde sonst an der alten Position stehen bleiben).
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
	// Spaetere Groessen (Theme-Font, Quellen-Knoepfe) kommen ueber die Events in
	// eventFilter/changeEvent/event; hier nur der Durchlauf nach dem Show-Layout.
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
	// Theme-/Density-Wechsel aendert Font und Style des Docks -> Groessen neu.
	if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange)
		schedule_layout_pass();
}

bool TextboxDock::event(QEvent *event)
{
	// Neu-Polish (Stylesheet) oder Wechsel auf einen Bildschirm mit anderer
	// Skalierung: gleiche Nachmessung wie bei Font/Style.
	if (event->type() == QEvent::PolishRequest || event->type() == QEvent::ScreenChangeInternal)
		schedule_layout_pass();
	return QFrame::event(event);
}

void TextboxDock::apply_top_row_margins()
{
	// Card-Flucht fuer die Kartenflaeche des Panels und Position des Profil-
	// Papierkorbs nachziehen. Deferred aufgerufen, damit die finale Widget-
	// Groesse nach Resize-Propagation benutzt wird. Die Baender haben keinen
	// Seitenrand (volle Dock-Breite, Anker-Layouts mit 0-Margins).
	if (!tb_top_row_ || !tbCardList_)
		return;
	// Card-Flucht (gemessene Karten-Item-Kante, Pane-x 12..402 bei 428er Pane;
	// ohne Karte die tb_metrics-Fallbacks) — nur noch fuer die Kartenflaeche.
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
	// Kartenflaeche des Panels in der Card-Flucht (Pixelspalten, panel-lokal).
	if (panel_) {
		const int off = panel_->mapTo(this, QPoint(0, 0)).x();
		panel_->setProperty("tbFluchtL", anchor_l - off);
		panel_->setProperty("tbFluchtR", width() - anchor_r - 1 - off);
		panel_->update();
	}
	// Combo-Breiten aus den Stretch-Faktoren 149:235 im Header-Bar; der
	// Papierkorb liegt als Overlay in der Profil-Combo.
	position_profil_del_btn();
}

void TextboxDock::position_profil_del_btn()
{
	if (!profil_select_ || !profil_del_btn_)
		return;
	QLineEdit *le = profil_select_->lineEdit();
	const int bw = profil_del_btn_->width();
	const int bh = profil_del_btn_->height();
	// Rechtsbuendig an der Edit-Flaeche (= vor dem Dropdown-Pfeil), vertikal mittig.
	const int right = le ? le->geometry().right() + 1 : profil_select_->width() - 22;
	profil_del_btn_->move(qMax(0, right - bw), qMax(0, (profil_select_->height() - bh) / 2));
	profil_del_btn_->raise();
	if (le)
		le->setTextMargins(0, 0, bw, 0); // Text laeuft nicht unter den Papierkorb
}

void TextboxDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	refresh_icon_sizes(); // Idempotenz ueber m_icon_sz_applied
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
	// Qt6.8 berechnet den Scroll-Range von QListWidget mit Item-Widgets falsch
	// (nur ~12px statt voller Content — der Scroll sprang von der ersten zur letzten Karte).
	// Die Liste bekommt daher ihre volle Content-Höhe als Minimum; der echte
	// Scroll läuft über dock_scroll_ (QScrollArea), dessen Range dadurch >0 wird.
	// Jeder Pfad, der Items hinzufuegt oder deren Hoehe aendert (Add, Duplizieren,
	// Reorder, Section-/Stil-Toggle, Regelzeilen) muss hierher.
	// QListView legt jedes Item mit spacing() ober- UND unterhalb ab (Item-Rect =
	// sizeHint + 2*spacing); mit nur +spacing*(n-1) fehlten pro Karte ~4px
	// und die letzte Karte war abgeschnitten.
	const int n = tbCardList_->count();
	std::vector<int> heights;
	heights.reserve(static_cast<std::size_t>(n));
	for (int i = 0; i < n; ++i)
		heights.push_back(tbCardList_->item(i)->sizeHint().height());
	// Innenabstand Liste->Viewport (QSS padding-top, Rahmen) gemessen, sobald gelayoutet.
	// QSS-padding oben UND unten (kListPadTop/-Bottom) — letzte Karte ->
	// Toolbar-Band = Item-Spacing + kListPadBottom = kSpaceDock.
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
	// Gleiche Regel wie refresh_top_row/Reorder: id + Zeile --zeile-3.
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
	// Dock ausgeblendet/geschlossen/abgedockt: das Topmost-Popup (eigenes
	// Tool-Fenster) darf nicht allein stehen bleiben.
	hide_search_popup("dock hidden");
	QFrame::hideEvent(event);
}

void TextboxDock::rebuild_deferred(const std::string &card_id)
{
	// Karten-Layout-Aenderungen (Collapse/Expand, Regel add/delete) bauen die
	// betroffene Karte im naechsten Event-Loop neu — hide/show + refresh_item
	// liess Items mit altem SizeHint (halb leere Box). Nur diese EINE Karte: ein
	// Rebuild aller Karten kostete live 5-6 s (UI eingefroren). Deferred, damit
	// Signal-Handler ihre eigenen Widgets nicht mitten in der Execution loeschen.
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
		rebuild_rows_keep_scroll(); // Karte nicht (mehr) eindeutig: wie bisher alles
		return;
	}
	QListWidgetItem *old_item = tbCardList_->item(row);
	QWidget *old_widget = tbCardList_->itemWidget(old_item);
	// Fokus in der alten Karte: aufs Dock setzen, sonst schob Qt ihn beim Loeschen
	// in die naechste Karte und dock_scroll_ sprang dorthin.
	if (QWidget *fw = QApplication::focusWidget(); fw && old_widget && old_widget->isAncestorOf(fw))
		setFocus(Qt::OtherFocusReason);
	QPointer<QScrollBar> vb = dock_scroll_ ? dock_scroll_->verticalScrollBar() : nullptr;
	const int keep = vb ? vb->value() : 0;
	tbCardList_->removeItemWidget(old_item); // loescht das alte Karten-Widget
	delete tbCardList_->takeItem(row);
	create_row_item(*card, row);
	update_card_list_height();
	schedule_layout_pass();
	if (vb) {
		vb->setValue(keep);
		// Die neue Content-Hoehe kommt erst mit dem naechsten Layout-Durchlauf an.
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
		setFocus(Qt::OtherFocusReason); // sonst springt der Fokus (und der Scroll) in eine Nachbarkarte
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
	// Aufsteigend einfuegen: alle Ziele davor stehen dann schon an ihrem Platz.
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

	// Template-Wechsel = Document-Neuerstellung -> Reload der
	// Browser-Quellen (farbliche Live-Pushes laufen über die CSS-Vars im Template).
	save_state();
	textbox_scene::reload_everywhere(*c, state_.settings);
	refresh_templates_ui();

	if (template_id.empty()) {
		set_dock_status(QStringLiteral("Karte %1: Vorlage „index.html“ (classic)")
					.arg(QString::fromUtf8(card_id.c_str())),
				false);
	} else if (textbox_html::render_template_html(*c, template_id, true).empty()) {
		// Pfad existiert/lesbar? Sonst fällt write_card still auf
		// classic zurück — ohne Hinweis wäre das für den Nutzer unsichtbar.
		set_dock_status(QStringLiteral("Vorlage \"%1\" nicht gefunden — Karte %2 nutzt „index.html“ (classic)")
					.arg(QString::fromUtf8(template_id.c_str()),
					     QString::fromUtf8(card_id.c_str())),
				true);
	} else {
		set_dock_status(QStringLiteral("Vorlage \"%1\" auf Karte %2 angewendet")
					.arg(QString::fromUtf8(template_id.c_str()),
					     QString::fromUtf8(card_id.c_str())),
				false);
	}
}

void TextboxDock::refresh_templates_ui()
{
	// Vorlagen sind Pfad-Eingaben — spiegle nur den State-Wert in die
	// Felder (keine Ordner-Discovery; der Pfad ist die Wahrheit).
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
		// ToolTip immer mit vollem Pfad aktualisieren
		edit->setToolTip(cur);
	}
}

void TextboxDock::refresh_top_row()
{
	if (profil_select_) {
		const QSignalBlocker blocker(profil_select_);
		profil_select_->clear();
		profil_select_->addItem(QStringLiteral("(keines)"), QString());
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
		// clear() hat die Zeilen-Hidden-Flags verworfen -> Filter neu anwenden.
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
	// Undo-Snapshot vor dem Anwenden: umfasst Karten UND active_profile.
	capture_undo_snapshot();
	if (state_.apply_quick_profile(name)) {
		state_.active_profile = name;
		save_state();
		sync_all_cards_live(prev_ids);
		rebuild_rows();
		set_dock_status(QString("Profil \"%1\" geladen").arg(QString::fromStdString(name)), false);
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
		// Die Liste hat keinen eigenen Scroll-Bereich (volle Content-
		// Hoehe, update_card_list_height) — gescrollt wird dock_scroll_. Karte
		// mittig, bzw. bei hoeher als der Viewport: Kartenoberkante kSpaceDock
		// unter dem Header-Band.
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
	// Auto-dismiss — Fehler bleiben 15 s sichtbar, Infos 6 s.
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

// Undo-Button an den Undo-Zustand angleichen.
void TextboxDock::sync_undo_button()
{
	if (undo_btn_)
		undo_btn_->setEnabled(state_.undo_available());
}

// Sichert den aktuellen Stand (Karten, Einstellungen, Profile) für einstufiges
// Undo und aktiviert den Undo-Button. Der Nachher-Stand wird beim ersten
// save_state() danach festgehalten (die Aktion speichert selbst).
void TextboxDock::capture_undo_snapshot()
{
	state_.undo_capture();
	sync_undo_button();
}

// Markiert eine Karte als "dirty" (HTML muss neu geschrieben werden) und startet
// einen Debounce-Timer (150 ms). Der Timer sammelt mehrere Änderungen, bevor save_state() läuft.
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
	// Abbruch vor allen Writes prüfen — sonst bleibt bei Abbruch mitten
	// im Loop ein partial geschriebener Zustand (HTML ohne state.json) stehen.
	if (cancel_ && *cancel_)
		return;
	// Undo: das erste Speichern nach capture_undo_snapshot() ist das der
	// Aktion selbst (Nachher-Stand festhalten); jede spätere Abweichung davon
	// ist eine unabhängige Bearbeitung -> Undo verfällt, Button aus.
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
				tb_log("HTML geschrieben: " + html_path);
				// Live-Text/Farbe ohne Reload in alle Szenen pushen.
				textbox_scene::push_all_scenes(*c, state_.settings);
			}
		}
	}
	if (!state_path_.empty()) {
		const std::string err = state_.save(state_path_);
		if (err.empty()) {
			tb_log("Zustand gespeichert (" + std::to_string(state_.cards.size()) + " Karten)");
			if (!last_save_error_.empty()) {
				last_save_error_.clear();
				blog(LOG_INFO, "[textbox] Speichern wieder erfolgreich");
				set_dock_status(QStringLiteral("Speichern wieder erfolgreich"), false);
			}
		} else {
			// Fehler nie still schlucken: Log (einmal je Fehlertext) + Dock-Status.
			if (err != last_save_error_)
				blog(LOG_WARNING, "[textbox] Speichern fehlgeschlagen: %s", err.c_str());
			last_save_error_ = err;
			set_dock_status(
				QStringLiteral("Speichern fehlgeschlagen: %1").arg(QString::fromUtf8(err.c_str())),
				true);
			// Erneut versuchen (z. B. Datei kurz gesperrt) — sonst bliebe der Stand
			// bis zur nächsten Bearbeitung ungespeichert.
			if (save_timer_)
				save_timer_->start(3000);
		}
	}
}

void TextboxDock::show_startup_warning()
{
	// Warnungen aus dem Konstruktor (beschädigter Zustand) erneut zeigen, wenn
	// OBS fertig geladen ist — der Start dauert länger als die 15-s-Anzeige.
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
		blog(LOG_INFO, "[textbox] Offene Änderungen vor dem Beenden gespeichert");
		save_state();
	}
}

void TextboxDock::save_collapse_state()
{
	std::vector<std::string> ids;
	ids.reserve(state_.cards.size());
	for (const auto &c : state_.cards)
		ids.push_back(c.id);
	// Geloeschte Karten fallen hier heraus; die Hashes selbst bleiben unberuehrt.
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
