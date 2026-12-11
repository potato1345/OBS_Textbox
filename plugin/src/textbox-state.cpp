/*
 * textbox-state.cpp — Implementierung von Zustandsspeicherung und JSON-/YAML-Parsing (v3).
 *
 * Zweck:
 *   - Liest und schreibt Zustand (textbox-state.json) atomar über Dateisystem.
 *   - Deserialisiert und validiert Karten, Schnell-Profile und Einstellungen.
 *   - Migriert Alt-Dateien: Farbprofile und Animations-Ordner gibt es nicht mehr; ihre
 *     Werte landen beim Laden in den Karten selbst.
 *   - Bietet Backup- und Wiederherstellungsfunktionen.
 *
 * Hinweis: Qt- und libobs-frei; wird auch in Standalone-Tests (test-textbox-state) verwendet.
 */

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-state.hpp"
#include "textbox-profiles.hpp"
#include "textbox-i18n.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>

namespace {

#ifdef TEXTBOX_DEV_TOKEN_PATH
constexpr const char *kFallbackTokenPath = TEXTBOX_DEV_TOKEN_PATH;
#else
constexpr const char *kFallbackTokenPath = "";
#endif
constexpr const char *kFallbackReferenzPath =
	""; // keine fest hinterlegte Referenztabelle; Datei optional über die UI wählbar

std::string g_module_referenz_path;

// UTF-8-Pfad -> filesystem::path (u8path; Windows-Unicode-fähig).
std::filesystem::path to_fs_path(const std::string &utf8_path)
{
	return std::filesystem::u8path(utf8_path);
}

// Frueherer Standard des Animations-Ordners (galt, wenn die Datei keinen Wert trug).
std::string legacy_animation_dir()
{
	const char *env = std::getenv("APPDATA");
	if (!env || env[0] == '\0')
		return "";
	std::string val(env);
	while (!val.empty() && (val.back() == '\\' || val.back() == '/'))
		val.pop_back();
	if (val.empty())
		return "";
	return val + "/obs-studio/plugin_config/textbox-studio/animations";
}

// Gelesene Alt-Daten, die nur noch der Migration beim Laden dienen.
struct LegacyLoad {
	std::vector<TextboxProfile> color_profiles; // "color_profiles" der Datei
	std::string anim_dir;                       // Basis relativer Animationspfade
};

// Karten sehr alter Dateien trugen keine eigenen Farbfelder; ihre Farben kamen
// allein ueber den Profilnamen. Ohne Farbprofile muessen die Werte in die Karte:
// als CSS-Regeln, denn dort stellt man Kartenfarben jetzt ein.
void migrate_profile_colors(TextboxCard &c, const nlohmann::json &item, const LegacyLoad &legacy)
{
	// Ohne "profile"-Key traegt c.profile nur den Struct-Default, keine Profilwahl.
	if (!item.contains("profile") || c.profile.empty() || item.contains("text_color") || item.contains("box_color"))
		return;
	for (const auto &rule : c.style) {
		if (rule.name == "--tb-color-text" || rule.name == "--tb-color-box")
			return;
	}
	const TextboxProfile *prof = textbox_profile_lookup(c.profile, legacy.color_profiles);
	if (!prof)
		return;
	std::vector<TextboxStyleRule> rules = profile_color_rules(*prof);
	rules.insert(rules.end(), prof->style.begin(), prof->style.end());
	for (const auto &rule : rules) {
		const bool owned = std::any_of(c.style.begin(), c.style.end(),
					       [&rule](const TextboxStyleRule &cr) { return cr.name == rule.name; });
		if (!owned)
			c.style.push_back(rule);
	}
}

bool is_url_or_absolute(const std::string &v)
{
	auto starts = [&v](const char *prefix) {
		const std::size_t n = std::char_traits<char>::length(prefix);
		if (v.size() < n)
			return false;
		for (std::size_t i = 0; i < n; ++i) {
			if (std::tolower(static_cast<unsigned char>(v[i])) != prefix[i])
				return false;
		}
		return true;
	};
	if (starts("http://") || starts("https://") || starts("file://") || starts("data:"))
		return true;
	const std::filesystem::path p = to_fs_path(v);
	return p.is_absolute() || p.has_root_directory() || p.has_root_name();
}

// Relative Animationsdateien lagen frueher im einstellbaren Animations-Ordner.
// Den gibt es nicht mehr: existiert die Datei dort, wird der Pfad absolut. Sonst
// bleibt er relativ (mitgelieferte Beispiel-Animationen findet der Renderer selbst).
void migrate_anim_path(std::string &value, const std::string &anim_dir)
{
	if (value.empty() || anim_dir.empty() || is_url_or_absolute(value))
		return;
	std::error_code ec;
	const std::filesystem::path base = to_fs_path(anim_dir).lexically_normal();
	const std::filesystem::path cand = (base / to_fs_path(value)).lexically_normal();
	const std::filesystem::path rel = cand.lexically_relative(base);
	if (rel.empty() || *rel.begin() == "..")
		return;
	if (!std::filesystem::is_regular_file(cand, ec) || ec)
		return;
	const std::filesystem::path abs = std::filesystem::absolute(cand, ec);
	value = (!ec && !abs.empty() ? abs : cand).generic_u8string();
}

void migrate_card_anim(TextboxCard &c, const LegacyLoad &legacy)
{
	migrate_anim_path(c.anim_file, legacy.anim_dir);
	for (auto &rule : c.style) {
		if (rule.type == "file" || rule.name == "--anim-file")
			migrate_anim_path(rule.value, legacy.anim_dir);
	}
}

TextboxCard card_from_json(const nlohmann::json &item, const LegacyLoad &legacy)
{
	TextboxCard c;
	if (item.contains("id") && item["id"].is_string())
		c.id = item["id"].get<std::string>();
	if (item.contains("zeile1") && item["zeile1"].is_string())
		c.zeile1 = item["zeile1"].get<std::string>();
	if (item.contains("zeile2") && item["zeile2"].is_string())
		c.zeile2 = item["zeile2"].get<std::string>();
	if (item.contains("zeile3") && item["zeile3"].is_string())
		c.zeile3 = item["zeile3"].get<std::string>();
	if (item.contains("rows") && item["rows"].is_array()) {
		for (const auto &r : item["rows"]) {
			if (c.rows.size() >= kMaxCardRows)
				break;
			TextboxRow row;
			if (r.is_object()) {
				if (r.contains("label") && r["label"].is_string())
					row.label = r["label"].get<std::string>();
				if (r.contains("value") && r["value"].is_string())
					row.value = r["value"].get<std::string>();
			} else if (r.is_string()) {
				row.value = r.get<std::string>();
			} else {
				continue;
			}
			c.rows.push_back(row);
		}
	}
	// rows sind authoritative; externe State-Edits dürfen zeile1..3 nicht gegen
	// rows vertauschen (Mirror wird bei Load repariert).
	if (!c.rows.empty()) {
		c.zeile1 = c.rows.size() > 0 ? c.rows[0].value : std::string();
		c.zeile2 = c.rows.size() > 1 ? c.rows[1].value : std::string();
		c.zeile3 = c.rows.size() > 2 ? c.rows[2].value : std::string();
	}
	if (item.contains("style") && item["style"].is_array()) {
		for (const auto &s : item["style"]) {
			if (!s.is_object())
				continue;
			TextboxStyleRule rule;
			if (s.contains("name") && s["name"].is_string())
				rule.name = s["name"].get<std::string>();
			if (s.contains("value") && s["value"].is_string())
				rule.value = s["value"].get<std::string>();
			if (s.contains("type") && s["type"].is_string())
				rule.type = s["type"].get<std::string>();
			else
				rule.type = infer_style_type(rule.value);
			if (!rule.name.empty())
				c.style.push_back(rule);
		}
	}
	if (item.contains("profile") && item["profile"].is_string())
		c.profile = profile_name_canonical(item["profile"].get<std::string>());
	if (item.contains("text_color") && item["text_color"].is_string())
		c.text_color = item["text_color"].get<std::string>();
	if (item.contains("text_opacity") && item["text_opacity"].is_number_integer())
		c.text_opacity = item["text_opacity"].get<int>();
	if (item.contains("box_color") && item["box_color"].is_string())
		c.box_color = item["box_color"].get<std::string>();
	if (item.contains("box_opacity") && item["box_opacity"].is_number_integer())
		c.box_opacity = item["box_opacity"].get<int>();
	if (item.contains("corner_color_a") && item["corner_color_a"].is_string())
		c.corner_color_a = item["corner_color_a"].get<std::string>();
	if (item.contains("corner_color_b") && item["corner_color_b"].is_string())
		c.corner_color_b = item["corner_color_b"].get<std::string>();
	if (item.contains("corner_opacity_a") && item["corner_opacity_a"].is_number_integer())
		c.corner_opacity_a = item["corner_opacity_a"].get<int>();
	if (item.contains("corner_opacity_b") && item["corner_opacity_b"].is_number_integer())
		c.corner_opacity_b = item["corner_opacity_b"].get<int>();
	if (item.contains("rainbow_corners") && item["rainbow_corners"].is_boolean())
		c.rainbow_corners = item["rainbow_corners"].get<bool>();
	if (item.contains("anim_file") && item["anim_file"].is_string())
		c.anim_file = item["anim_file"].get<std::string>();
	if (item.contains("show_anim") && item["show_anim"].is_boolean())
		c.show_anim = item["show_anim"].get<bool>();
	if (item.contains("anim_scale") && item["anim_scale"].is_number())
		c.anim_scale = item["anim_scale"].get<double>();
	if (item.contains("anim_x") && item["anim_x"].is_number_integer())
		c.anim_x = item["anim_x"].get<int>();
	if (item.contains("anim_y") && item["anim_y"].is_number_integer())
		c.anim_y = item["anim_y"].get<int>();
	if (item.contains("box_x") && item["box_x"].is_number_integer())
		c.box_x = item["box_x"].get<int>();
	if (item.contains("box_y") && item["box_y"].is_number_integer())
		c.box_y = item["box_y"].get<int>();
	if (item.contains("box_scale") && item["box_scale"].is_number())
		c.box_scale = item["box_scale"].get<double>();
	if (item.contains("template_id") && item["template_id"].is_string())
		c.template_id = item["template_id"].get<std::string>();
	if (item.contains("cleared") && item["cleared"].is_boolean())
		c.cleared = item["cleared"].get<bool>();
	migrate_profile_colors(c, item, legacy);
	migrate_card_anim(c, legacy);
	// CSS-Regeln sind die authoritative Quelle für Farben/Deckkraft.
	apply_style_rules(c);
	return c;
}

nlohmann::json card_to_json(const TextboxCard &c)
{
	// Legacy-Key zeile1..3 = Mirror der ersten drei Zeilen-Werte (Kompatibilität).
	auto legacy_value = [&](size_t i) -> std::string {
		const auto rows = effective_rows(c);
		return i < rows.size() ? rows[i].value : std::string();
	};
	nlohmann::json rows = nlohmann::json::array();
	for (const auto &r : c.rows)
		rows.push_back({{"label", r.label}, {"value", r.value}});
	nlohmann::json style = nlohmann::json::array();
	for (const auto &s : c.style)
		style.push_back({{"name", s.name}, {"value", s.value}, {"type", s.type}});
	nlohmann::json j = {
		{"id", c.id},
		{"zeile1", legacy_value(0)},
		{"zeile2", legacy_value(1)},
		{"zeile3", legacy_value(2)},
		{"rows", rows},
		{"style", style},
		{"profile", c.profile},
		{"text_color", c.text_color},
		{"text_opacity", c.text_opacity},
		{"box_color", c.box_color},
		{"box_opacity", c.box_opacity},
		{"corner_color_a", c.corner_color_a},
		{"corner_color_b", c.corner_color_b},
		{"corner_opacity_a", c.corner_opacity_a},
		{"corner_opacity_b", c.corner_opacity_b},
		{"rainbow_corners", c.rainbow_corners},
		{"anim_file", c.anim_file},
		{"show_anim", c.show_anim},
		{"anim_scale", c.anim_scale},
		{"anim_x", c.anim_x},
		{"anim_y", c.anim_y},
		{"box_x", c.box_x},
		{"box_y", c.box_y},
		{"box_scale", c.box_scale},
		{"template_id", c.template_id},
	};
	// optional: nur schreiben, wenn gesetzt (unveraenderte Karten bleiben byte-gleich).
	if (c.cleared)
		j["cleared"] = true;
	return j;
}

// hält next_id >= höchste Karten-Nummer, damit neue IDs nicht kollidieren.
void update_next_id_from_cards(const std::vector<TextboxCard> &card_list, int &inout_next_id)
{
	for (const auto &c : card_list) {
		if (c.id.rfind("box", 0) == 0 && c.id.size() > 3) {
			try {
				int num = std::stoi(c.id.substr(3));
				if (num >= inout_next_id)
					inout_next_id = num + 1;
			} catch (...) {
			}
		}
	}
}

nlohmann::json placement_to_json(const TextboxScenePlacement &p)
{
	return {
		{"scene", p.scene},
		{"pos", {p.pos_x, p.pos_y}},
		{"rot", p.rot},
		{"scale", {p.scale_x, p.scale_y}},
		{"alignment", p.alignment},
		{"bounds_type", p.bounds_type},
		{"bounds_alignment", p.bounds_alignment},
		{"bounds", {p.bounds_x, p.bounds_y}},
		{"crop_to_bounds", p.crop_to_bounds},
		{"crop", {p.crop_left, p.crop_top, p.crop_right, p.crop_bottom}},
		{"visible", p.visible},
		{"order", p.order},
	};
}

// Fehlende oder falsch typisierte Felder behalten den Default; ohne Szenenname kein Eintrag.
bool placement_from_json(const nlohmann::json &j, TextboxScenePlacement &p)
{
	if (!j.is_object() || !j.contains("scene") || !j["scene"].is_string())
		return false;
	p.scene = j["scene"].get<std::string>();
	if (p.scene.empty())
		return false;
	auto num = [&j](const char *key, std::size_t i, double &out) {
		if (j.contains(key) && j[key].is_array() && j[key].size() > i && j[key][i].is_number())
			out = j[key][i].get<double>();
	};
	auto inum = [&j](const char *key, std::size_t i, int &out) {
		if (j.contains(key) && j[key].is_array() && j[key].size() > i && j[key][i].is_number_integer())
			out = j[key][i].get<int>();
	};
	num("pos", 0, p.pos_x);
	num("pos", 1, p.pos_y);
	num("scale", 0, p.scale_x);
	num("scale", 1, p.scale_y);
	num("bounds", 0, p.bounds_x);
	num("bounds", 1, p.bounds_y);
	inum("crop", 0, p.crop_left);
	inum("crop", 1, p.crop_top);
	inum("crop", 2, p.crop_right);
	inum("crop", 3, p.crop_bottom);
	if (j.contains("rot") && j["rot"].is_number())
		p.rot = j["rot"].get<double>();
	if (j.contains("alignment") && j["alignment"].is_number_unsigned())
		p.alignment = j["alignment"].get<std::uint32_t>();
	if (j.contains("bounds_type") && j["bounds_type"].is_number_integer())
		p.bounds_type = j["bounds_type"].get<int>();
	if (j.contains("bounds_alignment") && j["bounds_alignment"].is_number_unsigned())
		p.bounds_alignment = j["bounds_alignment"].get<std::uint32_t>();
	if (j.contains("crop_to_bounds") && j["crop_to_bounds"].is_boolean())
		p.crop_to_bounds = j["crop_to_bounds"].get<bool>();
	if (j.contains("visible") && j["visible"].is_boolean())
		p.visible = j["visible"].get<bool>();
	if (j.contains("order") && j["order"].is_number_integer())
		p.order = j["order"].get<int>();
	return true;
}

TextboxSceneRecords scene_records_from_json(const nlohmann::json &root)
{
	TextboxSceneRecords out;
	if (!root.contains("scene_records") || !root["scene_records"].is_object())
		return out;
	for (const auto &[card_id, per_coll] : root["scene_records"].items()) {
		if (card_id.empty() || !per_coll.is_object())
			continue;
		for (const auto &[coll, list] : per_coll.items()) {
			if (!list.is_array())
				continue;
			std::vector<TextboxScenePlacement> placements;
			for (const auto &item : list) {
				TextboxScenePlacement p;
				if (placement_from_json(item, p))
					placements.push_back(std::move(p));
			}
			if (!placements.empty())
				out[card_id][coll] = std::move(placements);
		}
	}
	return out;
}

nlohmann::json state_to_json(const TextboxState &s)
{
	nlohmann::json cards_json = nlohmann::json::array();
	for (const auto &c : s.cards) {
		cards_json.push_back(card_to_json(c));
	}

	nlohmann::json qp_json = nlohmann::json::array();
	for (const auto &qp : s.quick_profiles) {
		nlohmann::json qp_cards = nlohmann::json::array();
		for (const auto &c : qp.cards) {
			qp_cards.push_back(card_to_json(c));
		}
		qp_json.push_back({
			{"name", qp.name},
			{"cards", std::move(qp_cards)},
		});
	}

	nlohmann::json out = {
		{"version", 1},
		{"next_id", s.next_id},
		{"active_profile", s.active_profile},
		{"settings",
		 {
			 {"google_form_id", s.settings.google_form_id},
			 {"token_path", s.settings.token_path},
			 {"openrouter_key_path", s.settings.openrouter_key_path},
			 {"markitdown_python", s.settings.markitdown_python},
			 {"referenz_path", s.settings.referenz_path},
			 {"textbox_path", s.settings.textbox_path},
			 {"ai_system_prompt", s.settings.ai_system_prompt},
			 {"ai_prompt_file", s.settings.ai_prompt_file},
			 {"openrouter_model", s.settings.openrouter_model},
			 {"data_url", s.settings.data_url},
			 {"url_source", s.settings.url_source},
			 {"kopf_fields", s.settings.kopf_fields},
		 }},
		{"quick_profiles", std::move(qp_json)},
		{"cards", std::move(cards_json)},
	};
	// Nur geschrieben, wenn gesetzt: Zustände ohne Schlüsseldatei bleiben byte-gleich.
	if (!s.settings.data_url_key_file.empty())
		out["settings"]["data_url_key_file"] = s.settings.data_url_key_file;
	// Nur geschrieben, wenn gesetzt: Zustände ohne Anbieter-Wahl bleiben byte-gleich.
	if (!s.settings.ai_provider.empty())
		out["settings"]["ai_provider"] = s.settings.ai_provider;
	nlohmann::json prov = nlohmann::json::object();
	for (const auto &[id, ps] : s.settings.ai_providers) {
		if (ps.empty())
			continue;
		prov[id] = {{"base_url", ps.base_url}, {"key_path", ps.key_path}, {"model", ps.model}};
	}
	if (!prov.empty())
		out["settings"]["ai_providers"] = std::move(prov);
	// Nur geschrieben, wenn vorhanden: Zustände ohne platzierte Karten bleiben byte-gleich.
	if (!s.scene_records.empty()) {
		nlohmann::json rec = nlohmann::json::object();
		for (const auto &[card_id, per_coll] : s.scene_records) {
			for (const auto &[coll, list] : per_coll) {
				nlohmann::json arr = nlohmann::json::array();
				for (const auto &p : list)
					arr.push_back(placement_to_json(p));
				rec[card_id][coll] = std::move(arr);
			}
		}
		out["scene_records"] = std::move(rec);
	}
	return out;
}

// Einstellungen aus "settings"; fehlende oder falsch typisierte Keys behalten den Default.
TextboxSettings settings_from_json(const nlohmann::json &st)
{
	TextboxSettings loaded_settings;
	if (st.contains("google_form_id") && st["google_form_id"].is_string())
		loaded_settings.google_form_id = st["google_form_id"].get<std::string>();
	if (st.contains("token_path") && st["token_path"].is_string()) {
		const std::string tp = st["token_path"].get<std::string>();
		if (!tp.empty())
			loaded_settings.token_path = tp;
	}
	if (st.contains("openrouter_key_path") && st["openrouter_key_path"].is_string())
		loaded_settings.openrouter_key_path = st["openrouter_key_path"].get<std::string>();
	if (st.contains("markitdown_python") && st["markitdown_python"].is_string())
		loaded_settings.markitdown_python = st["markitdown_python"].get<std::string>();
	if (st.contains("referenz_path") && st["referenz_path"].is_string()) {
		const std::string lp = st["referenz_path"].get<std::string>();
		if (!lp.empty())
			loaded_settings.referenz_path = lp;
	}
	if (st.contains("textbox_path") && st["textbox_path"].is_string())
		loaded_settings.textbox_path = st["textbox_path"].get<std::string>();
	if (st.contains("ai_system_prompt") && st["ai_system_prompt"].is_string())
		loaded_settings.ai_system_prompt = st["ai_system_prompt"].get<std::string>();
	for (auto [key, dst] :
	     {std::pair{"ai_prompt_file", &loaded_settings.ai_prompt_file},
	      std::pair{"openrouter_model", &loaded_settings.openrouter_model},
	      std::pair{"data_url", &loaded_settings.data_url}, std::pair{"url_source", &loaded_settings.url_source},
	      std::pair{"data_url_key_file", &loaded_settings.data_url_key_file}}) {
		if (st.contains(key) && st[key].is_string())
			*dst = st[key].get<std::string>();
	}
	if (st.contains("ai_provider") && st["ai_provider"].is_string())
		loaded_settings.ai_provider = st["ai_provider"].get<std::string>();
	if (st.contains("ai_providers") && st["ai_providers"].is_object()) {
		for (const auto &[id, pj] : st["ai_providers"].items()) {
			if (!pj.is_object())
				continue;
			AiProviderSettings ps;
			for (auto [key, dst] : {std::pair{"base_url", &ps.base_url},
						std::pair{"key_path", &ps.key_path}, std::pair{"model", &ps.model}}) {
				if (pj.contains(key) && pj[key].is_string())
					*dst = pj[key].get<std::string>();
			}
			if (!ps.empty())
				loaded_settings.ai_providers[id] = ps;
		}
	}
	if (st.contains("kopf_fields") && st["kopf_fields"].is_array()) {
		for (const auto &kf : st["kopf_fields"]) {
			if (kf.is_string())
				loaded_settings.kopf_fields.push_back(kf.get<std::string>());
		}
	}
	return loaded_settings;
}

TextboxQuickProfile quick_profile_from_json(const nlohmann::json &qp_item, const LegacyLoad &legacy)
{
	TextboxQuickProfile qp;
	if (qp_item.contains("name") && qp_item["name"].is_string())
		qp.name = qp_item["name"].get<std::string>();
	if (qp_item.contains("cards") && qp_item["cards"].is_array()) {
		for (const auto &c_item : qp_item["cards"]) {
			if (c_item.is_object())
				qp.cards.push_back(card_from_json(c_item, legacy));
		}
	}
	return qp;
}

// Ein Farbprofil aus dem Alt-Key "color_profiles" (nur noch fuer die Migration);
// Stilregeln ohne "type" bekommen ihn aus dem Wert abgeleitet.
TextboxProfile color_profile_from_json(const nlohmann::json &cp_item)
{
	TextboxProfile cp;
	if (cp_item.contains("name") && cp_item["name"].is_string())
		cp.name = cp_item["name"].get<std::string>();
	if (cp_item.contains("text_color") && cp_item["text_color"].is_string())
		cp.text_color = cp_item["text_color"].get<std::string>();
	if (cp_item.contains("box_color") && cp_item["box_color"].is_string())
		cp.box_color = cp_item["box_color"].get<std::string>();
	if (cp_item.contains("corner_a") && cp_item["corner_a"].is_string())
		cp.corner_a = cp_item["corner_a"].get<std::string>();
	if (cp_item.contains("corner_b") && cp_item["corner_b"].is_string())
		cp.corner_b = cp_item["corner_b"].get<std::string>();
	if (cp_item.contains("corner_op_a") && cp_item["corner_op_a"].is_number_integer())
		cp.corner_op_a = cp_item["corner_op_a"].get<int>();
	if (cp_item.contains("corner_op_b") && cp_item["corner_op_b"].is_number_integer())
		cp.corner_op_b = cp_item["corner_op_b"].get<int>();
	if (cp_item.contains("text_opacity") && cp_item["text_opacity"].is_number_integer())
		cp.text_opacity = cp_item["text_opacity"].get<int>();
	if (cp_item.contains("box_opacity") && cp_item["box_opacity"].is_number_integer())
		cp.box_opacity = cp_item["box_opacity"].get<int>();
	if (cp_item.contains("rainbow") && cp_item["rainbow"].is_boolean())
		cp.rainbow = cp_item["rainbow"].get<bool>();
	if (cp_item.contains("style") && cp_item["style"].is_array()) {
		for (const auto &s_item : cp_item["style"]) {
			if (!s_item.is_object())
				continue;
			TextboxStyleRule rule;
			if (s_item.contains("name") && s_item["name"].is_string())
				rule.name = s_item["name"].get<std::string>();
			if (s_item.contains("value") && s_item["value"].is_string())
				rule.value = s_item["value"].get<std::string>();
			if (s_item.contains("type") && s_item["type"].is_string())
				rule.type = s_item["type"].get<std::string>();
			else
				rule.type = infer_style_type(rule.value);
			if (!rule.name.empty())
				cp.style.push_back(rule);
		}
	}
	return cp;
}

// Karten aus "cards"; Fehlermeldung oder "" bei OK.
std::string cards_from_json(const nlohmann::json &root, const LegacyLoad &legacy,
			    std::vector<TextboxCard> &loaded_cards)
{
	if (root.contains("cards")) {
		if (!root["cards"].is_array())
			return "Invalid 'cards' field in state JSON";

		for (const auto &item : root["cards"]) {
			if (!item.is_object())
				return "Invalid card entry in state JSON";

			loaded_cards.push_back(card_from_json(item, legacy));
		}
		// Doppelte IDs machen remove/rename/HTML-Pfade inkonsistent
		// (zwei Karten teilen sich dieselbe <id>.html). Ablehn statt Stillstand.
		for (std::size_t i = 0; i < loaded_cards.size(); ++i) {
			for (std::size_t j = i + 1; j < loaded_cards.size(); ++j) {
				if (loaded_cards[i].id == loaded_cards[j].id)
					return "Duplicate card IDs in state JSON";
			}
		}
	}
	return "";
}

// deserialisiert den State aus JSON; Fehlermeldung oder "" bei OK.
std::string state_from_json(TextboxState &s, const nlohmann::json &root)
{
	if (root.is_discarded() || !root.is_object())
		return "Invalid JSON object";

	int loaded_next_id = 1;
	if (root.contains("next_id")) {
		if (!root["next_id"].is_number_integer())
			return "Invalid 'next_id' field in state JSON";
		loaded_next_id = root["next_id"].get<int>();
		if (loaded_next_id < 1)
			loaded_next_id = 1;
	}

	// Schnell-Profil-Name (der Farbprofil-Name frueherer Versionen passt auf keins).
	std::string loaded_active_profile;
	if (root.contains("active_profile") && root["active_profile"].is_string())
		loaded_active_profile = root["active_profile"].get<std::string>();

	TextboxSettings loaded_settings;
	if (root.contains("settings") && root["settings"].is_object())
		loaded_settings = settings_from_json(root["settings"]);

	// Alt-Keys "color_profiles", "profiles_seeded" und settings.animation_dir werden
	// nur gelesen, um ihre Werte in die Karten zu uebernehmen; gespeichert werden sie
	// nicht mehr. Fehlte animation_dir, galt frueher der Ordner unter plugin_config.
	LegacyLoad legacy;
	if (root.contains("color_profiles") && root["color_profiles"].is_array()) {
		for (const auto &cp_item : root["color_profiles"]) {
			if (cp_item.is_object())
				legacy.color_profiles.push_back(color_profile_from_json(cp_item));
		}
	}
	legacy.anim_dir = legacy_animation_dir();
	if (root.contains("settings") && root["settings"].is_object()) {
		const nlohmann::json &st = root["settings"];
		if (st.contains("animation_dir") && st["animation_dir"].is_string())
			legacy.anim_dir = st["animation_dir"].get<std::string>();
	}

	std::vector<TextboxQuickProfile> loaded_quick_profiles;
	if (root.contains("quick_profiles") && root["quick_profiles"].is_array()) {
		for (const auto &qp_item : root["quick_profiles"]) {
			if (qp_item.is_object())
				loaded_quick_profiles.push_back(quick_profile_from_json(qp_item, legacy));
		}
	}

	std::vector<TextboxCard> loaded_cards;
	if (const std::string err = cards_from_json(root, legacy, loaded_cards); !err.empty())
		return err;

	update_next_id_from_cards(loaded_cards, loaded_next_id);

	s.cards = std::move(loaded_cards);
	s.next_id = loaded_next_id;
	s.active_profile = std::move(loaded_active_profile);
	s.settings = std::move(loaded_settings);
	s.quick_profiles = std::move(loaded_quick_profiles);
	s.scene_records = scene_records_from_json(root);
	return "";
}

} // namespace

