/*
 * textbox-settings-dialog.cpp — Einstellungen-Fenster des Docks: ein Builder je
 * Tab (Allgemein, Vorlagen, AI-Import, Profile, Backup),
 * dazu die Aktionen dieser Tabs (Vorlagen-Ordner, Backup/Restore).
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock.hpp"
#include "textbox-dock-helpers.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-events.hpp"
#include "textbox-html.hpp"
#include "textbox-import.hpp"
#include "textbox-jobs.hpp"
#include "textbox-state.hpp"
#include "widgets/tb-buttons.hpp"
#include "widgets/tb-panels.hpp"

#include <obs.h>
#include <obs-frontend-api.h>

#include <QComboBox>
#include <QDate>
#include <QDesktopServices>
#include <QDialog>
#include <QFile>
#include <QFileDialog>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QTabBar>
#include <QTabWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <functional>
#include <thread>

using namespace tb::ui;

// Felder und Buttons, die ein Tab baut und Footer bzw. Verdrahtung spaeter brauchen.
struct TextboxDock::SettingsDialogUi {
	QLineEdit *edit_form = nullptr;
	QLineEdit *edit_token = nullptr;
	QPushButton *browse_btn = nullptr;
	QLineEdit *edit_key_path = nullptr;
	QPushButton *browse_key_btn = nullptr;
	QLineEdit *edit_py_path = nullptr;
	QPushButton *browse_py_btn = nullptr;
	QLineEdit *edit_referenz_path = nullptr;
	QPushButton *browse_referenz_btn = nullptr;
	QLineEdit *edit_prompt_path = nullptr;
	QPushButton *browse_prompt_btn = nullptr;
	QLineEdit *edit_model = nullptr;
};

void TextboxDock::on_open_settings_dialog()
{
	set_dock_status(QStringLiteral("Einstellungen geöffnet"), false);

	QWidget *mw = static_cast<QWidget *>(obs_frontend_get_main_window());
	QDialog dlg(mw ? mw : this);
	dlg.setProperty("tbPluginDialog", true); // Palette-Refresh: bei OBS-Design-Wechsel neu zeichnen
	dlg.setObjectName(QStringLiteral("tbSettingsDialog"));
	dlg.setWindowTitle(QStringLiteral("Einstellungen"));
	dlg.setMinimumSize(fontMetrics().averageCharWidth() * 72, fontMetrics().height() * 24);
	/* Ein Haupt-Fenster mit Tabs oben (Muster: Advanced Scene Switcher,
	 * QTabWidget "tabWidget"); Größe wie der freigegebene Figma-Frame, aber nie
	 * größer als der Bildschirm. */
	{
		int w = 1000, h = 680;
		if (auto *scr = QGuiApplication::primaryScreen()) {
			const QRect avail = scr->availableGeometry();
			w = std::min(w, avail.width() - 40);
			h = std::min(h, avail.height() - 80);
		}
		dlg.resize(w, h);
	}

	auto *root = new QVBoxLayout(&dlg);
	root->setContentsMargins(tb_dialog_metrics::kSettingsRootMargins);
	root->setSpacing(tb_dialog_metrics::kPageSpacing);

	auto *tabs = new QTabWidget(&dlg);
	tabs->setObjectName(QStringLiteral("tbSettingsTabs"));
	tabs->setAccessibleName(QStringLiteral("Einstellungs-Kategorien"));
	tabs->tabBar()->setObjectName(QStringLiteral("tbSettingsTabBar"));
	tabs->tabBar()->setExpanding(false);
	tabs->tabBar()->setUsesScrollButtons(true);
	root->addWidget(tabs, 1);

	/* Jede Tab-Seite in einer eigenen Scroll-Area (wie die OBS-Settings-Seiten). */
	auto add_tab_page = [tabs](const QString &title, const QString &obj_name) -> QVBoxLayout * {
		QVBoxLayout *page_layout = nullptr;
		auto *page = tb_make_dialog_page(obj_name, tb_dialog_metrics::kSettingsPageMargins, page_layout);
		page->setAccessibleName(title);
		tabs->addTab(page, title);
		return page_layout;
	};
	auto *page_general = add_tab_page(QStringLiteral("Allgemein"), QStringLiteral("tbSettingsPageGeneral"));
	auto *page_templates = add_tab_page(QStringLiteral("Vorlagen"), QStringLiteral("tbSettingsPageTemplates"));
	auto *page_ai = add_tab_page(QStringLiteral("AI-Import"), QStringLiteral("tbSettingsPageAi"));
	auto *page_profiles = add_tab_page(QStringLiteral("Profile"), QStringLiteral("tbSettingsPageProfiles"));
	auto *page_backup = add_tab_page(QStringLiteral("Backup"), QStringLiteral("tbSettingsPageBackup"));

	const TextboxSettings def_settings;

	SettingsDialogUi ui;
	build_settings_general_tab(dlg, page_general, ui);
	build_settings_templates_tab(dlg, page_templates);
	build_settings_ai_tab(dlg, page_ai, def_settings, ui);

	/* Dialogweite Statuszeile über dem Footer: Meldungen aller Tabs. */
	auto *status_lbl = new QLabel(&dlg);
	status_lbl->setObjectName(QStringLiteral("tbSettingsStatus"));
	status_lbl->setWordWrap(true);
	root->addWidget(status_lbl);

	// Tab „Profile“: Schnell-Profile
	page_profiles->addWidget(build_quick_profiles_panel(status_lbl));
	page_profiles->addStretch(1);

	build_settings_backup_tab(dlg, page_backup, status_lbl);

	QPushButton *save_btn = build_settings_footer(dlg, root, ui, def_settings);

	/* "Speichern" explizit als Default (Enter bestaetigt) statt des ersten
	 * autoDefault-Buttons nach dem Fokusfeld (z.B. "Durchsuchen"). */
	for (auto *b : dlg.findChildren<QPushButton *>())
		b->setAutoDefault(b == save_btn);
	save_btn->setDefault(true);

	/* Zuletzt geöffneten Tab wiederherstellen/merken (ASW: SetCurrentTab /
	 * SaveLastOpenedTab), persistiert als obs_data in ui-state.json. Gespeichert
	 * wird der Objektname: ein Index verrutscht, sobald ein Tab wegfällt. */
	{
		std::string last = tb_load_ui_string(state_path_, "settingsLastTabName");
		if (last.empty())
			last = tb::logic::legacy_settings_tab(tb_load_ui_int(state_path_, "settingsLastTab", 0));
		const QString want = QString::fromStdString(last);
		int idx = 0;
		for (int i = 0; i < tabs->count(); ++i) {
			if (tabs->widget(i)->objectName() == want)
				idx = i;
		}
		tabs->setCurrentIndex(idx);
	}
	dlg.exec();
	if (QWidget *cur = tabs->currentWidget())
		tb_save_ui_string(state_path_, "settingsLastTabName", cur->objectName().toStdString());
	tb_event_log(tb_event_log_dir_from_state_path(state_path_), "Einstellungen geschlossen");
	refresh_top_row();
}

