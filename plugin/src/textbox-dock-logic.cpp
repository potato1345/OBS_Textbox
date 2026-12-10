/*
 * textbox-dock-logic.cpp — reine Rechen-Logik des Docks (siehe textbox-dock-logic.hpp).
 */

#include "textbox-dock-logic.hpp"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <cstdlib>

namespace tb::logic {

double sort_clamp_offset(const std::vector<SortRow> &rows, int drag, double dy)
{
	const SortRow &d = rows[static_cast<std::size_t>(drag)];
	const int lo = rows.front().top;
	const int hi = rows.back().top + rows.back().h - d.h;
	return std::clamp(dy, double(lo - d.top), double(hi - d.top));
}

int sort_target_slot(const std::vector<SortRow> &rows, int drag, double top_now, double bottom_now)
{
	// Eine Zeile darüber wird überholt, sobald die Oberkante der gezogenen
	// Zeile ihre Mitte unterschreitet; eine Zeile darunter, sobald die
	// Unterkante ihre Mitte überschreitet (auch die letzte ist erreichbar).
	int target = 0;
	for (int j = 0; j < int(rows.size()); ++j) {
		if (j == drag)
			continue;
		const double mid = rows[static_cast<std::size_t>(j)].top + rows[static_cast<std::size_t>(j)].h / 2.0;
		if (j < drag ? top_now >= mid : bottom_now > mid)
			++target;
	}
	return target;
}

std::vector<int> sort_order_for(int count, int drag, int target)
{
	std::vector<int> ord;
	for (int j = 0; j < count; ++j)
		if (j != drag)
			ord.push_back(j);
	ord.insert(ord.begin() + std::clamp(target, 0, int(ord.size())), drag);
	return ord;
}

std::vector<double> sort_slot_offsets(const std::vector<SortRow> &rows, const std::vector<int> &order, int spacing)
{
	std::vector<double> offsets(rows.size(), 0.0);
	if (rows.empty())
		return offsets;
	int top = rows.front().top;
	for (int idx : order) {
		const SortRow &r = rows[static_cast<std::size_t>(idx)];
		offsets[static_cast<std::size_t>(idx)] = double(top - r.top);
		top += r.h + spacing;
	}
	return offsets;
}

int card_list_min_height(const std::vector<int> &item_heights, int spacing, int pad_top, int pad_bottom,
			 std::optional<int> measured_insets)
{
	int h = 0;
	for (int ih : item_heights)
		h += ih;
	h += 2 * spacing * int(item_heights.size());
	int insets = pad_top + pad_bottom;
	if (measured_insets)
		insets = std::max(insets, *measured_insets);
	return h + insets;
}

int wheel_step(int angle_delta_y, double pixel_delta_y)
{
	return (pixel_delta_y != 0.0) ? static_cast<int>(pixel_delta_y) : (angle_delta_y / 120) * 60;
}

int wheel_pitch(int first_item_h)
{
	return first_item_h > 0 ? first_item_h : 40;
}

int capped_step(int step, int pitch)
{
	return std::clamp(std::abs(step), 1, pitch) * (step < 0 ? -1 : 1);
}

int wheel_target(int base, int capped, int min_v, int max_v)
{
	return std::clamp(base - capped, min_v, max_v);
}

QString card_search_label(const QString &id, const QString &title)
{
	QString t = title.trimmed();
	if (t.size() > 20)
		t = t.left(20);
	return t.isEmpty() ? id : QStringLiteral("%1 · %2").arg(id, t);
}

bool search_matches(const QString &query, const QString &text, const QString &id)
{
	return query.isEmpty() || text.contains(query, Qt::CaseInsensitive) || id.contains(query, Qt::CaseInsensitive);
}

QString normalize_template_id(const QString &raw, const QString &tpl_dir)
{
	if (raw.isEmpty() || tpl_dir.isEmpty())
		return raw;
	const QDir tpl_qdir(tpl_dir);
	const QFileInfo fi(raw);
	// Relative (einfache Namen) bleiben, wie sie sind.
	if (!fi.isAbsolute())
		return raw;
	if (!fi.absoluteFilePath().startsWith(tpl_qdir.absolutePath() + '/', Qt::CaseInsensitive))
		return raw;
	// Der volle Pfad bleibt für den ToolTip beim Aufrufer erhalten.
	return fi.completeBaseName();
}

RuleSplit split_valid_rules(const std::vector<TextboxStyleRule> &raw,
			    const std::function<std::string(const std::string &)> &sanitize_name)
{
	RuleSplit out;
	for (const auto &r : raw) {
		TextboxStyleRule rule = r;
		rule.name = sanitize_name(r.name);
		if (rule.name.empty()) {
			// Frisch per "+" angelegt: kein CSS/JSON, aber im Dock sichtbar halten.
			rule.name = r.name;
			out.pending.push_back(rule);
			continue;
		}
		out.valid.push_back(rule);
	}
	return out;
}

} // namespace tb::logic
