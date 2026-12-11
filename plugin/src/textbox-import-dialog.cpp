/*
 * textbox-import-dialog.cpp — Datenarchiv (Import-Dialog) des Docks: eine
 * Methode je Seite (Datei, URL, AI) und je Hintergrund-Job. Die Jobs laufen in
 * std::thread, pruefen nur cancel/job_cancel und reichen Ergebnisse per
 * QueuedConnection an den UI-Thread, wo QPointer auf Dock und Dialog geprueft wird.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock.hpp"
#include "textbox-ai.hpp"
#include "textbox-cancel.hpp"
#include "textbox-dock-helpers.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-events.hpp"
#include "textbox-import.hpp"
#include "textbox-jobs.hpp"
#include "textbox-scene.hpp"
#include "textbox-state.hpp"
#include "textbox-text-util.hpp"
#include "widgets/tb-buttons.hpp"
#include "widgets/tb-panels.hpp"

#include <obs.h>
#include <obs-frontend-api.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMetaObject>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <thread>

using namespace tb::ui;

namespace {
// Spalten 1..n-1 auf Inhalt (gedeckelt), letzte streckt sich; ueberlange Zellen
// werden mit "…" gekuerzt (voller Text beim Bearbeiten und im Tooltip der Zelle).
void fit_lines_table(QTableWidget *table)
{
	const int n = table->columnCount() - 1;
	if (n <= 0)
		return;
	std::vector<int> content, min_w;
	const QFontMetrics hfm = table->horizontalHeader()->fontMetrics();
	for (int c = 0; c < n; ++c) {
		// sizeHintForColumn ist in QTableView protected, in QAbstractItemView public.
		content.push_back(static_cast<QAbstractItemView *>(table)->sizeHintForColumn(c));
		const QTableWidgetItem *h = table->horizontalHeaderItem(c);
		min_w.push_back((h ? hfm.horizontalAdvance(h->text()) : 0) + 2 * hfm.averageCharWidth() + 8);
	}
	const std::vector<int> w = tb::logic::preview_column_widths(content, min_w, table->viewport()->width());
	for (int c = 0; c < n; ++c)
		table->setColumnWidth(c, w[static_cast<std::size_t>(c)]);
}

// Viewport-Breite steht erst nach dem Layout fest (und aendert sich mit dem Dialog).
// Gefiltert wird der Viewport: beim Resize der Tabelle selbst hat er noch die alte Breite.
class LinesTableFit : public QObject {
public:
	explicit LinesTableFit(QTableWidget *table) : QObject(table), table_(table) {}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (watched == table_->viewport() && event->type() == QEvent::Resize)
			fit_lines_table(table_);
		return QObject::eventFilter(watched, event);
	}

private:
	QTableWidget *table_;
};

// Vorschau-Tabelle für alle Importe: so viele Spalten wie Werte, Überschrift = Feldname.
QTableWidget *make_lines_table(QWidget *parent, const QString &object_name, int min_rows_px)
{
	auto *table = new QTableWidget(0, 1, parent);
	table->setObjectName(object_name);
	table->setHorizontalHeaderLabels({QStringLiteral("Wert 1")});
	table->horizontalHeader()->setStretchLastSection(true);
	// ResizeToContents liess eine lange Zelle die letzte Spalte aus dem Bild schieben.
	table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
	table->setWordWrap(false);
	table->setTextElideMode(Qt::ElideRight);
	table->viewport()->installEventFilter(new LinesTableFit(table));
	table->verticalHeader()->setVisible(false);
	// Zellen vor dem Übernehmen korrigierbar; übernommen wird der Tabelleninhalt.
	table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
			       QAbstractItemView::AnyKeyPressed);
	table->setSelectionBehavior(QAbstractItemView::SelectItems);
	table->setMinimumHeight(min_rows_px);
	return table;
}

QTableWidgetItem *preview_item(const QString &text)
{
	auto *it = new QTableWidgetItem(text);
	it->setToolTip(text); // gekuerzte Zellen bleiben lesbar
	return it;
}

// Spalten der Vorschau: Breite = meiste Werte eines Eintrags; Überschrift = Feldname
// (erster Eintrag mit Namen an dieser Stelle), sonst "Wert N". Der Name steht zusätzlich
// in Qt::UserRole, damit die Zuordnung zu gleichnamigen Kartenzeilen erhalten bleibt.
void fill_lines_table(QTableWidget *table, const std::vector<ImportEntry> &lines)
{
	std::size_t cols = 1;
	for (const auto &l : lines)
		cols = std::max(cols, l.values.size());
	std::vector<std::string> keys(cols);
	for (std::size_t c = 0; c < cols; ++c) {
		for (const auto &l : lines) {
			if (c < l.values.size() && !l.key(c).empty()) {
				keys[c] = l.key(c);
				break;
			}
		}
	}
	table->setColumnCount(static_cast<int>(cols));
	for (std::size_t c = 0; c < cols; ++c) {
		auto *h = new QTableWidgetItem(keys[c].empty() ? QStringLiteral("Wert %1").arg(c + 1)
							       : QString::fromUtf8(keys[c].c_str()));
		h->setData(Qt::UserRole, QString::fromUtf8(keys[c].c_str()));
		table->setHorizontalHeaderItem(static_cast<int>(c), h);
	}
	table->setRowCount(static_cast<int>(lines.size()));
	for (std::size_t r = 0; r < lines.size(); ++r) {
		for (std::size_t c = 0; c < cols; ++c) {
			const std::string v = c < lines[r].values.size() ? lines[r].values[c] : std::string();
			table->setItem(static_cast<int>(r), static_cast<int>(c),
				       preview_item(QString::fromUtf8(v.c_str())));
		}
	}
	fit_lines_table(table);
}

// Offenen Zell-Editor übernehmen, dann den Tabelleninhalt lesen: Bearbeitungen sind das,
// was übernommen wird, nicht das ursprüngliche Ergebnis.
std::vector<ImportEntry> table_lines(QTableWidget *table)
{
	// Wechsel des aktuellen Index schreibt einen noch offenen Editor zurück (Tastatur-Weg).
	table->setCurrentIndex(QModelIndex());
	const int cols = table->columnCount();
	std::vector<std::string> keys;
	bool any_key = false;
	for (int c = 0; c < cols; ++c) {
		const QTableWidgetItem *h = table->horizontalHeaderItem(c);
		keys.push_back(h ? h->data(Qt::UserRole).toString().toUtf8().toStdString() : std::string());
		any_key = any_key || !keys.back().empty();
	}
	std::vector<ImportEntry> out;
	out.reserve(static_cast<std::size_t>(table->rowCount()));
	for (int r = 0; r < table->rowCount(); ++r) {
		std::vector<std::string> vals;
		for (int c = 0; c < cols; ++c) {
			const QTableWidgetItem *it = table->item(r, c);
			vals.push_back(it ? it->text().trimmed().toUtf8().toStdString() : std::string());
		}
		out.push_back(textbox_import::values_to_entry(vals, any_key ? keys : std::vector<std::string>{}));
	}
	return out;
}

// "Ab Karte" + "Restliche Karten leeren" über dem Übernehmen-Button einer Vorschau.
struct ApplyOptions {
	QSpinBox *start = nullptr;
	QCheckBox *clear_rest = nullptr;
};

ApplyOptions make_apply_options(QWidget *parent, QVBoxLayout *layout)
{
	auto *hint = new QLabel(
		QStringLiteral(
			"Zellen per Doppelklick bearbeiten; übernommen wird der Tabelleninhalt. Spalten gehen in "
			"die gleichnamigen Zeilen der Karte, die übrigen der Reihe nach; was nicht passt, wird an "
			"die letzte Zeile angehängt. Zeilen, Vorlage und CSS-Regeln der Karten bleiben, neue "
			"Karten übernehmen den Aufbau der letzten Karte."),
		parent);
	tb_mark_hint(hint);
	hint->setWordWrap(true);
	layout->addWidget(hint);
	auto *row = new QHBoxLayout();
	row->setContentsMargins(0, 0, 0, 0);
	row->setSpacing(tb_dialog_metrics::kCompactSpacing);
	auto *lbl = new QLabel(QStringLiteral("Ab Karte"), parent);
	ApplyOptions o;
	o.start = new QSpinBox(parent);
	o.start->setObjectName(QStringLiteral("tbImportStartCard"));
	o.start->setAccessibleName(QStringLiteral("Ab Karte"));
	o.start->setToolTip(
		QStringLiteral("Erster Eintrag landet auf dieser Karte; Karten davor bleiben unverändert."));
	o.start->setRange(1, 1);
	lbl->setBuddy(o.start);
	o.clear_rest = new QCheckBox(QStringLiteral("Restliche Karten leeren"), parent);
	o.clear_rest->setObjectName(QStringLiteral("tbImportClearRest"));
	o.clear_rest->setToolTip(
		QStringLiteral("Leert die Karten hinter den übernommenen Einträgen (früheres Verhalten)."));
	row->addWidget(lbl);
	row->addWidget(o.start);
	row->addSpacing(tb_dialog_metrics::kRowSpacing);
	row->addWidget(o.clear_rest);
	row->addStretch(1);
	layout->addLayout(row);
	return o;
}

// Bereich 1..Kartenzahl+1 (letzter Wert = hinten anhängen); der gewählte Wert bleibt, soweit gültig.
void prepare_apply_options(const ApplyOptions &o, std::size_t card_count)
{
	o.start->setMaximum(static_cast<int>(card_count) + 1);
}

ImportPlacement placement_of(const ApplyOptions &o)
{
	return ImportPlacement{static_cast<std::size_t>(std::max(1, o.start->value()) - 1), o.clear_rest->isChecked()};
}

// Dock-Meldung nach dem Übernehmen; der Zusatz nur, wenn nicht ab Karte 1 importiert wurde.
QString placement_suffix(const ImportPlacement &p)
{
	return p.start == 0 ? QString() : QStringLiteral(" (ab Karte %1)").arg(p.start + 1);
}

QString generic_summary(const textbox_import::GenericImport &gi, const QString &source)
{
	QString msg = QStringLiteral("Vorschau: %1 (%2, Quelle: %3)")
			      .arg(tb::logic::count_noun(gi.lines.size(), QStringLiteral("Eintrag"),
							 QStringLiteral("Einträge")))
			      .arg(QString::fromUtf8(gi.format.c_str()))
			      .arg(source);
	if (gi.truncated)
		msg += QStringLiteral(" — gekürzt auf die ersten %1").arg(textbox_import::kGenericMaxCards);
	return msg;
}

// Kartenzeilen einer Einreichung; ältere Ergebnisse ohne lines kommen aus den Blöcken.
std::vector<ImportEntry> service_lines(const textbox_import::TextboxService &svc)
{
	if (!svc.lines.empty())
		return svc.lines;
	std::vector<ImportEntry> out;
	out.reserve(svc.punkte.size());
	for (const auto &pt : svc.punkte)
		out.push_back(ImportEntry({pt.nr, pt.zeilen, pt.titel}, {"Nr", "Zeilen", "Titel"}));
	return out;
}

// Belegte Karten einer Einreichung (mindestens ein Wert nicht leer).
std::size_t count_service_blocks(const textbox_import::TextboxService &svc)
{
	std::size_t count = 0;
	for (const auto &l : service_lines(svc)) {
		if (l.has_text())
			++count;
	}
	return count;
}

// Offline-Auswertung ohne AI: Tabellen-Dokumente (MarkItDown) wie beim Datei-Import
// strukturiert lesen; sonst der Zeilen-Parser — beide ohne Markdown-Reste.
std::vector<textbox_ai::AiPoint> offline_document_items(const std::string &text)
{
	textbox_import::GenericImport gi;
	if (textbox_import::parse_generic(text, textbox_import::GenericFormat::Document, gi) ==
		    textbox_import::ImportError::None &&
	    gi.table) {
		return gi.lines;
	}
	std::string cleaned;
	for (const auto &line : textbox_text::split_char(text, '\n'))
		cleaned += textbox_import::strip_inline_markdown(line) + "\n";
	return textbox_ai::parse_textbox_locally(cleaned);
}

} // namespace

// Widgets, geteilter Zustand und Callbacks des Datenarchivs, die Seiten-Builder,
// Verdrahtung und Worker gemeinsam brauchen. Kopien davon leben in den
// Lambdas weiter (Zeiger, shared_ptr, std::function — keine Besitzrechte).
struct TextboxDock::ImportDialogUi {
	QLineEdit *edit_form_id = nullptr;
	QPushButton *api_btn = nullptr;
	QLabel *status_lbl = nullptr;
	QWidget *kopf_group = nullptr;
	QComboBox *service_combo = nullptr;
	QLabel *lbl_service_preview = nullptr;
	QWidget *kopf_fields_box = nullptr;
	QVBoxLayout *kopf_fields_layout = nullptr;
	QPushButton *kopf_edit_btn = nullptr;
	QPushButton *service_apply_btn = nullptr;
	QTableWidget *service_table = nullptr;
	QPushButton *csv_btn = nullptr;
	QLabel *file_status_lbl = nullptr;
	QLineEdit *ai_file_edit = nullptr;
	QPushButton *ai_file_btn = nullptr;
	QLineEdit *ai_key_edit = nullptr;
	QLabel *ai_prompt_lbl = nullptr;
	QPushButton *ai_start_btn = nullptr;
	QLabel *ai_status_lbl = nullptr;
	QGroupBox *ai_preview_group = nullptr;
	QLabel *ai_source_lbl = nullptr;
	QTableWidget *ai_table = nullptr;
	QPushButton *ai_apply_btn = nullptr;
	QLabel *error_lbl = nullptr;
	// Allgemeine URL-Quelle und generischer Datei-Import (Vorschau vor dem Übernehmen).
	QLineEdit *url_edit = nullptr;
	QLineEdit *key_edit = nullptr;
	QPushButton *url_fetch_btn = nullptr;
	QGroupBox *url_preview_group = nullptr;
	QTableWidget *url_table = nullptr;
	QPushButton *url_apply_btn = nullptr;
	QGroupBox *file_preview_group = nullptr;
	QTableWidget *file_table = nullptr;
	QPushButton *file_apply_btn = nullptr;
	ApplyOptions url_opts;
	ApplyOptions file_opts;
	ApplyOptions service_opts;
	ApplyOptions ai_opts;
	std::shared_ptr<textbox_import::GenericImport> pending_url = std::make_shared<textbox_import::GenericImport>();
	std::shared_ptr<textbox_import::GenericImport> pending_file = std::make_shared<textbox_import::GenericImport>();
	std::shared_ptr<textbox_ai::AiResult> pending_ai_res;
	std::shared_ptr<std::vector<textbox_import::TextboxService>> loaded_services;
	std::function<std::vector<std::string>()> collect_all_field_names;
	std::function<QString(const textbox_import::TextboxService &)> format_service_joined;
	std::function<void(const textbox_import::TextboxService &)> update_kopf_labels;
	std::function<void(int)> refresh_services_view;
	// Vorschau-Tabelle der gewählten Einreichung neu füllen (verwirft Bearbeitungen).
	std::function<void(int)> fill_service_table;
	std::function<void(const textbox_import::TextboxImportResult &, const QString &)> handle_success;
	// Fehler: dialogweites Fehlerlabel + Dock-Status + Statuszeile der auslösenden Seite.
	std::function<void(const std::string &, QLabel *)> handle_error;
	QPointer<QDialog> dlg_ptr;
	QPointer<TextboxDock> self_ptr; // nur im GUI-Thread lesen
	std::shared_ptr<tb_jobs::GuiTarget> gui;
	std::shared_ptr<std::atomic<bool>> cancel;
	std::shared_ptr<std::atomic<bool>> job_cancel;
	// Alle Import-Ausloeser (URL, Datei, AI-Start, AI-Uebernehmen) gemeinsam:
	// zwei parallele Jobs schrieben sonst beide dieselbe Kartenliste um.
	std::function<void(bool)> set_jobs_enabled;
};

void TextboxDock::on_open_import_dialog()
{
	set_dock_status(QStringLiteral("Datenarchiv geöffnet"), false);

	QWidget *mw = static_cast<QWidget *>(obs_frontend_get_main_window());
	QDialog dlg(mw ? mw : this);
	dlg.setProperty("tbPluginDialog", true); // Palette-Refresh: bei OBS-Design-Wechsel neu zeichnen
	dlg.setObjectName(QStringLiteral("tbImportDialog"));
	dlg.setWindowTitle(QStringLiteral("Datenarchiv"));
	dlg.setMinimumSize(fontMetrics().averageCharWidth() * 90, fontMetrics().height() * 24);

	/* Querformat-Fenster mit linker Kategorie-Schiene — exakt das Muster
	 * des OBS-Settings-Fensters (QListWidget "listWidget" links +
	 * QStackedWidget "settingsPages", currentRowChanged -> setCurrentIndex).
	 * Jede Seite scrollt für sich: nach URL-Import wächst der Detail-Block über
	 * die Bildschirmhöhe hinaus, Buttons blieben sonst off-screen. */
	auto *dlg_layout = new QHBoxLayout(&dlg);
	dlg_layout->setContentsMargins(0, 0, 0, 0);
	dlg_layout->setSpacing(0);

	auto *rail = new QListWidget(&dlg);
	rail->setObjectName(QStringLiteral("tbImportRail"));
	rail->setAccessibleName(QStringLiteral("Datenarchiv-Kategorien"));
	rail->setAttribute(Qt::WA_MacShowFocusRect, false);
	rail->setFixedWidth(tb_dialog_metrics::kRailW);
	rail->setSpacing(0);
	rail->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	rail->setSelectionMode(QAbstractItemView::SingleSelection);
	/* Icons pro Kategorie wie die OBS-Settings-Sidebar. */
	rail->setIconSize(QSize(18, 18));
	rail->addItem(new QListWidgetItem(palette_icon("file.svg"), QStringLiteral("Datei-Import")));
	rail->addItem(new QListWidgetItem(palette_icon("globe.svg"), QStringLiteral("Daten von URL")));
	rail->addItem(new QListWidgetItem(palette_icon("spark.svg"), QStringLiteral("AI-Import")));
	dlg_layout->addWidget(rail);

	auto *pages = new QStackedWidget(&dlg);
	pages->setObjectName(QStringLiteral("tbImportPages"));
	auto *right_col = new QWidget(&dlg);
	right_col->setObjectName(QStringLiteral("tbImportRight"));
	auto *right_layout = new QVBoxLayout(right_col);
	right_layout->setContentsMargins(0, 0, 0, 0);
	right_layout->setSpacing(0);
	right_layout->addWidget(pages, 1);
	dlg_layout->addWidget(right_col, 1);
	connect(rail, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

	const QMargins page_margins = tb_dialog_metrics::kImportPageMargins;
	QVBoxLayout *page_file = nullptr;
	QVBoxLayout *page_url = nullptr;
	QVBoxLayout *page_ai = nullptr;
	pages->addWidget(tb_make_dialog_page(QStringLiteral("tbImportPageFile"), page_margins, page_file));
	pages->addWidget(tb_make_dialog_page(QStringLiteral("tbImportPageUrl"), page_margins, page_url));
	pages->addWidget(tb_make_dialog_page(QStringLiteral("tbImportPageAi"), page_margins, page_ai));
	for (int i = 0; i < pages->count(); ++i)
		pages->widget(i)->setAccessibleName(rail->item(i)->text());

	ImportDialogUi ui;
	build_import_url_page(dlg, page_url, ui);
	build_import_file_page(dlg, page_file, ui);
	build_import_ai_page(dlg, page_ai, ui);

	// Ergebnis-/Fehler-Label unterhalb
	auto *error_lbl = new QLabel(&dlg);
	error_lbl->setObjectName(QStringLiteral("tbImportError"));
	error_lbl->setWordWrap(true);
	error_lbl->setVisible(false);
	error_lbl->setContentsMargins(24, 8, 24, 16);
	right_layout->addWidget(error_lbl); // dialogweit unter allen Seiten sichtbar
	{
		int w = 1280, h = 760;
		if (auto *scr = QGuiApplication::primaryScreen()) {
			const QRect avail = scr->availableGeometry();
			w = std::min(w, avail.width() - 40);
			h = std::min(h, avail.height() - 80);
		}
		dlg.resize(w, h);
	}

	ui.error_lbl = error_lbl;

	make_import_service_views(ui);
	wire_import_services(dlg, ui);

	QPointer<QDialog> dlg_ptr(&dlg);
	QPointer<TextboxDock> self_ptr(this);
	const auto cancel = cancel_;
	// Abbruch-Flag der Import-Jobs dieses Dialogs: gesetzt beim Schliessen des
	// Dialogs und im Dock-Destruktor. Bricht laufende WinHTTP-Anfragen, den
	// markitdown-Prozess und LLM-Retries ab (Threads enden dann schnell).
	const auto job_cancel = std::make_shared<std::atomic<bool>>(false);
	if (import_job_cancel_)
		import_job_cancel_->store(true);
	import_job_cancel_ = job_cancel;

	ui.dlg_ptr = dlg_ptr;
	ui.self_ptr = self_ptr;
	ui.gui = gui_target_;
	ui.cancel = cancel;
	ui.job_cancel = job_cancel;
	ui.set_jobs_enabled = [btns = std::vector<QPointer<QPushButton>>{
				       ui.api_btn, ui.csv_btn, ui.ai_start_btn, ui.ai_apply_btn, ui.url_fetch_btn,
				       ui.url_apply_btn, ui.file_apply_btn, ui.service_apply_btn}](bool on) {
		for (const auto &b : btns)
			if (b)
				b->setEnabled(on);
	};

	make_import_handlers(ui);
	wire_import_ai(dlg, ui);
	wire_import_api(dlg, ui);
	wire_import_url(dlg, ui);
	wire_import_file(dlg, ui);

	/* Enter in einem Eingabefeld darf keine beliebige Aktion ausloesen: QDialog
	 * macht sonst den ersten autoDefault-Button nach dem Fokusfeld zum Default
	 * (z.B. "Durchsuchen"). Native Dialoge haben nur einen expliziten Default. */
	for (auto *b : dlg.findChildren<QPushButton *>())
		b->setAutoDefault(false);

	/* Zuletzt gewählte Kategorie wiederherstellen/merken (obs_data, ui-state.json). */
	{
		const int last_page = tb_load_ui_int(state_path_, "importLastPage", 0);
		rail->setCurrentRow((last_page >= 0 && last_page < rail->count()) ? last_page : 0);
	}
	dlg.exec();
	// Dialog zu: laufende Import-Jobs abbrechen (ihr Ergebnis würde ohnehin
	// verworfen, da dlg_ptr dann null ist).
	job_cancel->store(true);
	tb_save_ui_int(state_path_, "importLastPage", rail->currentRow());
	if (dlg.result() == QDialog::Accepted) {
		tb_event_log(tb_event_log_dir_from_state_path(state_path_), "Datenarchiv geschlossen");
	} else {
		set_dock_status(QStringLiteral("Datenarchiv geschlossen"), false);
	}
}

