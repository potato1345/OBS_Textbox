/*
 * textbox-dock-logic.cpp — reine Rechen-Logik des Docks (siehe textbox-dock-logic.hpp).
 */

#include "textbox-dock-logic.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <unordered_map>
#include <unordered_set>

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

std::optional<std::vector<int>> cards_to_reinsert(const std::vector<std::string> &shown,
						  const std::vector<std::string> &wanted)
{
	if (shown.size() != wanted.size())
		return std::nullopt;
	std::unordered_map<std::string, int> pos;
	for (int i = 0; i < int(wanted.size()); ++i)
		if (!pos.emplace(wanted[static_cast<std::size_t>(i)], i).second)
			return std::nullopt;
	std::vector<int> seq; // Zielposition je angezeigtem Eintrag
	seq.reserve(shown.size());
	std::unordered_set<std::string> seen;
	for (const auto &id : shown) {
		const auto it = pos.find(id);
		if (it == pos.end() || !seen.insert(id).second)
			return std::nullopt;
		seq.push_back(it->second);
	}
	// Laengste aufsteigende Teilfolge (Patience, O(n log n)) mit Rueckverfolgung.
	std::vector<int> tails, tail_idx, prev(seq.size(), -1);
	for (int i = 0; i < int(seq.size()); ++i) {
		const int v = seq[static_cast<std::size_t>(i)];
		const auto k = int(std::lower_bound(tails.begin(), tails.end(), v) - tails.begin());
		if (k > 0)
			prev[static_cast<std::size_t>(i)] = tail_idx[static_cast<std::size_t>(k - 1)];
		if (k == int(tails.size())) {
			tails.push_back(v);
			tail_idx.push_back(i);
		} else {
			tails[static_cast<std::size_t>(k)] = v;
			tail_idx[static_cast<std::size_t>(k)] = i;
		}
	}
	std::vector<bool> keep(wanted.size(), false);
	for (int i = tail_idx.empty() ? -1 : tail_idx.back(); i >= 0; i = prev[static_cast<std::size_t>(i)])
		keep[static_cast<std::size_t>(seq[static_cast<std::size_t>(i)])] = true;
	std::vector<int> out;
	for (int i = 0; i < int(keep.size()); ++i)
		if (!keep[static_cast<std::size_t>(i)])
			out.push_back(i);
	return out;
}

int wheel_step(int angle_delta_y, double pixel_delta_y)
{
	if (pixel_delta_y != 0.0)
		return static_cast<int>(pixel_delta_y);
	// Anteilig statt ganzer Rasten: hochaufloesende Raeder melden Teil-Rasten
	// (z. B. 15), die frueher 0 ergaben und dann 1 px in die falsche Richtung
	// liefen. Jede Bewegung mindestens 1 px in ihre Richtung.
	const int step = angle_delta_y * 60 / 120;
	if (step == 0 && angle_delta_y != 0)
		return angle_delta_y < 0 ? -1 : 1;
	return step;
}

int wheel_pitch(int first_item_h)
{
	return first_item_h > 0 ? first_item_h : 40;
}

int capped_step(int step, int pitch)
{
	if (step == 0)
		return 0; // keine Bewegung bleibt keine Bewegung (frueher +1 = falsche Richtung)
	return std::clamp(std::abs(step), 1, std::max(1, pitch)) * (step < 0 ? -1 : 1);
}

int wheel_target(int base, int capped, int min_v, int max_v)
{
	return std::clamp(base - capped, min_v, max_v);
}

int wheel_row_step(int angle_delta_y, int pixel_delta_y, int &accum, int pitch)
{
	if (angle_delta_y != 0 && pixel_delta_y == 0) {
		accum = 0;
		return angle_delta_y < 0 ? 1 : -1;
	}
	if (pixel_delta_y == 0)
		return 0;
	// Richtungswechsel verwirft den Rest, sonst haengt die Umkehr einen Schritt nach.
	if ((accum < 0 && pixel_delta_y > 0) || (accum > 0 && pixel_delta_y < 0))
		accum = 0;
	accum += pixel_delta_y;
	const int p = std::max(1, pitch);
	if (accum <= -p) {
		accum += p;
		return 1;
	}
	if (accum >= p) {
		accum -= p;
		return -1;
	}
	return 0;
}