void TextboxDock::build_settings_general_tab(QDialog &dlg, QVBoxLayout *page_general, SettingsDialogUi &ui)
{
	auto *oauth_group = new QGroupBox(QStringLiteral("Google-Forms-API && OAuth"), &dlg);
	auto *oauth_layout = new QVBoxLayout(oauth_group);
	oauth_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	oauth_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	auto *lbl_form = new QLabel(QStringLiteral("Google-Form-ID"), oauth_group);
	lbl_form->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string cur_form_id = state_.settings.google_form_id;
	auto *edit_form = new QLineEdit(QString::fromUtf8(cur_form_id.c_str()), oauth_group);
	edit_form->setPlaceholderText(QStringLiteral("Google-Form-ID"));
	edit_form->setAccessibleName(QStringLiteral("Google-Form-ID"));

	auto *lbl_token = new QLabel(QStringLiteral("OAuth-Token-Pfad"), oauth_group);
	lbl_token->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string cur_token = state_.settings.token_path.empty() ? textbox_import::default_token_path_str()
									 : state_.settings.token_path;
	auto *token_row = new QHBoxLayout();
	token_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *edit_token = new QLineEdit(QString::fromUtf8(cur_token.c_str()), oauth_group);
	edit_token->setPlaceholderText(QString::fromUtf8(textbox_import::default_token_path_str()));
	edit_token->setAccessibleName(QStringLiteral("OAuth-Token-Pfad"));
	/* Ui4: quadratischer Browse-Button (OBS-Properties-Idiom), Ordner-Icon. */
	auto *browse_btn = new IconSquareButton(tb_icon_sz(this), oauth_group);
	browse_btn->setObjectName(QStringLiteral("tbBtn"));
	browse_btn->setIcon(palette_icon("folder.svg"));
	browse_btn->setIconSize(QSize(16, 16));
	browse_btn->setToolTip(QStringLiteral("Datei wählen"));
	browse_btn->setAccessibleName(QStringLiteral("OAuth-Token-Datei wählen"));
	token_row->addWidget(edit_token, 1);
	token_row->addWidget(browse_btn);

	oauth_layout->addWidget(lbl_form);
	oauth_layout->addWidget(edit_form);
	oauth_layout->addWidget(lbl_token);
	oauth_layout->addLayout(token_row);
	page_general->addWidget(oauth_group);
	page_general->addStretch(1);

	ui.edit_form = edit_form;
	ui.edit_token = edit_token;
	ui.browse_btn = browse_btn;
}