void TextboxDock::build_import_url_page(QDialog &dlg, QVBoxLayout *page_url, ImportDialogUi &ui)
{
	// Gruppe 1: Daten von URL (+ Kopfdaten-Auswahl)
	auto *google_group = new QGroupBox(QStringLiteral("Daten von URL"), &dlg);
	auto *google_layout = new QVBoxLayout(google_group);
	google_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	google_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);
	google_group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

	// Quelle: Link (Freigabelinks, JSON/CSV/Excel/Text) oder, erweitert, die Google-Forms-API mit OAuth.
	auto *lbl_source = new QLabel(QStringLiteral("Quelle"), google_group);
	lbl_source->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *source_combo = new QComboBox(google_group);
	source_combo->setObjectName(QStringLiteral("tbUrlSource"));
	source_combo->setAccessibleName(QStringLiteral("URL-Quelle"));
	source_combo->addItem(QStringLiteral("Link (Google Tabellen, Dropbox, OneDrive, JSON, CSV …)"),
			      QStringLiteral("url"));
	source_combo->addItem(QStringLiteral("Erweitert: Google-Forms-API (OAuth)"), QStringLiteral("google"));

	auto *generic_panel = new QWidget(google_group);
	auto *generic_layout = new QVBoxLayout(generic_panel);
	generic_layout->setContentsMargins(0, 0, 0, 0);
	generic_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);
	auto *lbl_url = new QLabel(QStringLiteral("URL"), generic_panel);
	lbl_url->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *url_edit = new QLineEdit(QString::fromUtf8(state_.settings.data_url.c_str()), generic_panel);
	url_edit->setObjectName(QStringLiteral("tbDataUrl"));
	url_edit->setPlaceholderText(QStringLiteral("https://… oder file:///…"));
	url_edit->setAccessibleName(QStringLiteral("Daten-URL"));
	auto *url_hint = new QLabel(
		QStringLiteral(
			"Freigabelinks von Google Tabellen, Google Docs, Google Drive, Dropbox, OneDrive/SharePoint, "
			"GitHub und Nextcloud werden automatisch zum Download-Link. Google Forms: unter „Antworten“ "
			"→ „In Tabellen verknüpfen“, die Tabelle für „Jeder mit dem Link“ freigeben und ihren Link "
			"hier einfügen. Formular-Tabellen erscheinen als Einreichungen, andere Daten (JSON, CSV, "
			"Excel, Text) je Eintrag als Karte."),
		generic_panel);
	tb_mark_hint(url_hint);
	url_hint->setWordWrap(true);
	auto *url_fetch_btn = new QPushButton(QStringLiteral("Daten von URL holen"), generic_panel);
	url_fetch_btn->setObjectName(QStringLiteral("tbBtnUrlFetch"));
	url_fetch_btn->setIcon(palette_icon("download.svg"));
	url_fetch_btn->setIconSize(QSize(22, 22));

	auto *url_preview_group = new QGroupBox(QStringLiteral("Vorschau"), generic_panel);
	auto *url_preview_layout = new QVBoxLayout(url_preview_group);
	url_preview_layout->setContentsMargins(10, 14, 10, 10);
	url_preview_layout->setSpacing(8);
	auto *url_table =
		make_lines_table(url_preview_group, QStringLiteral("tbUrlPreviewTable"), fontMetrics().height() * 10);
	auto *url_apply_btn = new QPushButton(QStringLiteral("In Karten übernehmen"), url_preview_group);
	url_apply_btn->setObjectName(QStringLiteral("tbBtnUrlApply"));
	url_preview_layout->addWidget(url_table);
	const ApplyOptions url_opts = make_apply_options(url_preview_group, url_preview_layout);
	url_preview_layout->addWidget(url_apply_btn);
	url_preview_group->setVisible(false);

	// Optional: Schlüsseldatei für Dienste mit API-Key (gespeichert wird nur der Pfad).
	auto *lbl_key = new QLabel(QStringLiteral("Zugangsschlüssel-Datei (optional)"), generic_panel);
	lbl_key->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *key_row = new QHBoxLayout();
	key_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *key_edit = new QLineEdit(QString::fromUtf8(state_.settings.data_url_key_file.c_str()), generic_panel);
	key_edit->setObjectName(QStringLiteral("tbDataUrlKeyFile"));
	key_edit->setPlaceholderText(QStringLiteral("Nur für Dienste mit API-Schlüssel"));
	key_edit->setAccessibleName(QStringLiteral("Zugangsschlüssel-Datei"));
	key_edit->setToolTip(QStringLiteral(
		"Textdatei mit dem Schlüssel. Er wird nur über https als „Authorization: Bearer …“ gesendet; "
		"eine Zeile „Header-Name: wert“ (z. B. X-API-Key: …) wird so übernommen."));
	auto *key_browse_btn = new IconSquareButton(tb_icon_sz(this), generic_panel);
	key_browse_btn->setObjectName(QStringLiteral("tbBtn"));
	key_browse_btn->setIcon(palette_icon("folder.svg"));
	key_browse_btn->setIconSize(QSize(16, 16));
	key_browse_btn->setToolTip(QStringLiteral("Datei wählen"));
	key_browse_btn->setAccessibleName(QStringLiteral("Zugangsschlüssel-Datei wählen"));
	key_row->addWidget(key_edit, 1);
	key_row->addWidget(key_browse_btn);
	const auto commit_key_file = [this, key_edit]() {
		const std::string path = key_edit->text().trimmed().toUtf8().toStdString();
		if (state_.settings.data_url_key_file != path) {
			state_.settings.data_url_key_file = path;
			save_state();
		}
	};
	connect(key_edit, &QLineEdit::editingFinished, this, commit_key_file);
	connect(key_browse_btn, &QPushButton::clicked, &dlg, [&dlg, key_edit, commit_key_file]() {
		const QString chosen =
			QFileDialog::getOpenFileName(&dlg, QStringLiteral("Zugangsschlüssel-Datei wählen"),
						     key_edit->text(), QString(), nullptr, dialog_options());
		if (chosen.isEmpty())
			return;
		key_edit->setText(chosen);
		commit_key_file();
	});

	generic_layout->addWidget(lbl_url);
	generic_layout->addWidget(url_edit);
	generic_layout->addWidget(url_hint);
	generic_layout->addWidget(lbl_key);
	generic_layout->addLayout(key_row);
	generic_layout->addWidget(url_fetch_btn);

	auto *google_panel = new QWidget(google_group);
	auto *google_panel_layout = new QVBoxLayout(google_panel);
	google_panel_layout->setContentsMargins(0, 0, 0, 0);
	google_panel_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);
	auto *google_info = new QLabel(
		QStringLiteral("Antworten direkt über die Google-Forms-API laden. Dafür braucht es ein eigenes "
			       "Google-Cloud-Projekt und ein OAuth-Token. Einfacher: die Antworten-Tabelle des "
			       "Formulars freigeben und unter „Link“ laden."),
		google_panel);
	tb_mark_hint(google_info);
	google_info->setWordWrap(true);

	auto *lbl_form_id = new QLabel(QStringLiteral("Form-ID"), google_panel);
	lbl_form_id->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string init_form_id = state_.settings.google_form_id;
	auto *edit_form_id = new QLineEdit(QString::fromUtf8(init_form_id.c_str()), google_panel);
	edit_form_id->setPlaceholderText(QStringLiteral("Google-Form-ID"));
	edit_form_id->setAccessibleName(QStringLiteral("Google-Form-ID"));

	auto *lbl_token_path = new QLabel(QStringLiteral("Token-Pfad"), google_panel);
	lbl_token_path->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string init_token_path = state_.settings.token_path.empty()
						    ? textbox_import::default_token_path_str()
						    : state_.settings.token_path;
	auto *edit_token_path = new QLineEdit(QString::fromUtf8(init_token_path.c_str()), google_panel);
	edit_token_path->setPlaceholderText(QString::fromUtf8(textbox_import::default_token_path_str()));
	edit_token_path->setAccessibleName(QStringLiteral("OAuth-Token-Pfad"));

	connect(edit_form_id, &QLineEdit::editingFinished, this, [this, edit_form_id]() {
		const std::string new_id = edit_form_id->text().trimmed().toUtf8().toStdString();
		if (state_.settings.google_form_id != new_id) {
			state_.settings.google_form_id = new_id;
			save_state();
			set_dock_status(QStringLiteral("Form-ID geändert"), false);
		}
	});

	connect(edit_token_path, &QLineEdit::editingFinished, this, [this, edit_token_path]() {
		std::string new_tp = edit_token_path->text().trimmed().toUtf8().toStdString();
		if (new_tp.empty())
			new_tp = textbox_import::default_token_path_str();
		if (state_.settings.token_path != new_tp) {
			state_.settings.token_path = new_tp;
			save_state();
			set_dock_status(QStringLiteral("Token-Pfad geändert"), false);
		}
	});

	auto *api_btn = new QPushButton(QStringLiteral("Antworten von Google Forms holen"), google_panel);
	api_btn->setObjectName(QStringLiteral("tbBtnApiImport"));
	api_btn->setIcon(palette_icon("download.svg"));
	api_btn->setIconSize(QSize(22, 22));

	auto *status_lbl = new QLabel(QStringLiteral("Bereit."), google_group);
	status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	status_lbl->setWordWrap(true);

	// Kopfdaten-Container innerhalb Gruppe 1 (erst nach erfolgreichem Laden sichtbar)
	auto *kopf_group = new QWidget(google_group);
	kopf_group->setObjectName(QStringLiteral("tbKopfContainer"));
	auto *kopf_layout = new QVBoxLayout(kopf_group);
	kopf_layout->setContentsMargins(0, 6, 0, 0);
	kopf_layout->setSpacing(tb_dialog_metrics::kCompactSpacing);

	auto *lbl_service_select = new QLabel(QStringLiteral("Einreichung auswählen"), kopf_group);
	lbl_service_select->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *service_combo = new QComboBox(kopf_group);
	service_combo->setObjectName(QStringLiteral("tbServiceSelect"));
	// Keine feste Hoehe: die OBS-Theme-Combo (Rand im QSS) ist so hoch wie die
	// Felder und Buttons des Dialogs; 30 fest malte sie sichtbar 4 px kleiner.
	service_combo->setAccessibleName(QStringLiteral("Einreichungsauswahl"));
	// Sehr lange Einreichungs-Items würden sonst das Content-Widget auf
	// mehrere tausend Pixel Breite aufblähen (QComboBox::minimumSizeHint =
	// längstes Item). Items werden vom Combo ohnehin elidiert.
	service_combo->setMinimumWidth(0);
	service_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	service_combo->setMinimumContentsLength(16);

	auto *lbl_service_preview = new QLabel(kopf_group);
	lbl_service_preview->setObjectName(QStringLiteral("tbServicePreview"));
	lbl_service_preview->setWordWrap(true);

	auto *kopf_fields_row = new QHBoxLayout();
	kopf_fields_row->setContentsMargins(0, 0, 0, 0);
	kopf_fields_row->setSpacing(tb_dialog_metrics::kCompactSpacing);

	auto *kopf_fields_box = new QWidget(kopf_group);
	kopf_fields_box->setObjectName(QStringLiteral("tbKopfFieldsBox"));
	auto *kopf_fields_layout = new QVBoxLayout(kopf_fields_box);
	kopf_fields_layout->setContentsMargins(0, 0, 0, 0);
	kopf_fields_layout->setSpacing(4);

	auto *kopf_edit_btn = new QPushButton(kopf_group);
	kopf_edit_btn->setObjectName(QStringLiteral("tbBtnKopfEdit"));
	kopf_edit_btn->setFixedSize(tb_icon_sz(this), tb_icon_sz(this)); // einheitliche Quadratgröße
	kopf_edit_btn->setIcon(palette_icon("rename.svg"));
	kopf_edit_btn->setIconSize(QSize(22, 22));
	kopf_edit_btn->setToolTip(QStringLiteral("Anzuzeigende Kopfdaten-Felder auswählen"));
	kopf_edit_btn->setAccessibleName(QStringLiteral("Kopfdaten-Felder auswählen"));

	kopf_fields_row->addWidget(kopf_fields_box, 1);
	kopf_fields_row->addWidget(kopf_edit_btn, 0, Qt::AlignTop);

	auto *service_apply_btn = new QPushButton(QStringLiteral("In Karten übernehmen"), kopf_group);
	service_apply_btn->setObjectName(QStringLiteral("tbBtnServiceApply"));
	auto *service_table =
		make_lines_table(kopf_group, QStringLiteral("tbServicePreviewTable"), fontMetrics().height() * 10);

	kopf_layout->addWidget(lbl_service_select);
	kopf_layout->addWidget(service_combo);
	kopf_layout->addWidget(lbl_service_preview);
	kopf_layout->addLayout(kopf_fields_row);
	kopf_layout->addWidget(service_table);
	const ApplyOptions service_opts = make_apply_options(kopf_group, kopf_layout);
	kopf_layout->addWidget(service_apply_btn);
	kopf_group->setVisible(false);

	google_panel_layout->addWidget(google_info);
	google_panel_layout->addWidget(lbl_form_id);
	google_panel_layout->addWidget(edit_form_id);
	google_panel_layout->addWidget(lbl_token_path);
	google_panel_layout->addWidget(edit_token_path);
	google_panel_layout->addWidget(api_btn);

	google_layout->addWidget(lbl_source);
	google_layout->addWidget(source_combo);
	google_layout->addWidget(generic_panel);
	google_layout->addWidget(google_panel);
	google_layout->addWidget(status_lbl);
	google_layout->addWidget(url_preview_group);
	// Einreichungs-/Kopfdaten-Auswahl bleibt quellenunabhängig sichtbar: auch
	// Formular-Exporte aus dem Datei-Import landen hier.
	google_layout->addWidget(kopf_group);
	page_url->addWidget(google_group);
	page_url->addStretch(1);

	auto show_source = [this, source_combo, generic_panel, google_panel, url_preview_group](int idx) {
		const QString key = source_combo->itemData(idx).toString();
		const bool generic = key != QStringLiteral("google");
		generic_panel->setVisible(generic);
		google_panel->setVisible(!generic);
		if (!generic)
			url_preview_group->setVisible(false);
		const std::string key_s = key.toStdString();
		if (state_.settings.url_source != key_s) {
			state_.settings.url_source = key_s;
			save_state();
		}
	};
	{
		const QSignalBlocker block(source_combo);
		source_combo->setCurrentIndex(effective_url_source(state_.settings) == "google" ? 1 : 0);
	}
	generic_panel->setVisible(source_combo->currentIndex() == 0);
	google_panel->setVisible(source_combo->currentIndex() == 1);
	connect(source_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg, show_source);

	ui.url_edit = url_edit;
	ui.key_edit = key_edit;
	ui.url_fetch_btn = url_fetch_btn;
	ui.url_preview_group = url_preview_group;
	ui.url_table = url_table;
	ui.url_apply_btn = url_apply_btn;
	ui.url_opts = url_opts;
	ui.service_opts = service_opts;
	ui.service_table = service_table;
	ui.edit_form_id = edit_form_id;
	ui.api_btn = api_btn;
	ui.status_lbl = status_lbl;
	ui.kopf_group = kopf_group;
	ui.service_combo = service_combo;
	ui.lbl_service_preview = lbl_service_preview;
	ui.kopf_fields_box = kopf_fields_box;
	ui.kopf_fields_layout = kopf_fields_layout;
	ui.kopf_edit_btn = kopf_edit_btn;
	ui.service_apply_btn = service_apply_btn;
}