std::string default_google_token_path()
{
	const char *env = std::getenv("LOCALAPPDATA");
	if (env && env[0] != '\0') {
		std::string val(env);
		while (!val.empty() && (val.back() == '\\' || val.back() == '/'))
			val.pop_back();
		if (!val.empty()) {
#ifdef _WIN32
			return val + "\\textbox-studio\\google_token.json";
#else
			return val + "/textbox-studio/google_token.json";
#endif
		}
	}
	return kFallbackTokenPath;
}

// Standard-Pfad der optionalen Referenztabelle (Plugin-Data; Dev-Fallback).
std::string default_referenz_path()
{
	if (!g_module_referenz_path.empty())
		return g_module_referenz_path;
	return kFallbackReferenzPath;
}

// setzt den modulglobalen referenz.md-Pfad (aufgelöst via obs_module_file).
void textbox_set_module_referenz_path(const std::string &path)
{
	if (path.empty()) {
		g_module_referenz_path.clear();
		return;
	}
	std::error_code ec;
	if (std::filesystem::exists(to_fs_path(path), ec) && !ec)
		g_module_referenz_path = path;
}

// setzt den State auf Defaults (leere Karten, keine Profile).
void TextboxState::reset()
{
	cards.clear();
	next_id = 1;
	active_profile.clear();
	settings = TextboxSettings{};
	quick_profiles.clear();
	scene_records.clear();
	pending_style.clear();
	undo_clear();
}