void TextboxDock::build_settings_templates_tab(QDialog &dlg, QVBoxLayout *page_templates)
{
	// Gruppe: Karten-Vorlagen (Templates)
	auto *tpl_group = new QGroupBox(QStringLiteral("Karten-Vorlagen"), &dlg);
	auto *tpl_group_layout = new QVBoxLayout(tpl_group);
	tpl_group_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	tpl_group_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	auto *tpl_info = new QLabel(
		QStringLiteral("Vorlagen sind .html-Dateien im Vorlagen-Ordner des Plugins; "
			       "jede Karte wählt seine Vorlage im Feld „VORLAGE“ (leer = index.html = Standard)."),
		tpl_group);
	tpl_info->setWordWrap(true);
	tpl_info->setObjectName(QStringLiteral("tbFieldLabel"));

	auto *tpl_btn_row = new QHBoxLayout();
	tpl_btn_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *tpl_folder_btn = new QPushButton(QStringLiteral("Vorlagen-Ordner öffnen"), tpl_group);
	tpl_folder_btn->setObjectName(QStringLiteral("tbBtn"));
	auto *tpl_copy_btn = new QPushButton(QStringLiteral("Neue Vorlage aus index.html kopieren"), tpl_group);
	tpl_copy_btn->setObjectName(QStringLiteral("tbBtn"));
	tpl_btn_row->addWidget(tpl_folder_btn);
	tpl_btn_row->addWidget(tpl_copy_btn);
	tpl_btn_row->addStretch(1);

	tpl_group_layout->addWidget(tpl_info);
	tpl_group_layout->addLayout(tpl_btn_row);
	page_templates->addWidget(tpl_group);
	page_templates->addStretch(1);

	connect(tpl_folder_btn, &QPushButton::clicked, &dlg, [this]() { on_open_templates_folder(); });
	connect(tpl_copy_btn, &QPushButton::clicked, &dlg, [this]() { on_copy_template_from_classic(); });
}