void TextboxDock::build_import_file_page(QDialog &dlg, QVBoxLayout *page_file, ImportDialogUi &ui)
{
	// Seite „Datei-Import“: Button vollbreit + Hinweis + Status + Vorschau (generische Dateien)
	auto *csv_btn = new QPushButton(QStringLiteral("Datei importieren …"), &dlg);
	csv_btn->setObjectName(QStringLiteral("tbBtnCsvImport"));
	auto *csv_hint = new QLabel(
		QStringLiteral(
			"Tabellen (CSV, TSV, XLSX, ZIP), JSON, Text/Markdown sowie PDF/DOCX (Text über MarkItDown, "
			"ohne AI), je Eintrag eine Karte. Dokumente mit AI auswerten: Seite „AI-Import“."),
		&dlg);
	tb_mark_hint(csv_hint);
	csv_hint->setWordWrap(true);
	/* Status des Datei-Imports auf der eigenen Seite; die Einreichungs-/
	 * Kopfdaten-Auswahl danach liegt (wie beim URL-Import) unter „Daten von URL“. */
	auto *file_status_lbl = new QLabel(&dlg);
	file_status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	file_status_lbl->setWordWrap(true);
	auto *file_preview_group = new QGroupBox(QStringLiteral("Vorschau"), &dlg);
	auto *file_preview_layout = new QVBoxLayout(file_preview_group);
	file_preview_layout->setContentsMargins(10, 14, 10, 10);
	file_preview_layout->setSpacing(8);
	auto *file_table =
		make_lines_table(file_preview_group, QStringLiteral("tbFilePreviewTable"), fontMetrics().height() * 10);
	auto *file_apply_btn = new QPushButton(QStringLiteral("In Karten übernehmen"), file_preview_group);
	file_apply_btn->setObjectName(QStringLiteral("tbBtnFileApply"));
	file_preview_layout->addWidget(file_table);
	ui.file_opts = make_apply_options(file_preview_group, file_preview_layout);
	file_preview_layout->addWidget(file_apply_btn);
	file_preview_group->setVisible(false);

	page_file->addWidget(csv_btn);
	page_file->addWidget(csv_hint);
	page_file->addWidget(file_status_lbl);
	page_file->addWidget(file_preview_group);
	page_file->addStretch(1);
	ui.file_preview_group = file_preview_group;
	ui.file_table = file_table;
	ui.file_apply_btn = file_apply_btn;
	ui.csv_btn = csv_btn;
	ui.file_status_lbl = file_status_lbl;
}

