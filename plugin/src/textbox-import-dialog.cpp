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
#include "textbox-dock-metrics.hpp"
#include "textbox-events.hpp"
#include "textbox-import.hpp"
#include "textbox-jobs.hpp"
#include "textbox-scene.hpp"
#include "textbox-state.hpp"
#include "widgets/tb-panels.hpp"

#include <obs.h>
#include <obs-frontend-api.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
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
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <thread>

using namespace tb::ui;

namespace {
// QTextEdit frisst Tab/Backtab (focusNextPrevChild ist protected). Subklasse
// reicht die Tasten an die Dialog-Fokus-Kette weiter.
struct PromptTabEdit : QPlainTextEdit {
	explicit PromptTabEdit(const QString &text, QWidget *parent = nullptr) : QPlainTextEdit(text, parent) {}
	void keyPressEvent(QKeyEvent *ke) override
	{
		if (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab) {
			if (focusNextPrevChild(ke->key() == Qt::Key_Tab))
				return;
		}
		QPlainTextEdit::keyPressEvent(ke);
	}
};

// Zählt die belegten Blöcke einer Einreichung (mindestens eines der Felder nr/zeilen/titel nicht leer).
std::size_t count_service_blocks(const textbox_import::TextboxService &svc)
{
	std::size_t count = 0;
	for (const auto &pt : svc.punkte) {
		if (!pt.nr.empty() || !pt.zeilen.empty() || !pt.titel.empty())
			++count;
	}
	return count;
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
	QPushButton *csv_btn = nullptr;
	QLabel *file_status_lbl = nullptr;
	QLineEdit *ai_file_edit = nullptr;
	QPushButton *ai_file_btn = nullptr;
	QLineEdit *ai_key_edit = nullptr;
	QPlainTextEdit *ai_prompt_edit = nullptr;
	QPushButton *ai_start_btn = nullptr;
	QLabel *ai_status_lbl = nullptr;
	QGroupBox *ai_preview_group = nullptr;
	QLabel *ai_source_lbl = nullptr;
	QTableWidget *ai_table = nullptr;
	QPushButton *ai_apply_btn = nullptr;
	QLabel *error_lbl = nullptr;
	std::shared_ptr<textbox_ai::AiResult> pending_ai_res;
	std::shared_ptr<std::vector<textbox_import::TextboxService>> loaded_services;
	std::function<std::vector<std::string>()> collect_all_field_names;
	std::function<QString(const textbox_import::TextboxService &)> format_service_joined;
	std::function<void(const textbox_import::TextboxService &)> update_kopf_labels;
	std::function<void(int)> refresh_services_view;
	std::function<void(const textbox_import::TextboxImportResult &, const QString &)> handle_success;
	std::function<void(const std::string &)> handle_error;
	QPointer<QDialog> dlg_ptr;
	QPointer<TextboxDock> self_ptr;
	std::shared_ptr<std::atomic<bool>> cancel;
	std::shared_ptr<std::atomic<bool>> job_cancel;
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
	ui.cancel = cancel;
	ui.job_cancel = job_cancel;

	make_import_handlers(ui);
	wire_import_ai(dlg, ui);
	wire_import_api(dlg, ui);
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

	auto *google_info = new QLabel(QStringLiteral("JSON-Antworten von einer URL laden"), google_group);
	google_info->setWordWrap(true);

	auto *lbl_form_id = new QLabel(QStringLiteral("Form-ID"), google_group);
	lbl_form_id->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string init_form_id = state_.settings.google_form_id;
	auto *edit_form_id = new QLineEdit(QString::fromUtf8(init_form_id.c_str()), google_group);
	edit_form_id->setPlaceholderText(QStringLiteral("Google-Form-ID"));
	edit_form_id->setAccessibleName(QStringLiteral("Google-Form-ID"));

	auto *lbl_token_path = new QLabel(QStringLiteral("Token-Pfad"), google_group);
	lbl_token_path->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string init_token_path = state_.settings.token_path.empty()
						    ? textbox_import::default_token_path_str()
						    : state_.settings.token_path;
	auto *edit_token_path = new QLineEdit(QString::fromUtf8(init_token_path.c_str()), google_group);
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

	auto *api_btn = new QPushButton(QStringLiteral("Daten von URL holen"), google_group);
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

	kopf_layout->addWidget(lbl_service_select);
	kopf_layout->addWidget(service_combo);
	kopf_layout->addWidget(lbl_service_preview);
	kopf_layout->addLayout(kopf_fields_row);
	kopf_layout->addWidget(service_apply_btn);
	kopf_group->setVisible(false);

	google_layout->addWidget(google_info);
	google_layout->addWidget(lbl_form_id);
	google_layout->addWidget(edit_form_id);
	google_layout->addWidget(lbl_token_path);
	google_layout->addWidget(edit_token_path);
	google_layout->addWidget(api_btn);
	google_layout->addWidget(status_lbl);
	google_layout->addWidget(kopf_group);
	page_url->addWidget(google_group);
	page_url->addStretch(1);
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
	// Seite „Datei-Import“ (CSV / XLSX / ZIP): Button vollbreit + Hinweis + Status
	auto *csv_btn = new QPushButton(QStringLiteral("Datei importieren (CSV / XLSX / ZIP) …"), &dlg);
	csv_btn->setObjectName(QStringLiteral("tbBtnCsvImport"));
	auto *csv_hint =
		new QLabel(QStringLiteral("CSV/XLSX-Tabellen oder ZIP-Archive werden als Karten importiert."), &dlg);
	csv_hint->setObjectName(QStringLiteral("tbHint"));
	csv_hint->setWordWrap(true);
	/* Status des Datei-Imports auf der eigenen Seite; die Einreichungs-/
	 * Kopfdaten-Auswahl danach liegt (wie beim URL-Import) unter „Daten von URL“. */
	auto *file_status_lbl = new QLabel(&dlg);
	file_status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	file_status_lbl->setWordWrap(true);
	page_file->addWidget(csv_btn);
	page_file->addWidget(csv_hint);
	page_file->addWidget(file_status_lbl);
	page_file->addStretch(1);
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

	auto *lbl_ai_key = new QLabel(QStringLiteral("API-Key"), ai_group);
	lbl_ai_key->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *ai_key_row = new QHBoxLayout();
	ai_key_row->setSpacing(tb_dialog_metrics::kCompactSpacing);
	std::string env_key_err;
	const std::string prefilled_key = textbox_ai::read_env_key(state_.settings.openrouter_key_path, env_key_err);
	auto *ai_key_edit = new QLineEdit(QString::fromUtf8(prefilled_key.c_str()), ai_group);
	ai_key_edit->setObjectName(QStringLiteral("tbAiApiKey"));
	ai_key_edit->setEchoMode(QLineEdit::Password);
	ai_key_edit->setAccessibleName(QStringLiteral("OpenRouter API-Key"));
	ai_key_edit->setPlaceholderText(QStringLiteral("OpenRouter API-Key (leer = lokale Offline-Analyse)"));
	/* Ui4: kein Auge-Emoji — natives Text-Toggle (OBS-Style: Text, kein Glyph). */
	auto *ai_key_toggle = new QPushButton(QStringLiteral("Key zeigen"), ai_group);
	ai_key_toggle->setObjectName(QStringLiteral("tbBtnAiKeyToggle"));
	ai_key_toggle->setToolTip(QStringLiteral("API-Key ein-/ausblenden"));
	ai_key_row->addWidget(ai_key_edit, 1);
	ai_key_row->addWidget(ai_key_toggle);
	ai_layout->addWidget(lbl_ai_key);
	ai_layout->addLayout(ai_key_row);

	connect(ai_key_toggle, &QPushButton::clicked, &dlg, [ai_key_edit, ai_key_toggle]() {
		const bool now_visible = ai_key_edit->echoMode() != QLineEdit::Password;
		ai_key_edit->setEchoMode(now_visible ? QLineEdit::Password : QLineEdit::Normal);
		ai_key_toggle->setText(now_visible ? QStringLiteral("Key zeigen") : QStringLiteral("Key verbergen"));
	});

	// Einklappbarer Master-Prompt (default ausgeklappt)
	auto *prompt_group = new QGroupBox(QStringLiteral("Master-Prompt"), ai_group);
	prompt_group->setObjectName(QStringLiteral("tbAnimGroup"));
	prompt_group->setCheckable(true);
	prompt_group->setChecked(true);
	prompt_group->setAccessibleName(QStringLiteral("Master-Prompt ein/ausklappen"));
	auto *prompt_group_layout = new QVBoxLayout(prompt_group);
	prompt_group_layout->setContentsMargins(8, 8, 8, 8);
	prompt_group_layout->setSpacing(tb_dialog_metrics::kCompactSpacing);

	auto *prompt_body = new QWidget(prompt_group);
	auto *prompt_body_layout = new QVBoxLayout(prompt_body);
	prompt_body_layout->setContentsMargins(0, 0, 0, 0);
	prompt_body_layout->setSpacing(tb_dialog_metrics::kCompactSpacing);

	const std::string init_prompt = state_.settings.ai_system_prompt.empty() ? textbox_ai::kDefaultSystemPrompt
										 : state_.settings.ai_system_prompt;
	QPlainTextEdit *ai_prompt_edit = new PromptTabEdit(QString::fromUtf8(init_prompt.c_str()), prompt_body);
	ai_prompt_edit->setObjectName(QStringLiteral("tbAiSystemPrompt"));
	ai_prompt_edit->setAccessibleName(QStringLiteral("Master-Prompt"));
	ai_prompt_edit->setFixedHeight(fontMetrics().height() * 8);

	auto *ai_prompt_reset_btn = new QPushButton(QStringLiteral("Zurücksetzen"), prompt_body);
	ai_prompt_reset_btn->setObjectName(QStringLiteral("tbBtnAiPromptReset"));
	prompt_body_layout->addWidget(ai_prompt_edit);
	prompt_body_layout->addWidget(ai_prompt_reset_btn);
	prompt_body->setVisible(true);
	prompt_group_layout->addWidget(prompt_body);
	connect(prompt_group, &QGroupBox::toggled, prompt_body, &QWidget::setVisible);
	ai_layout->addWidget(prompt_group);

	connect(ai_prompt_reset_btn, &QPushButton::clicked, &dlg, [this, ai_prompt_edit]() {
		ai_prompt_edit->setPlainText(QString::fromUtf8(textbox_ai::kDefaultSystemPrompt));
		state_.settings.ai_system_prompt.clear();
		save_state();
	});

	auto *ai_start_btn = new QPushButton(QStringLiteral("Starten"), ai_group);
	ai_start_btn->setObjectName(QStringLiteral("tbBtnAiStart"));
	ai_layout->addWidget(ai_start_btn);

	auto *ai_status_lbl = new QLabel(prefilled_key.empty() ? QStringLiteral("Kein API-Key – lokale Offline-Analyse")
							       : QStringLiteral("Bereit für AI-Import."),
					 ai_group);
	ai_status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	ai_status_lbl->setWordWrap(true);
	ai_layout->addWidget(ai_status_lbl);

	connect(ai_key_edit, &QLineEdit::textChanged, &dlg, [ai_status_lbl](const QString &txt) {
		if (txt.trimmed().isEmpty()) {
			ai_status_lbl->setText(QStringLiteral("Kein API-Key – lokale Offline-Analyse"));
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

	auto *ai_table = new QTableWidget(0, 3, ai_preview_group);
	ai_table->setObjectName(QStringLiteral("tbAiPreviewTable"));
	ai_table->setHorizontalHeaderLabels({
		QStringLiteral("Zeile 1"),
		QStringLiteral("Zeile 2"),
		QStringLiteral("Zeile 3"),
	});
	ai_table->horizontalHeader()->setStretchLastSection(true);
	ai_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	ai_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	ai_table->verticalHeader()->setVisible(false);
	ai_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	ai_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	ai_table->setMinimumHeight(fontMetrics().height() * 10);

	auto *ai_apply_btn = new QPushButton(QStringLiteral("Übernehmen"), ai_preview_group);
	ai_apply_btn->setObjectName(QStringLiteral("tbBtnAiApply"));

	ai_preview_layout->addWidget(ai_source_lbl);
	ai_preview_layout->addWidget(ai_table);
	ai_preview_layout->addWidget(ai_apply_btn);
	ai_preview_group->setVisible(false);
	ai_layout->addWidget(ai_preview_group);

	page_ai->addWidget(ai_group);
	page_ai->addStretch(1);
	ui.ai_file_edit = ai_file_edit;
	ui.ai_file_btn = ai_file_btn;
	ui.ai_key_edit = ai_key_edit;
	ui.ai_prompt_edit = ai_prompt_edit;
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
					preview_lines.append(QStringLiteral("• %1 Einträge").arg(n_entries));
				} else {
					preview_lines.append(
						QStringLiteral("• %1 · %2 Einträge").arg(joined).arg(n_entries));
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

	connect(service_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg,
		[loaded_services, update_kopf_labels](int idx) {
			if (idx >= 0 && static_cast<std::size_t>(idx) < loaded_services->size()) {
				update_kopf_labels((*loaded_services)[static_cast<std::size_t>(idx)]);
			}
		});

	connect(service_apply_btn, &QPushButton::clicked, &dlg,
		[this, service_combo, loaded_services, status_lbl, update_kopf_labels, format_service_joined]() {
			const int idx = service_combo->currentIndex();
			if (idx < 0 || static_cast<std::size_t>(idx) >= loaded_services->size())
				return;
			const auto &svc = (*loaded_services)[static_cast<std::size_t>(idx)];
			textbox_import::ImportResult single_res;
			single_res.service = svc;
			single_res.woche = svc.woche;
			single_res.tag = svc.tag;
			single_res.verantwortlich = svc.verantwortlich;
			single_res.zeitstempel = svc.zeitstempel;
			single_res.punkte = svc.punkte;
			single_res.services = {svc};
			apply_import_result(single_res);
			update_kopf_labels(svc);
			const QString joined = format_service_joined(svc);
			const QString msg = joined.isEmpty() ? QStringLiteral("Übernommen")
							     : QStringLiteral("Übernommen: %1").arg(joined);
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
	auto handle_success = [cancel, self_ptr, kopf_group, loaded_services, refresh_services_view, status_lbl,
			       file_status_lbl, error_lbl](const textbox_import::TextboxImportResult &res,
							   const QString &source_name = QString()) {
		if (*cancel || !self_ptr)
			return;
		self_ptr->apply_import_result(res);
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
		kopf_group->setVisible(true);
		error_lbl->clear();
		error_lbl->setVisible(false);
		const std::size_t svc_count = loaded_services->size();
		const QString count_str = QStringLiteral("%1 Einreichungen gefunden").arg(svc_count);
		const QString msg =
			source_name.isEmpty()
				? QStringLiteral(
					  "%1 — 12 Karten befüllt — im Dock editierbar, „Zu Szene“ legt sie in die Szene.")
					  .arg(count_str)
				: QStringLiteral("%1 — Importiert: %2 Einträge (Quelle: %3)")
					  .arg(count_str)
					  .arg(res.punkte.size())
					  .arg(source_name);
		status_lbl->setText(msg);
		if (!source_name.isEmpty())
			file_status_lbl->setText(
				msg + QStringLiteral(" — Einreichung/Kopfdaten wählen unter „Daten von URL“."));
		self_ptr->set_dock_status(msg, false);
	};

	auto handle_error = [cancel, self_ptr, status_lbl, file_status_lbl, error_lbl](const std::string &err_msg) {
		if (*cancel || !self_ptr)
			return;
		const QString qerr = QString::fromUtf8(err_msg.c_str());
		error_lbl->setText(qerr);
		error_lbl->setVisible(true);
		status_lbl->setText(qerr);
		file_status_lbl->setText(qerr);
		self_ptr->set_dock_status(qerr, true);
	};
	ui.handle_success = handle_success;
	ui.handle_error = handle_error;
}

void TextboxDock::wire_import_ai(QDialog &dlg, const ImportDialogUi &ui)
{
	const auto pending_ai_res = ui.pending_ai_res;
	QPushButton *api_btn = ui.api_btn;
	QLabel *status_lbl = ui.status_lbl;
	QPushButton *csv_btn = ui.csv_btn;
	QLineEdit *ai_file_edit = ui.ai_file_edit;
	QLineEdit *ai_key_edit = ui.ai_key_edit;
	QPlainTextEdit *ai_prompt_edit = ui.ai_prompt_edit;
	QPushButton *ai_start_btn = ui.ai_start_btn;
	QLabel *ai_status_lbl = ui.ai_status_lbl;
	QGroupBox *ai_preview_group = ui.ai_preview_group;
	QPushButton *ai_apply_btn = ui.ai_apply_btn;
	QLabel *error_lbl = ui.error_lbl;
	connect(ai_start_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, ui, api_btn, csv_btn, ai_start_btn, ai_file_edit, ai_key_edit, ai_prompt_edit,
		 ai_status_lbl, status_lbl, error_lbl, ai_preview_group]() {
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

			const std::string prompt_str = ai_prompt_edit->toPlainText().trimmed().toUtf8().toStdString();
			state_.settings.ai_system_prompt =
				(prompt_str == textbox_ai::kDefaultSystemPrompt) ? "" : prompt_str;
			save_state();

			const std::string file_utf8 = doc_file.toUtf8().toStdString();
			const std::filesystem::path doc_fsp = std::filesystem::u8path(file_utf8);
			set_dock_status(QStringLiteral("AI-Import gestartet: %1")
						.arg(QString::fromUtf8(doc_fsp.filename().u8string().c_str())),
					false);
			const std::string api_key = ai_key_edit->text().trimmed().toUtf8().toStdString();
			const std::string sys_prompt = prompt_str.empty() ? textbox_ai::kDefaultSystemPrompt
									  : prompt_str;
			const std::string python_exe = state_.settings.markitdown_python;
			const std::string referenz_path = state_.settings.referenz_path;

			api_btn->setEnabled(false);
			csv_btn->setEnabled(false);
			ai_start_btn->setEnabled(false);
			ai_preview_group->setVisible(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			ai_status_lbl->setText(QStringLiteral("Text aus Dokument extrahieren..."));
			status_lbl->setText(QStringLiteral("Text aus Dokument extrahieren..."));

			start_import_ai_job(ui, file_utf8, api_key, sys_prompt, python_exe, referenz_path);
		});

	connect(ai_apply_btn, &QPushButton::clicked, &dlg, [this, &dlg, pending_ai_res]() {
		if (pending_ai_res->items.empty())
			return;

		capture_undo_snapshot();

		const std::size_t total_items = pending_ai_res->items.size();
		while (state_.cards.size() < total_items) {
			state_.add_card(); // IDs aus next_id — indexbasierte IDs kollidierten nach Löschungen mit bestehenden Karten
		}
		if (static_cast<int>(state_.cards.size()) + 1 > state_.next_id)
			state_.next_id = static_cast<int>(state_.cards.size()) + 1;

		const std::size_t n = std::min(total_items, state_.cards.size());
		const std::size_t ignored = (total_items > n) ? (total_items - n) : 0;

		for (std::size_t i = 0; i < n; ++i) {
			state_.cards[i].zeile1 = pending_ai_res->items[i].zeile1;
			state_.cards[i].zeile2 = pending_ai_res->items[i].zeile2;
			state_.cards[i].zeile3 = pending_ai_res->items[i].zeile3;
			// rows fallen auf die neuen zeile1..3 zurueck.
			state_.cards[i].rows.clear();
			state_.cards[i].cleared = false; // neuer Inhalt hebt "Leeren" auf
		}
		// Überzählige Bestandskarten bereinigen, damit keine alten Einträge stehen bleiben.
		for (std::size_t i = n; i < state_.cards.size(); ++i) {
			if (!is_standard_card(state_.cards[i], i))
				state_.cards[i].zeile1.clear();
			state_.cards[i].zeile2.clear();
			state_.cards[i].zeile3.clear();
			state_.cards[i].rows.clear();
		}

		save_state();
		for (std::size_t i = 0; i < state_.cards.size(); ++i) {
			if (cancel_ && *cancel_)
				return;
			textbox_scene::update_everywhere(state_.cards[i], false, state_.settings);
		}
		rebuild_rows();

		const QString label_q = QString::fromUtf8(pending_ai_res->model_label.c_str());
		QString dock_msg = QStringLiteral("AI-Import: %1 Einträge (Quelle: %2)").arg(n).arg(label_q);
		if (ignored > 0) {
			dock_msg +=
				QStringLiteral(" — Übernommen: %1 Einträge (%2 weitere ignoriert)").arg(n).arg(ignored);
		}
		set_dock_status(dock_msg, false);
		dlg.accept();
	});
}

void TextboxDock::start_import_ai_job(const ImportDialogUi &ui, const std::string &file_utf8,
				      const std::string &api_key, const std::string &sys_prompt,
				      const std::string &python_exe, const std::string &referenz_path)
{
	QPushButton *api_btn = ui.api_btn;
	QLabel *status_lbl = ui.status_lbl;
	QPushButton *csv_btn = ui.csv_btn;
	QPushButton *ai_start_btn = ui.ai_start_btn;
	QLabel *ai_status_lbl = ui.ai_status_lbl;
	QGroupBox *ai_preview_group = ui.ai_preview_group;
	QLabel *ai_source_lbl = ui.ai_source_lbl;
	QTableWidget *ai_table = ui.ai_table;
	QLabel *error_lbl = ui.error_lbl;
	const auto pending_ai_res = ui.pending_ai_res;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, job_cancel, self_ptr, dlg_ptr, api_btn, csv_btn, ai_start_btn, ai_status_lbl, status_lbl,
		     error_lbl, ai_preview_group, ai_source_lbl, ai_table, pending_ai_res, file_utf8, api_key,
		     sys_prompt, python_exe, referenz_path]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;
		textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

		auto post_progress = [cancel, self_ptr, dlg_ptr, ai_status_lbl, status_lbl](const std::string &msg) {
			if (*cancel || !self_ptr)
				return;
			const QString qmsg = QString::fromUtf8(msg.c_str());
			QMetaObject::invokeMethod(
				self_ptr.data(),
				[cancel, self_ptr, dlg_ptr, ai_status_lbl, status_lbl, qmsg]() {
					if (*cancel || !self_ptr || !dlg_ptr)
						return;
					ai_status_lbl->setText(qmsg);
					status_lbl->setText(qmsg);
				},
				Qt::QueuedConnection);
		};

		textbox_ai::AiResult ai_res;
		std::string fatal_err;

		try {
			std::string ext_err;
			const std::string text =
				textbox_ai::extract_document_text(file_utf8, python_exe, ext_err, job_cancel);
			if (*cancel)
				return;
			if (text.empty()) {
				throw std::runtime_error(ext_err.empty() ? "Kein Text im Dokument gefunden." : ext_err);
			}

			if (!api_key.empty()) {
				blog(LOG_INFO, "[textbox] AI-Import: Verwende OpenRouter LLM");
				try {
					ai_res = textbox_ai::process_with_llm(api_key, text, sys_prompt, referenz_path,
									      post_progress, job_cancel);
					if (*cancel)
						return;
				} catch (const std::exception &llm_ex) {
					if (*cancel)
						return;
					blog(LOG_INFO, "[textbox] AI-Import: Wechsle auf Offline-Fallback-Parser");
					post_progress("Free-Tier nicht erreichbar – nutze lokalen Offline-Parser...");
					auto local_items = textbox_ai::parse_textbox_locally(text);
					if (local_items.empty())
						throw std::runtime_error(llm_ex.what());
					ai_res.items = std::move(local_items);
					ai_res.model_label = "Offline-Fallback";
				}
			} else {
				blog(LOG_INFO, "[textbox] AI-Import: Verwende lokalen Offline-Parser");
				post_progress("Kein API-Key – lokale Offline-Analyse");
				auto local_items = textbox_ai::parse_textbox_locally(text);
				if (local_items.empty()) {
					throw std::runtime_error(
						"Weder API-Key vorhanden noch konnte der lokale Parser Einträge erkennen.");
				}
				ai_res.items = std::move(local_items);
				ai_res.model_label = "Lokal (ohne API-Key)";
			}

			if (*cancel)
				return;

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

		if (*cancel || !self_ptr)
			return;

		QMetaObject::invokeMethod(
			self_ptr.data(),
			[cancel, self_ptr, dlg_ptr, api_btn, csv_btn, ai_start_btn, ai_status_lbl, status_lbl,
			 error_lbl, ai_preview_group, ai_source_lbl, ai_table, pending_ai_res,
			 ai_res = std::move(ai_res), fatal_err = std::move(fatal_err)]() mutable {
				if (*cancel || !self_ptr || !dlg_ptr)
					return;
				api_btn->setEnabled(true);
				csv_btn->setEnabled(true);
				ai_start_btn->setEnabled(true);

				if (!fatal_err.empty()) {
					const QString qerr = QString::fromUtf8(fatal_err.c_str());
					error_lbl->setText(qerr);
					error_lbl->setVisible(true);
					ai_status_lbl->setText(qerr);
					status_lbl->setText(qerr);
					self_ptr->set_dock_status(qerr, true);
					return;
				}

				*pending_ai_res = std::move(ai_res);
				const QString src_tag =
					QStringLiteral("AI-Import (%1)")
						.arg(QString::fromUtf8(pending_ai_res->model_label.c_str()));
				ai_source_lbl->setText(src_tag);

				ai_table->setRowCount(static_cast<int>(pending_ai_res->items.size()));
				for (std::size_t r = 0; r < pending_ai_res->items.size(); ++r) {
					const auto &pt = pending_ai_res->items[r];
					ai_table->setItem(static_cast<int>(r), 0,
							  new QTableWidgetItem(QString::fromUtf8(pt.zeile1.c_str())));
					ai_table->setItem(static_cast<int>(r), 1,
							  new QTableWidgetItem(QString::fromUtf8(pt.zeile2.c_str())));
					ai_table->setItem(static_cast<int>(r), 2,
							  new QTableWidgetItem(QString::fromUtf8(pt.zeile3.c_str())));
				}
				ai_preview_group->setVisible(true);
				const QString ok_msg = QStringLiteral("Vorschau: %1 Einträge (%2)")
							       .arg(pending_ai_res->items.size())
							       .arg(src_tag);
				ai_status_lbl->setText(ok_msg);
				status_lbl->setText(ok_msg);
			},
			Qt::QueuedConnection);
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

			api_btn->setEnabled(false);
			csv_btn->setEnabled(false);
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
	QPushButton *api_btn = ui.api_btn;
	QPushButton *csv_btn = ui.csv_btn;
	const auto handle_success = ui.handle_success;
	const auto handle_error = ui.handle_error;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, job_cancel, self_ptr, dlg_ptr, api_btn, csv_btn, cache_path, token_path, form_id,
		     handle_success, handle_error]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;
		// WinHTTP-Anfragen brechen bei Dialog-Schliessen/Shutdown sofort ab.
		textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

		std::string err_msg;
		auto res = textbox_import::import_from_api(&err_msg, cache_path, token_path, form_id);

		if (*cancel || !self_ptr)
			return;

		QMetaObject::invokeMethod(
			self_ptr.data(),
			[cancel, self_ptr, dlg_ptr, api_btn, csv_btn, res = std::move(res),
			 err_msg = std::move(err_msg), handle_success, handle_error]() {
				if (*cancel || !self_ptr || !dlg_ptr)
					return;
				api_btn->setEnabled(true);
				csv_btn->setEnabled(true);
				if (res) {
					handle_success(*res, QString());
				} else {
					handle_error(err_msg);
				}
			},
			Qt::QueuedConnection);
	}).detach();
}

void TextboxDock::wire_import_file(QDialog &dlg, const ImportDialogUi &ui)
{
	QPushButton *api_btn = ui.api_btn;
	QLabel *status_lbl = ui.status_lbl;
	QPushButton *csv_btn = ui.csv_btn;
	QLabel *file_status_lbl = ui.file_status_lbl;
	QLabel *error_lbl = ui.error_lbl;
	connect(csv_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, ui, api_btn, csv_btn, status_lbl, file_status_lbl, error_lbl]() {
			const QString file_name = QFileDialog::getOpenFileName(
				&dlg, QStringLiteral("Datei importieren"), QString(),
				QStringLiteral(
					"CSV-Dateien (*.csv);;Excel-Dateien (*.xlsx);;ZIP-Archive (*.zip);;Alle Dateien (*.*)"),
				nullptr, dialog_options());
			if (file_name.isEmpty())
				return;

			api_btn->setEnabled(false);
			csv_btn->setEnabled(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			status_lbl->setText(QStringLiteral("Importiere Datei …"));
			file_status_lbl->setText(QStringLiteral("Importiere Datei …"));

			const std::filesystem::path path = std::filesystem::u8path(file_name.toUtf8().toStdString());
			const QString source_basename = QString::fromUtf8(path.filename().u8string().c_str());

			start_import_file_job(ui, path, source_basename);
		});
}

void TextboxDock::start_import_file_job(const ImportDialogUi &ui, const std::filesystem::path &path,
					const QString &source_basename)
{
	QPushButton *api_btn = ui.api_btn;
	QPushButton *csv_btn = ui.csv_btn;
	const auto handle_success = ui.handle_success;
	const auto handle_error = ui.handle_error;
	const auto dlg_ptr = ui.dlg_ptr;
	const auto self_ptr = ui.self_ptr;
	const auto cancel = ui.cancel;
	const auto job_cancel = ui.job_cancel;
	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, job_cancel, self_ptr, dlg_ptr, api_btn, csv_btn, path, source_basename, handle_success,
		     handle_error]() {
		ActiveJobGuard job_guard;
		if (*cancel || *job_cancel)
			return;

		textbox_import::TextboxImportResult res;
		std::string err_msg;
		const auto err = textbox_import::parse_answers_file(path, res, nullptr, &err_msg);

		if (*cancel || !self_ptr)
			return;

		QMetaObject::invokeMethod(
			self_ptr.data(),
			[cancel, self_ptr, dlg_ptr, api_btn, csv_btn, err, res = std::move(res),
			 err_msg = std::move(err_msg), source_basename, handle_success, handle_error]() {
				if (*cancel || !self_ptr || !dlg_ptr)
					return;
				api_btn->setEnabled(true);
				csv_btn->setEnabled(true);
				if (err == textbox_import::ImportError::None) {
					handle_success(res, source_basename);
				} else {
					const std::string base_utf8 = source_basename.toUtf8().toStdString();
					const std::string full_err =
						(!base_utf8.empty() && err_msg.find(base_utf8) == std::string::npos)
							? (base_utf8 + ": " + err_msg)
							: err_msg;
					handle_error(full_err);
				}
			},
			Qt::QueuedConnection);
	}).detach();
}