TextboxUndoData TextboxState::undo_data() const
{
	TextboxUndoData d;
	d.cards = cards;
	d.active_profile = active_profile;
	d.settings = settings;
	d.quick_profiles = quick_profiles;
	d.pending_style = pending_style;
	return d;
}

void TextboxState::undo_capture()
{
	undo_pre_ = undo_data();
	undo_post_ = TextboxUndoData{};
	undo_available_ = true;
	undo_post_recorded_ = false;
}

void TextboxState::undo_capture_from(TextboxUndoData pre)
{
	undo_capture();
	undo_pre_ = std::move(pre);
}

void TextboxState::undo_record_post()
{
	if (!undo_available_ || undo_post_recorded_)
		return;
	undo_post_ = undo_data();
	undo_post_recorded_ = true;
}

bool TextboxState::undo_valid() const
{
	if (!undo_available_)
		return false;
	// Noch kein Nachher-Stand: die Aktion läuft gerade (capture -> save).
	if (!undo_post_recorded_)
		return true;
	return undo_data() == undo_post_;
}

bool TextboxState::undo_invalidate_if_stale()
{
	if (!undo_available_ || undo_valid())
		return false;
	undo_clear();
	return true;
}

bool TextboxState::undo_note_save()
{
	if (!undo_available_)
		return false;
	if (!undo_post_recorded_) {
		undo_record_post();
		return false;
	}
	return undo_invalidate_if_stale();
}

