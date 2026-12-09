/*
 * textbox-cancel.hpp — Thread-lokale Abbruch-Flags für Import-/AI-Hintergrund-Threads.
 *
 * Ein Hintergrund-Thread setzt per HttpCancelScope bis zu zwei Abbruch-Flags
 * (Dock-Shutdown + Import-Dialog geschlossen); WinHTTP-Anfragen in diesem
 * Thread (textbox-text-util.hpp: WinHttpCancelWatch) brechen dann sofort ab.
 *
 * Hinweis: Header-only, libobs-, Qt- und windows.h-frei.
 */

#pragma once

#include <atomic>

namespace textbox_text {

// Kooperativer Abbruch für synchrone WinHTTP-Aufrufe (Import-/AI-Threads).
// Der Hintergrund-Thread setzt per HttpCancelScope bis zu zwei Abbruch-Flags
// (z. B. Dock-Shutdown + Dialog geschlossen); jede WinHTTP-Anfrage in diesem
// Thread beobachtet sie über WinHttpCancelWatch.
struct HttpCancelFlags {
	const std::atomic<bool> *a = nullptr;
	const std::atomic<bool> *b = nullptr;
	bool any() const { return (a && a->load()) || (b && b->load()); }
	bool active() const { return a || b; }
};

inline HttpCancelFlags &http_cancel_flags()
{
	static thread_local HttpCancelFlags flags;
	return flags;
}

inline bool http_cancel_requested()
{
	return http_cancel_flags().any();
}

// Setzt die Abbruch-Flags des aktuellen Threads für die Dauer des Scopes.
class HttpCancelScope {
public:
	HttpCancelScope(const std::atomic<bool> *a, const std::atomic<bool> *b = nullptr)
		: prev_(http_cancel_flags())
	{
		http_cancel_flags() = HttpCancelFlags{a, b};
	}
	~HttpCancelScope() { http_cancel_flags() = prev_; }
	HttpCancelScope(const HttpCancelScope &) = delete;
	HttpCancelScope &operator=(const HttpCancelScope &) = delete;

private:
	HttpCancelFlags prev_;
};

} // namespace textbox_text