void TextboxDock::build_import_ai_page(QDialog &dlg, QVBoxLayout *page_ai, ImportDialogUi &ui)
{
	// Gruppe 3 (M5 D3): AI-Import (PDF/Dokument)
	auto *ai_group = new QGroupBox(QStringLiteral("AI-Import (PDF/Dokument)"), &dlg);
	ai_group->setObjectName(QStringLiteral("tbAiImportGroup"));
	auto *ai_layout = new QVBoxLayout(ai_group);
	ai_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	ai_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);
	ai_group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

	auto *lbl_ai_file = new QLabel(QStringLiteral("Dokument (PDF / DOCX)"), ai_group);
	lbl_ai_file->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *ai_file_row = new QHBoxLayout();
	ai_file_row->setSpacing(tb_dialog_metrics::kCompactSpacing);
	auto *ai_file_edit = new QLineEdit(ai_group);
	ai_file_edit->setObjectName(QStringLiteral("tbAiFilePath"));
	ai_file_edit->setPlaceholderText(QStringLiteral("PDF- oder DOCX-Datei auswählen …"));
	ai_file_edit->setAccessibleName(QStringLiteral("AI-Import-Dokumentpfad"));
	auto *ai_file_btn = new QPushButton(QStringLiteral("Datei wählen …"), ai_group);
	ai_file_btn->setObjectName(QStringLiteral("tbBtnAiFilePick"));
	ai_file_row->addWidget(ai_file_edit, 1);
	ai_file_row->addWidget(ai_file_btn);
	ai_layout->addWidget(lbl_ai_file);
	ai_layout->addLayout(ai_file_row);

	// Anbieter, Basis-URL, Key und Modell kommen aus den Einstellungen (Tab „AI-Import“).
	const std::string provider_id = effective_ai_provider(state_.settings);
	const textbox_ai::ProviderInfo &pinfo = textbox_ai::provider_or_default(provider_id);
	const AiProviderSettings pset = ai_provider_settings(state_.settings, pinfo.id);
	const QString pname = QString::fromUtf8(pinfo.display_name);

	auto *ai_key_box = new QWidget(ai_group);
	auto *ai_key_box_layout = new QVBoxLayout(ai_key_box);
	ai_key_box_layout->setContentsMargins(0, 0, 0, 0);
	ai_key_box_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);
	auto *lbl_ai_key = new QLabel(QStringLiteral("API-Key (%1)").arg(pname), ai_key_box);
	lbl_ai_key->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *ai_key_row = new QHBoxLayout();
	ai_key_row->setSpacing(tb_dialog_metrics::kCompactSpacing);
	const textbox_ai::KeyResolution key_res = textbox_ai::resolve_api_key(pinfo, pset.key_path, pset.base_url);
	const std::string prefilled_key = key_res.key;
	auto *ai_key_edit = new QLineEdit(QString::fromUtf8(prefilled_key.c_str()), ai_key_box);
	ai_key_edit->setObjectName(QStringLiteral("tbAiApiKey"));
	ai_key_edit->setEchoMode(QLineEdit::Password);
	ai_key_edit->setAccessibleName(QStringLiteral("%1 API-Key").arg(pname));
	ai_key_edit->setPlaceholderText(
		pinfo.key_required ? QStringLiteral("%1 API-Key (leer = Offline-Analyse, ungenau)").arg(pname)
				   : QStringLiteral("optional"));
	/* Ui4: kein Auge-Emoji — natives Text-Toggle (OBS-Style: Text, kein Glyph). */
	auto *ai_key_toggle = new QPushButton(QStringLiteral("Key zeigen"), ai_key_box);
	ai_key_toggle->setObjectName(QStringLiteral("tbBtnAiKeyToggle"));
	ai_key_toggle->setToolTip(QStringLiteral("API-Key ein-/ausblenden"));
	ai_key_row->addWidget(ai_key_edit, 1);
	ai_key_row->addWidget(ai_key_toggle);
	ai_key_box_layout->addWidget(lbl_ai_key);
	ai_key_box_layout->addLayout(ai_key_row);
	ai_key_box->setVisible(pinfo.key_supported);
	ai_layout->addWidget(ai_key_box);

	connect(ai_key_toggle, &QPushButton::clicked, &dlg, [ai_key_edit, ai_key_toggle]() {
		const bool now_visible = ai_key_edit->echoMode() != QLineEdit::Password;
		ai_key_edit->setEchoMode(now_visible ? QLineEdit::Password : QLineEdit::Normal);
		ai_key_toggle->setText(now_visible ? QStringLiteral("Key zeigen") : QStringLiteral("Key verbergen"));
	});

	// Master-Prompt und Modell kommen aus den Einstellungen (Tab „AI-Import“).
	QString prompt_info;
	if (state_.settings.ai_prompt_file.empty()) {
		prompt_info = QStringLiteral("Master-Prompt: neutrale Standardanweisung");
	} else {
		prompt_info = QStringLiteral("Master-Prompt: %1")
				      .arg(QString::fromUtf8(std::filesystem::u8path(state_.settings.ai_prompt_file)
								     .filename()
								     .u8string()
								     .c_str()));
	}
	const std::string eff_model = textbox_ai::effective_model(pinfo, pset.model);
	prompt_info += QStringLiteral(" · Anbieter: %1 · Modell: %2")
			       .arg(pname, eff_model == textbox_ai::kModelAutoFree
						   ? QStringLiteral("automatisch (kostenlos)")
						   : (eff_model.empty() ? QStringLiteral("erstes Modell des Servers")
									: QString::fromUtf8(eff_model.c_str())));
	auto *ai_prompt_lbl =
		new QLabel(prompt_info + QStringLiteral(" — ändern unter Einstellungen › AI-Import."), ai_group);
	tb_mark_hint(ai_prompt_lbl);
	ai_prompt_lbl->setWordWrap(true);
	if (!state_.settings.ai_prompt_file.empty())
		ai_prompt_lbl->setToolTip(QString::fromUtf8(state_.settings.ai_prompt_file.c_str()));
	ai_layout->addWidget(ai_prompt_lbl);

	auto *ai_start_btn = new QPushButton(QStringLiteral("Starten"), ai_group);
	ai_start_btn->setObjectName(QStringLiteral("tbBtnAiStart"));
	ai_layout->addWidget(ai_start_btn);

	const bool needs_key = pinfo.key_required;
	auto *ai_status_lbl = new QLabel(ai_group);
	if (needs_key && prefilled_key.empty()) {
		ai_status_lbl->setText(QStringLiteral("Kein API-Key – Offline-Analyse ohne AI (ungenau)") +
				       (key_res.err.empty()
						? QString()
						: QStringLiteral(" (%1)").arg(QString::fromUtf8(key_res.err.c_str()))));
	} else {
		ai_status_lbl->setText(key_res.source.empty()
					       ? QStringLiteral("Bereit für AI-Import.")
					       : QStringLiteral("Bereit für AI-Import (Key aus %1).")
							 .arg(QString::fromUtf8(key_res.source.c_str())));
	}
	ai_status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	ai_status_lbl->setWordWrap(true);
	ai_layout->addWidget(ai_status_lbl);

	connect(ai_key_edit, &QLineEdit::textChanged, &dlg, [ai_status_lbl, needs_key](const QString &txt) {
		if (needs_key && txt.trimmed().isEmpty()) {
			ai_status_lbl->setText(QStringLiteral("Kein API-Key – Offline-Analyse ohne AI (ungenau)"));
		} else {
			ai_status_lbl->setText(QStringLiteral("Bereit für AI-Import."));
		}
	});

	// AI-Preview-Box (Tabelle + Quellen-Label + Übernehmen)
	auto *ai_preview_group = new QGroupBox(QStringLiteral("Vorschau"), ai_group);
	auto *ai_preview_layout = new QVBoxLayout(ai_preview_group);
	ai_preview_layout->setContentsMargins(10, 14, 10, 10);
	ai_preview_layout->setSpacing(8);

	auto *ai_source_lbl = new QLabel(ai_preview_group);
	ai_source_lbl->setObjectName(QStringLiteral("tbAiSourceLabel"));
	ai_source_lbl->setWordWrap(true);

	auto *ai_table =
		make_lines_table(ai_preview_group, QStringLiteral("tbAiPreviewTable"), fontMetrics().height() * 10);

	auto *ai_apply_btn = new QPushButton(QStringLiteral("Übernehmen"), ai_preview_group);
	ai_apply_btn->setObjectName(QStringLiteral("tbBtnAiApply"));

	ai_preview_layout->addWidget(ai_source_lbl);
	ai_preview_layout->addWidget(ai_table);
	ui.ai_opts = make_apply_options(ai_preview_group, ai_preview_layout);
	ai_preview_layout->addWidget(ai_apply_btn);
	ai_preview_group->setVisible(false);
	ai_layout->addWidget(ai_preview_group);

	page_ai->addWidget(ai_group);
	page_ai->addStretch(1);
	ui.ai_file_edit = ai_file_edit;
	ui.ai_file_btn = ai_file_btn;
	ui.ai_key_edit = ai_key_edit;
	ui.ai_prompt_lbl = ai_prompt_lbl;
	ui.ai_start_btn = ai_start_btn;
	ui.ai_status_lbl = ai_status_lbl;
	ui.ai_preview_group = ai_preview_group;
	ui.ai_source_lbl = ai_source_lbl;
	ui.ai_table = ai_table;
	ui.ai_apply_btn = ai_apply_btn;
}

