/*
 * textbox-html.cpp — implementation of the HTML/CSS generation for OBS browser sources (v3).
 *
 * Purpose:
 *   - Assembles the complete DOM and CSS for each Textbox card.
 *   - Creates CEF-compatible animation elements (<img> for GIFs/images via data URI, <video> for clips).
 *   - Manages CSS variables (--zeile-1..3, --anim-file, --box-bg, etc.) for live injection.
 *   - Updates browser sources via obs_source_update.
 *
 * Note: also compiled into standalone tests with TEXTBOX_TEST_NO_OBS.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-html.hpp"
#include "textbox-textfmt.hpp"

#include <obs-module.h>
#include <obs.hpp>
#ifndef TEXTBOX_TEST_NO_OBS
#include <plugin-support.h>
#endif
#include <util/bmem.h>

#include <QByteArray>
#include <QJsonArray>
#include <QThread>
#ifndef TEXTBOX_TEST_NO_OBS
#include <QApplication>
#endif
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>

namespace textbox_html {

namespace {

#ifdef TEXTBOX_DEV_REPO_PATH
constexpr const char *kRepoTextboxPath = TEXTBOX_DEV_REPO_PATH;
#else
constexpr const char *kRepoTextboxPath = "";
#endif

// The rainbow magic lives in the HTML (plugin/data/index.html + templates + fallback
// template) and is controlled via --tb-rainbow / --triangle-background; the plugin only
// injects variables.

} // namespace

std::string build_repo_listener_script()
{
	std::string s = "<script>\n"
			"// Textbox plugin: live updates without reload (javascript_event → CustomEvent)\n"
			"(function () {\n"
			"    function setVar(name, value) {\n"
			"        document.documentElement.style.setProperty(name, value);\n"
			"    }\n"
			"    window.addEventListener(\"textbox_card_update\", function (ev) {\n"
			"        var d = ev.detail;\n"
			"        if (!d) return;\n"
			"        if (d.zeilen != null) {\n"
			"            var n = 0;\n"
			"            for (var i = 0; i < d.zeilen.length && i < 8; i++) {\n"
			"                setVar(\"--zeile-\" + (i + 1), JSON.stringify(d.zeilen[i]));\n"
			"                n = i + 1;\n"
			"            }\n"
			"            if (d.vn) {\n"
			"                for (var i = 0; i < d.vn.length && i < 8; i++) {\n"
			"                    if (d.vn[i]) setVar(d.vn[i], JSON.stringify(d.zeilen[i]));\n"
			"                }\n"
			"            }\n"
			"            setVar(\"--zeile-count\", String(n));\n"
			"        } else {\n"
			"            if (d.zeile1 != null) setVar(\"--zeile-1\", JSON.stringify(d.zeile1));\n"
			"            if (d.zeile2 != null) setVar(\"--zeile-2\", JSON.stringify(d.zeile2));\n"
			"            if (d.zeile3 != null) setVar(\"--zeile-3\", JSON.stringify(d.zeile3));\n"
			"        }\n"
			"        if (d.style != null) {\n"
			"            for (var j = 0; j < d.style.length; j++) {\n"
			"                var r = d.style[j];\n"
			"                if (r && r.name && r.value != null) setVar(r.name, String(r.value));\n"
			"            }\n"
			"        }\n"
			"        if (d.box_bg != null) setVar(\"--box-bg\", d.box_bg);\n"
			"        if (d.text_color != null) setVar(\"--text-color\", d.text_color);\n"
			"        if (d.box_opacity != null) setVar(\"--box-opacity\", String(d.box_opacity));\n"
			"        if (d.triangle_color_a != null) setVar(\"--triangle-color-a\", d.triangle_color_a);\n"
			"        if (d.triangle_color_b != null) setVar(\"--triangle-color-b\", d.triangle_color_b);\n"
			"        if (d.rainbow != null) {\n"
			"            setVar(\"--tb-rainbow\", String(d.rainbow));\n"
			"            setVar(\"--triangle-background\", Number(d.rainbow) ? \"none\" : \"\");\n"
			"        }\n"
			"        if (d.anim_file != null) setVar(\"--anim-file\", JSON.stringify(d.anim_file));\n"
			"        if (d.show_anim != null) setVar(\"--show-anim\", String(d.show_anim));\n"
			"        if (d.anim_scale != null) setVar(\"--anim-scale\", String(d.anim_scale));\n"
			"        if (d.anim_x != null) setVar(\"--anim-x\", String(d.anim_x) + \"px\");\n"
			"        if (d.anim_y != null) setVar(\"--anim-y\", String(d.anim_y) + \"px\");\n"
			"        if (d.box_x != null) setVar(\"--box-x\", String(d.box_x) + \"px\");\n"
			"        if (d.box_y != null) setVar(\"--box-y\", String(d.box_y) + \"px\");\n"
			"        if (d.box_scale != null) setVar(\"--box-scale\", String(d.box_scale));\n"
			"        // The page's 150 ms updateLines() poll applies the variables\n"
			"        // (show/hide rows, anim wrapper).\n"
			"    });\n"
			"})();\n"
			"</script>\n";
	return s;
}

namespace {

// Escapes HTML special characters (& < > " ').
std::string escape_html(const std::string &input)
{
	std::string out;
	out.reserve(input.size());
	for (char c : input) {
		switch (c) {
		case '&':
			out += "&amp;";
			break;
		case '<':
			out += "&lt;";
			break;
		case '>':
			out += "&gt;";
			break;
		case '"':
			out += "&quot;";
			break;
		case '\'':
			out += "&#39;";
			break;
		default:
			out += c;
			break;
		}
	}
	return out;
}

// Escapes a string for CSS variables in a <style> block: escape backslash, double quotes and < >
// & (control characters are ignored).
/**
 * Row labels are CSS variable names: a label with a "--" prefix (sanitized to
 * [A-Za-z0-9_-]) is used as the variable name; otherwise fallback "--zeile-N".
 */
std::string row_var_name(const std::string &label, std::size_t index)
{
	if (label.size() > 2 && label[0] == '-' && label[1] == '-') {
		std::string out;
		for (char c : label) {
			if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
			    c == '_')
				out += c;
		}
		if (out.size() > 2)
			return out;
	}
	return "--zeile-" + std::to_string(index + 1);
}

std::string escape_css_string(const std::string &input)
{
	std::string out;
	out.reserve(input.size());
	for (unsigned char uc : input) {
		if (uc < 0x20u || uc == 0x7Fu)
			continue;
		const char c = static_cast<char>(uc);
		switch (c) {
		case '\\':
			out += "\\\\";
			break;
		case '"':
			out += "\\\"";
			break;
		case '<':
			out += "\\3c ";
			break;
		case '>':
			out += "\\3e ";
			break;
		case '&':
			out += "\\26 ";
			break;
		// Escape backticks/term guards — otherwise CSS strings could contain
		// template-literal-like content.
		case '`':
			out += "\\60 ";
			break;
		case '$':
			out += "\\24 ";
			break;
		default:
			out += c;
			break;
		}
	}
	return out;
}

// Formats "#RRGGBB" + opacity (0..255) as "rgba(r,g,b,a)".
std::string format_rgba(const std::string &hex, uint32_t fallback_rgb, int opacity)
{
	const uint32_t rgb = parse_hex_color(hex, fallback_rgb);
	const int r = static_cast<int>((rgb >> 16) & 0xFFu);
	const int g = static_cast<int>((rgb >> 8) & 0xFFu);
	const int b = static_cast<int>(rgb & 0xFFu);
	const int alpha_clamped = std::clamp(opacity, 0, 255);

	std::ostringstream oss;
	oss.imbue(std::locale::classic());
	oss << "rgba(" << r << "," << g << "," << b << ",";
	if (alpha_clamped == 0) {
		oss << "0";
	} else if (alpha_clamped == 255) {
		oss << "1";
	} else {
		oss << (static_cast<double>(alpha_clamped) / 255.0);
	}
	oss << ")";
	return oss.str();
}

} // namespace

// Number token for CSS/HTML: whole values without decimals ("6" instead of "6.000000"),
// fractions with up to 3 decimal places and without trailing zeros ("2.5"). Needed
// because anim_scale/box_scale are double: std::to_string returns "6.000000" and so
// breaks the exact token substitution.
std::string format_num(double v)
{
	// inf/nan (only from a broken state) would not be a valid CSS token.
	if (!std::isfinite(v))
		return "0";
	if (v == std::floor(v) && std::abs(v) < 1e15)
		return std::to_string(static_cast<long long>(v));
	std::ostringstream oss;
	oss.imbue(std::locale::classic());
	oss << std::fixed << std::setprecision(3) << v;
	std::string s = oss.str();
	while (s.find('.') != std::string::npos && s.back() == '0')
		s.pop_back();
	// Whole values >= 1e15 and values that round to 0 decimal places would otherwise end
	// in "." ("1000000000000000.", "0.") — not a valid number token.
	if (!s.empty() && s.back() == '.')
		s.pop_back();
	if (s == "-0")
		s = "0";
	return s;
}

