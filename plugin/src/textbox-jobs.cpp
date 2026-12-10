/*
 * textbox-jobs.cpp — Zaehler laufender Hintergrund-Jobs und die begrenzte
 * Warteschleife fuer obs_module_unload.
 */

#include "textbox-jobs.hpp"

#include <obs-module.h>

#include <chrono>
#include <thread>

namespace tb_jobs {

std::atomic<int> g_active = 0;

void wait_for_active_jobs()
{
	// Die Abbruch-Flags setzt bereits der Dock-Destruktor (WinHTTP-Requests
	// werden geschlossen, markitdown beendet, LLM-Retries abgebrochen) — Jobs
	// enden daher normalerweise in < 1 s. Die Obergrenze greift nur, falls
	// ein Job unerwartet hängt.
	if (g_active.load() <= 0)
		return;
	blog(LOG_INFO, "[textbox] Warte auf %d Hintergrund-Job(s)", g_active.load());
	const auto start = std::chrono::steady_clock::now();
	while (g_active.load() > 0 && std::chrono::steady_clock::now() - start < std::chrono::seconds(30))
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	if (g_active.load() > 0)
		blog(LOG_WARNING, "[textbox] %d Hintergrund-Job(s) laufen noch beim Entladen", g_active.load());
}

} // namespace tb_jobs
