/*
 * textbox-dock-logic.hpp — pure computation logic of the dock (QtCore only, no
 * widgets, no libobs), so it runs without OBS in textbox-dock-logic-tests.
 */

#pragma once

#include "textbox-state.hpp"

#include <QHash>
#include <QString>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tb::logic {

// Moves the element from to position to (the others move up). false = nothing moved (same
// index or index out of range).
template<typename T> bool move_item(std::vector<T> &v, int from, int to)
{
	const int n = static_cast<int>(v.size());
	if (from < 0 || from >= n || to < 0 || to >= n || from == to)
		return false;
	T x = std::move(v[static_cast<std::size_t>(from)]);
	v.erase(v.begin() + from);
	v.insert(v.begin() + to, std::move(x));
	return true;
}

// ── Sort animation of the rule rows (RowSortAnimator) ───────────────────
// Rest geometry of a row in the section layout.
struct SortRow {
	int top = 0;
	int h = 0;
};

// Offset of the dragged row, limited to the range from the first to the last row.
double sort_clamp_offset(const std::vector<SortRow> &rows, int drag, double dy);

// Target slot = number of rows that end up above the dragged one.
int sort_target_slot(const std::vector<SortRow> &rows, int drag, double top_now, double bottom_now);

// Order of the row indices when the dragged row lands in slot target.
std::vector<int> sort_order_for(int count, int drag, int target);

// Offset per row (index like rows) from its rest position when the rows lie in order with
// spacing below each other.
std::vector<double> sort_slot_offsets(const std::vector<SortRow> &rows, const std::vector<int> &order, int spacing);

// ── Card list ───────────────────────────────────────────────────────────
// Minimum height of the card list: QListView puts spacing above AND below every item; measured_insets (list
// minus viewport) only once laid out.
int card_list_min_height(const std::vector<int> &item_heights, int spacing, int pad_top, int pad_bottom,
			 std::optional<int> measured_insets);

// New card order (search popup drag) with as little rebuilding as possible: indices in
// wanted whose list entry has to be inserted again (ascending). All others form the
// longest already correctly ordered subsequence and keep their widget. nullopt = shown
// and wanted do not contain the same unique IDs -> full rebuild.
std::optional<std::vector<int>> cards_to_reinsert(const std::vector<std::string> &shown,
						  const std::vector<std::string> &wanted);

// Mouse wheel of the card list: raw step from angleDelta/pixelDelta (pixelDelta wins;
// angleDelta proportionally 60 px per notch, partial notches at least 1 px in their
// direction).
int wheel_step(int angle_delta_y, double pixel_delta_y);
// Row pitch (height of the first card; 0 = no card -> 40).
int wheel_pitch(int first_item_h);
// One tick scrolls at most one pitch (huge pixelDelta values otherwise jumped to the end); 0 stays
// 0.
int capped_step(int step, int pitch);
// Target of the scroll bar: starting from base (running target or current value).
int wheel_target(int base, int capped, int min_v, int max_v);
// Search popup (one row per wheel tick): +1 = next row, -1 = previous, 0 = not enough
// yet. Touchpads only report pixelDelta in small pieces; they are collected in accum
// until a row height (pitch) is reached.
int wheel_row_step(int angle_delta_y, int pixel_delta_y, int &accum, int pitch);

// ── Card search ──────────────────────────────────────────────────────────
// "id · title" (title trimmed, shortened to 20 characters = grapheme clusters; empty = id only).
QString card_search_label(const QString &id, const QString &title);
// Filter of the search list; query is already trimmed.
bool search_matches(const QString &query, const QString &text, const QString &id);

// Object name of the settings tab for a previously saved tab index. Up to 1.2.73 the
// order with "Color profiles" (index 3) applied; "" = the tab no longer exists.
std::string legacy_settings_tab(int index);

// ── Templates ──────────────────────────────────────────────────────────────
// Absolute path in the templates folder tpl_dir -> base name without extension; otherwise unchanged.
QString normalize_template_id(const QString &raw, const QString &tpl_dir);

// ── General CSS rules ────────────────────────────────────────────────────
struct RuleSplit {
	std::vector<TextboxStyleRule> valid;
	std::vector<TextboxStyleRule> pending;
};
// raw: name = raw text of the name field. Rules whose cleaned name is empty stay in the
// dock with their raw name as "pending" until they are named.
RuleSplit split_valid_rules(const std::vector<TextboxStyleRule> &raw,
			    const std::function<std::string(const std::string &)> &sanitize_name);

// "1 entry" / "3 entries": number plus singular or plural form (only 1 is singular).
QString count_noun(qulonglong n, const QString &one, const QString &many);

// Card list before/after an import: which card widgets have to be rebuilt. structural =
// cards removed or order/IDs at the front changed -> rebuild everything.
struct CardListDiff {
	bool structural = false;
	std::vector<std::size_t> changed; // index in after, the card existed already
	std::vector<std::size_t> added;   // index in after, appended at the end
};
CardListDiff diff_card_list(const std::vector<TextboxCard> &before, const std::vector<TextboxCard> &after);

// Preview tables: widths of all columns except the last (which stretches). Each gets its
// content, at least min_w (header readable), at most 35 % of the viewport — long cells
// are shortened instead of pushing the last column away.
std::vector<int> preview_column_widths(const std::vector<int> &content_w, const std::vector<int> &min_w,
				       int viewport_w);

// ── Collapse states of the cards (ui-state.json, key "cardCollapse") ───────
// Per card only the sections the user has toggled; missing ones keep the default on load (SPECIFIC open, GENERAL
// closed, style area open). Only cards from card_ids are written (deleted ones drop out).
QString collapse_states_to_json(const QHash<QString, bool> &rows, const QHash<QString, bool> &css,
				const QHash<QString, bool> &style, const std::vector<std::string> &card_ids);
// Invalid JSON or wrong types are ignored (old ui-state.json without the key).
void collapse_states_from_json(const QString &json, QHash<QString, bool> &rows, QHash<QString, bool> &css,
			       QHash<QString, bool> &style);

} // namespace tb::logic