namespace {

// CSS var name from freely entered text: keeps [A-Za-z0-9-], prefixes '--'. "" if empty.

// Reads a file in binary mode and returns the content as a UTF-8 string. Empty string for
// a missing/empty/unreadable file.
std::string read_utf8_file(const char *utf8_path)
{
	std::error_code ec;
	const std::filesystem::path p = std::filesystem::u8path(utf8_path);
	if (!std::filesystem::exists(p, ec) || ec)
		return "";

	std::ifstream file(p, std::ios::binary);
	if (!file.is_open())
		return "";

	std::ostringstream ss;
	ss << file.rdbuf();
	if (!file.good() && !file.eof())
		return "";
	return ss.str();
}

bool starts_with_icase(const std::string &s, const char *prefix)
{
	std::size_t i = 0;
	for (; prefix[i] != '\0'; ++i) {
		if (i >= s.size())
			return false;
		if (std::tolower(static_cast<unsigned char>(s[i])) !=
		    std::tolower(static_cast<unsigned char>(prefix[i])))
			return false;
	}
	return true;
}

bool is_abs_win_path(const std::string &s)
{
	if (s.empty())
		return false;
	if (std::filesystem::path(std::filesystem::u8path(s)).is_absolute())
		return true;
	// Also treat UNC paths ("\\...") and POSIX absolute paths ("/...") as absolute on all platforms.
	if (s[0] == '/')
		return true;
	if (s.size() >= 2 && s[0] == '\\' && s[1] == '\\')
		return true;
	// Windows drive path ("C:\..." / "C:/...") — on non-Windows platforms
	// path::is_absolute() is false here, recognize it as absolute anyway (portable
	// tests).
	if (s.size() >= 3 && ((s[0] >= 'A' && s[0] <= 'Z') || (s[0] >= 'a' && s[0] <= 'z')) && s[1] == ':' &&
	    (s[2] == '\\' || s[2] == '/'))
		return true;
	return false;
}

// Resolves the path to index.html (standard template "classic"): 1. settings.textbox_path
// (settings override, if set and the file exists) 2. obs_module_file("index.html") (OBS plugin
// data directory, if present) 3. kRepoTextboxPath (dev fallback on this PC). Anonymous impl;
// exported wrapper at the end of the namespace (for the dock's "copy template from index.html").
std::string resolve_textbox_path_impl(const TextboxSettings &settings)
{
	std::error_code ec;
	if (!settings.textbox_path.empty()) {
		const std::filesystem::path p = std::filesystem::u8path(settings.textbox_path);
		if (std::filesystem::exists(p, ec) && !ec)
			return settings.textbox_path;
	}
#ifndef TEXTBOX_TEST_NO_OBS
	char *mod_file = obs_module_file("index.html");
	if (mod_file) {
		const std::string mod_path(mod_file);
		bfree(mod_file);
		if (!mod_path.empty()) {
			ec.clear();
			const std::filesystem::path p = std::filesystem::u8path(mod_path);
			if (std::filesystem::exists(p, ec) && !ec)
				return mod_path;
		}
	}
#endif
	if (kRepoTextboxPath[0] != '\0')
		return kRepoTextboxPath;
	return "";
}

std::string g_last_push_update_json;

std::string path_to_file_url(const std::string &path_utf8)
{
	std::string out = "file:///";
	out.reserve(out.size() + path_utf8.size() + 8);
	std::size_t start = 0;
	while (start < path_utf8.size() && (path_utf8[start] == '/' || path_utf8[start] == '\\'))
		++start;
	static const char hexd[] = "0123456789ABCDEF";
	for (std::size_t i = start; i < path_utf8.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(path_utf8[i]);
		if (c == '\\') {
			out += '/';
		} else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
			   c == '_' || c == '.' || c == '~' || c == ':' || c == '/') {
			// Unreserved characters (plus ':' for drive letters and '/' as separator) stay
			// raw. Deliberately ASCII-exact instead of std::isalnum: on macOS isalnum() is
			// true for high bytes in a UTF-8 locale and would leave umlauts raw.
			out += static_cast<char>(c);
		} else {
			// M5-1: everything else (spaces, umlauts/non-ASCII bytes, …) percent-encoded,
			// otherwise CEF refuses to load the file.
			out += '%';
			out += hexd[(c >> 4) & 0xF];
			out += hexd[c & 0xF];
		}
	}
	return out;
}

// Base64 URI for CEF-compatible data URIs (images ≤16 MB).
std::string base64_encode(const std::string &data)
{
	static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve((data.size() + 2) / 3 * 4);
	for (std::size_t i = 0; i < data.size(); i += 3) {
		const unsigned b0 = static_cast<unsigned char>(data[i]);
		const unsigned b1 = (i + 1 < data.size()) ? static_cast<unsigned char>(data[i + 1]) : 0;
		const unsigned b2 = (i + 2 < data.size()) ? static_cast<unsigned char>(data[i + 2]) : 0;
		const unsigned n = (b0 << 16) | (b1 << 8) | b2;
		out += tbl[(n >> 18) & 0x3F];
		out += tbl[(n >> 12) & 0x3F];
		out += (i + 1 < data.size()) ? tbl[(n >> 6) & 0x3F] : '=';
		out += (i + 2 < data.size()) ? tbl[n & 0x3F] : '=';
	}
	return out;
}

// Reads a file (max. max_bytes) as raw bytes; ok=false on error.
bool read_file_bytes(const std::string &path, std::size_t max_bytes, std::string &out)
{
	std::ifstream f(std::filesystem::u8path(path), std::ios::binary | std::ios::ate);
	if (!f.is_open())
		return false;
	const std::size_t size = static_cast<std::size_t>(f.tellg());
	if (size > max_bytes)
		return false;
	f.seekg(0, std::ios::beg);
	out.resize(size);
	if (size > 0 && !f.read(&out[0], static_cast<std::streamsize>(size)))
		return false;
	return true;
}

// Extract the lower-case file extension (without the dot) from a path; "" if none.
std::string ext_lowercase(const std::string &p)
{
	const std::size_t dot = p.find_last_of('.');
	const std::size_t slash = p.find_last_of("/\\");
	if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
		return "";
	std::string e = p.substr(dot + 1);
	for (char &c : e)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return e;
}

// true if the extension is an image format (gif/png/jpg/jpeg/webp/bmp).
bool is_image_ext(const std::string &e)
{
	return e == "gif" || e == "png" || e == "jpg" || e == "jpeg" || e == "webp" || e == "bmp";
}

// true if the extension is a video format (webm/mp4/mov).
bool is_video_ext(const std::string &e)
{
	return e == "webm" || e == "mp4" || e == "mov";
}

// MIME type for an image extension (image/gif, image/png, …); otherwise
// application/octet-stream.
std::string mime_for_ext(const std::string &e)
{
	if (e == "gif")
		return "image/gif";
	if (e == "png")
		return "image/png";
	if (e == "jpg" || e == "jpeg")
		return "image/jpeg";
	if (e == "webp")
		return "image/webp";
	if (e == "bmp")
		return "image/bmp";
	return "application/octet-stream";
}

// Only [A-Za-z0-9._-], otherwise '_' — for video copies next to the card HTML (ASCII, so
// the file:// URL never contains non-ASCII).
std::string sanitize_basename(const std::string &name)
{
	std::string out;
	out.reserve(name.size());
	for (const char c : name)
		out += (std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '.' || c == '_' || c == '-') ? c : '_';
	while (!out.empty() && out.back() == '_')
		out.pop_back();
	return out.empty() ? "anim" : out;
}

// true if `p` (absolute) lies strictly inside the directory `dir`.
bool path_inside_dir(const std::string &p, const std::string &dir)
{
	std::error_code ec1, ec2;
	const std::filesystem::path a = std::filesystem::weakly_canonical(std::filesystem::u8path(p), ec1);
	const std::filesystem::path b = std::filesystem::weakly_canonical(std::filesystem::u8path(dir), ec2);
	if (ec1 || ec2)
		return false;
	auto it = a.begin();
	auto ite = a.end();
	for (const auto &seg : b) {
		if (it == ite || !(*it == seg))
			return false;
		++it;
	}
	return it != ite;
}

} // namespace

// Exported wrapper (header declaration): classic template path for the dock & internal callers.
std::string resolve_textbox_path(const TextboxSettings &settings)
{
	return resolve_textbox_path_impl(settings);
}

std::string hex_to_rgba(const std::string &hex, int opacity_0_255)
{
	return format_rgba(hex, 0x000000u, opacity_0_255);
}

