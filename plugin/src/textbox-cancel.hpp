/*
 * textbox-cancel.hpp — thread-local cancel flags for import/AI background threads.
 *
 * A background thread sets up to two cancel flags via HttpCancelScope
 * (dock shutdown + import dialog closed); WinHTTP requests in this
 * thread (textbox-text-util.hpp: WinHttpCancelWatch) then abort immediately.
 *
 * Note: header-only, free of libobs, Qt and windows.h.
 */

#pragma once

#include <atomic>

namespace textbox_text {

// Cooperative cancel for synchronous WinHTTP calls (import/AI threads). The background
// thread sets up to two cancel flags via HttpCancelScope (e.g. dock shutdown + dialog
// closed); every WinHTTP request in this thread watches them via WinHttpCancelWatch.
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

// Sets the cancel flags of the current thread for the duration of the scope.
class HttpCancelScope {
public:
	HttpCancelScope(const std::atomic<bool> *a, const std::atomic<bool> *b = nullptr) : prev_(http_cancel_flags())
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
