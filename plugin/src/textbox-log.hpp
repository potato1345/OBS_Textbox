/*
 * textbox-log.hpp — central debug log helpers of the Textbox OBS plugin (v3, plugin/).
 *
 * Purpose:
 *   - tb_log(msg): verbose diagnostic lines (per field, per HTTP header or similar).
 *     Only written when the environment variable TEXTBOX_DEBUG=1 is set.
 *   - Normal lifecycle events (plugin load/unload, dock registered, state
 *     loaded/saved, import, scene push, source migration) are ALWAYS logged
 *     directly by the calling files via blog(LOG_INFO, "[textbox] ...").
 *
 * Interplay / limitations:
 *   - Requires libobs (blog). It may therefore ONLY be used in translation units
 *     that are linked exclusively into the plugin module (plugin-main.cpp,
 *     textbox-dock.cpp, textbox-scene.cpp).
 *   - The Qt/OBS-free test targets (textbox-tests, -import-, -ai-, -textfmt-,
 *     -icons-, -render-tests) do not link libobs; the files compiled there
 *     (textbox-state/import/ai/html/render.cpp and all headers) must NOT
 *     include this header.
 *   - The header is header-only and does not need to be listed in CMakeLists.txt.
 */

#pragma once

#include <obs.h>

#include <cstdlib>
#include <cstring>
#include <string>

/*
 * Returns true if TEXTBOX_DEBUG=1 is set in the environment.
 * The variable is read on the first call and cached afterwards (function-local
 * static → thread-safe initialization since C++11). Changes to the environment
 * at runtime are deliberately ignored; OBS must be started with the variable set.
 */
inline bool TextboxDebugEnabled()
{
	static const bool enabled = [] {
#ifdef _MSC_VER
		// MSVC marks getenv as unsafe (C4996, an error with /WX) → _dupenv_s is the safe
		// getenv equivalent; the buffer must be freed.
		char *value = nullptr;
		size_t len = 0;
		bool on = _dupenv_s(&value, &len, "TEXTBOX_DEBUG") == 0 && value != nullptr &&
			  std::strcmp(value, "1") == 0;
		std::free(value);
		return on;
#else
		const char *value = std::getenv("TEXTBOX_DEBUG");
		return value != nullptr && std::strcmp(value, "1") == 0;
#endif
	}();
	return enabled;
}

/*
 * Verbose debug line with the prefix "[textbox]" in the OBS log — only with TEXTBOX_DEBUG=1.
 * Without the variable set the call is just a bool check (no side effect).
 * Note: build the string at the call site as cheaply as possible, since it is
 * constructed even when debug is disabled.
 */
inline void tb_log(const std::string &msg)
{
	if (TextboxDebugEnabled())
		blog(LOG_INFO, "[textbox] %s", msg.c_str());
}