std::string normalize_anim_src(const std::string &raw, const TextboxSettings &settings, const std::string &copy_dir)
{
	if (raw.empty())
		return "";

	if (starts_with_icase(raw, "http://") || starts_with_icase(raw, "https://") ||
	    starts_with_icase(raw, "file://")) {
		return raw;
	}

	// Resolve a local path: absolute, or relative to the shipped example animations. Each
	// card sets its own files via its --anim-file rule (the file picker returns absolute
	// paths); there is no global animations folder any more.
	(void)settings;
	std::string resolved;
	if (is_abs_win_path(raw)) {
		resolved = std::filesystem::u8path(raw).generic_u8string();
	} else {
		const std::string shipped = shipped_animations_dir();
		if (shipped.empty())
			return "";
		std::error_code sec;
		const std::filesystem::path shipped_dir = std::filesystem::u8path(shipped);
		const std::filesystem::path shipped_cand = shipped_dir / std::filesystem::u8path(raw);
		// Path guard: relative paths must stay inside the plugin's animations folder.
		if (!path_inside_dir(shipped_cand.u8string(), shipped_dir.u8string()))
			return "";
		if (std::filesystem::exists(shipped_cand, sec) && !sec) {
			const std::filesystem::path abs_cand = std::filesystem::absolute(shipped_cand, sec);
			resolved = (!sec && !abs_cand.empty()) ? abs_cand.generic_u8string()
							       : shipped_cand.generic_u8string();
		}
	}
	if (resolved.empty())
		return "";

	const std::string ext = ext_lowercase(resolved);

	// M5.1 (CEF file access): the card HTML loads via file://; CEF 127 refuses to load
	// sub-resources from OTHER directory trees ("Not allowed to load local resource"). So
	// images are inlined as a base64 data URI (always loadable, no copy, stays fresh on
	// every push_update),
	if (is_image_ext(ext)) {
		static std::mutex s_cache_mtx;
		static std::map<std::string,
				std::pair<std::pair<std::filesystem::file_time_type, std::size_t>, std::string>>
			s_anim_cache;

		std::error_code ec;
		const std::filesystem::path img_path = std::filesystem::u8path(resolved);
		std::pair<std::filesystem::file_time_type, std::size_t> key_meta{};
		bool cacheable = false;
		{
			// Stat and cache lookup under the same mutex (no TOCTOU between
			// last_write_time and the lookup).
			std::lock_guard<std::mutex> lk(s_cache_mtx);
			const auto mtime = std::filesystem::last_write_time(img_path, ec);
			if (!ec) {
				const auto fsize = std::filesystem::file_size(img_path, ec);
				if (!ec && fsize <= 16 * 1024 * 1024) {
					key_meta = std::make_pair(mtime, static_cast<std::size_t>(fsize));
					cacheable = true;
					const auto it = s_anim_cache.find(resolved);
					if (it != s_anim_cache.end() && it->second.first == key_meta) {
						return it->second.second;
					}
				}
			} else {
				s_anim_cache.erase(resolved);
				return "";
			}
		}
		if (cacheable) {
			std::string bytes;
			if (read_file_bytes(resolved, 16 * 1024 * 1024, bytes)) {
				std::string uri = "data:" + mime_for_ext(ext) + ";base64," + base64_encode(bytes);
				std::lock_guard<std::mutex> lk(s_cache_mtx);
				s_anim_cache[resolved] = std::make_pair(key_meta, uri);
				return uri;
			}
		}
		// Read error → "" (CEF cannot load a file URL → the caller skips the rule).
		return "";
	}

	// Videos (webm/mp4/mov) are too large for data URIs → copy NEXT TO the card HTML
	// (same directory = allowed even under the strictest CEF policy) + file URL.
	if (is_video_ext(ext)) {
		if (!std::filesystem::exists(std::filesystem::u8path(resolved)))
			return "";
		if (!copy_dir.empty() && !path_inside_dir(resolved, copy_dir)) {
			std::error_code ec;
			std::filesystem::create_directories(std::filesystem::u8path(copy_dir), ec);
			const std::filesystem::path src = std::filesystem::u8path(resolved);
			const std::filesystem::path dest =
				std::filesystem::u8path(copy_dir) /
				std::filesystem::u8path(sanitize_basename(src.filename().u8string()));
			// Copy only on change — otherwise copy_file would run on EVERY push_update
			// (per typed character).
			const std::filesystem::file_time_type src_mtime = std::filesystem::last_write_time(src, ec);
			if (!ec) {
				std::error_code ec2;
				const std::filesystem::file_time_type dest_mtime =
					std::filesystem::last_write_time(dest, ec2);
				const auto src_size = std::filesystem::file_size(src, ec2);
				const auto dest_size = std::filesystem::file_size(dest, ec2);
				if (!ec2 && dest_mtime >= src_mtime && src_size == dest_size) {
					return path_to_file_url(dest.generic_u8string());
				}
			}
			std::filesystem::copy_file(src, dest, std::filesystem::copy_options::overwrite_existing, ec);
			if (!ec)
				return path_to_file_url(dest.generic_u8string());
		}
		return path_to_file_url(resolved);
	}

	return path_to_file_url(resolved);
}

std::string build_inject_css(const TextboxCard &card, const TextboxSettings &settings, const std::string &copy_dir)
{
	const std::string box_bg =
		format_rgba(card.box_color.empty() ? "#ffffff" : card.box_color, 0xFFFFFFu, card.box_opacity);
	const std::string text_col =
		format_rgba(card.text_color.empty() ? "#000000" : card.text_color, 0x000000u, card.text_opacity);
	const std::string tri_col_a = format_rgba(card.corner_color_a.empty() ? "#fce647" : card.corner_color_a,
						  0xFCE647u, card.corner_opacity_a);
	const std::string tri_col_b = format_rgba(card.corner_color_b.empty() ? "#fce647" : card.corner_color_b,
						  0xFCE647u, card.corner_opacity_b);
	const int box_opacity = card_rows_have_text(card) ? 1 : 0;
	const std::string norm_anim = normalize_anim_src(card.anim_file, settings, copy_dir);
	const int show_anim = card.show_anim ? 1 : 0;

	std::ostringstream oss;
	oss.imbue(std::locale::classic());
	oss << "/* OBS_TEXTBOX_INJECT_START */\n"
	    << ":root {\n";
	const auto rows = effective_rows(card);
	for (std::size_t i = 0; i < rows.size(); ++i)
		oss << "  " << row_var_name(rows[i].label, i) << ": \"" << escape_css_string(rows[i].value) << "\";\n";
	oss << "  --zeile-count: " << rows.size() << ";\n";
	oss << "  --anim-file: \"" << escape_css_string(norm_anim) << "\";\n"
	    << "  --show-anim: " << show_anim
	    << ";\n"
	    // format_num as in the template/push path: ostream would write "1e+15" or
	    // "0.333333" — the former is not a valid CSS number token.
	    << "  --anim-scale: " << format_num(card.anim_scale) << ";\n"
	    << "  --anim-x: " << format_num(card.anim_x) << "px;\n"
	    << "  --anim-y: " << format_num(card.anim_y) << "px;\n"
	    << "  --box-x: " << format_num(card.box_x) << "px;\n"
	    << "  --box-y: " << format_num(card.box_y) << "px;\n"
	    << "  --box-scale: " << format_num(card.box_scale) << ";\n"
	    << "  --box-bg: " << box_bg << ";\n"
	    << "  --triangle-color-a: " << tri_col_a << ";\n"
	    << "  --triangle-color-b: " << tri_col_b << ";\n"
	    << "  --text-color: " << text_col << ";\n"
	    << "  --box-opacity: " << box_opacity << ";\n";
	// Rainbow as a CSS variable — the magic (pseudo-elements, animation) lives in the
	// HTML; the plugin only provides --tb-rainbow and turns off the static triangle
	// background in rainbow mode.
	oss << "  --tb-rainbow: " << (card.rainbow_corners ? 1 : 0) << ";\n";
	if (card.rainbow_corners)
		oss << "  --triangle-background: none;\n";
	// General CSS rules (--name: value); invalid names/values are dropped. Emission
	// order: user rules AFTER the fixed --anim-* lines, so user values for
	// --anim-show/--show-anim/--anim-file etc. take precedence.
	for (const auto &rule : card.style) {
		// Alias: older seed rows are called --anim-show; the templates read --show-anim.
		// Normalizing here keeps old state files compatible.
		const std::string alias_name = rule.name == "--anim-show" ? "--show-anim" : rule.name;
		const std::string var_name = sanitize_css_var_name(alias_name);
		if (var_name.empty())
			continue;
		// Resolve file types (anim_file) via normalize_anim_src: Qt WebEngine cannot load
		// absolute Windows paths from file:// HTML. normalize_anim_src returns a data URI
		// (images) or a relative file URL (video) — both loadable. If the file does not
		// exist (return value ""), the rule is skipped entirely. Data URIs contain ';' —
		// sanitize_css_value would remove the ';' in the MIME type
		// ("data:image/gif;base64,..."), so file values are quoted and written with
		// escape_css_string instead of sanitize_css_value.
		if (rule.type == "file" || rule.name == "--anim-file" || alias_name == "--anim-file") {
			const std::string norm = normalize_anim_src(rule.value, settings, copy_dir);
			if (norm.empty())
				continue;
			oss << "  " << var_name << ": \"" << escape_css_string(norm) << "\";\n";
			continue;
		}
		const std::string var_value = sanitize_css_value(rule.value);
		if (var_value.empty())
			continue;
		oss << "  " << var_name << ": " << var_value << ";\n";
	}
	oss << "}\n"
	    << "html, body { background-color: rgba(0, 0, 0, 0) !important; }\n"
	    << "/* OBS_TEXTBOX_INJECT_END */";
	return oss.str();
}