void TextboxState::undo_clear()
{
	undo_pre_ = TextboxUndoData{};
	undo_post_ = TextboxUndoData{};
	undo_available_ = false;
	undo_post_recorded_ = false;
}

bool TextboxState::undo_apply()
{
	if (!undo_valid())
		return false;
	TextboxUndoData pre = std::move(undo_pre_);
	cards = std::move(pre.cards);
	active_profile = std::move(pre.active_profile);
	settings = std::move(pre.settings);
	quick_profiles = std::move(pre.quick_profiles);
	pending_style = std::move(pre.pending_style);
	// next_id nie zurücksetzen (IDs werden nicht wiederverwendet), nur anheben.
	update_next_id_from_cards(cards, next_id);
	undo_clear();
	return true;
}

// State -> JSON-String.
std::string TextboxState::serialize_json() const
{
	return state_to_json(*this).dump(2);
}

// JSON-String -> State; Fehlermeldung oder "" bei OK.
std::string TextboxState::deserialize_json(const std::string &json_str)
{
	nlohmann::json root = nlohmann::json::parse(json_str, nullptr, false);
	if (root.is_discarded() || !root.is_object())
		return "Invalid JSON";
	return state_from_json(*this, root);
}

// liest die State-Datei; Fehlermeldung oder "" bei OK.
std::string TextboxState::load(const std::string &path)
{
	reset();

	if (path.empty())
		return "";

	std::error_code ec;
	const std::filesystem::path fs_path = to_fs_path(path);
	if (!std::filesystem::exists(fs_path, ec)) {
		if (ec)
			return "Filesystem error: " + ec.message();
		return "";
	}

	std::ifstream file(fs_path, std::ios::binary);
	if (!file.is_open())
		return "Failed to open state file for reading: " + path;

	std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (file.bad())
		return "Failed to read state file: " + path;

	if (content.find_first_not_of(" \t\r\n") == std::string::npos)
		return "";

	nlohmann::json root = nlohmann::json::parse(content, nullptr, false);
	if (root.is_discarded() || !root.is_object())
		return "Invalid JSON in state file: " + path;

	const std::string err = state_from_json(*this, root);
	if (!err.empty())
		return err + ": " + path;

	return "";
}