void TextboxDock::make_import_service_views(ImportDialogUi &ui)
{
	QComboBox *service_combo = ui.service_combo;
	QLabel *lbl_service_preview = ui.lbl_service_preview;
	QWidget *kopf_fields_box = ui.kopf_fields_box;
	QVBoxLayout *kopf_fields_layout = ui.kopf_fields_layout;
	auto pending_ai_res = std::make_shared<textbox_ai::AiResult>();
	auto loaded_services = std::make_shared<std::vector<textbox_import::TextboxService>>();

	auto get_service_fields =
		[](const textbox_import::TextboxService &svc) -> std::vector<std::pair<std::string, std::string>> {
		if (!svc.fields.empty())
			return svc.fields;
		std::vector<std::pair<std::string, std::string>> fb;
		if (!svc.zeitstempel.empty())
			fb.emplace_back("Zeitstempel", svc.zeitstempel);
		if (!svc.woche.empty())
			fb.emplace_back("Woche", svc.woche);
		if (!svc.tag.empty())
			fb.emplace_back("Tag", svc.tag);
		if (!svc.verantwortlich.empty())
			fb.emplace_back("Verantwortlich", svc.verantwortlich);
		return fb;
	};

	auto collect_all_field_names = [loaded_services, get_service_fields]() -> std::vector<std::string> {
		std::vector<std::string> names;
		for (const auto &svc : *loaded_services) {
			for (const auto &kv : get_service_fields(svc)) {
				if (!kv.first.empty() &&
				    std::find(names.begin(), names.end(), kv.first) == names.end()) {
					names.push_back(kv.first);
				}
			}
		}
		return names;
	};

	auto get_selected_fields_for_service =
		[this, get_service_fields, collect_all_field_names](
			const textbox_import::TextboxService &svc) -> std::vector<std::pair<std::string, std::string>> {
		const auto all_svc_fields = get_service_fields(svc);
		const auto &cfg = state_.settings.kopf_fields;
		if (cfg.empty())
			return all_svc_fields;
		const auto all_names = collect_all_field_names();
		bool any_match = false;
		for (const auto &n : all_names) {
			if (std::find(cfg.begin(), cfg.end(), n) != cfg.end()) {
				any_match = true;
				break;
			}
		}
		if (!any_match)
			return all_svc_fields;
		std::vector<std::pair<std::string, std::string>> out;
		for (const auto &kv : all_svc_fields) {
			if (std::find(cfg.begin(), cfg.end(), kv.first) != cfg.end())
				out.push_back(kv);
		}
		return out;
	};

	auto format_service_joined =
		[get_selected_fields_for_service](const textbox_import::TextboxService &svc) -> QString {
		const auto sel = get_selected_fields_for_service(svc);
		QStringList parts;
		for (const auto &kv : sel) {
			parts.append(QStringLiteral("%1: %2").arg(QString::fromUtf8(kv.first.c_str()),
								  QString::fromUtf8(kv.second.c_str())));
		}
		return parts.join(QStringLiteral(" · "));
	};

	// Aktualisiert die dynamischen Kopfdaten-Labels für die gewählte Einreichung.
	auto update_kopf_labels = [kopf_fields_box, kopf_fields_layout,
				   get_selected_fields_for_service](const textbox_import::TextboxService &svc) {
		while (QLayoutItem *it = kopf_fields_layout->takeAt(0)) {
			if (QWidget *w = it->widget())
				delete w;
			delete it;
		}
		const auto sel = get_selected_fields_for_service(svc);
		for (const auto &kv : sel) {
			auto *lbl = new QLabel(QStringLiteral("%1: %2").arg(QString::fromUtf8(kv.first.c_str()),
									    QString::fromUtf8(kv.second.c_str())),
					       kopf_fields_box);
			lbl->setWordWrap(true);
			kopf_fields_layout->addWidget(lbl);
		}
	};

	auto refresh_services_view = [loaded_services, service_combo, lbl_service_preview, format_service_joined,
				      update_kopf_labels](int keep_index = 0) {
		if (loaded_services->empty())
			return;
		const int clamped_idx = std::clamp(keep_index, 0, static_cast<int>(loaded_services->size()) - 1);
		{
			const QSignalBlocker blocker(service_combo);
			service_combo->clear();
			QStringList preview_lines;
			for (const auto &svc : *loaded_services) {
				const QString joined = format_service_joined(svc);
				service_combo->addItem(joined.isEmpty() ? QStringLiteral("—") : joined);
				const std::size_t n_entries = count_service_blocks(svc);
				if (joined.isEmpty()) {
					preview_lines.append(QStringLiteral("• %1").arg(tb::logic::count_noun(
						n_entries, QStringLiteral("Eintrag"), QStringLiteral("Einträge"))));
				} else {
					preview_lines.append(
						QStringLiteral("• %1 · %2")
							.arg(joined)
							.arg(tb::logic::count_noun(n_entries, QStringLiteral("Eintrag"),
										   QStringLiteral("Einträge"))));
				}
			}
			service_combo->setCurrentIndex(clamped_idx);
			lbl_service_preview->setText(preview_lines.join(QLatin1Char('\n')));
		}
		update_kopf_labels((*loaded_services)[static_cast<std::size_t>(clamped_idx)]);
	};
	ui.pending_ai_res = pending_ai_res;
	ui.loaded_services = loaded_services;
	ui.collect_all_field_names = collect_all_field_names;
	ui.format_service_joined = format_service_joined;
	ui.update_kopf_labels = update_kopf_labels;
	ui.refresh_services_view = refresh_services_view;
	// Titel aus der Nachschlagetabelle schon in der Vorschau ergänzen, damit sie
	// sichtbar und korrigierbar sind, bevor sie auf den Karten landen.
	ui.fill_service_table = [this, loaded_services, service_table = ui.service_table](int idx) {
		if (idx < 0 || static_cast<std::size_t>(idx) >= loaded_services->size())
			return;
		std::vector<textbox_ai::AiPoint> pts = service_lines((*loaded_services)[static_cast<std::size_t>(idx)]);
		const auto ref_table = load_reference_table(state_.settings.referenz_path);
		if (!ref_table.empty())
			textbox_ai::enrich_titles_from_reference(pts, ref_table);
		fill_lines_table(service_table, ai_points_to_lines(pts));
	};
}