void TextboxDock::build_settings_ai_tab(QDialog &dlg, QVBoxLayout *page_ai, const TextboxSettings &def_settings,
					SettingsDialogUi &ui)
{
	// Gruppe 2 (M5): AI-Import-Pfade. Animationen gehoeren je Karte in ihre CSS-Regel
	// --anim-file (Datei-Auswahl an der Regel), daher kein Ordner mehr hier.
	auto *m5_group = new QGroupBox(QStringLiteral("AI-Import"), &dlg);
	auto *m5_layout = new QVBoxLayout(m5_group);
	m5_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	m5_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	auto make_path_row = [this, m5_group](QVBoxLayout *parent_l, const QString &label_txt,
					      const std::string &cur_val, const std::string &def_val,
					      QPushButton *&out_btn, const QString &acc_name) -> QLineEdit * {
		auto *lbl = new QLabel(label_txt, m5_group);
		lbl->setObjectName(QStringLiteral("tbFieldLabel"));
		auto *row = new QHBoxLayout();
		row->setSpacing(tb_dialog_metrics::kRowSpacing);
		const std::string v = cur_val.empty() ? def_val : cur_val;
		auto *edit = new QLineEdit(QString::fromUtf8(v.c_str()), m5_group);
		edit->setPlaceholderText(QString::fromUtf8(def_val.c_str()));
		edit->setAccessibleName(acc_name);
		out_btn = new IconSquareButton(tb_icon_sz(m5_group), m5_group);
		out_btn->setObjectName(QStringLiteral("tbBtn"));
		out_btn->setIcon(palette_icon("folder.svg"));
		out_btn->setIconSize(QSize(16, 16));
		out_btn->setToolTip(QStringLiteral("Datei wählen"));
		out_btn->setAccessibleName(acc_name + QStringLiteral(" wählen"));
		row->addWidget(edit, 1);
		row->addWidget(out_btn);
		parent_l->addWidget(lbl);
		parent_l->addLayout(row);
		return edit;
	};

	QPushButton *browse_prompt_btn = nullptr;
	auto *edit_prompt_path = make_path_row(m5_layout, QStringLiteral("MASTER-PROMPT-DATEI"),
					       state_.settings.ai_prompt_file, def_settings.ai_prompt_file,
					       browse_prompt_btn, QStringLiteral("Master-Prompt-Datei"));
	edit_prompt_path->setPlaceholderText(QStringLiteral("leer = neutrale Standardanweisung (nur Ausgabeformat)"));
	auto *prompt_hint =
		new QLabel(QStringLiteral("Anweisung an die AI für jeden AI-Import (Text- oder Markdown-Datei). "
					  "Das JSON-Ausgabeformat hängt das Plugin immer selbst an. "
					  "Beispiel: examples/ablaufplan-master-prompt.md im Plugin-Datenordner."),
			   m5_group);
	tb_mark_hint(prompt_hint);
	prompt_hint->setWordWrap(true);
	m5_layout->addWidget(prompt_hint);

	QPushButton *browse_key_btn = nullptr;
	auto *edit_key_path = make_path_row(m5_layout, QStringLiteral("OPENROUTER-API-KEY-PFAD (api.env)"),
					    state_.settings.openrouter_key_path, def_settings.openrouter_key_path,
					    browse_key_btn, QStringLiteral("OpenRouter-API-Key-Pfad"));
	edit_key_path->setPlaceholderText(QStringLiteral("Datei mit der Zeile OPENROUTER_API_KEY=…"));
	auto *key_hint = new QLabel(QStringLiteral("Die Datei enthält OPENROUTER_API_KEY=… — der Key selbst wird "
						   "weder gespeichert noch protokolliert."),
				    m5_group);
	tb_mark_hint(key_hint);
	key_hint->setWordWrap(true);
	m5_layout->addWidget(key_hint);

	auto *model_lbl = new QLabel(QStringLiteral("OPENROUTER-MODELL"), m5_group);
	model_lbl->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *edit_model = new QLineEdit(QString::fromUtf8(state_.settings.openrouter_model.c_str()), m5_group);
	edit_model->setPlaceholderText(QStringLiteral("leer = automatisch (kostenloses Modell)"));
	edit_model->setAccessibleName(QStringLiteral("OpenRouter-Modell"));
	edit_model->setToolTip(QStringLiteral("Modell-ID wie auf openrouter.ai, z. B. anbieter/modell:free"));
	m5_layout->addWidget(model_lbl);
	m5_layout->addWidget(edit_model);

	QPushButton *browse_py_btn = nullptr;
	auto *edit_py_path = make_path_row(m5_layout, QStringLiteral("MARKITDOWN-PYTHON-PFAD"),
					   state_.settings.markitdown_python, def_settings.markitdown_python,
					   browse_py_btn, QStringLiteral("Markitdown-Python-Pfad"));

	QPushButton *browse_referenz_btn = nullptr;
	auto *edit_referenz_path = make_path_row(m5_layout, QStringLiteral("REFERENZ-INDEX"),
						 state_.settings.referenz_path, def_settings.referenz_path,
						 browse_referenz_btn, QStringLiteral("Referenz-Index"));

	page_ai->addWidget(m5_group);
	page_ai->addStretch(1);

	ui.edit_key_path = edit_key_path;
	ui.browse_key_btn = browse_key_btn;
	ui.edit_py_path = edit_py_path;
	ui.browse_py_btn = browse_py_btn;
	ui.edit_referenz_path = edit_referenz_path;
	ui.browse_referenz_btn = browse_referenz_btn;
	ui.edit_prompt_path = edit_prompt_path;
	ui.browse_prompt_btn = browse_prompt_btn;
	ui.edit_model = edit_model;
}

void TextboxDock::build_settings_backup_tab(QDialog &dlg, QVBoxLayout *page_backup, QLabel *status_lbl)
{
	// Tab „Backup“: Backup erstellen / wiederherstellen
	auto *backup_group = new QGroupBox(QStringLiteral("Backup"), &dlg);
	backup_group->setObjectName(QStringLiteral("tbBackupGroup"));
	auto *backup_layout = new QVBoxLayout(backup_group);
	backup_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	backup_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);
	auto *backup_btn_row = new QHBoxLayout();
	backup_btn_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *backup_btn = new QPushButton(QStringLiteral("Backup erstellen"), backup_group);
	backup_btn->setObjectName(QStringLiteral("tbBtnBackup"));
	auto *restore_btn = new QPushButton(QStringLiteral("Backup wiederherstellen …"), backup_group);
	restore_btn->setObjectName(QStringLiteral("tbBtnRestore"));
	restore_btn->setToolTip(QStringLiteral(
		"Ersetzt Karten, Profile und Einstellungen durch das Backup; das Fenster schließt dabei."));
	backup_btn_row->addWidget(backup_btn);
	backup_btn_row->addWidget(restore_btn);
	backup_btn_row->addStretch(1);
	auto *backup_hint =
		new QLabel(QStringLiteral("JSON-Backup aller Karten, Profile und Einstellungen."), backup_group);
	tb_mark_hint(backup_hint);
	backup_hint->setWordWrap(true);
	backup_layout->addLayout(backup_btn_row);
	backup_layout->addWidget(backup_hint);
	page_backup->addWidget(backup_group);
	page_backup->addStretch(1);

	connect(backup_btn, &QPushButton::clicked, &dlg, [this, status_lbl]() {
		on_backup_state();
		status_lbl->setText(QStringLiteral("Backup wird geschrieben — Ergebnis in der Dock-Statuszeile."));
	});
	/* Restore ersetzt den gesamten Zustand inkl. Einstellungen: Fenster ohne
	 * Speichern schließen, sonst würde „Speichern“ die wiederhergestellten
	 * Einstellungen mit den hier noch angezeigten alten Werten überschreiben. */
	connect(restore_btn, &QPushButton::clicked, &dlg, [this, &dlg]() {
		const QString file_name =
			QFileDialog::getOpenFileName(&dlg, QStringLiteral("JSON-Backup wiederherstellen"), QString(),
						     QStringLiteral("JSON-Backup (*.json)"), nullptr, dialog_options());
		if (file_name.isEmpty())
			return;
		dlg.reject();
		restore_state_from_file(file_name);
	});
}