// Atomarer Schreib (tmp + rename). Erst NACH erfolgreichem Ersetzen wird der
// vorherige Inhalt (nur wenn er gültiges JSON war) als <path>.bak abgelegt —
// eine rotierende Vorversion, die eine beschädigte Hauptdatei nie überschreibt.
// Fehlermeldung oder "" bei OK; bei Fehler bleibt die Zieldatei unverändert.
std::string TextboxState::save(const std::string &path) const
{
	if (path.empty())
		return "Empty state path";

	const std::filesystem::path fs_path = to_fs_path(path);
	if (fs_path.has_parent_path() && !fs_path.parent_path().empty()) {
		std::error_code ec;
		std::filesystem::create_directories(fs_path.parent_path(), ec);
		if (ec)
			return "Failed to create directory: " + ec.message();
	}

	// Vorversion merken (nur gültiges JSON-Objekt; leere/defekte Dateien nicht).
	std::string previous;
	{
		std::error_code ec;
		if (std::filesystem::exists(fs_path, ec) && !ec) {
			std::ifstream in(fs_path, std::ios::binary);
			if (in.is_open()) {
				std::string content((std::istreambuf_iterator<char>(in)),
						    std::istreambuf_iterator<char>());
				if (!in.bad()) {
					const nlohmann::json old_root = nlohmann::json::parse(content, nullptr, false);
					if (!old_root.is_discarded() && old_root.is_object())
						previous = std::move(content);
				}
			}
		}
	}

	const std::string serialized = serialize_json();
	if (!previous.empty() && previous == serialized)
		return ""; // unverändert: Datei und Backup bleiben, kein Schreibzugriff nötig

	// Atomares Speichern: erst in temporäre Datei schreiben, danach per rename ersetzen.
	const std::filesystem::path tmp = to_fs_path(path + ".tmp");
	{
		std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
		if (!file.is_open())
			return "Failed to open state file for writing: " + path;

		file.write(serialized.data(), static_cast<std::streamsize>(serialized.size()));
		file.flush();
		if (!file.good()) {
			file.close();
			std::error_code rm_ec;
			std::filesystem::remove(tmp, rm_ec);
			return "Failed to write state file: " + path;
		}
	}

	std::error_code ec;
	std::filesystem::rename(tmp, fs_path, ec);
	if (ec) {
		std::error_code rm_ec;
		std::filesystem::remove(tmp, rm_ec);
		return "Failed to rename state file: " + ec.message();
	}

	// Backup erst nach erfolgreichem Speichern rotieren (best effort; ein
	// fehlgeschlagenes Backup macht das Speichern nicht ungültig).
	if (!previous.empty()) {
		const std::filesystem::path bak = to_fs_path(path + ".bak");
		const std::filesystem::path bak_tmp = to_fs_path(path + ".bak.tmp");
		bool ok = false;
		{
			std::ofstream out(bak_tmp, std::ios::binary | std::ios::trunc);
			if (out.is_open()) {
				out.write(previous.data(), static_cast<std::streamsize>(previous.size()));
				out.flush();
				ok = out.good();
			}
		}
		std::error_code bak_ec;
		if (ok)
			std::filesystem::rename(bak_tmp, bak, bak_ec);
		if (!ok || bak_ec)
			std::filesystem::remove(bak_tmp, bak_ec);
	}

	return "";
}

