/*
 * test-textbox-templates.cpp — unit tests for the Textbox template engine (suite 8).
 *
 * Purpose:
 *   1. substitute_tokens(): full substitution of all tokens, rgba formatting, UTF-8, clear=true/false.
 *   2. Unknown tokens ({{unbekannt}}) are kept unchanged.
 *   3. Hex validation: invalid color values fall back to default colors.
 *   4. render_template_html(): reading from templates_dir() + substitution; missing/empty file -> "".
 *   5. write_card() with template_id: writes the substituted template without INJECT marker;
 *      missing template -> fallback to the classic path (OBS_TEXTBOX_INJECT_START present).
 *   6. write_card() with empty template_id: classic path unchanged.
 *   (The state round trip for template_id is covered by state test #28 — left out here.)
 *   8. push_update(): all 14 existing keys unchanged + template_id.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "../textbox-html.hpp"
#include "../textbox-state.hpp"
#include "../textbox-textfmt.hpp"
#include "../textbox-profiles.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>

namespace textbox_html {
std::string last_push_update_json();
} // namespace textbox_html

namespace {

int g_failures = 0;

void check(bool cond, const char *name, const std::string &detail = "")
{
	if (cond) {
		std::cout << "[PASS] " << name << "\n";
	} else {
		std::cerr << "[FAIL] " << name;
		if (!detail.empty())
			std::cerr << " — " << detail;
		std::cerr << "\n";
		++g_failures;
	}
}

std::string read_file_utf8(const std::filesystem::path &p)
{
	std::ifstream f(p, std::ios::binary);
	if (!f.is_open())
		return "";
	std::ostringstream ss;
	ss << f.rdbuf();
	return ss.str();
}

void write_file_bytes(const std::filesystem::path &p, const std::string &bytes)
{
	std::ofstream f(p, std::ios::binary | std::ios::trunc);
	f.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
}

} // namespace

int main()
{
	// 1. substitute_tokens: all tokens substituted, rgba exact, UTF-8 raw text, clear=false/true
	{
		TextboxCard c;
		c.id = "box7";
		c.zeile1 = "Beginn";
		c.zeile2 = "Grüße 1+4";
		c.zeile3 = "Gemeinsame Planungsrunde";
		c.text_color = "#eff0f1";
		c.text_opacity = 240;
		c.box_color = "#3C404D";
		c.box_opacity = 128;
		c.corner_color_a = "#123456";
		c.corner_opacity_a = 200;
		c.corner_color_b = "#654321";
		c.corner_opacity_b = 100;
		c.rainbow_corners = true;
		c.anim_file = "https://example.org/anim.webm";
		c.show_anim = true;
		c.anim_scale = 6;
		c.anim_x = -40;
		c.anim_y = 75;

		const std::string tpl =
			"id={{card_id}}|z1={{zeile1}}|z2={{zeile2}}|z3={{zeile3}}|"
			"tc={{text_color}}|bc={{box_color}}|ca={{corner_a}}|cb={{corner_b}}|"
			"top={{text_opacity}}|bop={{box_opacity}}|rb={{rainbow}}|"
			"asrc={{anim_src}}|sa={{show_anim}}|asc={{anim_scale}}|ax={{anim_x}}|ay={{anim_y}}|"
			"clr={{clear}}";

		const std::string out_norm = textbox_html::substitute_tokens(c, tpl, false);
		const std::string expected_norm = "id=box7|z1=Beginn|z2=Grüße 1+4|z3=Gemeinsame Planungsrunde|"
						  "tc=" +
						  textbox_html::hex_to_rgba("#eff0f1", 240) +
						  "|bc=" + textbox_html::hex_to_rgba("#3C404D", 128) +
						  "|ca=" + textbox_html::hex_to_rgba("#123456", 200) +
						  "|cb=" + textbox_html::hex_to_rgba("#654321", 100) +
						  "|top=240|bop=128|rb=rainbow|"
						  "asrc=https://example.org/anim.webm|sa=1|asc=6|ax=-40|ay=75|"
						  "clr=0";
		check(out_norm == expected_norm,
		      "1a. substitute_tokens(clear=false): alle Tokens inkl. UTF-8 und rgba exakt substituiert",
		      out_norm);

		const std::string out_clear = textbox_html::substitute_tokens(c, tpl, true);
		const std::string expected_clear = "id=box7|z1=|z2=|z3=|"
						   "tc=" +
						   textbox_html::hex_to_rgba("#eff0f1", 240) +
						   "|bc=" + textbox_html::hex_to_rgba("#3C404D", 128) +
						   "|ca=" + textbox_html::hex_to_rgba("#123456", 200) +
						   "|cb=" + textbox_html::hex_to_rgba("#654321", 100) +
						   "|top=240|bop=128|rb=rainbow|"
						   "asrc=https://example.org/anim.webm|sa=1|asc=6|ax=-40|ay=75|"
						   "clr=1";
		check(out_clear == expected_clear,
		      "1b. substitute_tokens(clear=true): zeile1..3 leer und {{clear}}=\"1\"", out_clear);
	}

	// 1c. Double values (anim_scale/box_scale): whole numbers without decimals, fractions
	// clean ("2.5", not "2.500000").
	{
		TextboxCard c;
		c.id = "box9";
		c.anim_scale = 2.5;
		c.anim_x = -40;
		c.anim_y = 75;
		const std::string tpl = "asc={{anim_scale}}|ax={{anim_x}}|ay={{anim_y}}|bs={{box_scale}}";
		c.box_scale = 1;
		const std::string out_frac = textbox_html::substitute_tokens(c, tpl, false);
		check(out_frac == "asc=2.5|ax=-40|ay=75|bs=1",
		      "1c. Double-Tokens: Bruchwerte sauber, ganze Werte ohne Nachkomma", out_frac);
		c.box_scale = 0.75;
		const std::string out_frac2 = textbox_html::substitute_tokens(c, tpl, false);
		check(out_frac2 == "asc=2.5|ax=-40|ay=75|bs=0.75", "1d. Double-Tokens: box_scale Bruchwert 0.75",
		      out_frac2);
	}

	// 2. Unknown tokens are kept literally (no-op)
	{
		TextboxCard c;
		c.id = "box1";
		c.zeile1 = "Review";
		const std::string tpl = "<div>{{zeile1}} - {{unbekannt}} - {{foo}}</div>";
		const std::string out = textbox_html::substitute_tokens(c, tpl, false);
		check(out == "<div>Review - {{unbekannt}} - {{foo}}</div>",
		      "2. substitute_tokens: unbekannte Tokens ({{unbekannt}}, {{foo}}) bleiben wörtlich erhalten",
		      out);
	}

	// 3. Hex validation: invalid/empty color fields -> fallback colors as valid rgba(...)
	{
		TextboxCard c;
		c.text_color = "#xyz";
		c.text_opacity = 255;
		c.box_color = "not-a-color";
		c.box_opacity = 255;
		c.corner_color_a = "#12";
		c.corner_opacity_a = 255;
		c.corner_color_b = "";
		c.corner_opacity_b = 255;

		const std::string tpl = "tc={{text_color}}|bc={{box_color}}|ca={{corner_a}}|cb={{corner_b}}";
		const std::string out = textbox_html::substitute_tokens(c, tpl, false);
		check(out.find("tc=rgba(0,0,0,1)") != std::string::npos &&
			      out.find("bc=rgba(255,255,255,1)") != std::string::npos &&
			      out.find("ca=rgba(252,230,71,1)") != std::string::npos &&
			      out.find("cb=rgba(252,230,71,1)") != std::string::npos,
		      "3. Hex-Validierung: ungültige/leere Farben fallen auf #000000 / #ffffff / #fce647 zurück", out);
	}

	// 4. render_template_html with a real file in templates_dir() + missing file -> ""
	{
		const std::string tdir = textbox_html::templates_dir();
		check(!tdir.empty(), "4a. templates_dir() liefert gültiges Verzeichnis im Test-Modus", tdir);

		const std::filesystem::path tpl_file = std::filesystem::u8path(tdir) / "rounded_test.html";
		write_file_bytes(tpl_file,
				 "<!DOCTYPE html><html><body><h1 style=\"color:{{text_color}}\">{{zeile1}}</h1>"
				 "<p>{{zeile3}}</p></body></html>");

		TextboxCard c;
		c.id = "box2";
		c.zeile1 = "Beginn";
		c.zeile3 = "Lobet den Herren";
		c.text_color = "#112233";
		c.text_opacity = 255;

		const std::string rendered = textbox_html::render_template_html(c, "rounded_test", false);
		check(rendered.find("<h1 style=\"color:rgba(17,34,51,1)\">Beginn</h1>") != std::string::npos &&
			      rendered.find("<p>Lobet den Herren</p>") != std::string::npos,
		      "4b. render_template_html: liest Datei aus templates_dir() und substituiert Tokens", rendered);

		const std::string missing = textbox_html::render_template_html(c, "does_not_exist_tpl", false);
		const std::string empty_id = textbox_html::render_template_html(c, "", false);
		check(missing.empty() && empty_id.empty(),
		      "4c. render_template_html: fehlende Datei oder leere template_id liefert \"\"");

		std::error_code ec;
		std::filesystem::remove(tpl_file, ec);
	}

	// 4d/4e: template by path — full path as-is, name with ".html" in the templates
	// folder, non-existing path -> "" (classic fallback)
	{
		const std::string tdir = textbox_html::templates_dir();
		const std::filesystem::path pf = std::filesystem::u8path(tdir) / "path_test.html";
		write_file_bytes(pf, "<!DOCTYPE html><html><body>{{zeile1}}</body></html>");

		TextboxCard c;
		c.id = "box_path";
		c.zeile1 = "Pfadvorlage";

		const std::string as_path = textbox_html::render_template_html(c, pf.u8string(), false);
		const std::string with_html = textbox_html::render_template_html(c, "path_test.html", false);
		check(as_path.find("Pfadvorlage") != std::string::npos &&
			      with_html.find("Pfadvorlage") != std::string::npos,
		      "4d. IMP-H7: template_id als voller Pfad und als 'name.html' funktionieren", as_path);

		const std::string bad = textbox_html::render_template_html(c, "C:/no/such/dir/tpl.html", false);
		check(bad.empty(), "4e. IMP-H7: nicht existierender Vorlagen-Pfad liefert \"\"");

		std::error_code ec;
		std::filesystem::remove(pf, ec);
	}

	// 5. write_card with template_id -> writes the substituted template (no INJECT marker);
	// missing template -> fallback to the classic path (OBS_TEXTBOX_INJECT_START present)
	{
		const std::string tdir = textbox_html::templates_dir();
		const std::filesystem::path tpl_file = std::filesystem::u8path(tdir) / "custom_card.html";
		write_file_bytes(
			tpl_file,
			"<!DOCTYPE html><html><body><div id=\"tpl-custom\">{{card_id}}:{{zeile1}}:{{zeile2}}</div></body></html>");

		TextboxCard c;
		c.id = "box_tpl_ok";
		c.zeile1 = "Beginn";
		c.zeile2 = "Grüße 1+4";
		c.template_id = "custom_card";

		std::string out_path;
		const bool wrote_tpl = textbox_html::write_card(c, out_path);
		const std::string html_tpl = wrote_tpl ? read_file_utf8(std::filesystem::u8path(out_path)) : "";
		check(wrote_tpl &&
			      html_tpl.find("<div id=\"tpl-custom\">box_tpl_ok:Beginn:Grüße 1+4</div>") !=
				      std::string::npos &&
			      html_tpl.find("OBS_TEXTBOX_INJECT_START") != std::string::npos,
		      "5a. write_card mit gültiger template_id: Template-HTML + CSS-Injektionsblock (IMP-L6)",
		      html_tpl);

		// Missing template -> fallback to the classic path (with settings.textbox_path
		// override)
		const std::filesystem::path tmp_dir =
			std::filesystem::temp_directory_path() / "textbox_tpl_fallback_test";
		std::error_code ec;
		std::filesystem::create_directories(tmp_dir, ec);
		const std::filesystem::path classic_tpl = tmp_dir / "textbox_classic.html";
		write_file_bytes(
			classic_tpl,
			"<!DOCTYPE html><html><head><style>.textbox-container { padding: 15px 60px 20px 50px; }</style></head>"
			"<body><div class=\"textbox-container\"></div></body></html>");

		TextboxSettings st;
		st.textbox_path = classic_tpl.u8string();

		c.id = "box_tpl_missing";
		c.template_id = "missing_template_xyz";
		std::string out_fallback_path;
		const bool wrote_fb = textbox_html::write_card(c, out_fallback_path, st);
		const std::string html_fb = wrote_fb ? read_file_utf8(std::filesystem::u8path(out_fallback_path)) : "";
		check(wrote_fb && html_fb.find("OBS_TEXTBOX_INJECT_START") != std::string::npos,
		      "5b. write_card mit fehlendem Template: fällt auf classic-Weg (OBS_TEXTBOX_INJECT_START) zurück");

		// 6. write_card with empty template_id -> classic behavior unchanged (INJECT marker present)
		c.id = "box_tpl_empty";
		c.template_id = "";
		std::string out_classic_path;
		const bool wrote_cl = textbox_html::write_card(c, out_classic_path, st);
		const std::string html_cl = wrote_cl ? read_file_utf8(std::filesystem::u8path(out_classic_path)) : "";
		check(wrote_cl && html_cl.find("OBS_TEXTBOX_INJECT_START") != std::string::npos &&
			      html_cl.find("padding: 15px 60px 20px 50px;") != std::string::npos,
		      "6. write_card mit template_id=\"\": classic-Verhalten unverändert (INJECT-Marker vorhanden)");

		std::filesystem::remove(tpl_file, ec);
		std::filesystem::remove_all(tmp_dir, ec);
	}

	// 8. push_update: the last JSON contains all 14 old keys UNCHANGED + template_id with card text
	{
		TextboxCard c;
		c.id = "box9";
		c.zeile1 = "Sanctus";
		c.zeile2 = "198, 1";
		c.zeile3 = "Wiederholung, Wiederholung, Wiederholung";
		c.box_color = "#252d3a";
		c.box_opacity = 200;
		c.text_color = "#c9d1d9";
		c.text_opacity = 255;
		c.corner_color_a = "#123456";
		c.corner_opacity_a = 255;
		c.corner_color_b = "#654321";
		c.corner_opacity_b = 128;
		c.rainbow_corners = true;
		c.anim_file = "https://example.com/sanctus.webm";
		c.show_anim = true;
		c.anim_scale = 4;
		c.anim_x = -15;
		c.anim_y = 30;
		c.template_id = "rounded";

		obs_source_t *dummy_src = reinterpret_cast<obs_source_t *>(0x1);
		textbox_html::push_update(dummy_src, c, false);
		const std::string raw = textbox_html::last_push_update_json();
		const nlohmann::json j = nlohmann::json::parse(raw, nullptr, false);

		const bool ok = !j.is_discarded() && j.is_object() && j.size() == 21 && j.contains("zeilen") &&
				j.contains("style") && j.value("zeile1", "") == "Sanctus" &&
				j.value("zeile2", "") == "198, 1" &&
				j.value("zeile3", "") == "Wiederholung, Wiederholung, Wiederholung" &&
				j.value("box_bg", "") == textbox_html::hex_to_rgba("#252d3a", 200) &&
				j.value("text_color", "") == "rgba(201,209,217,1)" && j.value("box_opacity", -1) == 1 &&
				j.value("triangle_color_a", "") == "rgba(18,52,86,1)" &&
				j.value("triangle_color_b", "") == textbox_html::hex_to_rgba("#654321", 128) &&
				j.value("rainbow", -1) == 1 &&
				j.value("anim_file", "") == "https://example.com/sanctus.webm" &&
				j.value("show_anim", -1) == 1 && j.value("anim_scale", -1) == 4 &&
				j.value("anim_x", 0) == -15 && j.value("anim_y", 0) == 30 && j.value("box_x", 0) == 0 &&
				j.value("box_y", 0) == 0 && j.value("box_scale", -1) == 1 &&
				j.value("template_id", "") == "rounded";
		check(ok,
		      "8. push_update: enthält alle Keys (inkl. box_x/box_y/box_scale) unverändert + template_id=\"rounded\"",
		      raw);
	}

	// 9. F2b: example templates in the builtin folder (plugin/templates/) are found,
	// token-substituted and delivered via write_card.
	{
		std::error_code ec;
		const std::string user_dir = textbox_html::templates_dir();
		check(!user_dir.empty(), "9a. templates_dir() liefert gültiges Verzeichnis im Test-Modus", user_dir);

		// Empty the user folder so the builtin examples are found.
		for (const auto &entry : std::filesystem::directory_iterator(std::filesystem::u8path(user_dir), ec)) {
			if (entry.is_regular_file())
				std::filesystem::remove(entry.path(), ec);
		}

		const std::vector<std::string> ids = textbox_html::list_template_ids();
		const bool has_standard = std::find(ids.begin(), ids.end(), "standard") != ids.end();
		const bool has_display = std::find(ids.begin(), ids.end(), "display") != ids.end();
		const bool has_minimal = std::find(ids.begin(), ids.end(), "minimal") != ids.end();
		const bool has_badge = std::find(ids.begin(), ids.end(), "badge") != ids.end();
		const bool has_board = std::find(ids.begin(), ids.end(), "board") != ids.end();
		// Five example templates are shipped (standard, display, minimal, badge, board).
		std::string id_list;
		for (const std::string &id : ids)
			id_list += id + ",";
		check(has_standard && has_display && has_minimal && has_badge && has_board && ids.size() == 5,
		      "9b. list_template_ids(): fünf builtin-Vorlagen (standard, display, minimal, badge, board)",
		      id_list);

		TextboxCard c;
		c.id = "box_builtin";
		c.zeile1 = "Vorgehen";
		c.zeile2 = "501, 1";
		c.zeile3 = "Block 3 aktiv";
		c.box_color = "#101820";
		c.box_opacity = 180;
		c.text_color = "#c9d1d9";
		c.text_opacity = 255;
		c.corner_color_a = "#123456";
		c.corner_opacity_a = 255;
		c.corner_color_b = "#654321";
		c.corner_opacity_b = 128;
		c.rainbow_corners = true;

		// standard.html: Marker + Token-Substitution + rainbow-Klasse.
		const std::string html_std = textbox_html::render_template_html(c, "standard");
		const bool c_marker = html_std.find("TEXTBOX_TEMPLATE: standard") != std::string::npos;
		const bool c_rainbow = html_std.find("class=\"rainbow\"") != std::string::npos;
		const bool c_rgba = html_std.find("--tb-bg-color: rgba(16,24,32,0.705882)") != std::string::npos;
		const bool c_line = html_std.find("\"Vorgehen\"") != std::string::npos;
		const bool c_clean = html_std.find("{{") == std::string::npos;
		std::string c_detail = std::string(c_marker ? "marker " : "NO-marker ") +
				       (c_rainbow ? "rainbow " : "NO-rainbow ") + (c_rgba ? "rgba " : "NO-rgba ") +
				       (c_line ? "line " : "NO-line ") +
				       (c_clean ? "clean" : "TOKEN-REST: " + html_std.substr(html_std.find("{{"), 40));
		check(c_marker && c_rainbow && c_rgba && c_line && c_clean,
		      "9c. standard.html: Marker, rainbow-Klasse, rgba-Tokens + Zeilen substituiert, kein Token-Rest",
		      c_detail);

		// standard.html without rainbow: renders without the rainbow class.
		c.rainbow_corners = false;
		const std::string html_norain = textbox_html::render_template_html(c, "standard");
		// Check exactly the body attribute (the template comment contains the literal
		// class="rainbow" as documentation, which must not count as a false hit).
		check(html_norain.find("TEXTBOX_TEMPLATE: standard") != std::string::npos &&
			      html_norain.find("<body class=\"0\">") != std::string::npos &&
			      html_norain.find("<body class=\"rainbow\">") == std::string::npos,
		      "9d. standard.html ohne rainbow_corners: body ohne rainbow-Klasse");
		c.rainbow_corners = true;

		// Live push contract: builtin templates contain the update listener.
		const std::string builtin_dir = textbox_html::builtin_templates_dir();
		const std::string tpl_raw = read_file_utf8(std::filesystem::u8path(builtin_dir) / "standard.html");
		check(tpl_raw.find("textbox_card_update") != std::string::npos,
		      "9e. standard.html enthält textbox_card_update-Listener (reload-free push)", builtin_dir);

		// write_card(template_id="standard"): fresh template + INJECT marker (CSS rules
		// and row custom vars are baked into the written HTML).
		c.template_id = "standard";
		std::string out_path;
		const bool wrote = textbox_html::write_card(c, out_path);
		const std::string html_disp = wrote ? read_file_utf8(std::filesystem::u8path(out_path)) : "";
		check(wrote && html_disp.find("TEXTBOX_TEMPLATE: standard") != std::string::npos &&
			      html_disp.find("OBS_TEXTBOX_INJECT_START") != std::string::npos,
		      "9f. write_card(template_id=\"standard\"): Template-HTML mit CSS-Injektion (IMP-L6)");

		// Missing template -> classic fallback (INJECT marker), no crash. Classic base
		// explicitly via settings.textbox_path: CI runners have no dev repo path
		// (kRepoTextboxPath), without the override the base HTML is missing.
		c.template_id = "gibt-es-nicht";
		TextboxSettings st_classic;
		const std::filesystem::path classic_base =
			std::filesystem::temp_directory_path() / "textbox_tpl_classic9.html";
		write_file_bytes(
			classic_base,
			"<!DOCTYPE html><html><head><style>.textbox-container { padding: 15px 60px 20px 50px; }</style></head>"
			"<body><div class=\"textbox-container\"></div></body></html>");
		st_classic.textbox_path = classic_base.u8string();
		std::string out_fb;
		const bool wrote_fb = textbox_html::write_card(c, out_fb, st_classic);
		const std::string html_fb = wrote_fb ? read_file_utf8(std::filesystem::u8path(out_fb)) : "";
		check(wrote_fb && html_fb.find("OBS_TEXTBOX_INJECT_START") != std::string::npos,
		      "9g. write_card mit fehlender Vorlage: fällt auf classic zurück");

		// User folder overrides builtin (same id).
		write_file_bytes(std::filesystem::u8path(user_dir) / "standard.html",
				 "<!DOCTYPE html><html><body>{{zeile1}}</body></html>");
		const std::string html_override = textbox_html::render_template_html(c, "standard");
		check(html_override.find("<body>Vorgehen") != std::string::npos &&
			      html_override.find("OBS_TEXTBOX_INJECT_START") != std::string::npos,
		      "9h. user-Vorlage überschreibt builtin-Vorlage gleicher id (IMP-L6: + Injektion)", html_override);
		std::filesystem::remove(std::filesystem::u8path(user_dir) / "standard.html", ec);
	}

	// 12. Overlong lines in all builtin templates: wrap instead of clipping, optional
	// upper limit --tb-max-width, no more nowrap in the template CSS.
	{
		const std::string builtin_dir = textbox_html::builtin_templates_dir();
		for (const char *id : {"standard", "badge", "board", "display", "minimal"}) {
			const std::string raw =
				read_file_utf8(std::filesystem::u8path(builtin_dir) / (std::string(id) + ".html"));
			const std::size_t s0 = raw.find("<style>");
			const std::size_t s1 = raw.find("</style>");
			const std::string css = (s0 == std::string::npos || s1 == std::string::npos)
							? std::string()
							: raw.substr(s0, s1 - s0);
			std::string detail = id;
			const bool wrap = css.find("overflow-wrap: anywhere;") != std::string::npos;
			const bool maxw = css.find("var(--tb-max-width") != std::string::npos;
			const bool nowrap = css.find("white-space: nowrap") != std::string::npos;
			detail += std::string(wrap ? " wrap" : " NO-wrap") + (maxw ? " maxw" : " NO-maxw") +
				  (nowrap ? " NOWRAP" : "");
			check(!css.empty() && wrap && maxw && !nowrap,
			      (std::string("12a. ") + id + ".html: Umbruch + --tb-max-width, kein nowrap").c_str(),
			      detail);
		}
		// Fixed row positions: wrapped rows push the following ones down.
		for (const char *id : {"display", "minimal"}) {
			const std::string raw =
				read_file_utf8(std::filesystem::u8path(builtin_dir) / (std::string(id) + ".html"));
			check(raw.find("function pushWrapped(ids)") != std::string::npos &&
				      raw.find("pushWrapped(['l1', 'l2'") != std::string::npos,
			      (std::string("12b. ") + id + ".html: umgebrochene Zeile verdrängt die folgende").c_str());
		}

		// The CSS rule --tb-max-width also works in the template path (injected after the
		// template style).
		TextboxCard c;
		c.id = "box_maxw";
		c.zeile1 = "Glockengeläut, Countdown-Video läuft aus";
		c.style.push_back({"--tb-max-width", "420px", "px"});
		const std::string html = textbox_html::render_template_html(c, "badge");
		const std::size_t pos_rule = html.find("--tb-max-width: 420px;");
		check(pos_rule != std::string::npos && pos_rule > html.find("</style>"),
		      "12c. badge: CSS-Regel --tb-max-width wird nach dem Vorlagen-CSS injiziert", html.substr(0, 200));
	}

	// 8) context-dependent token escaping (CSS string vs. HTML)
	{
		const std::string tdir = textbox_html::templates_dir();
		const std::filesystem::path css_tpl = std::filesystem::u8path(tdir) / "escape_test.html";
		write_file_bytes(css_tpl, "<!DOCTYPE html><html><head><style>:root{ --zeile-1: \"{{zeile1}}\"; }"
					  "</style></head><body><p>{{zeile1}}</p></body></html>");

		TextboxCard c;
		c.id = "box_esc";
		c.zeile1 = "A\"; color: red; --evil: \"B<script>";

		const std::string html = textbox_html::render_template_html(c, "escape_test.html", false);
		check(html.find("A\"; color: red") == std::string::npos,
		      "8a. CSS-Kontext: rohes Quote bleibt in der CSS-String", html);
		check(html.find("--zeile-1: \"A\\\"; color: red; --evil: \\\"B\\3c script\\3e \";") !=
			      std::string::npos,
		      "8b. CSS-Kontext: Token ist CSS-escaped", html);
		check(html.find("<p>A&quot;; color: red; --evil: &quot;B&lt;script&gt;</p>") != std::string::npos,
		      "8c. HTML-Kontext: Token ist HTML-escaped", html);

		std::error_code ec;
		std::filesystem::remove(css_tpl, ec);
	}

	// 9) #RGB short form + negative numbers as num type (header without namespace).
	check(parse_hex_color("#f0a", 0) == 0xff00aa, "9a. parse_hex_color: #RGB-Kurzform expandiert");
	check(infer_style_type("-12") == "num", "9b. infer_style_type: negative Zahl -> num");
	check(infer_style_type("#ff00000") == "text", "9c. infer_style_type: 8-Zeichen-Hex -> text");

	// 10) The CSS value sanitizer rejects url()/expression().
	check(textbox_html::sanitize_css_value("url(javascript:alert(1))").empty(), "10a. url() wird verworfen");
	check(textbox_html::sanitize_css_value("expression( x)").empty(), "10b. expression() wird verworfen");
	check(textbox_html::sanitize_css_value("rgb(255 0 0)") == "rgb(255 0 0)",
	      "10c. normale Funktionswerte bleiben erhalten");

	// 11) relative template IDs cannot traverse.
	{
		const std::string tdir = textbox_html::templates_dir();
		// File above the template dir, would be hit without the guard.
		const std::filesystem::path outside = std::filesystem::u8path(tdir) / ".." / "evil_outside.html";
		write_file_bytes(outside, "<html><body>OUTSIDE {{zeile1}}</body></html>");
		TextboxCard c;
		c.id = "box_trav";
		c.zeile1 = "TOUCHED";
		const std::string html = textbox_html::render_template_html(c, "../evil_outside.html", false);
		check(html.find("OUTSIDE") == std::string::npos, "11a. ../-Template-ID trifft die Datei oberhalb nicht",
		      html);
		std::error_code ec;
		std::filesystem::remove(outside, ec);
	}

	if (g_failures > 0) {
		std::cerr << g_failures << " check(s) failed.\n";
		return 1;
	}
	std::cout << "All test-textbox-templates checks passed.\n";
	return 0;
}
