/*
 * textbox-settings-ai.cpp — Tab „AI-Import“ des Einstellungen-Fensters:
 * Anbieter, Basis-URL, API-Key-Datei, Modell (mit „Modelle laden“) und
 * „Verbindung testen“, dazu Master-Prompt, MarkItDown-Python und Nachschlagetabelle (Referenz-Index).
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-ai.hpp"
#include "textbox-cancel.hpp"
#include "textbox-dock.hpp"
#include "textbox-dock-helpers.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-jobs.hpp"
#include "textbox-settings-dialog-ui.hpp"
#include "textbox-state.hpp"
#include "widgets/tb-buttons.hpp"

#include <obs.h>

#include <QAbstractItemView>
#include <QComboBox>
#include <QCompleter>
#include <QDialog>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <vector>

using namespace tb::ui;

namespace {

// Rolle mit Zusatztext (Name, Preis) eines Modell-Eintrags: nur in der Liste
// gezeigt, das Eingabefeld behält die reine Modell-ID.
constexpr int kModelExtraRole = Qt::UserRole + 1;

const QString &auto_free_label()
{
	static const QString s = QStringLiteral("Automatisch (kostenlose Modelle)");
	return s;
}

class ModelItemDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

protected:
	void initStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const override
	{
		QStyledItemDelegate::initStyleOption(option, index);
		const QString extra = index.data(kModelExtraRole).toString();
		if (!extra.isEmpty())
			option->text += QStringLiteral("  —  ") + extra;
	}
};

// Entwürfe aller Anbieter, solange das Fenster offen ist: ein Wechsel des
// Anbieters verwirft keine Eingaben, gespeichert wird erst mit „Speichern“.
struct AiTabState {
	std::string current;
	std::map<std::string, AiProviderSettings> per;
	std::map<std::string, std::vector<textbox_ai::ModelInfo>> loaded;
	std::shared_ptr<std::atomic<bool>> job_cancel = std::make_shared<std::atomic<bool>>(false);
	// Ein Aufruf zur Zeit. Die Buttons bleiben aktiv: ein deaktivierter Button gäbe
	// den Fokus an das nächste Feld ab (Master-Prompt, Text markiert).
	bool busy = false;
};

QString model_extra(const textbox_ai::ModelInfo &m)
{
	QStringList parts;
	if (!m.name.empty())
		parts << QString::fromUtf8(m.name.c_str());
	const std::string price = textbox_ai::format_model_price(m);
	if (!price.empty())
		parts << QString::fromUtf8(price.c_str());
	return parts.join(QStringLiteral(" · "));
}

} // namespace

void TextboxDock::build_settings_ai_tab(QDialog &dlg, QVBoxLayout *page_ai, const TextboxSettings &def_settings,
					SettingsDialogUi &ui)
{
	auto st = std::make_shared<AiTabState>();
	for (const auto &p : textbox_ai::providers())
		st->per[p.id] = ai_provider_settings(state_.settings, p.id);
	st->current = textbox_ai::provider_or_default(effective_ai_provider(state_.settings)).id;
	// Laufende „Modelle laden“/„Verbindung testen“ enden mit dem Fenster.
	connect(&dlg, &QDialog::finished, &dlg, [st]() { *st->job_cancel = true; });

	auto make_label = [](const QString &text, QWidget *parent) {
		auto *lbl = new QLabel(text, parent);
		lbl->setObjectName(QStringLiteral("tbFieldLabel"));
		return lbl;
	};
	auto make_browse_btn = [this](QWidget *parent, const QString &acc_name) {
		auto *btn = new IconSquareButton(tb_icon_sz(parent), parent);
		btn->setObjectName(QStringLiteral("tbBtn"));
		btn->setIcon(palette_icon("folder.svg"));
		btn->setIconSize(QSize(16, 16));
		btn->setToolTip(QStringLiteral("Datei wählen"));
		btn->setAccessibleName(acc_name + QStringLiteral(" wählen"));
		return btn;
	};
	// Abschnitt, der je nach Anbieter ein- oder ausgeblendet wird.
	auto make_section = [](QWidget *parent, QVBoxLayout *into) {
		auto *w = new QWidget(parent);
		auto *l = new QVBoxLayout(w);
		l->setContentsMargins(0, 0, 0, 0);
		l->setSpacing(tb_dialog_metrics::kGroupSpacing);
		into->addWidget(w);
		return std::pair<QWidget *, QVBoxLayout *>{w, l};
	};

	// ---- Gruppe „AI-Anbieter“ ----
	auto *prov_group = new QGroupBox(QStringLiteral("AI-Anbieter"), &dlg);
	prov_group->setObjectName(QStringLiteral("tbAiProviderGroup"));
	auto *prov_layout = new QVBoxLayout(prov_group);
	prov_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	prov_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	prov_layout->addWidget(make_label(QStringLiteral("ANBIETER"), prov_group));
	auto *provider_combo = new QComboBox(prov_group);
	provider_combo->setObjectName(QStringLiteral("tbAiProvider"));
	provider_combo->setAccessibleName(QStringLiteral("AI-Anbieter"));
	for (const auto &p : textbox_ai::providers())
		provider_combo->addItem(QString::fromUtf8(p.display_name), QString::fromUtf8(p.id));
	prov_layout->addWidget(provider_combo);

	// Einzeln statt als structured binding: Lambdas fangen url_box ein (C++17).
	const auto url_section = make_section(prov_group, prov_layout);
	auto *url_box = url_section.first;
	auto *url_layout = url_section.second;
	url_layout->addWidget(make_label(QStringLiteral("BASIS-URL"), url_box));
	auto *edit_url = new QLineEdit(url_box);
	edit_url->setObjectName(QStringLiteral("tbAiBaseUrl"));
	edit_url->setAccessibleName(QStringLiteral("Basis-URL des AI-Servers"));
	url_layout->addWidget(edit_url);
	auto *url_hint = new QLabel(url_box);
	tb_mark_hint(url_hint);
	url_hint->setWordWrap(true);
	url_layout->addWidget(url_hint);

	// Einzeln statt als structured binding: Lambdas fangen key_box ein (C++17).
	const auto key_section = make_section(prov_group, prov_layout);
	auto *key_box = key_section.first;
	auto *key_layout = key_section.second;
	key_layout->addWidget(make_label(QStringLiteral("API-KEY-DATEI"), key_box));
	auto *key_row = new QHBoxLayout();
	key_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *edit_key_path = new QLineEdit(key_box);
	edit_key_path->setObjectName(QStringLiteral("tbAiKeyPath"));
	edit_key_path->setAccessibleName(QStringLiteral("API-Key-Datei"));
	auto *browse_key_btn = make_browse_btn(key_box, QStringLiteral("API-Key-Datei"));
	key_row->addWidget(edit_key_path, 1);
	key_row->addWidget(browse_key_btn);
	key_layout->addLayout(key_row);
	auto *key_hint = new QLabel(key_box);
	tb_mark_hint(key_hint);
	key_hint->setWordWrap(true);
	key_layout->addWidget(key_hint);

	prov_layout->addWidget(make_label(QStringLiteral("MODELL"), prov_group));
	auto *model_row = new QHBoxLayout();
	model_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *model_combo = new QComboBox(prov_group);
	model_combo->setObjectName(QStringLiteral("tbAiModel"));
	model_combo->setAccessibleName(QStringLiteral("AI-Modell"));
	model_combo->setEditable(true);
	model_combo->setInsertPolicy(QComboBox::NoInsert);
	model_combo->setMaxVisibleItems(20);
	model_combo->setItemDelegate(new ModelItemDelegate(model_combo));
	model_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	model_combo->setMinimumContentsLength(24);
	if (QCompleter *comp = model_combo->completer()) {
		comp->setCaseSensitivity(Qt::CaseInsensitive);
		comp->setFilterMode(Qt::MatchContains);
		comp->setCompletionMode(QCompleter::PopupCompletion);
	}
	auto *load_models_btn = new QPushButton(QStringLiteral("Modelle laden"), prov_group);
	load_models_btn->setObjectName(QStringLiteral("tbBtnAiLoadModels"));
	load_models_btn->setToolTip(QStringLiteral("Modell-Liste beim Anbieter abfragen"));
	model_row->addWidget(model_combo, 1);
	model_row->addWidget(load_models_btn);
	prov_layout->addLayout(model_row);
	auto *model_hint = new QLabel(prov_group);
	tb_mark_hint(model_hint);
	model_hint->setWordWrap(true);
	prov_layout->addWidget(model_hint);

	auto *test_row = new QHBoxLayout();
	test_row->setSpacing(tb_dialog_metrics::kRowSpacing);
	auto *test_btn = new QPushButton(QStringLiteral("Verbindung testen"), prov_group);
	test_btn->setObjectName(QStringLiteral("tbBtnAiTest"));
	test_btn->setToolTip(QStringLiteral("Sendet eine sehr kurze Anfrage an das gewählte Modell"));
	test_row->addWidget(test_btn);
	test_row->addStretch(1);
	prov_layout->addLayout(test_row);
	auto *ai_status = new QLabel(prov_group);
	ai_status->setObjectName(QStringLiteral("tbAiProviderStatus"));
	ai_status->setWordWrap(true);
	ai_status->setTextInteractionFlags(Qt::TextSelectableByMouse);
	prov_layout->addWidget(ai_status);

	page_ai->addWidget(prov_group);

	// ---- Anbieter-Logik ----
	auto current_info = [st]() -> const textbox_ai::ProviderInfo & {
		return textbox_ai::provider_or_default(st->current);
	};
	auto model_value = [model_combo]() -> std::string {
		const QString t = model_combo->currentText().trimmed();
		if (t == auto_free_label())
			return textbox_ai::kModelAutoFree;
		return t.toUtf8().toStdString();
	};
	auto store_fields = [st, edit_url, edit_key_path, model_value, current_info]() {
		const auto &info = current_info();
		AiProviderSettings ps;
		const std::string url = edit_url->text().trimmed().toUtf8().toStdString();
		// Standard-URL nicht festschreiben: so greift ein späterer neuer Standard.
		ps.base_url = textbox_ai::effective_base_url(info, url) == info.default_base_url ? "" : url;
		ps.key_path = edit_key_path->text().trimmed().toUtf8().toStdString();
		ps.model = model_value();
		st->per[st->current] = ps;
	};
	auto update_model_hint = [st, model_combo, model_hint, current_info]() {
		const auto &info = current_info();
		const QString text = model_combo->currentText().trimmed();
		QString hint;
		const int idx = text.isEmpty() ? -1 : model_combo->findText(text, Qt::MatchFixedString);
		if (idx >= 0) {
			hint = model_combo->itemData(idx, kModelExtraRole).toString();
			if (text == auto_free_label())
				hint = QStringLiteral(
					"Wählt bei jedem Import ein kostenloses Modell (wechselnde Qualität, "
					"oft ausgelastet).");
		} else if (text.isEmpty()) {
			if (*info.default_model) {
				hint = QStringLiteral("Leer = Standard: %1").arg(QString::fromUtf8(info.default_model));
				const int di = model_combo->findText(QString::fromUtf8(info.default_model));
				const QString extra = di >= 0 ? model_combo->itemData(di, kModelExtraRole).toString()
							      : QString();
				if (!extra.isEmpty())
					hint += QStringLiteral(" (%1)").arg(extra);
			} else {
				hint = QStringLiteral("Leer = das erste Modell, das der Server meldet.");
			}
		} else if (st->loaded.count(info.id) && !st->loaded[info.id].empty()) {
			hint = QStringLiteral("Nicht in der geladenen Liste – Modell-ID prüfen.");
		}
		model_hint->setText(hint);
		model_hint->setVisible(!hint.isEmpty());
	};
	auto fill_model_combo = [st, model_combo, current_info, update_model_hint](const std::string &value) {
		const auto &info = current_info();
		const QSignalBlocker block(model_combo);
		model_combo->clear();
		std::map<std::string, textbox_ai::ModelInfo> known;
		const auto lit = st->loaded.find(info.id);
		if (lit != st->loaded.end()) {
			for (const auto &m : lit->second)
				known[m.id] = m;
		}
		std::set<std::string> added;
		auto add = [&](const std::string &id) {
			if (id.empty() || !added.insert(id).second)
				return;
			if (id == textbox_ai::kModelAutoFree) {
				model_combo->addItem(auto_free_label());
				model_combo->setItemData(model_combo->count() - 1, QStringLiteral("kostenlos"),
							 kModelExtraRole);
				return;
			}
			model_combo->addItem(QString::fromUtf8(id.c_str()));
			auto k = known.find(id);
			if (k != known.end())
				model_combo->setItemData(model_combo->count() - 1, model_extra(k->second),
							 kModelExtraRole);
		};
		for (const char *p : info.presets) {
			if (!p)
				break;
			add(p);
		}
		if (lit != st->loaded.end()) {
			std::vector<std::string> ids;
			for (const auto &m : lit->second)
				ids.push_back(m.id);
			std::sort(ids.begin(), ids.end());
			for (const auto &id : ids)
				add(id);
		}
		model_combo->setCurrentIndex(-1);
		const QString shown = value == textbox_ai::kModelAutoFree ? auto_free_label()
									  : QString::fromUtf8(value.c_str());
		model_combo->setEditText(shown);
		if (model_combo->lineEdit()) {
			model_combo->lineEdit()->setPlaceholderText(
				*info.default_model ? QStringLiteral("leer = Standard (%1)")
							      .arg(QString::fromUtf8(info.default_model))
						    : QStringLiteral("leer = erstes Modell des Servers"));
		}
		update_model_hint();
	};
	auto load_fields = [st, edit_url, edit_key_path, url_box, key_box, url_hint, key_hint, ai_status,
			    fill_model_combo, current_info]() {
		const auto &info = current_info();
		const AiProviderSettings &ps = st->per[info.id];
		edit_url->setText(QString::fromUtf8(textbox_ai::effective_base_url(info, ps.base_url).c_str()));
		edit_url->setPlaceholderText(QString::fromUtf8(info.default_base_url));
		url_hint->setText(
			info.local
				? QStringLiteral("Adresse des lokalen Servers (Standard: %1). Ein Key ist nicht nötig.")
					  .arg(QString::fromUtf8(info.default_base_url))
				: QStringLiteral("Adresse eines OpenAI-kompatiblen Servers inkl. /v1."));
		url_box->setVisible(info.show_base_url);

		edit_key_path->setText(QString::fromUtf8(ps.key_path.c_str()));
		QString hint;
		if (info.key_required) {
			const QString name = QString::fromUtf8(info.key_file_name);
			hint = QStringLiteral("Datei mit der Zeile %1=… ").arg(name);
			if (info.env_var) {
				hint += info.env_var_alt
						? QStringLiteral("– ohne Datei gilt die Umgebungsvariable %1 bzw. %2. ")
							  .arg(QString::fromUtf8(info.env_var),
							       QString::fromUtf8(info.env_var_alt))
						: QStringLiteral("– ohne Datei gilt die Umgebungsvariable %1. ")
							  .arg(QString::fromUtf8(info.env_var));
			}
		} else {
			hint = QStringLiteral(
				       "Optional: nur nötig, wenn am Server ein API-Key eingerichtet ist (Datei mit "
				       "der Zeile %1=… oder nur dem Key). ")
				       .arg(QString::fromUtf8(info.key_file_name ? info.key_file_name : "API_KEY"));
		}
		hint += QStringLiteral("Der Key wird weder gespeichert noch angezeigt oder protokolliert.");
		key_hint->setText(hint);
		edit_key_path->setPlaceholderText(info.key_required
							  ? QStringLiteral("Pfad zur Key-Datei (z. B. api.env)")
							  : QStringLiteral("optional"));
		key_box->setVisible(info.key_supported);

		fill_model_combo(ps.model);
		ai_status->clear();
		ai_status->setVisible(false);
	};

	const int cur_idx = provider_combo->findData(QString::fromUtf8(st->current.c_str()));
	provider_combo->setCurrentIndex(cur_idx < 0 ? 0 : cur_idx);
	load_fields();

	connect(provider_combo, &QComboBox::currentIndexChanged, &dlg,
		[st, provider_combo, store_fields, load_fields](int idx) {
			if (idx < 0)
				return;
			store_fields();
			st->current = provider_combo->itemData(idx).toString().toUtf8().toStdString();
			load_fields();
		});
	connect(model_combo, &QComboBox::editTextChanged, &dlg,
		[update_model_hint](const QString &) { update_model_hint(); });
	connect(browse_key_btn, &QPushButton::clicked, &dlg, [&dlg, edit_key_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("API-Key-Datei wählen"), edit_key_path->text(),
			QStringLiteral("Env-/Textdateien (*.env *.txt);;Alle Dateien (*.*)"), nullptr,
			dialog_options());
		if (!chosen.isEmpty())
			edit_key_path->setText(chosen);
	});

	// Hintergrund-Aufrufe: Key wird erst im Worker gelesen, Ergebnis per
	// GuiTarget zurück; nach Fenster-Schluss (job_cancel) wird nichts mehr angezeigt.
	auto run_job = [this, &dlg, st, store_fields, ai_status, fill_model_combo, model_value](bool test) {
		if (st->busy)
			return;
		st->busy = true;
		store_fields();
		const std::string pid = st->current;
		const AiProviderSettings ps = st->per[pid];
		const auto cancel = cancel_;
		const auto job_cancel = st->job_cancel;
		const auto gui = gui_target_;
		QPointer<TextboxDock> self_ptr(this);
		QPointer<QDialog> dlg_ptr(&dlg);
		const auto &info = textbox_ai::provider_or_default(pid);
		ai_status->setVisible(true);
		ai_status->setText(
			test ? QStringLiteral("Teste Verbindung zu %1 …").arg(QString::fromUtf8(info.display_name))
			     : QStringLiteral("Lade Modell-Liste von %1 …").arg(QString::fromUtf8(info.display_name)));

		std::thread([cancel, job_cancel, gui, self_ptr, dlg_ptr, st, pid, ps, test, ai_status, fill_model_combo,
			     model_value]() {
			ActiveJobGuard job_guard;
			if (*cancel || *job_cancel)
				return;
			textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());
			const auto &pinfo = textbox_ai::provider_or_default(pid);
			const textbox_ai::KeyResolution key =
				textbox_ai::resolve_api_key(pinfo, ps.key_path, ps.base_url);
			textbox_ai::AiConnection conn{pid, ps.base_url, key.key, ps.model};
			std::vector<textbox_ai::ModelInfo> models;
			std::string msg;
			bool ok = false;
			try {
				if (!key.err.empty() && key.key.empty())
					throw std::runtime_error(key.err);
				if (test) {
					msg = textbox_ai::test_connection(conn, job_cancel);
					if (!key.source.empty())
						msg += " Key aus " + key.source + ".";
				} else {
					models = textbox_ai::list_models(conn, job_cancel);
					msg = std::to_string(models.size()) + " Modelle geladen.";
				}
				ok = true;
			} catch (const std::exception &ex) {
				msg = ex.what();
			}
			if (*cancel || *job_cancel)
				return;
			blog(LOG_INFO, "[textbox] AI-Einstellungen: %s %s (%s)",
			     test ? "Verbindungstest" : "Modell-Liste", ok ? "ok" : "fehlgeschlagen",
			     pinfo.display_name);
			gui->post([cancel, job_cancel, self_ptr, dlg_ptr, st, pid, test, ok, models = std::move(models),
				   msg, ai_status, fill_model_combo, model_value]() mutable {
				if (*cancel || *job_cancel || !self_ptr || !dlg_ptr)
					return;
				st->busy = false;
				if (ok && !test)
					st->loaded[pid] = std::move(models);
				// Antwort zu einem inzwischen abgewählten Anbieter nicht anzeigen.
				if (pid != st->current)
					return;
				// Liste neu füllen, die Eingabe bleibt stehen.
				if (ok && !test)
					fill_model_combo(model_value());
				ai_status->setVisible(true);
				ai_status->setText(QString::fromUtf8(msg.c_str()));
			});
		}).detach();
	};
	connect(load_models_btn, &QPushButton::clicked, &dlg, [run_job]() { run_job(false); });
	connect(test_btn, &QPushButton::clicked, &dlg, [run_job]() { run_job(true); });

	ui.commit_ai = [st, store_fields](TextboxSettings &s) {
		store_fields();
		// OpenRouter bleibt als leerer Wert gespeichert: alte Zustände bleiben byte-gleich.
		s.ai_provider = st->current == textbox_ai::kDefaultProviderId ? "" : st->current;
		for (const auto &[id, ps] : st->per)
			set_ai_provider_settings(s, id, ps);
	};
	ui.reset_ai = [st, provider_combo, load_fields]() {
		for (auto &kv : st->per)
			kv.second = AiProviderSettings{};
		const int idx = provider_combo->findData(QString::fromUtf8(textbox_ai::kDefaultProviderId));
		if (provider_combo->currentIndex() == idx) {
			load_fields();
		} else {
			// currentIndexChanged speichert sonst die alten Felder in den Entwurf zurück.
			const QSignalBlocker block(provider_combo);
			provider_combo->setCurrentIndex(idx);
			st->current = textbox_ai::kDefaultProviderId;
			load_fields();
		}
	};

	// ---- Gruppe „AI-Import“ (Dokument und Anweisung) ----
	auto *m5_group = new QGroupBox(QStringLiteral("AI-Import"), &dlg);
	auto *m5_layout = new QVBoxLayout(m5_group);
	m5_layout->setContentsMargins(tb_dialog_metrics::kGroupMargins);
	m5_layout->setSpacing(tb_dialog_metrics::kGroupSpacing);

	auto make_path_row = [make_label, make_browse_btn, m5_group](QVBoxLayout *parent_l, const QString &label_txt,
								     const std::string &cur_val,
								     const std::string &def_val, QPushButton *&out_btn,
								     const QString &acc_name) -> QLineEdit * {
		auto *row = new QHBoxLayout();
		row->setSpacing(tb_dialog_metrics::kRowSpacing);
		const std::string v = cur_val.empty() ? def_val : cur_val;
		auto *edit = new QLineEdit(QString::fromUtf8(v.c_str()), m5_group);
		edit->setPlaceholderText(QString::fromUtf8(def_val.c_str()));
		edit->setAccessibleName(acc_name);
		out_btn = make_browse_btn(m5_group, acc_name);
		row->addWidget(edit, 1);
		row->addWidget(out_btn);
		parent_l->addWidget(make_label(label_txt, m5_group));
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

	QPushButton *browse_py_btn = nullptr;
	auto *edit_py_path = make_path_row(m5_layout, QStringLiteral("MARKITDOWN-PYTHON-PFAD"),
					   state_.settings.markitdown_python, def_settings.markitdown_python,
					   browse_py_btn, QStringLiteral("Markitdown-Python-Pfad"));

	QPushButton *browse_referenz_btn = nullptr;
	// Neutral benannt (nicht nur Liednummern); der State-Schlüssel referenz_path bleibt.
	auto *edit_referenz_path = make_path_row(m5_layout, QStringLiteral("NACHSCHLAGETABELLE (REFERENZ-INDEX)"),
						 state_.settings.referenz_path, def_settings.referenz_path,
						 browse_referenz_btn,
						 QStringLiteral("Nachschlagetabelle (Referenz-Index)"));
	auto *referenz_hint = new QLabel(
		QStringLiteral(
			"Optional: ordnet Nummern einen Titel zu, z. B. Liednummer → Liedtitel. Beim AI-Import "
			"(auch bei der Offline-Analyse) und beim Formular-Import gilt: Ist Zeile 3 leer und steht "
			"in Zeile 2 eine Nummer, wird der Titel aus der Tabelle eingesetzt. Format: Markdown-Tabelle "
			"mit Kopfzeile „| Nr | Titel |“, danach je Eintrag eine Zeile wie „| 123 | Großer Gott |“."),
		m5_group);
	tb_mark_hint(referenz_hint);
	referenz_hint->setWordWrap(true);
	m5_layout->addWidget(referenz_hint);

	page_ai->addWidget(m5_group);
	page_ai->addStretch(1);

	ui.edit_py_path = edit_py_path;
	ui.browse_py_btn = browse_py_btn;
	ui.edit_referenz_path = edit_referenz_path;
	ui.browse_referenz_btn = browse_referenz_btn;
	ui.edit_prompt_path = edit_prompt_path;
	ui.browse_prompt_btn = browse_prompt_btn;
}