std::string render_card_html(const TextboxCard &card, const std::string &repo_html, const TextboxSettings &settings,
			     const std::string &copy_dir)
{
	if (repo_html.empty())
		return card_html(card);

	const std::size_t head_pos = repo_html.rfind("</head>");
	const std::size_t body_pos = repo_html.rfind("</body>");
	if (head_pos == std::string::npos || body_pos == std::string::npos || head_pos >= body_pos)
		return card_html(card);

	const std::string style_block = "<style>\n" + build_inject_css(card, settings, copy_dir) + "\n</style>\n";
	const std::string listener_script = build_repo_listener_script();

	std::string out;
	out.reserve(repo_html.size() + style_block.size() + listener_script.size());
	out.append(repo_html, 0, head_pos);
	out.append(style_block);
	out.append(repo_html, head_pos, body_pos - head_pos);
	out.append(listener_script);
	out.append(repo_html, body_pos, repo_html.size() - body_pos);
	return out;
}

// The card ID is used as a file name under cards/. IDs from loaded state/backup JSON are
// unvalidated — without cleaning, a value like "../../evil" could write files outside the
// cards folder. Allowed is the same pattern as in the UI rename: [A-Za-z0-9_-], max 32.
std::string sanitize_card_id(const std::string &id)
{
	std::string out;
	out.reserve(id.size());
	for (const char ch : id) {
		const unsigned char c = static_cast<unsigned char>(ch);
		const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
				c == '_' || c == '-';
		out.push_back(ok ? ch : '_');
	}
	if (out.size() > 32)
		out.resize(32);
	return out;
}

std::string cards_dir()
{
#ifdef TEXTBOX_TEST_NO_OBS
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / "textbox_cards_test";
#else
	char *cfg_path = obs_module_config_path("textbox-state.json");
	const std::string base = cfg_path ? cfg_path : "";
	bfree(cfg_path);
	if (base.empty())
		return "";

	const std::filesystem::path dir = std::filesystem::u8path(base).parent_path() / "cards";
#endif
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);

	std::string out = dir.generic_u8string();
	while (!out.empty() && (out.back() == '/' || out.back() == '\\'))
		out.pop_back();
	return out;
}

namespace {

std::string lower_ascii(std::string s)
{
	for (char &ch : s)
		ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
	return s;
}

} // namespace

