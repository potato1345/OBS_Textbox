/*
 * textbox-html.hpp — HTML and CSS generation for OBS browser sources (v3).
 *
 * Purpose:
 *   - Creates self-contained HTML files for each card in <config>/cards/<card_id>.html.
 *   - Resolves animation files (GIF/WEBM/MP4) safely for CEF (Base64 data URI or local file:// URLs).
 *   - Computes CSS injections and pushes settings via obs_source_update.
 *
 * Note: also used in standalone tests.
 */

#pragma once

#include "textbox-state.hpp"
#include <obs.h>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace textbox_html {

// <obs-data>/plugins/textbox/cards/ – created on the first call (create_directories), base
// as in the dock: obs_module_config_path("textbox-state.json") without the file name.
// Returns: UTF-8 path of the directory (without trailing separator).
std::string cards_dir();

// Cleans a card ID to the UI rename pattern [A-Za-z0-9_-] (max 32); other characters are
// replaced by '_'. Protects write_card/file names against path traversal from loaded or
// imported JSON.
std::string sanitize_card_id(const std::string &id);

// Live update listener script (javascript_event → CustomEvent): two separate loops —
// first positional (--zeile-N), then label-bound (d.vn); the label binding wins after a
// drag reorder. Public declaration for the regression test repo_listener_two_pass
// (test-textbox-html.cpp).
std::string build_repo_listener_script();

// Directory of the user templates: <plugin_config>/textbox-studio/templates/, base like
// cards_dir() (obs_module_config_path("textbox-state.json").parent_path()), in test mode
// (TEXTBOX_TEST_NO_OBS) temp_directory_path()/textbox_templates_test. create_directories like
// cards_dir(); UTF-8 path without trailing separator; "" on error.
std::string templates_dir();

// Substitutes {{token}} in a template string (bytes, UTF-8-safe; no UTF-8 parsing). Card values are
// formatted as in build_inject_css/push_update:
//   {{zeile1}} {{zeile2}} {{zeile3}}   -> raw text of the row (clear=false) or "" (clear=true)
//   {{text_color}}   -> rgba(...) from text_color+text_opacity (empty -> #000000 fallback)
//   {{box_color}}    -> rgba(...) from box_color+box_opacity   (empty -> #ffffff fallback)
//   {{corner_a}} {{corner_b}} -> rgba(...) from corner_color_a/b + corner_opacity_a/b (empty -> #fce647)
//   {{text_opacity}} {{box_opacity}} -> "1" if >0 (transparent 0), otherwise the string of the 0..255 value —
//     KEEP EXACTLY the formatting build_inject_css uses for --box-opacity today:
//     --box-opacity is 1 if the card has text, otherwise 0. text_opacity/box_opacity tokens:
//     number 0..255 (clamped) as a string.
//   {{rainbow}}    -> "1"/"0"
//   {{anim_src}}   -> normalize_anim_src(card.anim_file, settings, copy_dir)
//   {{show_anim}}  -> "1"/"0"
//   {{anim_scale}} {{anim_x}} {{anim_y}} -> numbers as strings
//   {{card_id}}    -> card.id
//   {{clear}}      -> "1" if clear=true, otherwise "0"
// Unknown tokens ({{foo}}) stay unreplaced in the output (no-op). A token that does not appear in the
// template at all is irrelevant. Hex validation: color fields go through parse_hex_color with the same
// fallbacks as today (invalid/empty -> default color), the output is always a valid rgba(...).
std::string substitute_tokens(const TextboxCard &card, const std::string &template_html, bool clear = false,
			      const TextboxSettings &settings = TextboxSettings(), const std::string &copy_dir = "");

// Directory of the installed example templates (plugin data directory, base
// obs_module_file("templates/standard.html")). In test mode: repo plugin/templates via
// TEXTBOX_REPO_ROOT; otherwise "".
std::string builtin_templates_dir();

// Reads <template_id>.html from the search path — first templates_dir() (user-editable,
// overrides builtin), then builtin_templates_dir() — and substitutes. Returns "" if: id
// is empty, the file is missing/empty/unreadable. No log here (the caller logs).
std::string render_template_html(const TextboxCard &card, const std::string &template_id, bool clear = false,
				 const TextboxSettings &settings = TextboxSettings(), const std::string &copy_dir = "");

// Template IDs of both search directories (user dir + builtin), deduplicated, sorted.
// "classic" is not included here (empty template_id = classic path).
std::vector<std::string> list_template_ids();

// Resolves the path of the classic template (index.html): settings.textbox_path →
// obs_module_file("index.html") → repo fallback. For "copy template from classic".
std::string resolve_textbox_path(const TextboxSettings &settings = TextboxSettings());

// Browser source reload via proc_handler "reload" (template change -> reload). false for
// nullptr / without a reload procedure / in test mode.
bool reload_browser_source(obs_source_t *source);

// Removes all existing "/* tb_reload N */" comments from css and appends exactly one new
// one with the nonce (CSS does not grow on repeated reloads).
std::string css_with_reload_nonce(const std::string &css, int nonce);

