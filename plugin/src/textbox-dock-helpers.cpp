/*
 * textbox-dock-helpers.cpp — gemeinsame Helfer des Docks (siehe Header).
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock-helpers.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-ai.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-html.hpp"
#include "textbox-import.hpp"
#include "textbox-palette.hpp"
#include "textbox-profiles.hpp"

#include <obs.hpp>

#include <QLabel>
#include <QToolButton>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
/* UI-Zustand der Haupt-Dialoge (zuletzt geöffneter Tab / Schienen-
 * Eintrag) als obs_data neben der State-Datei — analog zu Advanced Scene
 * Switchers SaveLastOpenedTab/SetCurrentTab (tab-helpers.cpp). */
static std::string tb_ui_state_path(const std::string &state_path)
{
	if (state_path.empty())
		return {};
	return (std::filesystem::u8path(state_path).parent_path() / "ui-state.json").u8string();
}
} // namespace

namespace tb::ui {

int tb_load_ui_int(const std::string &state_path, const char *key, int def_val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return def_val;
	OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		return def_val;
	obs_data_set_default_int(data, key, def_val);
	return static_cast<int>(obs_data_get_int(data, key));
}

void tb_save_ui_int(const std::string &state_path, const char *key, int val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return;
	OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		data = obs_data_create();
	obs_data_set_int(data, key, val);
	obs_data_save_json_safe(data, path.c_str(), "tmp", "bak");
}

std::string tb_load_ui_string(const std::string &state_path, const char *key)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return {};
	OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		return {};
	const char *v = obs_data_get_string(data, key);
	return v ? std::string(v) : std::string();
}

void tb_save_ui_string(const std::string &state_path, const char *key, const std::string &val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return;
	OBSDataAutoRelease data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		data = obs_data_create();
	obs_data_set_string(data, key, val.c_str());
	obs_data_save_json_safe(data, path.c_str(), "tmp", "bak");
}

void tb_mark_hint(QLabel *label)
{
	label->setObjectName(QStringLiteral("tbHint"));
	label->setStyleSheet(
		QStringLiteral("QLabel#tbHint { color: %1; }").arg(tb_palette::css(tb_palette::hint_text())));
}

/* Rahmenfarbe fuer Karten-Gruppen: aus der OBS-Palette (Window -> WindowText). */
QString tb_group_border_color()
{
	return tb_palette::css(tb_palette::group_border());
}

// Normalisiert eine template_id: liegt ein absoluter Pfad innerhalb des
// Vorlagen-Ordners (plugin_config/textbox-studio/templates), wird auf den
// einfachen Dateinamen ohne .html-Extension verkürzt.
// Pfade außerhalb bleiben unverändert.
QString normalize_template_id(const QString &raw)
{
	// templates_dir() legt den Ordner an: bei leerer ID wie bisher gar nicht aufrufen.
	if (raw.isEmpty())
		return raw;
	return tb::logic::normalize_template_id(raw, QString::fromStdString(textbox_html::templates_dir()));
}

// Regel: alle Datei-Picker nutzen den NATIVEN Windows-Dialog,
// kein Qt-eigener Dialog.
QFileDialog::Options dialog_options()
{
	return QFileDialog::Options();
}

// Abschnittsüberschrift als QToolButton (einklappbare Bereiche).
QToolButton *make_section_toolbtn(const QString &text, QWidget *parent)
{
	auto *btn = new QToolButton(parent);
	btn->setObjectName(QStringLiteral("tbFieldLabel"));
	btn->setAutoRaise(true);
	btn->setText(text);
	btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
	btn->setContentsMargins(0, 0, 0, 0);
	btn->setFixedHeight(tb_bar_h(parent)); // so hoch wie die Chips derselben Kopfzeile
	return btn;
}

std::map<std::string, std::pair<std::string, std::string>> load_reference_table(const std::string &referenz_path)
{
	if (referenz_path.empty())
		return {};
	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(referenz_path);
	if (!std::filesystem::exists(fsp, ec) || ec)
		return {};
	std::ifstream in(fsp, std::ios::binary);
	if (!in.is_open())
		return {};
	std::ostringstream ss;
	ss << in.rdbuf();
	return textbox_ai::parse_reference_table(ss.str());
}

// Erzeugt eine Standardkarte für Index i (box1..boxN) mit Standardprofil "Karte Dunkel".
TextboxCard make_default_card(std::size_t i)
{
	TextboxCard c;
	c.id = "box" + std::to_string(i + 1);
	c.profile = "Karte Dunkel";
	if (const TextboxProfile *prof = profile_by_name(c.profile)) {
		profile_apply(*prof, c);
	}
	return c;
}

// Prüft, ob zeile1 der Karte i einem Standard-Eintrag entspricht.
bool is_standard_card(const TextboxCard &c, std::size_t i)
{
	return i < textbox_import::PROGRAM_POINTS.size() && c.zeile1 == textbox_import::PROGRAM_POINTS[i];
}

std::vector<std::array<std::string, 3>> ai_points_to_lines(const std::vector<textbox_ai::AiPoint> &points)
{
	std::vector<std::array<std::string, 3>> out;
	out.reserve(points.size());
	for (const auto &pt : points)
		out.push_back({pt.zeile1, pt.zeile2, pt.zeile3});
	return out;
}

} // namespace tb::ui