void TextboxDock::wire_import_services(QDialog &dlg, const ImportDialogUi &ui)
{
	QLabel *status_lbl = ui.status_lbl;
	QComboBox *service_combo = ui.service_combo;
	QPushButton *kopf_edit_btn = ui.kopf_edit_btn;
	QPushButton *service_apply_btn = ui.service_apply_btn;
	QLineEdit *ai_file_edit = ui.ai_file_edit;
	QPushButton *ai_file_btn = ui.ai_file_btn;
	const auto loaded_services = ui.loaded_services;
	const auto collect_all_field_names = ui.collect_all_field_names;
	const auto format_service_joined = ui.format_service_joined;
	const auto update_kopf_labels = ui.update_kopf_labels;
	const auto refresh_services_view = ui.refresh_services_view;
	connect(kopf_edit_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, service_combo, collect_all_field_names, refresh_services_view]() {
			const auto all_names = collect_all_field_names();
			QDialog edit_dlg(&dlg);
			edit_dlg.setProperty("tbPluginDialog",
					     true); // Palette-Refresh: bei OBS-Design-Wechsel neu zeichnen
			edit_dlg.setObjectName(QStringLiteral("tbKopfEditDialog"));
			edit_dlg.setWindowTitle(QStringLiteral("Kopfdaten-Felder auswählen"));
			edit_dlg.setMinimumWidth(fontMetrics().averageCharWidth() * 30);

			auto *lay = new QVBoxLayout(&edit_dlg);
			lay->setContentsMargins(14, 14, 14, 14);
			lay->setSpacing(8);

			const auto &cfg = state_.settings.kopf_fields;
			bool has_overlap = false;
			for (const auto &n : all_names) {
				if (std::find(cfg.begin(), cfg.end(), n) != cfg.end()) {
					has_overlap = true;
					break;
				}
			}

			std::vector<std::pair<std::string, QCheckBox *>> checks;
			for (const auto &n : all_names) {
				auto *cb = new QCheckBox(QString::fromUtf8(n.c_str()), &edit_dlg);
				const bool checked = cfg.empty() || !has_overlap ||
						     (std::find(cfg.begin(), cfg.end(), n) != cfg.end());
				cb->setChecked(checked);
				lay->addWidget(cb);
				checks.emplace_back(n, cb);
			}

			/* QDialogButtonBox: plattform-native Reihenfolge (Windows OK|Abbrechen,
			 * macOS Abbrechen|OK) und OK als Default-Button (Enter bestaetigt). */
			auto *btn_box =
				new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &edit_dlg);
			auto *ok_btn = btn_box->button(QDialogButtonBox::Ok);
			ok_btn->setText(QStringLiteral("OK"));
			ok_btn->setObjectName(QStringLiteral("tbBtnKopfEditOk"));
			ok_btn->setDefault(true);
			auto *cancel_btn = btn_box->button(QDialogButtonBox::Cancel);
			cancel_btn->setText(QStringLiteral("Abbrechen"));
			cancel_btn->setObjectName(QStringLiteral("tbBtnKopfEditCancel"));
			lay->addWidget(btn_box);

			connect(btn_box, &QDialogButtonBox::accepted, &edit_dlg, &QDialog::accept);
			connect(btn_box, &QDialogButtonBox::rejected, &edit_dlg, &QDialog::reject);

			if (edit_dlg.exec() == QDialog::Accepted) {
				std::vector<std::string> chosen;
				for (const auto &pr : checks) {
					if (pr.second->isChecked())
						chosen.push_back(pr.first);
				}
				state_.settings.kopf_fields = std::move(chosen);
				save_state();
				refresh_services_view(service_combo->currentIndex());
				set_dock_status(QStringLiteral("Kopfdaten-Felder gespeichert"), false);
			}
		});

	const auto fill_service_table = ui.fill_service_table;
	connect(service_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg,
		[loaded_services, update_kopf_labels, fill_service_table](int idx) {
			if (idx >= 0 && static_cast<std::size_t>(idx) < loaded_services->size()) {
				update_kopf_labels((*loaded_services)[static_cast<std::size_t>(idx)]);
				fill_service_table(idx);
			}
		});

	connect(service_apply_btn, &QPushButton::clicked, &dlg,
		[this, service_combo, loaded_services, status_lbl, format_service_joined,
		 service_table = ui.service_table, opts = ui.service_opts]() {
			const int idx = service_combo->currentIndex();
			if (idx < 0 || static_cast<std::size_t>(idx) >= loaded_services->size())
				return;
			const auto &svc = (*loaded_services)[static_cast<std::size_t>(idx)];
			const ImportPlacement placement = placement_of(opts);
			const auto lines = table_lines(service_table);
			if (!apply_import_lines(lines, placement))
				return;
			// Der Dialog bleibt offen (weitere Einreichung wählbar): Bereich an die neue Kartenzahl anpassen.
			prepare_apply_options(opts, state_.cards.size());
			const QString joined = format_service_joined(svc);
			const QString msg = (joined.isEmpty() ? QStringLiteral("Übernommen")
							      : QStringLiteral("Übernommen: %1").arg(joined)) +
					    placement_suffix(placement);
			status_lbl->setText(msg);
			set_dock_status(msg, false);
		});

	connect(ai_file_btn, &QPushButton::clicked, &dlg, [&dlg, ai_file_edit]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Dokument auswählen"), ai_file_edit->text(),
			QStringLiteral("Dokumente (*.pdf *.docx);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty()) {
			ai_file_edit->setText(chosen);
		}
	});
}

void TextboxDock::make_import_handlers(ImportDialogUi &ui)
{
	QLabel *status_lbl = ui.status_lbl;
	QWidget *kopf_group = ui.kopf_group;
	QLabel *file_status_lbl = ui.file_status_lbl;
	QLabel *error_lbl = ui.error_lbl;
	const auto loaded_services = ui.loaded_services;
	const auto refresh_services_view = ui.refresh_services_view;
	const auto self_ptr = ui.self_ptr;
	const auto cancel = ui.cancel;
	const auto fill_service_table = ui.fill_service_table;
	const ApplyOptions service_opts = ui.service_opts;
	// Einreichungen erst als Vorschau zeigen; übernommen wird per Button (wie bei den
	// anderen Quellen), damit Korrekturen und „Ab Karte“ greifen.
	auto handle_success = [cancel, self_ptr, kopf_group, loaded_services, refresh_services_view, status_lbl,
			       file_status_lbl, error_lbl, fill_service_table,
			       service_opts](const textbox_import::TextboxImportResult &res,
					     const QString &source_name = QString()) {
		if (*cancel || !self_ptr)
			return;

		loaded_services->clear();
		if (!res.services.empty()) {
			*loaded_services = res.services;
		} else {
			textbox_import::TextboxService fallback_svc = res.service;
			if (fallback_svc.punkte.empty()) {
				fallback_svc.woche = res.woche;
				fallback_svc.tag = res.tag;
				fallback_svc.verantwortlich = res.verantwortlich;
				fallback_svc.zeitstempel = res.zeitstempel;
				fallback_svc.punkte = res.punkte;
			}
			loaded_services->push_back(std::move(fallback_svc));
		}

		refresh_services_view(0);
		fill_service_table(0);
		prepare_apply_options(service_opts, self_ptr->state_.cards.size());
		kopf_group->setVisible(true);
		error_lbl->clear();
		error_lbl->setVisible(false);
		const std::size_t svc_count = loaded_services->size();
		const QString count_str = tb::logic::count_noun(svc_count, QStringLiteral("Einreichung"),
								QStringLiteral("Einreichungen")) +
					  QStringLiteral(" gefunden");
		const QString msg =
			source_name.isEmpty()
				? QStringLiteral("%1 — Vorschau: %2 — prüfen und „In Karten übernehmen“.")
					  .arg(count_str)
					  .arg(tb::logic::count_noun(service_lines(loaded_services->front()).size(),
								     QStringLiteral("Eintrag"),
								     QStringLiteral("Einträge")))
				: QStringLiteral("%1 — Vorschau: %2 (Quelle: %3)")
					  .arg(count_str)
					  .arg(tb::logic::count_noun(service_lines(loaded_services->front()).size(),
								     QStringLiteral("Eintrag"),
								     QStringLiteral("Einträge")))
					  .arg(source_name);
		status_lbl->setText(msg);
		if (!source_name.isEmpty())
			file_status_lbl->setText(
				msg + QStringLiteral(" — Einreichung wählen und übernehmen unter „Daten von URL“."));
		self_ptr->set_dock_status(msg, false);
	};

	// Nur die Seite des Jobs bekommt die Meldung; sonst stand ein URL-Fehler noch
	// auf der Datei-Seite (und umgekehrt), obwohl dort nichts schiefging.
	auto handle_error = [cancel, self_ptr, error_lbl](const std::string &err_msg, QLabel *page_lbl) {
		if (*cancel || !self_ptr)
			return;
		const QString qerr = QString::fromUtf8(err_msg.c_str());
		error_lbl->setText(qerr);
		error_lbl->setVisible(true);
		if (page_lbl)
			page_lbl->setText(qerr);
		self_ptr->set_dock_status(qerr, true);
	};
	ui.handle_success = handle_success;
	ui.handle_error = handle_error;
}

void TextboxDock::wire_import_ai(QDialog &dlg, const ImportDialogUi &ui)
{
	const auto pending_ai_res = ui.pending_ai_res;
	QPushButton *api_btn = ui.api_btn;
	QPushButton *csv_btn = ui.csv_btn;
	QLineEdit *ai_file_edit = ui.ai_file_edit;
	QLineEdit *ai_key_edit = ui.ai_key_edit;
	QPushButton *ai_start_btn = ui.ai_start_btn;
	QLabel *ai_status_lbl = ui.ai_status_lbl;
	QGroupBox *ai_preview_group = ui.ai_preview_group;
	QPushButton *ai_apply_btn = ui.ai_apply_btn;
	QLabel *error_lbl = ui.error_lbl;
	connect(ai_start_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, ui, api_btn, csv_btn, ai_start_btn, ai_file_edit, ai_key_edit, ai_status_lbl, error_lbl,
		 ai_preview_group]() {
			QString doc_file = ai_file_edit->text().trimmed();
			if (doc_file.isEmpty()) {
				doc_file = QFileDialog::getOpenFileName(
					&dlg, QStringLiteral("Dokument auswählen"), QString(),
					QStringLiteral("Dokumente (*.pdf *.docx);;Alle Dateien (*.*)"), nullptr,
					dialog_options());
				if (doc_file.isEmpty())
					return;
				ai_file_edit->setText(doc_file);
			}

			// Prompt-Datei bei jedem Start frisch lesen (Änderungen ohne Neustart wirksam);
			// eine gesetzte, aber unlesbare Datei bricht ab statt still neutral zu laufen.
			std::string prompt_err;
			const std::string user_prompt =
				textbox_ai::read_prompt_file(state_.settings.ai_prompt_file, prompt_err);
			if (!prompt_err.empty()) {
				const QString qerr = QString::fromUtf8(prompt_err.c_str());
				error_lbl->setText(qerr);
				error_lbl->setVisible(true);
				ai_status_lbl->setText(qerr);
				set_dock_status(qerr, true);
				return;
			}

			const std::string file_utf8 = doc_file.toUtf8().toStdString();
			const std::filesystem::path doc_fsp = std::filesystem::u8path(file_utf8);
			set_dock_status(QStringLiteral("AI-Import gestartet: %1")
						.arg(QString::fromUtf8(doc_fsp.filename().u8string().c_str())),
					false);
			const std::string api_key = ai_key_edit->text().trimmed().toUtf8().toStdString();
			const std::string python_exe = state_.settings.markitdown_python;
			const std::string referenz_path = state_.settings.referenz_path;

			ui.set_jobs_enabled(false);
			ai_preview_group->setVisible(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			ai_status_lbl->setText(QStringLiteral("Text aus Dokument extrahieren..."));

			start_import_ai_job(ui, file_utf8, api_key, user_prompt, python_exe, referenz_path);
		});

	connect(ai_apply_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, pending_ai_res, ai_table = ui.ai_table, opts = ui.ai_opts]() {
			if (pending_ai_res->items.empty())
				return;

			const auto lines = table_lines(ai_table);
			const ImportPlacement placement = placement_of(opts);
			const QString label_q = QString::fromUtf8(pending_ai_res->model_label.c_str());
			apply_after_close(dlg, lines, placement,
					  QStringLiteral("AI-Import: %1 (Quelle: %2)")
							  .arg(tb::logic::count_noun(lines.size(),
										     QStringLiteral("Eintrag"),
										     QStringLiteral("Einträge")))
							  .arg(label_q) +
						  placement_suffix(placement));
		});
}