// Creates the self-contained HTML of the card (template below) and writes it to
// cards_dir() + "/" + card.id + ".html" (UTF-8, via std::filesystem::u8path). true on
// success. path_out = full path of the file (UTF-8).
bool write_card(const TextboxCard &card, std::string &path_out, const TextboxSettings &settings = TextboxSettings());

// Deletes orphan HTML in cards_dir(): cards/<id>.html whose ID is not in live_ids (e.g.
// leftovers of deleted cards). Returns the number of deleted files; errors are ignored.
std::size_t prune_orphan_card_html(const std::vector<std::string> &live_ids);

// Pure string template (for testability), without file access.
std::string card_html(const TextboxCard &card);

// True if file is a card HTML of the plugin: <dir>/<name>.html or
// .../textbox-studio/cards/<name>.html (moved config folder). Case-insensitive
// comparison, Windows paths are case-insensitive.
bool is_card_html_path(const std::string &file, const std::string &dir);

// Top-left corner that centers a w x h item in the canvas; never negative.
std::pair<float, float> centered_pos(std::uint32_t canvas_w, std::uint32_t canvas_h, std::uint32_t w, std::uint32_t h);

// Number token for CSS/HTML: whole values without decimals ("6"), otherwise up to 3
// decimal places without trailing zeros ("2.5"); never with a trailing ".".
std::string format_num(double v);

// Formats "#RRGGBB" + opacity (0..255) as "rgba(r,g,b,a)".
std::string hex_to_rgba(const std::string &hex, int opacity_0_255);

// Normalizes a freely entered CSS var name: keeps [A-Za-z0-9-], prefixes '--'; "" if empty.
std::string sanitize_css_var_name(const std::string &raw);

// Sanitizes a CSS value: removes structure/injection characters ; { } < CR LF.
std::string sanitize_css_value(const std::string &raw);

// Converts the raw anim_file value into a src value CEF can load:
// - "" → ""
// - starts with "http://" / "https://" / "file://" → unchanged
// - local file (absolute path, or relative name in the shipped animations folder):
//   * images (gif/png/jpg/jpeg/webp/bmp, ≤16 MB) → base64 DATA URI
//     ("data:<mime>;base64,...") — CEF 127 does NOT load file:// pages with
//     sub-resources from other directory trees ("Not allowed to load
//     local resource"); data URIs are always loadable.
//     File not readable → fallback file URL (best effort).
//   * videos (webm/mp4/mov) → if copy_dir is set and the file is not already
//     in it: copy to copy_dir/<sanitized name> (same directory as the
//     card HTML) + file URL to the copy; otherwise file URL to the original path.
//   * other extensions → file URL.
// - file/name not resolvable → unchanged (relative to the card HTML, best effort).
// File URLs: forward slashes, '%' encoding for everything except unreserved/':'/'/' (e.g.
// spaces → %20, umlauts → %C3%BC).
std::string normalize_anim_src(const std::string &raw, const TextboxSettings &settings = TextboxSettings(),
			       const std::string &copy_dir = "");

// The animations folder shipped with the plugin (plugin data/animations). Empty if no
// such folder exists.
std::string shipped_animations_dir();

// Creates the CSS injection block (:root with --zeile-1/2/3, --box-bg,
// --triangle-color-a/b, --text-color, --box-opacity etc.) from the card's state fields.
// copy_dir is passed on to normalize_anim_src (video copies; see above).
std::string build_inject_css(const TextboxCard &card, const TextboxSettings &settings = TextboxSettings(),
			     const std::string &copy_dir = "");

// Renders the complete HTML file of the card (pure string, testable):
// 1. repo_html empty → card_html(card) (fallback template incl. rainbow pseudo-elements).
// 2. otherwise (content of plugin/data/index.html):
//    a) before the LAST "</head>": <style>\n + build_inject_css(card, settings) + "\n</style>\n
//       (rainbow is controlled via --tb-rainbow / --triangle-background;
//       the pseudo-element magic lives in the HTML).
//    b) before the LAST "</body>": listener script for textbox_card_update.
// 3. If a marker (</head> or </body>) is missing in repo_html → fallback card_html(card).
std::string render_card_html(const TextboxCard &card, const std::string &repo_html,
			     const TextboxSettings &settings = TextboxSettings(), const std::string &copy_dir = "");

// Sends the card event to an EXISTING browser source (without reload): proc handler "javascript_event" with
// eventName="textbox_card_update", jsonString = JSON {zeile1,zeile2,zeile3,box_bg,text_color,box_opacity,
// triangle_color_a,triangle_color_b,rainbow,anim_file,show_anim,anim_scale,anim_x,anim_y} (clear=true → all
// rows "" and box_opacity = 0). JSON via Qt (QJsonObject/QJsonDocument::toJson(Compact)). src==nullptr → no-op.
// copy_dir: see normalize_anim_src.
void push_update(obs_source_t *src, const TextboxCard &card, bool clear,
		 const TextboxSettings &settings = TextboxSettings(), const std::string &copy_dir = "");

} // namespace textbox_html