QPushButton *TextboxDock::build_settings_footer(QDialog &dlg, QVBoxLayout *root, const SettingsDialogUi &ui,
						const TextboxSettings &def_settings)
{
	QLineEdit *edit_form = ui.edit_form;
	QLineEdit *edit_token = ui.edit_token;
	QPushButton *browse_btn = ui.browse_btn;
	QLineEdit *edit_key_path = ui.edit_key_path;
	QPushButton *browse_key_btn = ui.browse_key_btn;
	QLineEdit *edit_py_path = ui.edit_py_path;
	QPushButton *browse_py_btn = ui.browse_py_btn;
	QLineEdit *edit_referenz_path = ui.edit_referenz_path;
	QPushButton *browse_referenz_btn = ui.browse_referenz_btn;
	QLineEdit *edit_prompt_path = ui.edit_prompt_path;
	QPushButton *browse_prompt_btn = ui.browse_prompt_btn;
	QLineEdit *edit_model = ui.edit_model;

	auto *btn_row = new QHBoxLayout();
	btn_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *reset_btn = new QPushButton(QStringLiteral("Standardwerte"), &dlg);
	reset_btn->setObjectName(QStringLiteral("tbBtn"));
	auto *save_btn = new QPushButton(QStringLiteral("Speichern"), &dlg);
	save_btn->setObjectName(QStringLiteral("tbBtnAccent"));
	btn_row->addWidget(reset_btn);
	btn_row->addStretch(1);
	btn_row->addWidget(save_btn);
	root->addLayout(btn_row);

	connect(browse_btn, &QPushButton::clicked, &dlg, [&dlg, edit_token]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Google-OAuth-Token-Datei wählen"), edit_token->text(),
			QStringLiteral("JSON-Dateien (*.json);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_token->setText(chosen);
	});

	connect(browse_key_btn, &QPushButton::clicked, &dlg, [&dlg, edit_key_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("OpenRouter-Key-Datei (api.env) wählen"), edit_key_path->text(),
			QStringLiteral("Env-Dateien (*.env);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_key_path->setText(chosen);
	});

	connect(browse_py_btn, &QPushButton::clicked, &dlg, [&dlg, edit_py_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("MarkItDown-Python-Executable wählen"), edit_py_path->text(),
			QStringLiteral("Ausführbare Dateien (*.exe);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_py_path->setText(chosen);
	});

	connect(browse_prompt_btn, &QPushButton::clicked, &dlg, [&dlg, edit_prompt_path]() {
		// Ohne gesetzte Datei im mitgelieferten Beispielordner starten.
		QString start = edit_prompt_path->text();
		if (start.trimmed().isEmpty()) {
			const std::string anim = textbox_html::shipped_animations_dir();
			if (!anim.empty())
				start = QString::fromUtf8(
					(std::filesystem::u8path(anim).parent_path() / "examples").u8string().c_str());
		}
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Master-Prompt-Datei wählen"), start,
			QStringLiteral("Text/Markdown (*.txt *.md);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_prompt_path->setText(chosen);
	});

	connect(browse_referenz_btn, &QPushButton::clicked, &dlg, [&dlg, edit_referenz_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Referenz-Index-Datei wählen"), edit_referenz_path->text(),
			QStringLiteral("Markdown-Dateien (*.md);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_referenz_path->setText(chosen);
	});

	connect(reset_btn, &QPushButton::clicked, &dlg,
		[edit_form, edit_token, edit_key_path, edit_py_path, edit_referenz_path, edit_prompt_path, edit_model,
		 def_settings]() {
			edit_form->setText(QString());
			edit_prompt_path->setText(QString());
			edit_model->setText(QString());
			edit_token->setText(QString::fromUtf8(textbox_import::default_token_path_str()));
			edit_key_path->setText(QString::fromUtf8(def_settings.openrouter_key_path.c_str()));
			edit_py_path->setText(QString::fromUtf8(def_settings.markitdown_python.c_str()));
			edit_referenz_path->setText(QString::fromUtf8(def_settings.referenz_path.c_str()));
		});

	connect(save_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, edit_form, edit_token, edit_key_path, edit_py_path, edit_referenz_path, edit_prompt_path,
		 edit_model, def_settings]() {
			const std::string fid = edit_form->text().trimmed().toUtf8().toStdString();
			const std::string tpath = edit_token->text().trimmed().toUtf8().toStdString();
			const std::string kpath = edit_key_path->text().trimmed().toUtf8().toStdString();
			const std::string pypath = edit_py_path->text().trimmed().toUtf8().toStdString();
			const std::string lpath = edit_referenz_path->text().trimmed().toUtf8().toStdString();

			state_.settings.google_form_id = fid;
			state_.settings.token_path = tpath.empty() ? textbox_import::default_token_path_str() : tpath;
			state_.settings.openrouter_key_path = kpath.empty() ? def_settings.openrouter_key_path : kpath;
			state_.settings.markitdown_python = pypath.empty() ? def_settings.markitdown_python : pypath;
			state_.settings.referenz_path = lpath.empty() ? def_settings.referenz_path : lpath;
			state_.settings.ai_prompt_file = edit_prompt_path->text().trimmed().toUtf8().toStdString();
			state_.settings.openrouter_model = edit_model->text().trimmed().toUtf8().toStdString();

			save_state();
			set_dock_status(QStringLiteral("Einstellungen gespeichert."), false);
			dlg.accept();
		});
	return save_btn;
}

QWidget *TextboxDock::build_quick_profiles_panel(QLabel *status_lbl)
{
	/* Schnell-Profile als Panel im Tab „Profile“ des Einstellungen-Fensters
	 * (Controls, objectNames und accessibleNames bewusst stabil). */
	auto *panel = new QWidget();
	panel->setObjectName(QStringLiteral("tbQuickProfilesPanel"));
	auto *root = new QVBoxLayout(panel);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(tb_dialog_metrics::kPageSpacing);

	auto make_default_name = [this]() -> QString {
		const int next_num = static_cast<int>(state_.quick_profiles.size()) + 1;
		const QString date_str = QDate::currentDate().toString(QStringLiteral("dd.MM."));
		return QStringLiteral("Profil %1 (%2)").arg(next_num).arg(date_str);
	};

	// Gruppe 1: Aktuellen Stand als Schnell-Profil speichern
	auto *save_group = new QGroupBox(QStringLiteral("Aktuellen Stand speichern"), panel);
	auto *save_layout = new QVBoxLayout(save_group);
	save_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	save_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	auto *lbl_name = new QLabel(QStringLiteral("Name"), save_group);
	lbl_name->setObjectName(QStringLiteral("tbFieldLabel"));

	auto *save_row = new QHBoxLayout();
	save_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *name_edit = new QLineEdit(make_default_name(), save_group);
	name_edit->setPlaceholderText(QStringLiteral("Name des Schnell-Profils"));
	name_edit->setAccessibleName(QStringLiteral("Schnellprofil-Name"));
	auto *save_btn = new QPushButton(QStringLiteral("Speichern"), save_group);
	save_btn->setObjectName(QStringLiteral("tbBtnQuickSave"));
	save_row->addWidget(name_edit, 1);
	save_row->addWidget(save_btn);

	save_layout->addWidget(lbl_name);
	save_layout->addLayout(save_row);
	root->addWidget(save_group);

	// Gruppe 2: Gespeicherte Schnell-Profile verwalten
	auto *list_group = new QGroupBox(QStringLiteral("Gespeicherte Schnell-Profile"), panel);
	auto *list_layout = new QVBoxLayout(list_group);
	list_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	list_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	auto *combo = new QComboBox(list_group);
	// Keine feste Hoehe: Theme-Hoehe wie Felder/Buttons des Dialogs (siehe Import).
	combo->setAccessibleName(QStringLiteral("Schnellprofil-Auswahl"));

	auto *action_row = new QHBoxLayout();
	action_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *apply_btn = new QPushButton(QStringLiteral("Übernehmen"), list_group);
	apply_btn->setObjectName(QStringLiteral("tbBtnQuickApply"));
	auto *del_btn = new QPushButton(QStringLiteral("Löschen"), list_group);
	del_btn->setObjectName(QStringLiteral("tbBtnQuickDelete"));
	del_btn->setIcon(palette_icon("trash.svg"));
	del_btn->setIconSize(QSize(18, 18));
	del_btn->setProperty("tbDanger", true);
	action_row->addWidget(apply_btn, 1);
	action_row->addWidget(del_btn, 1);

	list_layout->addWidget(combo);
	list_layout->addLayout(action_row);
	root->addWidget(list_group);

	auto refresh_combo = [this, combo, apply_btn, del_btn]() {
		combo->clear();
		for (const auto &qp : state_.quick_profiles) {
			const QString label = QStringLiteral("%1 (%2 Karten)")
						      .arg(QString::fromUtf8(qp.name.c_str()))
						      .arg(qp.cards.size());
			combo->addItem(label);
		}
		const bool has_items = !state_.quick_profiles.empty();
		combo->setEnabled(has_items);
		apply_btn->setEnabled(has_items);
		del_btn->setEnabled(has_items);
	};

	refresh_combo();

	connect(save_btn, &QPushButton::clicked, panel,
		[this, name_edit, status_lbl, refresh_combo, make_default_name]() {
			const QString qname = name_edit->text().trimmed();
			const std::string name_utf8 =
				(qname.isEmpty() ? make_default_name() : qname).toUtf8().toStdString();
			state_.save_quick_profile(name_utf8);
			save_state();
			refresh_combo();
			name_edit->setText(make_default_name());
			refresh_top_row(); // Top-Combo kennt das neue Profil sofort, nicht erst beim Dialog-Schließen
			const QString msg = QStringLiteral("Schnell-Profil gespeichert: %1")
						    .arg(QString::fromUtf8(name_utf8.c_str()));
			status_lbl->setText(msg);
			set_dock_status(msg, false);
		});

	connect(apply_btn, &QPushButton::clicked, panel, [this, combo, status_lbl]() {
		const int idx = combo->currentIndex();
		if (idx < 0 || static_cast<std::size_t>(idx) >= state_.quick_profiles.size())
			return;

		const std::string prof_name = state_.quick_profiles[static_cast<std::size_t>(idx)].name;
		apply_quick_profile(prof_name);
		const QString msg =
			QStringLiteral("Schnell-Profil übernommen: %1").arg(QString::fromUtf8(prof_name.c_str()));
		status_lbl->setText(msg);
	});

	connect(del_btn, &QPushButton::clicked, panel, [this, combo, status_lbl, refresh_combo]() {
		const int idx = combo->currentIndex();
		if (idx < 0 || static_cast<std::size_t>(idx) >= state_.quick_profiles.size())
			return;

		const std::string prof_name = state_.quick_profiles[static_cast<std::size_t>(idx)].name;
		if (state_.remove_quick_profile(static_cast<std::size_t>(idx))) {
			save_state();
			refresh_combo();
			refresh_top_row();
			const QString msg =
				QStringLiteral("Schnell-Profil gelöscht: %1").arg(QString::fromUtf8(prof_name.c_str()));
			status_lbl->setText(msg);
			set_dock_status(msg, false);
		}
	});

	return panel;
}

void TextboxDock::on_backup_state()
{
	const QString file_name = QFileDialog::getSaveFileName(this, QStringLiteral("JSON-Backup speichern"),
							       QStringLiteral("textbox-backup.json"),
							       QStringLiteral("JSON-Backup (*.json)"), nullptr,
							       dialog_options());
	if (file_name.isEmpty())
		return;

	const std::string out_path = file_name.toUtf8().toStdString();
	const TextboxState snap = state_;
	const auto cancel = cancel_;
	QPointer<TextboxDock> self_ptr(this); // nur im GUI-Thread lesen
	const auto gui = gui_target_;

	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, self_ptr, gui, snap, out_path, file_name]() {
		ActiveJobGuard job_guard;
		if (*cancel)
			return;
		const std::string err = snap.save(out_path);
		if (*cancel)
			return;
		gui->post([cancel, self_ptr, err, file_name]() {
			if (*cancel || !self_ptr)
				return;
			if (err.empty()) {
				self_ptr->set_dock_status(QStringLiteral("Backup nach %1").arg(file_name), false);
			} else {
				self_ptr->set_dock_status(
					QStringLiteral("Backup fehlgeschlagen: %1").arg(QString::fromUtf8(err.c_str())),
					true);
			}
		});
	}).detach();
}

void TextboxDock::restore_state_from_file(const QString &file_name)
{
	if (file_name.isEmpty())
		return;

	const std::string in_path = file_name.toUtf8().toStdString();
	const auto cancel = cancel_;
	QPointer<TextboxDock> self_ptr(this); // nur im GUI-Thread lesen
	const auto gui = gui_target_;

	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, self_ptr, gui, in_path, file_name]() {
		ActiveJobGuard job_guard;
		if (*cancel)
			return;
		TextboxState restored;
		const std::string err = restored.restore_backup(in_path);
		if (*cancel)
			return;
		gui->post([cancel, self_ptr, err, restored = std::move(restored), file_name]() mutable {
			if (*cancel || !self_ptr)
				return;
			if (!err.empty()) {
				self_ptr->set_dock_status(
					QStringLiteral("Restore fehlgeschlagen: %1").arg(QString::fromUtf8(err.c_str())),
					true);
				return;
			}

			std::vector<std::string> prev_ids;
			prev_ids.reserve(self_ptr->state_.cards.size());
			for (const auto &c : self_ptr->state_.cards)
				prev_ids.push_back(c.id);

			// Undo stellt den kompletten Vorher-Stand her (Karten, Einstellungen,
			// Schnell- und Farbprofile) — Restore ersetzt sie alle.
			TextboxUndoData prev = self_ptr->state_.undo_data();
			self_ptr->state_ = std::move(restored);
			self_ptr->state_.undo_capture_from(std::move(prev));
			self_ptr->sync_undo_button();
			self_ptr->save_state();
			self_ptr->sync_all_cards_live(prev_ids);
			if (*cancel)
				return;
			self_ptr->rebuild_rows();
			self_ptr->set_dock_status(QStringLiteral("Restore erfolgreich: %1").arg(file_name), false);
		});
	}).detach();
}

