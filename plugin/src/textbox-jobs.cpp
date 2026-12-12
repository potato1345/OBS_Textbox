/*
 * textbox-jobs.cpp — counter of running background jobs and the bounded
 * wait loop for obs_module_unload.
 */

#include "textbox-jobs.hpp"

#include <obs-module.h>

#include <chrono>
#include <thread>

namespace tb_jobs {

std::atomic<int> g_active = 0;

void wait_for_active_jobs()
{
	// The dock destructor already sets the cancel flags (WinHTTP requests are closed,
	// markitdown is ended, LLM retries are aborted) — so jobs normally end in < 1 s. The
	// upper limit only applies if a job hangs unexpectedly.
	if (g_active.load() <= 0)
		return;
	blog(LOG_INFO, "[textbox] Waiting for %d background job(s)", g_active.load());
	const auto start = std::chrono::steady_clock::now();
	while (g_active.load() > 0 && std::chrono::steady_clock::now() - start < std::chrono::seconds(30))
		std::this_thread::sleep_for(std::chrono::milliseconds(50));
	if (g_active.load() > 0)
		blog(LOG_WARNING, "[textbox] %d background job(s) still running at unload", g_active.load());
}

} // namespace tb_jobs