void TextboxDock::start_import_ai_job(const ImportDialogUi &ui, const std::string &file_utf8,
				      const std::string &api_key, const std::string &user_prompt,
				      const std::string &python_exe, const std::string &referenz_path)
{
	const textbox_ai::ProviderInfo &pinfo = textbox_ai::provider_or_default(effective_ai_provider(state_.settings));
	const AiProviderSettings pset = ai_provider_settings(state_.settings, pinfo.id);
	const textbox_ai::AiConnection conn{pinfo.id, pset.base_url, api_key, pset.model};
	const bool use_llm = !pinfo.key_required || !api_key.empty();
	QLabel *ai_status_lbl = ui.ai_status_lbl;
	QGroupBox *ai_preview_group = ui.ai_preview_group;
	QLabel *ai_source_lbl = ui.ai_source_lbl;
	QTableWidget *ai_table = ui.ai_table;
	QLabel *error_lbl = ui.error_lbl;
	const auto pending_ai_res = ui.pending_ai_res;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto gui = ui.gui;
	const auto set_jobs_enabled = ui.set_jobs_enabled;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	const ApplyOptions ai_opts = ui.ai_opts;
	// Feldnamen für die AI aus den Zeilen der Karten (nicht fest im Code).
	const std::vector<std::string> fields = card_field_names(state_.cards);
	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, job_cancel, self_ptr, gui, set_jobs_enabled, dlg_ptr, ai_status_lbl, error_lbl,
		     ai_preview_group, ai_source_lbl, ai_table, pending_ai_res, file_utf8, user_prompt, python_exe,
		     referenz_path, conn, use_llm, ai_opts, fields]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;
		textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

		auto post_progress = [cancel, self_ptr, gui, dlg_ptr, ai_status_lbl](const std::string &msg) {
			if (*cancel)
				return;
			const QString qmsg = QString::fromUtf8(msg.c_str());
			gui->post([cancel, self_ptr, dlg_ptr, ai_status_lbl, qmsg]() {
				if (*cancel || !self_ptr || !dlg_ptr)
					return;
				ai_status_lbl->setText(qmsg);
			});
		};

		textbox_ai::AiResult ai_res;
		std::string fatal_err;
		// Der Offline-Parser rät anhand von Zeilenmustern; das muss in der Vorschau sichtbar sein.
		bool offline = false;

		try {
			std::string ext_err;
			const std::string text =
				textbox_ai::extract_document_text(file_utf8, python_exe, ext_err, job_cancel);
			if (*cancel)
				return;
			if (text.empty()) {
				throw std::runtime_error(ext_err.empty() ? "Kein Text im Dokument gefunden." : ext_err);
			}

			if (use_llm) {
				const auto &info = textbox_ai::provider_or_default(conn.provider_id);
				const std::string model_log = textbox_ai::effective_model(info, conn.model);
				blog(LOG_INFO, "[textbox] AI-Import: Anbieter %s, Modell %s", info.display_name,
				     model_log.empty() ? "(erstes Server-Modell)" : model_log.c_str());
				try {
					ai_res = textbox_ai::process_with_provider(conn, text, user_prompt,
										   referenz_path, post_progress,
										   job_cancel, fields);
					if (*cancel)
						return;
				} catch (const std::exception &llm_ex) {
					if (*cancel)
						return;
					// Grund ins Log: sonst sieht man nur "Offline-Fallback" ohne Ursache.
					blog(LOG_INFO,
					     "[textbox] AI-Import: AI fehlgeschlagen, wechsle auf Offline-Analyse (ungenau) (%s)",
					     llm_ex.what());
					post_progress(std::string(info.display_name) +
						      " nicht nutzbar – nutze Offline-Analyse (ungenau) ...");
					auto local_items = offline_document_items(text);
					if (local_items.empty())
						throw std::runtime_error(llm_ex.what());
					ai_res.items = std::move(local_items);
					ai_res.model_label = "Offline-Analyse (ungenau, AI fehlgeschlagen)";
					offline = true;
					ai_res.notice = llm_ex.what();
				}
			} else {
				blog(LOG_INFO, "[textbox] AI-Import: Kein API-Key, verwende Offline-Analyse (ungenau)");
				post_progress("Kein API-Key – Offline-Analyse ohne AI (ungenau)");
				auto local_items = offline_document_items(text);
				if (local_items.empty()) {
					throw std::runtime_error(
						"Weder API-Key vorhanden noch konnte der lokale Parser Einträge erkennen.");
				}
				ai_res.items = std::move(local_items);
				ai_res.model_label = "Offline-Analyse (ungenau, ohne API-Key)";
				offline = true;
			}

			if (*cancel)
				return;

			// Modelle antworten trotz JSON-Vorgabe gelegentlich mit **fett** in den Werten.
			for (auto &pt : ai_res.items) {
				for (std::string &v : pt.values)
					v = textbox_text::trim_str(textbox_import::strip_inline_markdown(v));
			}

			const auto ref_table = load_reference_table(referenz_path);
			if (*cancel)
				return;
			if (!ref_table.empty()) {
				textbox_ai::enrich_titles_from_reference(ai_res.items, ref_table);
			}

			if (ai_res.items.empty()) {
				throw std::runtime_error("Keine Einträge erkannt.");
			}
		} catch (const std::exception &ex) {
			fatal_err = ex.what();
		}

		if (*cancel)
			return;

		gui->post([cancel, self_ptr, dlg_ptr, set_jobs_enabled, ai_status_lbl, error_lbl, ai_preview_group,
			   ai_source_lbl, ai_table, pending_ai_res, ai_opts, offline, ai_res = std::move(ai_res),
			   fatal_err = std::move(fatal_err)]() mutable {
			if (*cancel || !self_ptr || !dlg_ptr)
				return;
			set_jobs_enabled(true);

			if (!fatal_err.empty()) {
				const QString qerr = QString::fromUtf8(fatal_err.c_str());
				error_lbl->setText(qerr);
				error_lbl->setVisible(true);
				ai_status_lbl->setText(qerr);
				self_ptr->set_dock_status(qerr, true);
				return;
			}

			*pending_ai_res = std::move(ai_res);
			const QString label_q = QString::fromUtf8(pending_ai_res->model_label.c_str());
			const QString src_tag = offline ? label_q : QStringLiteral("AI-Import (%1)").arg(label_q);
			ai_source_lbl->setText(src_tag);

			fill_lines_table(ai_table, pending_ai_res->items);
			prepare_apply_options(ai_opts, self_ptr->state_.cards.size());
			ai_preview_group->setVisible(true);
			QString ok_msg = QStringLiteral("Vorschau: %1 (%2)")
						 .arg(tb::logic::count_noun(pending_ai_res->items.size(),
									    QStringLiteral("Eintrag"),
									    QStringLiteral("Einträge")))
						 .arg(src_tag);
			if (offline && !pending_ai_res->notice.empty()) {
				// Fallback nach AI-Fehler: deutlich sagen, dass die Einträge nur geraten sind.
				ok_msg = QStringLiteral(
						 "AI fehlgeschlagen – stattdessen Offline-Analyse (ungenau) verwendet, "
						 "bitte %1 der Vorschau prüfen. Grund: %2")
						 .arg(tb::logic::count_noun(pending_ai_res->items.size(),
									    QStringLiteral("Eintrag"),
									    QStringLiteral("Einträge")))
						 .arg(QString::fromUtf8(pending_ai_res->notice.c_str()));
				self_ptr->set_dock_status(
					QStringLiteral("AI fehlgeschlagen – Offline-Analyse (ungenau) verwendet"),
					false);
			} else if (offline) {
				ok_msg += QStringLiteral(" – bitte prüfen");
			} else if (!pending_ai_res->notice.empty()) {
				ok_msg += QStringLiteral(" – Grund: %1")
						  .arg(QString::fromUtf8(pending_ai_res->notice.c_str()));
			}
			ai_status_lbl->setText(ok_msg);
		});
	}).detach();
}

void TextboxDock::wire_import_api(QDialog &dlg, const ImportDialogUi &ui)
{
	QLineEdit *edit_form_id = ui.edit_form_id;
	QPushButton *api_btn = ui.api_btn;
	QLabel *status_lbl = ui.status_lbl;
	QPushButton *csv_btn = ui.csv_btn;
	QLabel *error_lbl = ui.error_lbl;
	connect(api_btn, &QPushButton::clicked, &dlg,
		[this, ui, api_btn, csv_btn, edit_form_id, status_lbl, error_lbl]() {
			const std::string form_id = edit_form_id->text().trimmed().toUtf8().toStdString();
			state_.settings.google_form_id = form_id;
			save_state();
			if (form_id.empty()) {
				const QString msg = QStringLiteral("Bitte zuerst eine FORM-ID eintragen");
				status_lbl->setText(msg);
				error_lbl->setText(msg);
				error_lbl->setVisible(true);
				set_dock_status(msg, true);
				return;
			}

			ui.set_jobs_enabled(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			status_lbl->setText(QStringLiteral("Lade …"));

			std::filesystem::path cache_path;
			if (!state_path_.empty()) {
				std::error_code ec;
				cache_path =
					std::filesystem::u8path(state_path_).parent_path() / "google_access_token.json";
			}

			const std::filesystem::path token_path = std::filesystem::u8path(
				state_.settings.token_path.empty() ? textbox_import::default_token_path_str()
								   : state_.settings.token_path);

			start_import_api_job(ui, cache_path, token_path, form_id);
		});
}

void TextboxDock::start_import_api_job(const ImportDialogUi &ui, const std::filesystem::path &cache_path,
				       const std::filesystem::path &token_path, const std::string &form_id)
{
	const auto set_jobs_enabled = ui.set_jobs_enabled;
	const auto handle_success = ui.handle_success;
	const auto handle_error = ui.handle_error;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto gui = ui.gui;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	QLabel *status_lbl = ui.status_lbl;
	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, job_cancel, self_ptr, gui, dlg_ptr, set_jobs_enabled, cache_path, token_path, form_id,
		     handle_success, handle_error, status_lbl]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;
		// WinHTTP-Anfragen brechen bei Dialog-Schliessen/Shutdown sofort ab.
		textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

		std::string err_msg;
		auto res = textbox_import::import_from_api(&err_msg, cache_path, token_path, form_id);

		if (*cancel)
			return;

		gui->post([cancel, self_ptr, dlg_ptr, set_jobs_enabled, res = std::move(res),
			   err_msg = std::move(err_msg), handle_success, handle_error, status_lbl]() {
			if (*cancel || !self_ptr || !dlg_ptr)
				return;
			set_jobs_enabled(true);
			if (res) {
				handle_success(*res, QString());
			} else {
				handle_error(err_msg, status_lbl);
			}
		});
	}).detach();
}

void TextboxDock::apply_after_close(QDialog &dlg, const std::vector<ImportEntry> &lines,
				    const ImportPlacement &placement, const QString &done_msg)
{
	if (lines.empty())
		return;
	// Erst schließen, dann anwenden: der Neuaufbau blockierte sonst den noch sichtbaren
	// Dialog, und der Klick schien nichts zu bewirken.
	dlg.accept();
	QTimer::singleShot(0, this, [this, lines, placement, done_msg]() {
		if (apply_import_lines(lines, placement))
			set_dock_status(done_msg, false);
	});
}

bool TextboxDock::apply_import_lines(const std::vector<ImportEntry> &lines, const ImportPlacement &placement)
{
	if (lines.empty())
		return false;
	if (cancel_ && *cancel_)
		return false;
	// Ein zweites Übernehmen desselben Inhalts (Doppelklick während des Neuaufbaus) ändert
	// nichts; es darf aber den Undo-Stand nicht überschreiben, sonst wäre der erste Import
	// nicht mehr rückgängig zu machen.
	TextboxState probe = state_;
	apply_lines_to_cards(probe, lines, placement, is_standard_card);
	if (probe.cards == state_.cards) {
		blog(LOG_INFO, "[textbox] Import ohne Änderung (Karten bereits auf diesem Stand)");
		return true;
	}
	// Der Neuaufbau aller Karten dauert bei vielen Karten Sekunden; ohne Rückmeldung
	// wirkte der erste Klick wirkungslos.
	QGuiApplication::setOverrideCursor(Qt::WaitCursor);
	struct CursorGuard {
		~CursorGuard() { QGuiApplication::restoreOverrideCursor(); }
	} cursor_guard;
	QElapsedTimer timer;
	timer.start();
	// Ein Snapshot vor dem ganzen Import: Rückgängig nimmt ihn in einem Schritt zurück,
	// auch neu angelegte Karten.
	capture_undo_snapshot();
	const std::vector<TextboxCard> before = state_.cards;
	apply_lines_to_cards(state_, lines, placement, is_standard_card);
	save_state();
	// Nur geaenderte und neue Karten anfassen: der Neuaufbau aller Karten-Widgets
	// kostete bei vielen Karten Sekunden, obwohl ein Import meist wenige betrifft.
	const tb::logic::CardListDiff diff = tb::logic::diff_card_list(before, state_.cards);
	std::vector<std::size_t> touched = diff.changed;
	touched.insert(touched.end(), diff.added.begin(), diff.added.end());
	if (diff.structural) {
		touched.clear();
		for (std::size_t i = 0; i < state_.cards.size(); ++i)
			touched.push_back(i);
	}
	for (std::size_t i : touched) {
		if (cancel_ && *cancel_)
			return false;
		textbox_scene::update_everywhere(state_.cards[i], false, state_.settings);
	}
	if (diff.structural) {
		rebuild_rows();
	} else {
		for (std::size_t i : diff.changed) {
			rebuild_card(state_.cards[i].id);
			update_search_entry(state_.cards[i].id);
		}
		for (std::size_t i : diff.added)
			create_row_item(state_.cards[i]);
		if (!diff.added.empty()) {
			update_card_list_height();
			refresh_top_row();
		}
	}
	blog(LOG_INFO, "[textbox] Import übernommen: %zu Einträge ab Karte %zu%s, %zu Karte(n) neu gebaut (%lld ms)",
	     lines.size(), placement.start + 1, placement.clear_rest ? ", restliche Karten geleert" : "",
	     diff.structural ? state_.cards.size() : touched.size(), static_cast<long long>(timer.elapsed()));
	return true;
}

