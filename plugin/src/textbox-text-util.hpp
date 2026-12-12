/*
 * textbox-text-util.hpp — shared text and WinHTTP helpers.
 *
 * Purpose:
 *   - trim_str / utf8_casefold / is_ascii_space / split_char are shared by
 *     textbox-import.cpp and textbox-ai.cpp — kept here centrally as inline.
 *   - WinHttpHandle (RAII) and utf8_to_wide as well; only available under
 *     _WIN32 (windows.h + winhttp.h).
 *
 * Note: header-only, free of libobs and Qt; used by textbox-import, textbox-ai
 * and their standalone tests.
 */

#pragma once

#include "textbox-cancel.hpp"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace textbox_text {

inline bool is_ascii_space(unsigned char c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

// Trims ASCII whitespace and UTF-8 encoded NBSP (0xC2 0xA0) on both sides.
inline std::string trim_str(std::string_view sv)
{
	std::size_t start = 0;
	while (start < sv.size()) {
		if (is_ascii_space(static_cast<unsigned char>(sv[start]))) {
			++start;
		} else if (start + 1 < sv.size() && static_cast<unsigned char>(sv[start]) == 0xC2 &&
			   static_cast<unsigned char>(sv[start + 1]) == 0xA0) {
			start += 2;
		} else {
			break;
		}
	}

	std::size_t end = sv.size();
	while (end > start) {
		if (is_ascii_space(static_cast<unsigned char>(sv[end - 1]))) {
			--end;
		} else if (end >= start + 2 && static_cast<unsigned char>(sv[end - 2]) == 0xC2 &&
			   static_cast<unsigned char>(sv[end - 1]) == 0xA0) {
			end -= 2;
		} else {
			break;
		}
	}

	return std::string(sv.substr(start, end - start));
}

// ASCII casefold plus umlaut mapping (Ä/Ö/Ü -> ä/ö/ü); U+00D7 (×) stays.
inline std::string utf8_casefold(std::string_view sv)
{
	std::string out;
	out.reserve(sv.size());
	for (std::size_t i = 0; i < sv.size(); ++i) {
		const unsigned char c = static_cast<unsigned char>(sv[i]);
		if (c >= 'A' && c <= 'Z') {
			out.push_back(static_cast<char>(c + ('a' - 'A')));
		} else if (c == 0xC3 && i + 1 < sv.size()) {
			const unsigned char next = static_cast<unsigned char>(sv[i + 1]);
			// U+00C4 (Ä) -> U+00E4 (ä), U+00D6 (Ö) -> U+00F6 (ö), U+00DC (Ü) -> U+00FC (ü)
			if (next >= 0x80 && next <= 0x9E && next != 0x97) {
				out.push_back(static_cast<char>(0xC3));
				out.push_back(static_cast<char>(next + 0x20));
				++i;
			} else {
				out.push_back(sv[i]);
			}
		} else {
			out.push_back(sv[i]);
		}
	}
	return out;
}

// Splits at delim (empty input -> one empty element).
inline std::vector<std::string> split_char(std::string_view sv, char delim)
{
	std::vector<std::string> parts;
	std::size_t start = 0;
	while (true) {
		const std::size_t pos = sv.find(delim, start);
		if (pos == std::string_view::npos) {
			parts.emplace_back(sv.substr(start));
			break;
		}
		parts.emplace_back(sv.substr(start, pos - start));
		start = pos + 1;
	}
	return parts;
}

#ifdef _WIN32
// RAII helper for WinHTTP handles (session, connect, request).
struct WinHttpHandle {
	HINTERNET h = nullptr;
	WinHttpHandle() = default;
	explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
	~WinHttpHandle()
	{
		if (h)
			WinHttpCloseHandle(h);
	}
	WinHttpHandle(const WinHttpHandle &) = delete;
	WinHttpHandle &operator=(const WinHttpHandle &) = delete;
	operator HINTERNET() const { return h; }
	explicit operator bool() const { return h != nullptr; }
};

inline std::wstring utf8_to_wide(std::string_view sv)
{
	if (sv.empty())
		return {};
	const int len = MultiByteToWideChar(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), nullptr, 0);
	if (len <= 0)
		return {};
	std::wstring out(static_cast<std::size_t>(len), L'\0');
	MultiByteToWideChar(CP_UTF8, 0, sv.data(), static_cast<int>(sv.size()), out.data(), len);
	return out;
}
#endif

#ifdef _WIN32
// Watches the cancel flags during a synchronous WinHTTP request. On cancel a watch thread
// closes the request handle — according to the WinHTTP docs this aborts running
// synchronous calls (send/receive/read) immediately. The handle then no longer belongs to
// the caller: the destructor sets request.h = nullptr so it is not closed twice. The
// watch must be declared AFTER the request handle (so it is destroyed before it).
class WinHttpCancelWatch {
public:
	explicit WinHttpCancelWatch(WinHttpHandle &request) : request_(request), flags_(http_cancel_flags())
	{
		if (!flags_.active() || !request_.h)
			return;
		thread_ = std::thread([this]() {
			std::unique_lock<std::mutex> lk(m_);
			while (!done_) {
				if (flags_.any()) {
					WinHttpCloseHandle(request_.h);
					closed_ = true;
					return;
				}
				cv_.wait_for(lk, std::chrono::milliseconds(50));
			}
		});
	}
	~WinHttpCancelWatch()
	{
		{
			std::lock_guard<std::mutex> lk(m_);
			done_ = true;
		}
		cv_.notify_all();
		if (thread_.joinable())
			thread_.join();
		if (closed_)
			request_.h = nullptr; // closed by the watch -> no second close
	}
	bool cancelled() const { return flags_.any(); }
	WinHttpCancelWatch(const WinHttpCancelWatch &) = delete;
	WinHttpCancelWatch &operator=(const WinHttpCancelWatch &) = delete;

private:
	WinHttpHandle &request_;
	HttpCancelFlags flags_;
	std::mutex m_;
	std::condition_variable cv_;
	bool done_ = false;
	bool closed_ = false;
	std::thread thread_;
};
#endif

} // namespace textbox_text