// stellt den State aus der Backup-Datei wieder her.
std::string TextboxState::restore_backup(const std::string &path)
{
	if (path.empty())
		return tb_text("State.NoFilePathGiven");

	std::error_code ec;
	const std::filesystem::path fs_path = to_fs_path(path);
	if (!std::filesystem::exists(fs_path, ec) || ec)
		return tb_text("Import.FileNotFound") + path;

	std::ifstream file(fs_path, std::ios::binary);
	if (!file.is_open())
		return tb_text("State.CouldNotOpenFile") + path;

	std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	if (file.bad() || content.find_first_not_of(" \t\r\n") == std::string::npos)
		return tb_text("State.FileIsEmptyOrUnreadable") + path;

	nlohmann::json root = nlohmann::json::parse(content, nullptr, false);
	if (root.is_discarded() || !root.is_object())
		return tb_text("State.InvalidJSONInBackupFile") + path;

	TextboxState temp;
	const std::string err = state_from_json(temp, root);
	if (!err.empty())
		return err;

	*this = std::move(temp);
	return "";
}

const TextboxCard *TextboxState::find(const std::string &id) const
{
	for (const auto &c : cards) {
		if (c.id == id)
			return &c;
	}
	return nullptr;
}

void TextboxState::sync_next_id()
{
	update_next_id_from_cards(cards, next_id);
}

TextboxCard &TextboxState::add_card()
{
	// Eine Umbenennung auf "boxN" hebt next_id nicht zwingend an; ohne dieses
	// Nachziehen würde die nächste Karte eine bereits vergebene ID bekommen.
	sync_next_id();
	while (find("box" + std::to_string(next_id)))
		++next_id;
	TextboxCard c;
	c.id = "box" + std::to_string(next_id++);
	c.profile = "Karte Dunkel";
	if (const TextboxProfile *prof = profile_by_name(c.profile)) {
		profile_apply(*prof, c);
	}
	cards.push_back(std::move(c));
	return cards.back();
}

// entfernt die Karte mit id; false wenn nicht vorhanden.
bool TextboxState::remove_card(const std::string &id)
{
	auto it = std::find_if(cards.begin(), cards.end(), [&id](const TextboxCard &c) { return c.id == id; });
	if (it == cards.end())
		return false;
	cards.erase(it);
	return true;
}

// snapshotpt den aktuellen State als Schnell-Profil unter name.
void TextboxState::save_quick_profile(const std::string &name)
{
	const std::string clean_name =
		name.empty() ? (tb_text("State.Profile") + std::to_string(quick_profiles.size() + 1)) : name;
	for (auto &qp : quick_profiles) {
		if (qp.name == clean_name) {
			qp.cards = cards;
			return;
		}
	}
	quick_profiles.push_back(TextboxQuickProfile{clean_name, cards});
}

