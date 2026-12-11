#pragma once
/*
 * textbox-i18n.hpp — UI text lookup.
 *
 * The plugin calls tb_set_text_lookup(obs_module_text) on load, so every text
 * follows the language set in OBS (data/locale/<lang>.ini, en-US as fallback).
 * Unit tests run without OBS: they read the file named by TB_LOCALE_FILE.
 * Unknown keys return the key itself, like obs_module_text.
 */

#include <fstream>
#include <initializer_list>
#include <string>
#include <unordered_map>

namespace tb_i18n {

using LookupFn = const char *(*)(const char *);

inline LookupFn &lookup_fn()
{
	static LookupFn fn = nullptr;
	return fn;
}

/* Parses key="value" lines like OBS does (quotes stripped, # comments). */
inline std::unordered_map<std::string, std::string> parse_ini(const std::string &path)
{
	std::unordered_map<std::string, std::string> map;
	std::ifstream in(path, std::ios::binary);
	std::string line;
	while (std::getline(in, line)) {
		if (!line.empty() && line.back() == '\r')
			line.pop_back();
		if (line.empty() || line[0] == '#')
			continue;
		const size_t eq = line.find('=');
		if (eq == std::string::npos || eq == 0)
			continue;
		std::string value = line.substr(eq + 1);
		if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
			value = value.substr(1, value.size() - 2);
		map.emplace(line.substr(0, eq), value);
	}
	return map;
}

inline const std::unordered_map<std::string, std::string> &fallback_map()
{
#ifdef TB_LOCALE_FILE
	static const auto map = parse_ini(TB_LOCALE_FILE);
#else
	static const std::unordered_map<std::string, std::string> map;
#endif
	return map;
}

} // namespace tb_i18n

inline void tb_set_text_lookup(tb_i18n::LookupFn fn)
{
	tb_i18n::lookup_fn() = fn;
}

/* Text for a locale key in the OBS language. */
inline const char *tb_text(const char *key)
{
	if (const auto fn = tb_i18n::lookup_fn())
		return fn(key);
	const auto &map = tb_i18n::fallback_map();
	const auto it = map.find(key);
	return it != map.end() ? it->second.c_str() : key;
}

/* tb_text with %1..%9 replaced by args (for std::string messages). */
inline std::string tb_format(const char *key, std::initializer_list<std::string> args)
{
	const std::string fmt = tb_text(key);
	std::string out;
	out.reserve(fmt.size() + 32);
	for (size_t i = 0; i < fmt.size(); ++i) {
		if (fmt[i] == '%' && i + 1 < fmt.size() && fmt[i + 1] >= '1' && fmt[i + 1] <= '9') {
			const size_t n = static_cast<size_t>(fmt[i + 1] - '1');
			if (n < args.size()) {
				out += *(args.begin() + n);
				++i;
				continue;
			}
		}
		out += fmt[i];
	}
	return out;
}

#if defined(QT_CORE_LIB)
#include <QString>
/* tb_text as QString (use .arg() for %1 placeholders). */
inline QString tbt(const char *key)
{
	return QString::fromUtf8(tb_text(key));
}
#endif