void TextboxDock::on_open_templates_folder()
{
	const std::string dir = textbox_html::templates_dir();
	if (dir.empty()) {
		set_dock_status(QStringLiteral("Vorlagen-Ordner konnte nicht bestimmt werden."), true);
		return;
	}

	// Beispiele seeden, wenn der user-Ordner noch leer ist (kopiert aus dem
	// builtin-Data-Verzeichnis; Überschreiben existierender Dateien = NO-OP).
	const std::string builtin = textbox_html::builtin_templates_dir();
	if (!builtin.empty()) {
		std::error_code ec;
		for (const auto &entry : std::filesystem::directory_iterator(builtin, ec)) {
			if (!entry.is_regular_file())
				continue;
			const std::filesystem::path dst = std::filesystem::u8path(dir) / entry.path().filename();
			if (std::filesystem::exists(dst, ec))
				continue;
			std::filesystem::copy_file(entry.path(), dst, std::filesystem::copy_options::overwrite_existing,
						   ec);
		}
	}
	refresh_templates_ui();

	const QUrl url = QUrl::fromLocalFile(QString::fromUtf8(dir.c_str()));
	if (!QDesktopServices::openUrl(url)) {
		set_dock_status(
			QStringLiteral("Ordner konnte nicht geöffnet werden: %1").arg(QString::fromUtf8(dir.c_str())),
			true);
		return;
	}
	set_dock_status(QStringLiteral("Vorlagen-Ordner geöffnet: %1").arg(QString::fromUtf8(dir.c_str())), false);
}