// stellt das Schnell-Profil #index wieder her.
bool TextboxState::apply_quick_profile(std::size_t index)
{
	if (index >= quick_profiles.size())
		return false;
	cards = quick_profiles[index].cards;
	update_next_id_from_cards(cards, next_id);
	return true;
}

// stellt das Schnell-Profil mit name wieder her.
bool TextboxState::apply_quick_profile(const std::string &name)
{
	for (std::size_t i = 0; i < quick_profiles.size(); ++i) {
		if (quick_profiles[i].name == name)
			return apply_quick_profile(i);
	}
	return false;
}

// löscht das Schnell-Profil #index.
bool TextboxState::remove_quick_profile(std::size_t index)
{
	if (index >= quick_profiles.size())
		return false;
	quick_profiles.erase(quick_profiles.begin() + static_cast<std::ptrdiff_t>(index));
	return true;
}

// nicht-leere Textzeilen der Karte als Rows für das Rendering.
std::vector<TextboxRow> effective_rows(const TextboxCard &card)
{
	if (!card.rows.empty())
		return card.rows;
	std::vector<TextboxRow> rows;
	rows.push_back({kTextboxRowLabels[0], card.zeile1});
	rows.push_back({kTextboxRowLabels[1], card.zeile2});
	rows.push_back({kTextboxRowLabels[2], card.zeile3});
	return rows;
}

std::string card_search_title(const TextboxCard &card)
{
	const auto rows = effective_rows(card);
	for (const auto &r : rows)
		if (r.label == kTextboxRowLabels[2])
			return r.value;
	return rows.size() > 2 ? rows[2].value : std::string();
}

bool card_rows_have_text(const TextboxCard &card)
{
	for (const auto &r : effective_rows(card))
		if (!r.value.empty())
			return true;
	return false;
}

bool card_any_text_field(const TextboxCard &card)
{
	if (!card.zeile1.empty() || !card.zeile2.empty() || !card.zeile3.empty())
		return true;
	for (const auto &r : card.rows)
		if (!r.value.empty())
			return true;
	return false;
}

LoadVerdict assess_load(const std::string &err, bool file_exists, std::uintmax_t file_size, bool cards_empty,
			const std::function<std::string()> &read_raw)
{
	// 0 Karten aus einer nicht-leeren Datei: nur verdächtig, wenn die
	// "cards"-Liste fehlt oder kaputt ist (eine leere Liste ist gültig).
	bool cards_array_missing = false;
	if (err.empty() && file_exists && file_size > 0 && cards_empty) {
		const nlohmann::json root =
			nlohmann::json::parse(read_raw ? read_raw() : std::string(), nullptr, false);
		cards_array_missing = root.is_discarded() || !root.is_object() || !root.contains("cards") ||
				      !root["cards"].is_array();
	}
	LoadVerdict v;
	v.suspect = !err.empty() || cards_array_missing;
	// Mit leerer ID-Liste hätte der Prune sämtliche Karten-HTMLs gelöscht.
	v.skip_prune = v.suspect || (file_exists && file_size > 0 && cards_empty);
	return v;
}

void fill_card_from_entry(TextboxCard &c, const ImportEntry &e)
{
	std::vector<TextboxRow> rows = effective_rows(c);
	const bool legacy = c.rows.empty();
	for (auto &r : rows)
		r.value.clear();
	std::vector<bool> filled(rows.size(), false);
	std::vector<bool> used(e.values.size(), false);
	// 1. Namen
	for (std::size_t j = 0; j < e.values.size(); ++j) {
		const std::string key = normalize_field_key(e.key(j));
		if (key.empty())
			continue;
		for (std::size_t r = 0; r < rows.size(); ++r) {
			if (!filled[r] && normalize_field_key(rows[r].label) == key) {
				rows[r].value = e.values[j];
				filled[r] = true;
				used[j] = true;
				break;
			}
		}
	}
	// 2./3. Reihenfolge, Überlauf an die letzte Zeile
	std::size_t next = 0;
	for (std::size_t j = 0; j < e.values.size(); ++j) {
		if (used[j])
			continue;
		while (next < rows.size() && filled[next])
			++next;
		if (next < rows.size()) {
			rows[next].value = e.values[j];
			filled[next] = true;
			continue;
		}
		if (e.values[j].empty() || rows.empty())
			continue;
		std::string &last = rows.back().value;
		last = last.empty() ? e.values[j] : last + " · " + e.values[j];
	}
	const bool default_layout = legacy && rows.size() == 3 && rows[0].label == kTextboxRowLabels[0] &&
				    rows[1].label == kTextboxRowLabels[1] && rows[2].label == kTextboxRowLabels[2];
	if (!default_layout)
		c.rows = rows;
	c.zeile1 = rows.size() > 0 ? rows[0].value : std::string();
	c.zeile2 = rows.size() > 1 ? rows[1].value : std::string();
	c.zeile3 = rows.size() > 2 ? rows[2].value : std::string();
	c.cleared = false; // neuer Inhalt hebt "Leeren" auf
}

TextboxCard card_structure_copy(const TextboxCard &tpl)
{
	TextboxCard c = tpl;
	c.id.clear();
	c.zeile1.clear();
	c.zeile2.clear();
	c.zeile3.clear();
	for (auto &r : c.rows)
		r.value.clear();
	c.cleared = false;
	return c;
}

void apply_lines_to_cards(TextboxState &state, const std::vector<ImportEntry> &entries,
			  const ImportPlacement &placement,
			  const std::function<bool(const TextboxCard &, std::size_t)> &keep_zeile1)
{
	const std::size_t start = std::min(placement.start, state.cards.size());
	const std::size_t end = start + entries.size();
	while (state.cards.size() < end) {
		// Neue Karten wie die letzte vorhandene (Aufbau aus dem aktuellen Profil, nicht fest).
		const bool has_tpl = !state.cards.empty();
		const TextboxCard tpl = has_tpl ? card_structure_copy(state.cards.back()) : TextboxCard{};
		TextboxCard &added = state.add_card(); // indexbasierte IDs kollidierten nach Loeschungen
		if (has_tpl) {
			const std::string id = added.id;
			added = tpl;
			added.id = id;
		}
	}
	if (static_cast<int>(state.cards.size()) + 1 > state.next_id)
		state.next_id = static_cast<int>(state.cards.size()) + 1;
	for (std::size_t i = 0; i < entries.size(); ++i)
		fill_card_from_entry(state.cards[start + i], entries[i]);
	if (!placement.clear_rest)
		return;
	for (std::size_t i = end; i < state.cards.size(); ++i) {
		TextboxCard &c = state.cards[i];
		const bool keep1 = keep_zeile1 && keep_zeile1(c, i);
		const std::string first = c.zeile1;
		const std::string first_row = c.rows.empty() ? std::string() : c.rows[0].value;
		c.zeile1.clear();
		c.zeile2.clear();
		c.zeile3.clear();
		for (auto &r : c.rows)
			r.value.clear();
		if (keep1) {
			c.zeile1 = first;
			if (!c.rows.empty())
				c.rows[0].value = first_row;
		}
	}
}