QString card_search_label(const QString &id, const QString &title)
{
	QString t = title.trimmed();
	// 20 sichtbare Zeichen (Graphem-Cluster), nicht 20 UTF-16-Einheiten: left(20)
	// zerschnitt Emoji (Surrogatpaare) und Akzent-Kombinationen.
	QTextBoundaryFinder bf(QTextBoundaryFinder::Grapheme, t);
	qsizetype cut = 0;
	for (int n = 0; n < 20; ++n) {
		const qsizetype next = bf.toNextBoundary();
		if (next < 0)
			break;
		cut = next;
	}
	if (cut < t.size())
		t.truncate(cut);
	return t.isEmpty() ? id : QStringLiteral("%1 · %2").arg(id, t);
}

bool search_matches(const QString &query, const QString &text, const QString &id)
{
	return query.isEmpty() || text.contains(query, Qt::CaseInsensitive) || id.contains(query, Qt::CaseInsensitive);
}

std::string legacy_settings_tab(int index)
{
	static constexpr const char *kLegacyTabs[] = {"tbSettingsPageGeneral",  "tbSettingsPageTemplates",
						      "tbSettingsPageAi",       "",
						      "tbSettingsPageProfiles", "tbSettingsPageBackup"};
	if (index < 0 || index >= static_cast<int>(std::size(kLegacyTabs)))
		return "";
	return kLegacyTabs[index];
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

QString count_noun(qulonglong n, const QString &one, const QString &many)
{
	return QStringLiteral("%1 %2").arg(n).arg(n == 1 ? one : many);
}

CardListDiff diff_card_list(const std::vector<TextboxCard> &before, const std::vector<TextboxCard> &after)
{
	CardListDiff d;
	if (after.size() < before.size()) {
		d.structural = true;
		return d;
	}
	for (std::size_t i = 0; i < before.size(); ++i) {
		if (after[i].id != before[i].id) {
			d.structural = true;
			d.changed.clear();
			return d;
		}
		if (!(after[i] == before[i]))
			d.changed.push_back(i);
	}
	for (std::size_t i = before.size(); i < after.size(); ++i)
		d.added.push_back(i);
	return d;
}

std::vector<int> preview_column_widths(const std::vector<int> &content_w, const std::vector<int> &min_w, int viewport_w)
{
	std::vector<int> out;
	out.reserve(content_w.size());
	for (std::size_t i = 0; i < content_w.size(); ++i) {
		const int lo = i < min_w.size() ? std::max(0, min_w[i]) : 0;
		// Ohne Layout (Breite 0) nicht deckeln, sonst schrumpften alle auf den Kopf.
		const int cap = viewport_w > 0 ? std::max(lo, viewport_w * 35 / 100) : std::max(lo, content_w[i]);
		out.push_back(std::clamp(content_w[i], lo, cap));
	}
	return out;
}

QString collapse_states_to_json(const QHash<QString, bool> &rows, const QHash<QString, bool> &css,
				const QHash<QString, bool> &style, const std::vector<std::string> &card_ids)
{
	QJsonObject root;
	for (const std::string &id : card_ids) {
		const QString key = QString::fromStdString(id);
		QJsonObject entry;
		if (rows.contains(key))
			entry.insert(QStringLiteral("rows"), rows.value(key));
		if (css.contains(key))
			entry.insert(QStringLiteral("css"), css.value(key));
		if (style.contains(key))
			entry.insert(QStringLiteral("style"), style.value(key));
		if (!entry.isEmpty())
			root.insert(key, entry);
	}
	return QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

void collapse_states_from_json(const QString &json, QHash<QString, bool> &rows, QHash<QString, bool> &css,
			       QHash<QString, bool> &style)
{
	const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
	if (!doc.isObject())
		return;
	const QJsonObject root = doc.object();
	for (auto it = root.begin(); it != root.end(); ++it) {
		if (it.key().isEmpty() || !it.value().isObject())
			continue;
		const QJsonObject entry = it.value().toObject();
		auto take = [&entry, &it](const char *name, QHash<QString, bool> &into) {
			const QJsonValue v = entry.value(QLatin1String(name));
			if (v.isBool())
				into.insert(it.key(), v.toBool());
		};
		take("rows", rows);
		take("css", css);
		take("style", style);
	}
}

} // namespace tb::logic
