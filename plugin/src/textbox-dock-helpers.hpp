/*
 * textbox-dock-helpers.hpp — small stateless helpers shared by several parts of the
 * dock (dock, card row, dialogs, scene sync).
 */

#pragma once

#include "textbox-ai.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-state.hpp"

#include <QFileDialog>
#include <QString>

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

class QLabel;
class QToolButton;
class QWidget;

namespace tb::ui {

// Number of default cards when the state file is missing or damaged.
constexpr int kDefaultCardCount = 12;

// UI state of the dialogs (last opened tab / rail entry) in ui-state.json.
int tb_load_ui_int(const std::string &state_path, const char *key, int def_val);
void tb_save_ui_int(const std::string &state_path, const char *key, int val);
std::string tb_load_ui_string(const std::string &state_path, const char *key);
void tb_save_ui_string(const std::string &state_path, const char *key, const std::string &val);

// Hint label (objectName tbHint) muted. Dialogs get no plugin QSS and the OBS QSS sets
// QWidget { color }, hence the color on the label itself (palette role hint_text).
void tb_mark_hint(QLabel *label);

// Frame color for card groups (from the OBS palette).
QString tb_group_border_color();

// Shorten a template_id in the templates folder to the simple name.
QString normalize_template_id(const QString &raw);

// Label of the card search ("id · title"), pure logic in textbox-dock-logic.
using tb::logic::card_search_label;

// Options of all file pickers (native Windows dialog).
QFileDialog::Options dialog_options();

// Collapsible section heading.
QToolButton *make_section_toolbtn(const QString &text, QWidget *parent);

// Lookup index (Markdown table) for title enrichment on import.
std::map<std::string, std::pair<std::string, std::string>> load_reference_table(const std::string &referenz_path);

// Default card boxN with the default card colors.
TextboxCard make_default_card(std::size_t i);

// zeile1 of card i matches a default entry.
bool is_standard_card(const TextboxCard &c, std::size_t i);

// AI/import points as zeile1..3 for apply_points_to_cards.
std::vector<ImportEntry> ai_points_to_lines(const std::vector<textbox_ai::AiPoint> &points);

// Push card data live into existing browser sources (textbox-dock-scene.cpp).
void push_card_live(const TextboxCard &card, const TextboxSettings &settings);

} // namespace tb::ui