bool is_card_html_path(const std::string &file, const std::string &dir)
{
	if (file.empty())
		return false;
	const std::filesystem::path f = std::filesystem::u8path(file).lexically_normal();
	if (lower_ascii(f.extension().generic_u8string()) != ".html")
		return false;
	const std::string parent = lower_ascii(f.parent_path().generic_u8string());
	if (!dir.empty()) {
		std::string d = lower_ascii(std::filesystem::u8path(dir).lexically_normal().generic_u8string());
		while (!d.empty() && d.back() == '/')
			d.pop_back();
		if (parent == d)
			return true;
	}
	// The config folder may have moved (portable/other profile): still recognize our own
	// sources there as plugin sources, otherwise they would be left behind on delete.
	const std::string suffix = "/textbox-studio/cards";
	return parent.size() >= suffix.size() &&
	       parent.compare(parent.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::pair<float, float> centered_pos(std::uint32_t canvas_w, std::uint32_t canvas_h, std::uint32_t w, std::uint32_t h)
{
	const float x = (static_cast<float>(canvas_w) - static_cast<float>(w)) / 2.0f;
	const float y = (static_cast<float>(canvas_h) - static_cast<float>(h)) / 2.0f;
	return {x < 0.0f ? 0.0f : x, y < 0.0f ? 0.0f : y};
}

std::size_t prune_orphan_card_html(const std::vector<std::string> &live_ids)
{
	const std::string dir = cards_dir();
	if (dir.empty())
		return 0;

	std::error_code ec;
	std::filesystem::directory_iterator it(std::filesystem::u8path(dir), ec);
	if (ec)
		return 0;

	std::size_t removed = 0;
	for (const auto &entry : it) {
		if (!entry.is_regular_file(ec) || ec)
			continue;
		const std::string name = entry.path().filename().u8string();
		if (name.size() < 6 || name.compare(name.size() - 5, 5, ".html") != 0)
			continue;
		const std::string stem = name.substr(0, name.size() - 5);
		if (std::find(live_ids.begin(), live_ids.end(), stem) != live_ids.end())
			continue;
		std::error_code rm;
		std::filesystem::remove(entry.path(), rm);
		if (!rm)
			++removed;
	}
	return removed;
}

std::string templates_dir()
{
#ifdef TEXTBOX_TEST_NO_OBS
	const std::filesystem::path dir = std::filesystem::temp_directory_path() / "textbox_templates_test";
#else
	char *cfg_path = obs_module_config_path("textbox-state.json");
	const std::string base = cfg_path ? cfg_path : "";
	bfree(cfg_path);
	if (base.empty())
		return "";

	const std::filesystem::path dir = std::filesystem::u8path(base).parent_path() / "templates";
#endif
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);
	if (ec)
		return "";

	std::string out = dir.generic_u8string();
	while (!out.empty() && (out.back() == '/' || out.back() == '\\'))
		out.pop_back();
	return out;
}

// true if the token occurrence is inside a quoted string on the same line (CSS context:
// --zeile-1: "{{zeile1}}"); otherwise HTML context.
static bool token_in_quoted_string(const std::string &text, std::size_t pos)
{
	const std::size_t line_start = text.rfind('\n', pos);
	const std::size_t from = (line_start == std::string::npos) ? 0 : line_start + 1;
	std::size_t quotes = 0;
	for (std::size_t i = from; i < pos; ++i) {
		if (text[i] == '"')
			++quotes;
	}
	return (quotes % 2) != 0;
}

std::string substitute_tokens(const TextboxCard &card, const std::string &template_html, bool clear,
			      const TextboxSettings &settings, const std::string &copy_dir)
{
	if (template_html.empty())
		return "";

	const std::string text_col =
		format_rgba(card.text_color.empty() ? "#000000" : card.text_color, 0x000000u, card.text_opacity);
	const std::string box_col =
		format_rgba(card.box_color.empty() ? "#ffffff" : card.box_color, 0xFFFFFFu, card.box_opacity);
	const std::string corner_a = format_rgba(card.corner_color_a.empty() ? "#fce647" : card.corner_color_a,
						 0xFCE647u, card.corner_opacity_a);
	const std::string corner_b = format_rgba(card.corner_color_b.empty() ? "#fce647" : card.corner_color_b,
						 0xFCE647u, card.corner_opacity_b);
	const std::string text_op = std::to_string(std::clamp(card.text_opacity, 0, 255));
	const std::string box_op = std::to_string(std::clamp(card.box_opacity, 0, 255));
	const std::string corner_op_a = std::to_string(std::clamp(card.corner_opacity_a, 0, 255));
	const std::string corner_op_b = std::to_string(std::clamp(card.corner_opacity_b, 0, 255));
	// Template token: standard.html expects class="rainbow"/"0" (CSS body.rainbow).
	const std::string rainbow = card.rainbow_corners ? "rainbow" : "0";
	const std::string anim_src = (template_html.find("{{anim_src}}") != std::string::npos)
					     ? normalize_anim_src(card.anim_file, settings, copy_dir)
					     : std::string();
	const std::string show_anim = card.show_anim ? "1" : "0";
	const std::string anim_scale = format_num(card.anim_scale);
	const std::string anim_x = format_num(card.anim_x);
	const std::string anim_y = format_num(card.anim_y);
	const std::string box_x = format_num(card.box_x);
	const std::string box_y = format_num(card.box_y);
	const std::string box_scale = format_num(card.box_scale);
	const std::string clear_str = clear ? "1" : "0";

	const std::pair<const char *, std::string> tokens[] = {
		// Values are escaped context-dependently in the substitution loop (CSS string vs.
		// HTML) — here they stay raw.
		{"{{zeile1}}", clear ? std::string() : card.zeile1},
		{"{{zeile2}}", clear ? std::string() : card.zeile2},
		{"{{zeile3}}", clear ? std::string() : card.zeile3},
		{"{{text_color}}", text_col},
		{"{{box_color}}", box_col},
		{"{{corner_a}}", corner_a},
		{"{{corner_b}}", corner_b},
		{"{{corner_op_a}}", corner_op_a},
		{"{{corner_op_b}}", corner_op_b},
		{"{{text_opacity}}", text_op},
		{"{{box_opacity}}", box_op},
		{"{{rainbow}}", rainbow},
		{"{{anim_src}}", anim_src},
		{"{{show_anim}}", show_anim},
		{"{{anim_scale}}", anim_scale},
		{"{{anim_x}}", anim_x},
		{"{{anim_y}}", anim_y},
		{"{{box_x}}", box_x},
		{"{{box_y}}", box_y},
		{"{{box_scale}}", box_scale},
		{"{{card_id}}", card.id},
		{"{{clear}}", clear_str},
	};

	std::string out = template_html;
	for (const auto &kv : tokens) {
		const std::string key(kv.first);
		const std::string &val = kv.second;
		std::size_t pos = 0;
		while ((pos = out.find(key, pos)) != std::string::npos) {
			// User text (also from Google Forms) is escaped context-dependently: inside
			// quoted CSS strings CSS-safe, otherwise HTML-safe. Otherwise a quote leaves
			// the CSS string (CSS injection) or '<' breaks the HTML (script in the
			// browser source).
			const std::string esc = token_in_quoted_string(out, pos) ? escape_css_string(val)
										 : escape_html(val);
			out.replace(pos, key.size(), esc);
			pos += esc.size();
		}
	}
	// Dynamic row tokens {{zeile-1}}..{{zeile-8}} + {{zeile-count}}.
	const auto rows = effective_rows(card);
	for (std::size_t i = 0; i < kMaxCardRows; ++i) {
		const std::string key = "{{zeile-" + std::to_string(i + 1) + "}}";
		const std::string val = (i < rows.size() && !clear) ? rows[i].value : std::string();
		std::size_t pos = 0;
		while ((pos = out.find(key, pos)) != std::string::npos) {
			// Context-dependent escaping as above.
			const std::string esc = token_in_quoted_string(out, pos) ? escape_css_string(val)
										 : escape_html(val);
			out.replace(pos, key.size(), esc);
			pos += esc.size();
		}
	}
	// Rows by name: {{feld:titel}} = value of the row "--titel" (case-insensitive),
	// independent of the position and number of rows; empty without such a row.
	{
		const std::string prefix = "{{feld:";
		std::size_t pos = 0;
		while ((pos = out.find(prefix, pos)) != std::string::npos) {
			const std::size_t close = out.find("}}", pos + prefix.size());
			if (close == std::string::npos)
				break;
			const std::string want =
				normalize_field_key(out.substr(pos + prefix.size(), close - pos - prefix.size()));
			std::string val;
			for (const auto &r : rows) {
				if (!clear && normalize_field_key(r.label) == want) {
					val = r.value;
					break;
				}
			}
			const std::string esc = token_in_quoted_string(out, pos) ? escape_css_string(val)
										 : escape_html(val);
			out.replace(pos, close + 2 - pos, esc);
			pos += esc.size();
		}
	}
	{
		const std::string key = "{{zeile-count}}";
		const std::string val = std::to_string(rows.size());
		std::size_t pos = 0;
		while ((pos = out.find(key, pos)) != std::string::npos) {
			out.replace(pos, key.size(), val);
			pos += val.size();
		}
	}
	return out;
}

std::string builtin_templates_dir()
{
#ifdef TEXTBOX_TEST_NO_OBS
#if defined(TEXTBOX_REPO_ROOT)
	const std::filesystem::path dir = std::filesystem::u8path(TEXTBOX_REPO_ROOT) / "plugin" / "templates";
	if (std::filesystem::is_directory(dir))
		return dir.generic_u8string();
#endif
	return "";
#else
	// OBS often returns NULL for obs_module_file here (the data path derivation depends
	// on the installation). Like resolve_textbox_path: first the plugin data directory
	// (if present), then the repo fallback next to the dev textbox path.
	char *mod_file = obs_module_file("templates/standard.html");
	const std::string base = mod_file ? mod_file : "";
	bfree(mod_file);
	if (!base.empty()) {
		const std::filesystem::path dir = std::filesystem::u8path(base).parent_path();
		if (std::filesystem::is_directory(dir)) {
			std::string out = dir.generic_u8string();
			while (!out.empty() && (out.back() == '/' || out.back() == '\\'))
				out.pop_back();
			obs_log(LOG_INFO, "Textbox: built-in templates folder (data): %s", out.c_str());
			return out;
		}
	}
	const std::filesystem::path repo_dir =
		std::filesystem::u8path(kRepoTextboxPath).parent_path().parent_path() / "plugin" / "templates";
	if (std::filesystem::is_directory(repo_dir)) {
		std::string out = repo_dir.generic_u8string();
		while (!out.empty() && (out.back() == '/' || out.back() == '\\'))
			out.pop_back();
		obs_log(LOG_INFO, "Textbox: built-in templates folder (repo): %s", out.c_str());
		return out;
	}
	obs_log(LOG_INFO, "Textbox: no built-in templates folder found");
	return "";
#endif
}

std::string shipped_animations_dir()
{
#ifdef TEXTBOX_TEST_NO_OBS
#if defined(TEXTBOX_REPO_ROOT)
	const std::filesystem::path dir = std::filesystem::u8path(TEXTBOX_REPO_ROOT) / "plugin" / "data" / "animations";
	if (std::filesystem::is_directory(dir))
		return dir.generic_u8string();
#endif
	return "";
#else
	char *mod_file = obs_module_file("animations/sparkle.webp");
	const std::string base = mod_file ? mod_file : "";
	bfree(mod_file);
	if (!base.empty()) {
		const std::filesystem::path dir = std::filesystem::u8path(base).parent_path();
		if (std::filesystem::is_directory(dir)) {
			std::string out = dir.generic_u8string();
			while (!out.empty() && (out.back() == '/' || out.back() == '\\'))
				out.pop_back();
			return out;
		}
	}
	return "";
#endif
}

std::string render_template_html(const TextboxCard &card, const std::string &template_id, bool clear,
				 const TextboxSettings &settings, const std::string &copy_dir)
{
	if (template_id.empty())
		return "";

	// template_id is a template path (user input). Candidates: 1) path as-is (absolute or
	// relative), 2) legacy ID scheme <dir>/<id>.html (user dir first, overrides builtin),
	// 3) <dir>/<id> for names with an ".html" extension. Missing path -> "" (write_card
	// falls back to classic).
	const std::string user_dir = templates_dir();
	const std::string builtin_dir = builtin_templates_dir();
	const bool ends_html = template_id.size() >= 5 && template_id.compare(template_id.size() - 5, 5, ".html") == 0;
	std::vector<std::string> candidates;
	// Relative template IDs are normalized to harmless names (no '/', '\\', no
	// traversal); absolute paths stay allowed (chosen by the user via the GUI file
	// picker).
	if (std::filesystem::u8path(template_id).is_absolute())
		candidates.push_back(template_id);
	std::string tid_safe;
	for (unsigned char uc : template_id) {
		if ((uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') || (uc >= '0' && uc <= '9') || uc == '_' ||
		    uc == '-' || uc == '.')
			tid_safe.push_back(static_cast<char>(uc));
	}
	const std::string dirs[] = {user_dir, builtin_dir};
	for (const std::string &dir : dirs) {
		if (dir.empty() || tid_safe.empty())
			continue;
		if (!ends_html)
			candidates.push_back(dir + "/" + tid_safe + ".html");
		candidates.push_back(dir + "/" + tid_safe);
	}
	for (const std::string &tpl_path : candidates) {
		const std::string tpl_html = read_utf8_file(tpl_path.c_str());
		if (!tpl_html.empty()) {
			std::string out = substitute_tokens(card, tpl_html, clear, settings, copy_dir);
			// Otherwise templates only get token-baked values — general CSS rules
			// (--name) and row custom variables were missing in the written HTML and only
			// took effect after a live push. The same :root inject block as in the
			// classic path, directly after the template style (the last definition wins).
			if (!clear) {
				// Insert before </head>; minimal templates without </head> get the block
				// before </body>.
				std::size_t insert_pos = out.rfind("</head>");
				if (insert_pos == std::string::npos)
					insert_pos = out.rfind("</body>");
				if (insert_pos != std::string::npos) {
					const std::string style_block = "<style>\n" +
									build_inject_css(card, settings, copy_dir) +
									"\n</style>\n";
					// Rainbow comes as a variable from build_inject_css; the template
					// magic (classes/pseudo-elements) lives in the HTML.
					out.insert(insert_pos, style_block);
				}
			}
			return out;
		}
	}
	return "";
}

std::vector<std::string> list_template_ids()
{
	std::vector<std::string> ids;
	const std::string dirs[] = {templates_dir(), builtin_templates_dir()};
	for (const std::string &dir : dirs) {
		if (dir.empty())
			continue;
		std::error_code ec;
		if (!std::filesystem::is_directory(dir, ec))
			continue;
		for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
			if (!entry.is_regular_file())
				continue;
			const std::string name = entry.path().filename().u8string();
			if (name.size() < 6 || name.compare(name.size() - 5, 5, ".html") != 0)
				continue;
			std::string id = name.substr(0, name.size() - 5);
			if (id.empty())
				continue;
			if (std::find(ids.begin(), ids.end(), id) == ids.end())
				ids.push_back(id);
		}
	}
	std::sort(ids.begin(), ids.end());
	return ids;
}

std::string css_with_reload_nonce(const std::string &css, int nonce)
{
	// Remove old nonce comments (also several in a row from older versions) so that at
	// most one is in the CSS.
	static const std::regex re(R"(/\*\s*tb_reload\b[^*]*\*/)");
	std::string out = std::regex_replace(css, re, "");
	out += "/* tb_reload " + std::to_string(nonce) + " */";
	return out;
}

bool reload_browser_source(obs_source_t *source)
{
	if (!source)
		return false;
#ifdef TEXTBOX_TEST_NO_OBS
	(void)source;
	return false;
#else
	// Thread safety: only call from the main thread (the OBS API is not thread-safe).
#ifndef TEXTBOX_TEST_NO_OBS
	Q_ASSERT(QThread::currentThread() == qApp->thread());
#endif

	// The browser source has the proc "reload" (no arguments); proc_handler_call from
	// callback/proc.h calls it with empty calldata. false if the proc is missing.
	proc_handler_t *ph = obs_source_get_proc_handler(source);
	if (ph) {
		calldata_t cd;
		calldata_init(&cd);
		const bool ok = proc_handler_call(ph, "reload", &cd);
		calldata_free(&cd);
		if (ok)
			return true; // obs-browser-alt / custom reload proc found
	}

	// obs-browser has no reload proc; the CSS nonce forces obs_source_update, which
	// recreates the browser.
	OBSDataAutoRelease sd = obs_source_get_settings(source);
	if (!sd)
		return false;
	static std::atomic<int> nonce{0};
	// The counter restarts per OBS run: if the result were exactly the saved CSS (e.g.
	// "tb_reload 1" from the last run), obs-browser would discard the update as unchanged
	// -> keep counting the nonce until the CSS differs.
	const std::string old_css = obs_data_get_string(sd, "css");
	std::string css = css_with_reload_nonce(old_css, ++nonce);
	while (css == old_css)
		css = css_with_reload_nonce(old_css, ++nonce);
	obs_data_set_string(sd, "css", css.c_str());
	obs_source_update(source, sd);
	return true;
#endif
}

namespace {

// <head>: :root variables of the card (start values before the first live push) plus the
// fixed layout CSS.
std::string card_html_head(const TextboxCard &card)
{
	const std::string tri_a_rgba = format_rgba(card.corner_color_a.empty() ? "#fce647" : card.corner_color_a,
						   0xFCE647u, card.corner_opacity_a);
	const std::string tri_b_rgba = format_rgba(card.corner_color_b.empty() ? "#fce647" : card.corner_color_b,
						   0xFCE647u, card.corner_opacity_b);
	const std::string norm_anim = card.anim_file.empty() ? std::string() : normalize_anim_src(card.anim_file);
	const int show_anim = card.show_anim ? 1 : 0;

	std::string html;
	html += "<!DOCTYPE html>\n"
		"<html lang=\"de\">\n"
		"<head>\n"
		"<meta charset=\"utf-8\">\n"
		"<style>\n"
		":root {\n"
		"\t--triangle-color-a: " +
		tri_a_rgba +
		";\n"
		"	--triangle-color-b: " +
		tri_b_rgba +
		";\n"
		"	--tb-rainbow: " +
		(card.rainbow_corners ? "1" : "0") +
		";\n"
		"	--triangle-background: " +
		(card.rainbow_corners ? "none" : "") +
		";\n"
		"	--anim-file: \"" +
		escape_css_string(norm_anim) +
		"\";\n"
		"\t--show-anim: " +
		std::to_string(show_anim) +
		";\n"
		"	--anim-scale: " +
		format_num(card.anim_scale) +
		";\n"
		"	--anim-x: " +
		format_num(card.anim_x) +
		"px;\n"
		"	--anim-y: " +
		format_num(card.anim_y) +
		"px;\n"
		"	--box-x: " +
		format_num(card.box_x) +
		"px;\n"
		"	--box-y: " +
		format_num(card.box_y) +
		"px;\n"
		"	--box-scale: " +
		format_num(card.box_scale) +
		";\n"
		"}\n"
		"html, body {\n"
		"\tmargin: 0;\n"
		"\tpadding: 0;\n"
		"\twidth: 800px;\n"
		"\theight: 400px;\n"
		"\tbackground: transparent;\n"
		"\toverflow: hidden;\n"
		"}\n"
		"#card {\n"
		"\tposition: relative;\n"
		"\twidth: 800px;\n"
		"\theight: 400px;\n"
		"\ttransform: translate(var(--box-x, 0px), var(--box-y, 0px)) scale(var(--box-scale, 1));\n"
		"\ttransform-origin: top left;\n"
		"}\n"
		"#box {\n"
		"\tposition: absolute;\n"
		"\tinset: 0;\n"
		"\twidth: 800px;\n"
		"\theight: 400px;\n"
		"\tborder-radius:24px;\n"
		"\toverflow: hidden;\n"
		"	background-image: var(--triangle-background,\n"
		"		linear-gradient(135deg, var(--triangle-color-a) 50%, transparent 50%),\n"
		"		linear-gradient(315deg, var(--triangle-color-b) 50%, transparent 50%));\n"
		"\tbackground-size: 50px 50px, 50px 50px;\n"
		"\tbackground-position: top left, bottom right;\n"
		"\tbackground-repeat: no-repeat;\n"
		"	transition: opacity 0.3s ease;\n"
		"}\n"
		"/* IMP-U: rainbow corners as pseudo-elements; visible via --tb-rainbow */\n"
		"#box::before, #box::after {\n"
		"	content: \"\";\n"
		"	position: absolute;\n"
		"	width: 50px;\n"
		"	height: 50px;\n"
		"	pointer-events: none;\n"
		"	z-index: 0;\n"
		"	opacity: var(--tb-rainbow, 0);\n"
		"	animation: tb-rainbow-rotate 12s linear infinite;\n"
		"}\n"
		"#box::before {\n"
		"	top: 0;\n"
		"	left: 0;\n"
		"	border-top-left-radius: 24px;\n"
		"	background: linear-gradient(135deg, var(--triangle-color-a) 50%, transparent 50%);\n"
		"}\n"
		"#box::after {\n"
		"	bottom: 0;\n"
		"	right: 0;\n"
		"	border-bottom-right-radius: 24px;\n"
		"	background: linear-gradient(315deg, var(--triangle-color-b) 50%, transparent 50%);\n"
		"}\n"
		"@keyframes tb-rainbow-rotate {\n"
		"	from { filter: hue-rotate(0deg); }\n"
		"	to   { filter: hue-rotate(360deg); }\n"
		"}\n"
		"#lines {\n"
		"	position: relative;\n"
		"	z-index: 1;\n"
		"	width: 800px;\n"
		"	height: 400px;\n"
		"	display: flex;\n"
		"	flex-direction: column;\n"
		"	align-items: center;\n"
		"	justify-content: center;\n"
		"	text-align: center;\n"
		"	font-family: 'Segoe UI', sans-serif;\n"
		"	line-height: 1.25;\n"
		"	box-sizing: border-box;\n"
		"}\n"
		// Rows wrap at word boundaries; overflow-wrap catches single words that are wider
		// than the box (otherwise they stuck out past the source edge).
		".tb-row {\n"
		"	font-size: 44px;\n"
		"	width: 100%;\n"
		"	overflow-wrap: anywhere;\n"
		"}\n"
		".tb-row.tb-last {\n"
		"	font-size: 60px;\n"
		"}\n"
		".anim-wrapper {\n"
		"\tposition: absolute;\n"
		"\tbottom: 100%;\n"
		"\tright: 0;\n"
		"\tmargin-bottom: 15px;\n"
		"\tz-index: 10;\n"
		"\ttransform: translate(var(--anim-x, 0px), var(--anim-y, 0px)) scale(var(--anim-scale, 3));\n"
		"\ttransform-origin: bottom right;\n"
		"}\n"
		".anim-wrapper img, .anim-wrapper video {\n"
		"\tdisplay: block;\n"
		"\timage-rendering: pixelated;\n"
		"}\n"
		"</style>\n"
		"</head>\n"
		"<body>\n";
	return html;
}

// <body> up to the script: box, animation container and the text rows.
std::string card_html_body(const TextboxCard &card)
{
	const int box_alpha = std::clamp(card.box_opacity, 0, 255);
	const std::string box_rgba = format_rgba(card.box_color, 0xFFFFFFu, box_alpha);
	const std::string text_rgba = format_rgba(card.text_color, 0x000000u, card.text_opacity);

	const bool visible = card_rows_have_text(card);
	std::string box_style = "background:" + box_rgba + ";";
	if (!visible)
		box_style += "opacity:0; pointer-events:none;";

	const std::string lines_style = "color:" + text_rgba + ";" + (visible ? "" : "opacity:0; pointer-events:none;");

	std::string html;
	if (box_alpha <= 0) {
		html += "<!-- id=\"box\" style=\"background:" + box_rgba + ";display:none;\" -->\n";
	}
	html += "<div id=\"card\">\n"
		"\t<div class=\"anim-wrapper\" id=\"anim-wrapper\" style=\"display:none;\"></div>\n"
		"\t<div id=\"box\" style=\"" +
		box_style +
		"\"></div>\n"
		"\t<div id=\"lines\" style=\"" +
		lines_style + "\">\n";

	// Dynamic rows: count = effective_rows(card) (1..8); the last row is larger.
	const auto rows = effective_rows(card);
	for (std::size_t i = 0; i < rows.size(); ++i) {
		std::string div = "		<div id=\"l" + std::to_string(i + 1) + "\"";
		if (rows[i].value.empty())
			div += " style=\"display:none;\"";
		div += " class=\"tb-row";
		if (i + 1 == rows.size())
			div += " tb-last";
		div += "\">" + escape_html(rows[i].value) + "</div>\n";
		html += div;
	}

	html += "\t</div>\n"
		"</div>\n";
	return html;
}

// Live update script: takes over the textbox_card_update events from push_update without
// reloading the browser source.
constexpr const char *kCardScript =
	"<script>\n"
	"var currentAnimFile = \"\";\n"
	"function setVar(name, value) {\n"
	"	document.documentElement.style.setProperty(name, value);\n"
	"\tvar box = document.getElementById(\"box\");\n"
	"\tif (box) box.style.setProperty(name, value);\n"
	"}\n"
	"function setLine(id, val) {\n"
	"\tvar el = document.getElementById(id);\n"
	"\tif (!el) return;\n"
	"\tvar text = val == null ? \"\" : String(val);\n"
	"\tel.textContent = text;\n"
	"\tel.style.display = text.length > 0 ? \"block\" : \"none\";\n"
	"}\n"
	"function updateAnim() {\n"
	"\tvar cs = getComputedStyle(document.documentElement);\n"
	"\tvar showRaw = (cs.getPropertyValue(\"--show-anim\") || \"\").trim();\n"
	"\tvar fileRaw = (cs.getPropertyValue(\"--anim-file\") || \"\").trim();\n"
	"\tvar animFile = fileRaw.replace(/^[\"']|[\"']$/g, \"\");\n"
	"\tvar animWrapper = document.getElementById(\"anim-wrapper\");\n"
	"\tif (!animWrapper) return;\n"
	"\tif (showRaw === \"1\" && animFile) {\n"
	"\t\tanimWrapper.style.display = \"block\";\n"
	"\t\tif (animFile !== currentAnimFile) {\n"
	"\t\t\tcurrentAnimFile = animFile;\n"
	"\t\t\tanimWrapper.innerHTML = \"\";\n"
	"\t\t\tvar low = animFile.toLowerCase();\n"
	"\t\t\tif (low.endsWith(\".webm\") || low.endsWith(\".mp4\")) {\n"
	"\t\t\t\tvar vid = document.createElement(\"video\");\n"
	"\t\t\t\tvid.src = animFile; vid.autoplay = true; vid.loop = true; vid.muted = true;\n"
	"\t\t\t\tanimWrapper.appendChild(vid);\n"
	"\t\t\t} else {\n"
	"\t\t\t\tvar img = document.createElement(\"img\");\n"
	"\t\t\t\timg.src = animFile;\n"
	"\t\t\t\tanimWrapper.appendChild(img);\n"
	"\t\t\t}\n"
	"\t\t}\n"
	"\t} else {\n"
	"\t\tanimWrapper.style.display = \"none\";\n"
	"\t\tif (currentAnimFile !== \"\") { currentAnimFile = \"\"; animWrapper.innerHTML = \"\"; }\n"
	"\t}\n"
	"}\n"
	"function syncRows(count) {\n"
	"	var linesEl = document.getElementById(\"lines\");\n"
	"	if (!linesEl) return;\n"
	"	var rows = linesEl.querySelectorAll(\".tb-row\");\n"
	"	while (rows.length < count) {\n"
	"		var el = document.createElement(\"div\");\n"
	"		el.id = \"l\" + (rows.length + 1);\n"
	"		el.className = \"tb-row\";\n"
	"		linesEl.appendChild(el);\n"
	"		rows = linesEl.querySelectorAll(\".tb-row\");\n"
	"	}\n"
	"	while (rows.length > count) {\n"
	"		linesEl.removeChild(rows[rows.length - 1]);\n"
	"		rows = linesEl.querySelectorAll(\".tb-row\");\n"
	"	}\n"
	"	for (var k = 0; k < rows.length; k++)\n"
	"		rows[k].className = \"tb-row\" + (k + 1 === rows.length ? \" tb-last\" : \"\");\n"
	"}\n"
	"function applyCard(d) {\n"
	"	if (!d) return;\n"
	"	if (d.zeilen != null) {\n"
	"		var count = Math.min(d.zeilen.length, 8);\n"
	"		syncRows(count);\n"
	"		for (var i = 0; i < count; i++) setLine(\"l\" + (i + 1), d.zeilen[i]);\n"
	"	} else {\n"
	"		setLine(\"l1\", d.zeile1); setLine(\"l2\", d.zeile2); setLine(\"l3\", d.zeile3);\n"
	"	}\n"
	"	if (d.style != null) {\n"
	"		for (var j = 0; j < d.style.length; j++) {\n"
	"			var r = d.style[j];\n"
	"			if (r && r.name && r.value != null) setVar(r.name, String(r.value));\n"
	"		}\n"
	"	}\n"
	"\tvar box = document.getElementById(\"box\");\n"
	"\tvar lines = document.getElementById(\"lines\");\n"
	"\tif (box) {\n"
	"\t\tif (d.box_bg != null) box.style.background = d.box_bg;\n"
	"\t\tif (d.box_opacity != null) {\n"
	"\t\t\tvar vis = Number(d.box_opacity) > 0;\n"
	"\t\t\tbox.style.opacity = vis ? \"1\" : \"0\";\n"
	"\t\t\tbox.style.pointerEvents = vis ? \"auto\" : \"none\";\n"
	"\t\t\tif (lines) { lines.style.opacity = vis ? \"1\" : \"0\"; lines.style.pointerEvents = vis ? \"auto\" : \"none\"; }\n"
	"\t\t}\n"
	"\t}\n"
	"\tif (d.text_color != null && lines) lines.style.color = d.text_color;\n"
	"\tif (d.triangle_color_a != null) setVar(\"--triangle-color-a\", d.triangle_color_a);\n"
	"\tif (d.triangle_color_b != null) setVar(\"--triangle-color-b\", d.triangle_color_b);\n"
	"	if (d.rainbow != null) {\n"
	"		setVar(\"--tb-rainbow\", String(d.rainbow));\n"
	"		setVar(\"--triangle-background\", Number(d.rainbow) ? \"none\" : \"\");\n"
	"	}\n"
	"\tif (d.anim_file != null) setVar(\"--anim-file\", JSON.stringify(d.anim_file));\n"
	"\tif (d.show_anim != null) setVar(\"--show-anim\", String(d.show_anim));\n"
	"\tif (d.anim_scale != null) setVar(\"--anim-scale\", String(d.anim_scale));\n"
	"\tif (d.anim_x != null) setVar(\"--anim-x\", String(d.anim_x) + \"px\");\n"
	"\tif (d.anim_y != null) setVar(\"--anim-y\", String(d.anim_y) + \"px\");\n"
	"\tif (d.box_x != null) setVar(\"--box-x\", String(d.box_x) + \"px\");\n"
	"\tif (d.box_y != null) setVar(\"--box-y\", String(d.box_y) + \"px\");\n"
	"\tif (d.box_scale != null) setVar(\"--box-scale\", String(d.box_scale));\n"
	"\tupdateAnim();\n"
	"}\n"
	"updateAnim();\n"
	"window.addEventListener(\"textbox_card_update\", ev => applyCard(ev.detail));\n"
	"</script>\n"
	"</body>\n"
	"</html>\n";

} // namespace

std::string card_html(const TextboxCard &card)
{
	std::string html;
	html.reserve(4096);
	html += card_html_head(card);
	html += card_html_body(card);
	html += kCardScript;
	return html;
}

bool write_card(const TextboxCard &card, std::string &path_out, const TextboxSettings &settings)
{
	if (card.id.empty())
		return false;

	const std::string dir = cards_dir();
	if (dir.empty())
		return false;

	// Clean the ID before building the file name (prevent traversal from loaded/imported
	// JSON).
	const std::string safe_id = sanitize_card_id(card.id);
	if (safe_id.empty())
		return false;

	// "Clear" is persistent: cleared cards write an empty disk HTML (like
	// update_everywhere(clear=true)) until sent/edited again.
	TextboxCard blank;
	if (card.cleared) {
		blank = card;
		blank.zeile1.clear();
		blank.zeile2.clear();
		blank.zeile3.clear();
		blank.rows.clear();
	}
	const TextboxCard &disk_card = card.cleared ? blank : card;

	std::string html;
	if (!disk_card.template_id.empty()) {
		html = render_template_html(disk_card, disk_card.template_id, false, settings, dir);
		if (html.empty()) {
#ifndef TEXTBOX_TEST_NO_OBS
			obs_log(LOG_WARNING, "Textbox: template '%s' not found or empty; card uses index.html",
				card.template_id.c_str());
#endif
		}
	}

	if (html.empty()) {
		const std::string textbox_path = resolve_textbox_path(settings);
		const std::string repo_html = read_utf8_file(textbox_path.c_str());
		if (repo_html.empty()) {
#ifndef TEXTBOX_TEST_NO_OBS
			obs_log(LOG_INFO, "Textbox: index.html not found, using fallback template");
#endif
		}
		html = render_card_html(disk_card, repo_html, settings, dir);
	}

	const std::string full_path = dir + "/" + safe_id + ".html";

	std::ofstream file(std::filesystem::u8path(full_path), std::ios::binary | std::ios::trunc);
	if (!file.is_open()) {
		path_out.clear(); // The writer expects an empty path on failure.
		return false;
	}

	file.write(html.data(), static_cast<std::streamsize>(html.size()));
	file.flush();
	if (!file.good())
		return false;

	path_out = full_path;
	return true;
}

// Parses the JSON data last sent via push_update (for tests).
std::string last_push_update_json()
{
	return g_last_push_update_json;
}

void push_update(obs_source_t *src, const TextboxCard &card, bool clear, const TextboxSettings &settings,
		 const std::string &copy_dir)
{
	if (!src)
		return;
	// Persistent "clear": cleared cards push empty until sent again.
	clear = clear || card.cleared;

	const std::string box_bg =
		format_rgba(card.box_color.empty() ? "#ffffff" : card.box_color, 0xFFFFFFu, card.box_opacity);
	const std::string text_col =
		format_rgba(card.text_color.empty() ? "#000000" : card.text_color, 0x000000u, card.text_opacity);
	const std::string tri_col_a = format_rgba(card.corner_color_a.empty() ? "#fce647" : card.corner_color_a,
						  0xFCE647u, card.corner_opacity_a);
	const std::string tri_col_b = format_rgba(card.corner_color_b.empty() ? "#fce647" : card.corner_color_b,
						  0xFCE647u, card.corner_opacity_b);
	const int box_opacity = clear ? 0 : (card_rows_have_text(card) ? 1 : 0);
	const int rainbow = card.rainbow_corners ? 1 : 0;
	const std::string norm_anim = normalize_anim_src(card.anim_file, settings, copy_dir);
	const int show_anim = card.show_anim ? 1 : 0;

	QJsonObject obj;
	obj.insert(QStringLiteral("zeile1"), clear ? QStringLiteral("") : QString::fromUtf8(card.zeile1.c_str()));
	obj.insert(QStringLiteral("zeile2"), clear ? QStringLiteral("") : QString::fromUtf8(card.zeile2.c_str()));
	obj.insert(QStringLiteral("zeile3"), clear ? QStringLiteral("") : QString::fromUtf8(card.zeile3.c_str()));
	const auto rows = effective_rows(card);
	QJsonArray zeilen;
	for (const auto &r : rows)
		zeilen.append(clear ? QStringLiteral("") : QString::fromUtf8(r.value.c_str()));
	obj.insert(QStringLiteral("zeilen"), zeilen);
	QJsonArray vn;
	for (std::size_t i = 0; i < rows.size(); ++i)
		vn.append(QString::fromUtf8(row_var_name(rows[i].label, i).c_str()));
	obj.insert(QStringLiteral("vn"), vn);
	QJsonArray style_arr;
	for (const auto &rule : card.style) {
		const std::string name = sanitize_css_var_name(rule.name);
		const std::string value = sanitize_css_value(rule.value);
		if (name.empty() || value.empty())
			continue;
		QJsonObject r;
		r.insert(QStringLiteral("name"), QString::fromUtf8(name.c_str()));
		r.insert(QStringLiteral("value"), QString::fromUtf8(value.c_str()));
		style_arr.append(r);
	}
	obj.insert(QStringLiteral("style"), style_arr);
	obj.insert(QStringLiteral("box_bg"), QString::fromUtf8(box_bg.c_str()));
	obj.insert(QStringLiteral("text_color"), QString::fromUtf8(text_col.c_str()));
	obj.insert(QStringLiteral("box_opacity"), box_opacity);
	obj.insert(QStringLiteral("triangle_color_a"), QString::fromUtf8(tri_col_a.c_str()));
	obj.insert(QStringLiteral("triangle_color_b"), QString::fromUtf8(tri_col_b.c_str()));
	obj.insert(QStringLiteral("rainbow"), rainbow);
	obj.insert(QStringLiteral("anim_file"), QString::fromUtf8(norm_anim.c_str()));
	obj.insert(QStringLiteral("show_anim"), show_anim);
	obj.insert(QStringLiteral("anim_scale"), card.anim_scale);
	obj.insert(QStringLiteral("anim_x"), card.anim_x);
	obj.insert(QStringLiteral("anim_y"), card.anim_y);
	obj.insert(QStringLiteral("box_x"), card.box_x);
	obj.insert(QStringLiteral("box_y"), card.box_y);
	obj.insert(QStringLiteral("box_scale"), card.box_scale);
	obj.insert(QStringLiteral("template_id"), QString::fromUtf8(card.template_id.c_str()));

	const QByteArray json_bytes = QJsonDocument(obj).toJson(QJsonDocument::Compact);
	g_last_push_update_json.assign(json_bytes.constData(), static_cast<std::size_t>(json_bytes.size()));

#ifndef TEXTBOX_TEST_NO_OBS
	proc_handler_t *ph = obs_source_get_proc_handler(src);
	if (!ph)
		return;

	calldata_t cd = {};
	calldata_init(&cd);
	calldata_set_string(&cd, "eventName", "textbox_card_update");
	calldata_set_string(&cd, "jsonString", json_bytes.constData());
	proc_handler_call(ph, "javascript_event", &cd);
	calldata_free(&cd);
#else
	(void)json_bytes;
#endif
}

std::string sanitize_css_var_name(const std::string &raw)
{
	std::string core;
	for (char ch : raw) {
		if ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '-')
			core.push_back(ch);
	}
	while (!core.empty() && core[0] == '-')
		core.erase(core.begin());
	if (core.empty())
		return "";
	return "--" + core;
}

// CSS value from freely entered text: drops structure/injection characters (; { } < CR
// LF).
std::string sanitize_css_value(const std::string &raw)
{
	std::string out;
	for (char ch : raw) {
		if (ch == ';' || ch == '{' || ch == '}' || ch == '<' || ch == '\n' || ch == '\r')
			continue;
		out.push_back(ch);
	}
	// Reject function/scheme values — url()/expression() would be CSS data exfiltration
	// (url() can trigger external requests).
	std::string low = out;
	for (auto &ch : low)
		ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
	if (low.find("url(") != std::string::npos || low.find("expression(") != std::string::npos ||
	    low.find("javascript:") != std::string::npos || low.find("vbscript:") != std::string::npos)
		return {};
	return out;
}
} // namespace textbox_html