void TextboxDock::on_copy_template_from_classic()
{
	bool ok = false;
	const QString raw_name =
		QInputDialog::getText(this, QStringLiteral("Vorlage aus index.html (classic) kopieren"),
				      QStringLiteral("Vorlagename (Datei <name>.html im Vorlagen-Ordner):"),
				      QLineEdit::Normal, QStringLiteral("meine-vorlage"), &ok);
	if (!ok)
		return;
	QString name = raw_name.trimmed();
	name.replace(QRegularExpression(QStringLiteral("[^a-zA-Z0-9_-]")), QStringLiteral("_"));
	if (name.isEmpty()) {
		set_dock_status(QStringLiteral("Bitte einen Vorlagennamen eingeben."), true);
		return;
	}

	const std::string src_path = textbox_html::resolve_textbox_path(state_.settings);
	QFile src(QString::fromUtf8(src_path.c_str()));
	if (!src.open(QIODevice::ReadOnly)) {
		set_dock_status(
			QStringLiteral("index.html (classic) nicht lesbar: %1").arg(QString::fromUtf8(src_path.c_str())),
			true);
		return;
	}
	const QByteArray contents = src.readAll();
	src.close();
	if (contents.isEmpty()) {
		set_dock_status(QStringLiteral("index.html (classic) ist leer."), true);
		return;
	}

	const std::string dir = textbox_html::templates_dir();
	if (dir.empty()) {
		set_dock_status(QStringLiteral("Vorlagen-Ordner konnte nicht bestimmt werden."), true);
		return;
	}
	const QString dst = QString::fromUtf8(dir.c_str()) + "/" + name + ".html";
	QFile out(dst);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		set_dock_status(QStringLiteral("Vorlage konnte nicht geschrieben werden: %1").arg(dst), true);
		return;
	}
	out.write(contents);
	out.close();

	refresh_templates_ui();
	set_dock_status(QStringLiteral("Vorlage \"%1\" aus index.html kopiert").arg(name), false);
}