void TextboxDock::wire_import_url(QDialog &dlg, const ImportDialogUi &ui)
{
	QLineEdit *url_edit = ui.url_edit;
	QPushButton *url_fetch_btn = ui.url_fetch_btn;
	QPushButton *url_apply_btn = ui.url_apply_btn;
	QLabel *status_lbl = ui.status_lbl;
	QLabel *error_lbl = ui.error_lbl;
	QGroupBox *url_preview_group = ui.url_preview_group;

	connect(url_fetch_btn, &QPushButton::clicked, &dlg,
		[this, ui, url_edit, status_lbl, error_lbl, url_preview_group]() {
			const std::string url = url_edit->text().trimmed().toUtf8().toStdString();
			if (state_.settings.data_url != url) {
				state_.settings.data_url = url;
				save_state();
			}
			const std::string key_path = ui.key_edit->text().trimmed().toUtf8().toStdString();
			if (state_.settings.data_url_key_file != key_path) {
				state_.settings.data_url_key_file = key_path;
				save_state();
			}
			if (url.empty()) {
				const QString msg = QStringLiteral("Bitte zuerst eine URL eintragen.");
				status_lbl->setText(msg);
				error_lbl->setText(msg);
				error_lbl->setVisible(true);
				set_dock_status(msg, true);
				return;
			}
			ui.set_jobs_enabled(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			url_preview_group->setVisible(false);
			// Schlüssel erst hier lesen (nie gespeichert oder geloggt).
			std::string secret;
			if (!key_path.empty()) {
				std::string key_err;
				secret = textbox_import::read_secret_file(std::filesystem::u8path(key_path), &key_err);
				if (secret.empty()) {
					ui.set_jobs_enabled(true);
					ui.handle_error(key_err.empty() ? std::string("Schlüsseldatei nicht lesbar.")
									: key_err,
							status_lbl);
					return;
				}
			}
			status_lbl->setText(QStringLiteral("Lade …"));
			start_import_url_job(ui, url, secret);
		});

	connect(url_apply_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, url_table = ui.url_table, opts = ui.url_opts]() {
			const auto lines = table_lines(url_table);
			const ImportPlacement placement = placement_of(opts);
			apply_after_close(dlg, lines, placement,
					  QStringLiteral("URL-Import: %1 übernommen")
							  .arg(tb::logic::count_noun(lines.size(),
										     QStringLiteral("Eintrag"),
										     QStringLiteral("Einträge"))) +
						  placement_suffix(placement));
		});
}

void TextboxDock::start_import_url_job(const ImportDialogUi &ui, const std::string &url, const std::string &secret)
{
	const auto handle_success = ui.handle_success;
	QLabel *status_lbl = ui.status_lbl;
	QGroupBox *url_preview_group = ui.url_preview_group;
	QTableWidget *url_table = ui.url_table;
	const auto pending_url = ui.pending_url;
	const auto set_jobs_enabled = ui.set_jobs_enabled;
	const auto handle_error = ui.handle_error;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto gui = ui.gui;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	const ApplyOptions url_opts = ui.url_opts;
	std::thread([cancel, job_cancel, self_ptr, gui, dlg_ptr, set_jobs_enabled, handle_error, status_lbl,
		     url_preview_group, url_table, pending_url, url, secret, url_opts, handle_success]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;
		textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

		std::string err_msg;
		textbox_import::GenericImport gi;
		textbox_import::TextboxImportResult form;
		bool is_form = false;
		bool ok = false;
		std::string service;
		if (auto fetched = textbox_import::fetch_url(url, &err_msg, secret)) {
			service = fetched->service;
			ok = textbox_import::parse_fetched(*fetched, form, gi, is_form, &err_msg) ==
			     textbox_import::ImportError::None;
		}
		if (*cancel)
			return;

		gui->post([cancel, self_ptr, dlg_ptr, set_jobs_enabled, handle_error, handle_success, status_lbl,
			   url_preview_group, url_table, pending_url, url_opts, ok, is_form, gi = std::move(gi),
			   form = std::move(form), service = std::move(service),
			   err_msg = std::move(err_msg)]() mutable {
			if (*cancel || !self_ptr || !dlg_ptr)
				return;
			set_jobs_enabled(true);
			if (!ok) {
				handle_error(err_msg.empty() ? "Keine Einträge gefunden." : err_msg, status_lbl);
				return;
			}
			if (is_form) {
				// Formular-Tabelle: Einreichung wählen wie beim Datei-Import.
				handle_success(form, service.empty() ? QStringLiteral("URL")
								     : QString::fromStdString(service));
				return;
			}
			*pending_url = std::move(gi);
			fill_lines_table(url_table, pending_url->lines);
			prepare_apply_options(url_opts, self_ptr->state_.cards.size());
			url_preview_group->setVisible(true);
			const QString msg = generic_summary(*pending_url, service.empty()
										  ? QStringLiteral("URL")
										  : QString::fromStdString(service));
			status_lbl->setText(msg);
			self_ptr->set_dock_status(msg, false);
		});
	}).detach();
}

void TextboxDock::wire_import_file(QDialog &dlg, const ImportDialogUi &ui)
{
	QPushButton *csv_btn = ui.csv_btn;
	QLabel *file_status_lbl = ui.file_status_lbl;
	QLabel *error_lbl = ui.error_lbl;
	QGroupBox *file_preview_group = ui.file_preview_group;
	QPushButton *file_apply_btn = ui.file_apply_btn;
	connect(csv_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, ui, file_status_lbl, error_lbl, file_preview_group]() {
			const QString file_name = QFileDialog::getOpenFileName(
				&dlg, QStringLiteral("Datei importieren"), QString(),
				QStringLiteral(
					"Alle unterstützten Dateien (*.csv *.tsv *.xlsx *.zip *.json *.txt *.md "
					"*.pdf *.docx);;Tabellen (*.csv *.tsv *.xlsx *.zip);;JSON (*.json);;"
					"Text/Markdown (*.txt *.md);;Dokumente (*.pdf *.docx);;Alle Dateien (*.*)"),
				nullptr, dialog_options());
			if (file_name.isEmpty())
				return;

			ui.set_jobs_enabled(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			file_preview_group->setVisible(false);
			file_status_lbl->setText(QStringLiteral("Importiere Datei …"));

			const std::filesystem::path path = std::filesystem::u8path(file_name.toUtf8().toStdString());
			const QString source_basename = QString::fromUtf8(path.filename().u8string().c_str());

			start_import_file_job(ui, path, source_basename);
		});

	connect(file_apply_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, file_table = ui.file_table, opts = ui.file_opts]() {
			const auto lines = table_lines(file_table);
			const ImportPlacement placement = placement_of(opts);
			apply_after_close(dlg, lines, placement,
					  QStringLiteral("Datei-Import: %1 übernommen")
							  .arg(tb::logic::count_noun(lines.size(),
										     QStringLiteral("Eintrag"),
										     QStringLiteral("Einträge"))) +
						  placement_suffix(placement));
		});
}

void TextboxDock::start_import_file_job(const ImportDialogUi &ui, const std::filesystem::path &path,
					const QString &source_basename)
{
	const auto set_jobs_enabled = ui.set_jobs_enabled;
	const auto handle_success = ui.handle_success;
	const auto handle_error = ui.handle_error;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto gui = ui.gui;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	QLabel *file_status_lbl = ui.file_status_lbl;
	QGroupBox *file_preview_group = ui.file_preview_group;
	QTableWidget *file_table = ui.file_table;
	const auto pending_file = ui.pending_file;
	const std::string python_exe = state_.settings.markitdown_python;
	const ApplyOptions file_opts = ui.file_opts;
	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, job_cancel, self_ptr, gui, dlg_ptr, set_jobs_enabled, path, source_basename,
		     handle_success, handle_error, file_status_lbl, file_preview_group, file_table, pending_file,
		     python_exe, file_opts]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;

		std::string ext = path.extension().u8string();
		std::transform(ext.begin(), ext.end(), ext.begin(),
			       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

		// Formular-Exporte (altes Block-Layout oder Zeitstempel-Spalte vorn) behalten ihren
		// Einreichungs-Weg; alles andere geht generisch mit Vorschau.
		textbox_import::TextboxImportResult res;
		textbox_import::GenericImport gi;
		std::string err_msg;
		auto err = textbox_import::ImportError::Format;
		bool generic = true;
		if (ext == ".csv" || ext == ".xlsx" || ext == ".zip") {
			err = textbox_import::parse_answers_file(path, res, nullptr, &err_msg);
			// Kein altes Block-Layout: Export eines beliebigen Formulars (Zeitstempel vorn)?
			if (err == textbox_import::ImportError::Format) {
				err_msg.clear();
				err = textbox_import::parse_form_export_file(path, res, nullptr, &err_msg);
			}
			generic = err == textbox_import::ImportError::Format;
		}
		if (generic) {
			err_msg.clear();
			if (ext == ".pdf" || ext == ".docx") {
				const std::string text = textbox_ai::extract_document_text(path.u8string(), python_exe,
											   err_msg, job_cancel);
				if (*cancel)
					return;
				err = text.empty()
					      ? textbox_import::ImportError::File
					      : textbox_import::parse_generic(
							text, textbox_import::GenericFormat::Document, gi, &err_msg);
				if (text.empty() && err_msg.empty())
					err_msg = "Kein Text im Dokument gefunden.";
			} else {
				err = textbox_import::parse_generic_file(path, gi, &err_msg);
			}
		}

		if (*cancel)
			return;

		gui->post([cancel, self_ptr, dlg_ptr, set_jobs_enabled, err, generic, res = std::move(res),
			   gi = std::move(gi), err_msg = std::move(err_msg), source_basename, handle_success,
			   handle_error, file_status_lbl, file_preview_group, file_table, pending_file,
			   file_opts]() mutable {
			if (*cancel || !self_ptr || !dlg_ptr)
				return;
			set_jobs_enabled(true);
			if (err != textbox_import::ImportError::None) {
				const std::string base_utf8 = source_basename.toUtf8().toStdString();
				const std::string full_err =
					(!base_utf8.empty() && err_msg.find(base_utf8) == std::string::npos)
						? (base_utf8 + ": " + err_msg)
						: err_msg;
				handle_error(full_err, file_status_lbl);
				return;
			}
			if (!generic) {
				handle_success(res, source_basename);
				return;
			}
			*pending_file = std::move(gi);
			fill_lines_table(file_table, pending_file->lines);
			prepare_apply_options(file_opts, self_ptr->state_.cards.size());
			file_preview_group->setVisible(true);
			const QString msg = generic_summary(*pending_file, source_basename);
			file_status_lbl->setText(msg);
			self_ptr->set_dock_status(msg, false);
		});
	}).detach();
}