void apply_points_to_cards(TextboxState &state, const std::vector<ImportEntry> &entries,
			   const std::function<bool(const TextboxCard &, std::size_t)> &keep_zeile1)
{
	apply_lines_to_cards(state, entries, ImportPlacement{0, true}, keep_zeile1);
}

std::vector<std::string> card_field_names(const std::vector<TextboxCard> &cards)
{
	std::vector<std::string> out;
	std::vector<std::string> seen;
	const auto add = [&](const std::string &label) {
		std::string name = label;
		while (!name.empty() && name.front() == '-')
			name.erase(0, 1);
		const std::string key = normalize_field_key(name);
		if (name.empty() || std::find(seen.begin(), seen.end(), key) != seen.end())
			return;
		seen.push_back(key);
		out.push_back(name);
	};
	for (const auto &c : cards)
		for (const auto &r : effective_rows(c))
			add(r.label);
	if (out.empty())
		for (const char *l : kTextboxRowLabels)
			add(l);
	return out;
}

std::string effective_url_source(const TextboxSettings &s)
{
	if (s.url_source == "url" || s.url_source == "google")
		return s.url_source;
	return (!s.google_form_id.empty() && s.data_url.empty()) ? "google" : "url";
}

bool google_forms_in_use(const TextboxSettings &s)
{
	return effective_url_source(s) == "google" || !s.google_form_id.empty();
}

std::string effective_ai_provider(const TextboxSettings &s)
{
	return s.ai_provider.empty() ? std::string("openrouter") : s.ai_provider;
}

AiProviderSettings ai_provider_settings(const TextboxSettings &s, const std::string &provider_id)
{
	AiProviderSettings out;
	if (auto it = s.ai_providers.find(provider_id); it != s.ai_providers.end())
		out = it->second;
	if (provider_id == "openrouter") {
		out.key_path = s.openrouter_key_path;
		out.model = s.openrouter_model;
	}
	return out;
}

void set_ai_provider_settings(TextboxSettings &s, const std::string &provider_id, const AiProviderSettings &v)
{
	AiProviderSettings stored = v;
	if (provider_id == "openrouter") {
		// Alte Felder bleiben die Quelle: ältere Plugin-Versionen lesen nur diese.
		s.openrouter_key_path = v.key_path;
		s.openrouter_model = v.model;
		stored.key_path.clear();
		stored.model.clear();
	}
	if (stored.empty())
		s.ai_providers.erase(provider_id);
	else
		s.ai_providers[provider_id] = stored;
}

bool migrate_legacy_ai_prompt(TextboxSettings &s, const std::string &config_dir, std::string &written_path)
{
	written_path.clear();
	const bool has_text = std::any_of(s.ai_system_prompt.begin(), s.ai_system_prompt.end(),
					  [](unsigned char ch) { return !std::isspace(ch); });
	if (!has_text || !s.ai_prompt_file.empty() || config_dir.empty())
		return false;
	std::error_code ec;
	const std::filesystem::path dir = std::filesystem::u8path(config_dir);
	std::filesystem::create_directories(dir, ec);
	std::filesystem::path target = dir / "master-prompt.txt";
	// Vorhandene Datei nie überschreiben — sie könnte vom Nutzer stammen.
	for (int n = 2; std::filesystem::exists(target, ec) && n < 100; ++n)
		target = dir / ("master-prompt-" + std::to_string(n) + ".txt");
	{
		std::ofstream out(target, std::ios::binary | std::ios::trunc);
		if (!out.is_open())
			return false;
		out << s.ai_system_prompt;
		out.close();
		if (!out)
			return false;
	}
	// config_dir kommt mit gemischten Trennern ("C:\…\obs-studio/plugin_config/…");
	// einheitlich für Log und Einstellungsfeld.
	written_path = target.make_preferred().u8string();
	s.ai_prompt_file = written_path;
	s.ai_system_prompt.clear();
	return true;
}

bool scene_record_set(TextboxState &state, const std::string &card_id, const std::string &collection,
		      const std::vector<TextboxScenePlacement> &placements)
{
	if (card_id.empty() || collection.empty())
		return false;
	auto it = state.scene_records.find(card_id);
	if (placements.empty()) {
		if (it == state.scene_records.end() || !it->second.erase(collection))
			return false;
		if (it->second.empty())
			state.scene_records.erase(it);
		return true;
	}
	auto &slot = state.scene_records[card_id][collection];
	if (slot == placements)
		return false;
	slot = placements;
	return true;
}

bool scene_record_forget(TextboxState &state, const std::string &card_id)
{
	return state.scene_records.erase(card_id) > 0;
}

bool scene_record_rename_card(TextboxState &state, const std::string &old_id, const std::string &new_id)
{
	if (old_id == new_id)
		return false;
	auto it = state.scene_records.find(old_id);
	if (it == state.scene_records.end())
		return false;
	auto moved = std::move(it->second);
	state.scene_records.erase(it);
	state.scene_records[new_id] = std::move(moved);
	return true;
}

bool scene_record_rename_collection(TextboxState &state, const std::string &old_name, const std::string &new_name)
{
	if (old_name.empty() || new_name.empty() || old_name == new_name)
		return false;
	bool changed = false;
	for (auto &[card_id, per_coll] : state.scene_records) {
		auto it = per_coll.find(old_name);
		if (it == per_coll.end())
			continue;
		auto moved = std::move(it->second);
		per_coll.erase(it);
		per_coll[new_name] = std::move(moved);
		changed = true;
	}
	return changed;
}

bool scene_records_prune(TextboxState &state)
{
	bool changed = false;
	for (auto it = state.scene_records.begin(); it != state.scene_records.end();) {
		if (state.find(it->first)) {
			++it;
			continue;
		}
		it = state.scene_records.erase(it);
		changed = true;
	}
	return changed;
}

std::vector<TextboxScenePlacement>
scene_placements_to_recreate(const std::vector<TextboxScenePlacement> &recorded,
			     const std::function<bool(const std::string &)> &scene_exists,
			     const std::function<bool(const std::string &)> &card_in_scene)
{
	std::vector<TextboxScenePlacement> out;
	for (const auto &p : recorded) {
		// Liegt die Quelle in dieser Szene noch (auch nur eine Kopie), bleibt die Szene
		// unangetastet: der Nutzer hat dort selbst entschieden, wie viele Items es gibt.
		if (scene_exists && !scene_exists(p.scene))
			continue;
		if (card_in_scene && card_in_scene(p.scene))
			continue;
		out.push_back(p);
	}
	return out;
}
