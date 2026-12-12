/*
 * textbox-dock-helpers.cpp — shared helpers of the dock (see header).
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
/* UI state of the main dialogs (last opened tab / rail
 * entry) as obs_data next to the state file — like Advanced Scene
 * Switcher's SaveLastOpenedTab/SetCurrentTab (tab-helpers.cpp). */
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

/* Frame color for card groups: from the OBS palette (Window -> WindowText). */
QString tb_group_border_color()
{
	return tb_palette::css(tb_palette::group_border());
}

// Normalizes a template_id: if an absolute path lies inside the templates folder
// (plugin_config/textbox-studio/templates), it is shortened to the simple file name
// without the .html extension. Paths outside stay unchanged.
QString normalize_template_id(const QString &raw)
{
	// templates_dir() creates the folder: with an empty ID do not call it at all, as
	// before.
	if (raw.isEmpty())
		return raw;
	return tb::logic::normalize_template_id(raw, QString::fromStdString(textbox_html::templates_dir()));
}

// Rule: all file pickers use the NATIVE Windows dialog, no Qt-own dialog.
QFileDialog::Options dialog_options()
{
	return QFileDialog::Options();
}

// Section heading as a QToolButton (collapsible areas).
QToolButton *make_section_toolbtn(const QString &text, QWidget *parent)
{
	auto *btn = new QToolButton(parent);
	btn->setObjectName(QStringLiteral("tbFieldLabel"));
	btn->setAutoRaise(true);
	btn->setText(text);
	btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
	btn->setContentsMargins(0, 0, 0, 0);
	btn->setFixedHeight(tb_bar_h(parent)); // as high as the chips of the same header row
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

// Creates a default card for index i (box1..boxN) with the default profile "Karte
// Dunkel".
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

// Checks whether zeile1 of card i matches a default entry.
bool is_standard_card(const TextboxCard &c, std::size_t i)
{
	return i < textbox_import::PROGRAM_POINTS.size() && c.zeile1 == textbox_import::PROGRAM_POINTS[i];
}

std::vector<ImportEntry> ai_points_to_lines(const std::vector<textbox_ai::AiPoint> &points)
{
	return points;
}

} // namespace tb::ui
