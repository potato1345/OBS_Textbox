/*
 * textbox-ai.cpp — Implementierung der KI- und Offline-Dokument-Analyse (v3).
 *
 * Zweck:
 *   - Ruft markitdown als Python-Subprozess auf, um Text aus PDF/Word/Bild-Dateien zu extrahieren.
 *   - Spricht die Anbieter (OpenRouter, Anthropic, Gemini, Ollama, Strata, OpenAI-kompatibel)
 *     über WinHTTP an, wählt bei Bedarf kostenlose OpenRouter-Modelle und steuert Wiederholungen.
 *   - Säubert und parst JSON-Modellausgaben robust aus Markdown-Umgebungen.
 *   - Bietet einen deterministischen Regex-Offline-Parser bei Ausfall der KI-Schnittstelle.
 *   - Gleicht Nummern mit der Referenzdatei ab und ergänzt offizielle Titel.
 *
 * Hinweis: Qt- und libobs-frei; wird auch in Standalone-Tests (test-textbox-ai) verwendet.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-ai.hpp"
#include "textbox-text-util.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <thread>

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

namespace textbox_ai {

namespace {

// Text-Helfer und WinHTTP-RAII aus textbox-text-util.hpp — waren hier und in
// textbox-import.cpp identisch kopiert.
using textbox_text::is_ascii_space;
using textbox_text::split_char;
using textbox_text::trim_str;
using textbox_text::utf8_casefold;
#ifdef _WIN32
using textbox_text::utf8_to_wide;
using textbox_text::WinHttpHandle;
#endif

std::string strip_leading_commas_spaces(std::string_view sv)
{
	std::size_t pos = 0;
	while (pos < sv.size()) {
		const unsigned char c = static_cast<unsigned char>(sv[pos]);
		if (c == ',' || is_ascii_space(c)) {
			++pos;
		} else if (pos + 1 < sv.size() && c == 0xC2 && static_cast<unsigned char>(sv[pos + 1]) == 0xA0) {
			pos += 2;
		} else {
			break;
		}
	}
	return trim_str(sv.substr(pos));
}

std::string strip_trailing_commas_spaces(std::string_view sv)
{
	std::size_t end = sv.size();
	while (end > 0) {
		const unsigned char c = static_cast<unsigned char>(sv[end - 1]);
		if (c == ',' || is_ascii_space(c)) {
			--end;
		} else if (end >= 2 && static_cast<unsigned char>(sv[end - 2]) == 0xC2 && c == 0xA0) {
			end -= 2;
		} else {
			break;
		}
	}
	return trim_str(sv.substr(0, end));
}

// Liest eine Datei als UTF-8-Bytes (leerer String bei Fehler).
std::string read_file_utf8(const std::string &path)
{
	if (path.empty())
		return "";
	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(path);
	if (!std::filesystem::exists(fsp, ec) || ec)
		return "";
	std::ifstream in(fsp, std::ios::binary);
	if (!in.is_open())
		return "";
	std::ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

#ifdef _WIN32

// Maskiert ein Argument für Win32 CreateProcessW (Backslashes vor " und am Ende verdoppeln, " als \").
std::wstring quote_win32_arg(const std::wstring &arg)
{
	std::wstring out;
	out.push_back(L'"');
	std::size_t bs_count = 0;
	for (wchar_t ch : arg) {
		if (ch == L'\\') {
			++bs_count;
		} else if (ch == L'"') {
			out.append(bs_count * 2 + 1, L'\\');
			out.push_back(L'"');
			bs_count = 0;
		} else {
			if (bs_count > 0) {
				out.append(bs_count, L'\\');
				bs_count = 0;
			}
			out.push_back(ch);
		}
	}
	if (bs_count > 0)
		out.append(bs_count * 2, L'\\');
	out.push_back(L'"');
	return out;
}

struct HttpResp {
	DWORD status = 0;
	std::string body;
	std::string net_err;
	unsigned long net_code = 0; // GetLastError() des fehlgeschlagenen WinHTTP-Aufrufs
	bool cancelled = false;
};

HttpResp winhttp_call(const HttpRequestSpec &spec)
{
	HttpResp result;
	const std::wstring wurl = utf8_to_wide(spec.url);
	URL_COMPONENTS uc{};
	uc.dwStructSize = sizeof(uc);
	wchar_t host_buf[256]{};
	wchar_t path_buf[2048]{};
	wchar_t extra_buf[1024]{};
	uc.lpszHostName = host_buf;
	uc.dwHostNameLength = static_cast<DWORD>(std::size(host_buf));
	uc.lpszUrlPath = path_buf;
	uc.dwUrlPathLength = static_cast<DWORD>(std::size(path_buf));
	uc.lpszExtraInfo = extra_buf;
	uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extra_buf));

	if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
		result.net_err = "Ungültige URL: " + spec.url;
		result.net_code = GetLastError();
		return result;
	}

	// Lokale Server nie über einen System-Proxy ansprechen: der kennt 127.0.0.1 nicht.
	const DWORD access = is_local_url(spec.url) ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
	WinHttpHandle session(
		WinHttpOpen(L"OBS-Textbox/1.0", access, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session) {
		result.net_code = GetLastError();
		result.net_err = "WinHttpOpen fehlgeschlagen (" + std::to_string(result.net_code) + ")";
		return result;
	}

	WinHttpSetTimeouts(session, 10000, 15000, 30000, spec.timeout_ms);

	const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
	const std::wstring path =
		std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength) + std::wstring(uc.lpszExtraInfo, uc.dwExtraInfoLength);
	WinHttpHandle connect(WinHttpConnect(session, host.c_str(), uc.nPort, 0));
	if (!connect) {
		result.net_code = GetLastError();
		result.net_err = "WinHttpConnect fehlgeschlagen (" + std::to_string(result.net_code) + ")";
		return result;
	}

	const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
	const std::wstring wmethod = utf8_to_wide(spec.method);
	WinHttpHandle request(WinHttpOpenRequest(connect, wmethod.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
						 WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
	if (!request) {
		result.net_code = GetLastError();
		result.net_err = "WinHttpOpenRequest fehlgeschlagen (" + std::to_string(result.net_code) + ")";
		return result;
	}
	// Abbruch (Dialog zu / Dock-Shutdown) schliesst den Request sofort.
	if (textbox_text::http_cancel_requested()) {
		result.net_err = "Abgebrochen";
		result.cancelled = true;
		return result;
	}
	textbox_text::WinHttpCancelWatch cancel_watch(request);

	std::wstring headers;
	for (const auto &h : spec.headers)
		headers += utf8_to_wide(h.first) + L": " + utf8_to_wide(h.second) + L"\r\n";
	LPCWSTR hdr_ptr = headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str();
	DWORD hdr_len = headers.empty() ? 0 : static_cast<DWORD>(headers.size());
	LPVOID body_ptr = spec.body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char *>(spec.body.data());
	DWORD body_len = static_cast<DWORD>(spec.body.size());

	if (!WinHttpSendRequest(request, hdr_ptr, hdr_len, body_ptr, body_len, body_len, 0) ||
	    !WinHttpReceiveResponse(request, nullptr)) {
		result.net_code = GetLastError();
		result.cancelled = cancel_watch.cancelled();
		result.net_err = result.cancelled ? std::string("Abgebrochen")
						  : "Netzwerkfehler/Timeout (" + std::to_string(result.net_code) + ")";
		return result;
	}
	if (cancel_watch.cancelled()) {
		result.net_err = "Abgebrochen";
		result.cancelled = true;
		return result;
	}

	DWORD status_code = 0;
	DWORD status_size = sizeof(status_code);
	WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);
	result.status = status_code;

	while (true) {
		DWORD avail = 0;
		if (cancel_watch.cancelled()) {
			result.net_err = "Abgebrochen";
			result.cancelled = true;
			break;
		}
		if (!WinHttpQueryDataAvailable(request, &avail) || avail == 0)
			break;
		std::string chunk(avail, '\0');
		DWORD read = 0;
		if (!WinHttpReadData(request, chunk.data(), avail, &read))
			break;
		chunk.resize(read);
		result.body.append(chunk);
	}

	return result;
}

#endif // _WIN32

} // namespace

// Durchsucht bekannte Windows-Pfade nach einem vorhandenen Python-Interpreter
// (Fallback, wenn der Gear-Pfad leer oder ungültig ist).
// Reihenfolge: py.exe (System, LOCALAPPDATA), Python 3.14-3.10 (Program Files,
// LOCALAPPDATA), PATH.
std::string detect_python_exe()
{
#ifdef _WIN32
	// 1. C:/Windows/py.exe
	{
		const std::filesystem::path p = L"C:/Windows/py.exe";
		std::error_code ec;
		if (std::filesystem::exists(p, ec))
			return p.string();
	}

	// 2. %LOCALAPPDATA%/Microsoft/WindowsApps/py.exe
	{
		wchar_t buf[MAX_PATH];
		DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
		if (len > 0 && len < MAX_PATH) {
			const std::filesystem::path p = std::wstring(buf) + L"\\Microsoft\\WindowsApps\\py.exe";
			std::error_code ec;
			if (std::filesystem::exists(p, ec))
				return p.string();
		}
	}

	// 3. C:/Program Files/Python3{14..10}/python.exe
	// 4. %LOCALAPPDATA%/Programs/Python/Python3{14..10}/python.exe
	{
		wchar_t localappdata[MAX_PATH];
		DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", localappdata, MAX_PATH);
		const std::wstring lappd = (len > 0 && len < MAX_PATH) ? std::wstring(localappdata) : L"";

		for (int ver = 314; ver >= 310; --ver) {
			const std::wstring ver_str = std::to_wstring(ver);
			// Program Files
			{
				const std::filesystem::path p = L"C:/Program Files/Python" + ver_str + L"/python.exe";
				std::error_code ec;
				if (std::filesystem::exists(p, ec))
					return p.string();
			}
			// LOCALAPPDATA
			if (!lappd.empty()) {
				const std::filesystem::path p =
					lappd + L"\\Programs\\Python\\Python" + ver_str + L"\\python.exe";
				std::error_code ec;
				if (std::filesystem::exists(p, ec))
					return p.string();
			}
		}
	}

	// 5. SearchPathW — PATH-Fallback (inkl. Store-Alias python.exe)
	{
		wchar_t buf[MAX_PATH];
		DWORD ret = SearchPathW(nullptr, L"python.exe", nullptr, MAX_PATH, buf, nullptr);
		if (ret > 0 && ret < MAX_PATH) {
			std::error_code ec;
			const std::filesystem::path p = std::wstring(buf);
			if (std::filesystem::exists(p, ec))
				return p.string();
		}
	}

	return "";
#else
	return "";
#endif
}

std::string read_key_file(const std::string &path, const std::vector<std::string> &names, std::string &err)
{
	err.clear();
	if (trim_str(path).empty()) {
		err = "Kein Pfad zur API-Key-Datei angegeben.";
		return "";
	}

	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(path);
	if (!std::filesystem::exists(fsp, ec) || ec) {
		err = "API-Key-Datei nicht gefunden: " + path;
		return "";
	}

	std::ifstream in(fsp, std::ios::binary);
	if (!in.is_open()) {
		err = "API-Key-Datei konnte nicht geöffnet werden: " + path;
		return "";
	}

	std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::string_view sv(content);
	if (sv.size() >= 3 && static_cast<unsigned char>(sv[0]) == 0xEF && static_cast<unsigned char>(sv[1]) == 0xBB &&
	    static_cast<unsigned char>(sv[2]) == 0xBF) {
		sv.remove_prefix(3);
	}

	std::map<std::string, std::string> assigned;
	std::vector<std::string> bare_lines;
	for (const auto &raw_line : split_char(sv, '\n')) {
		const std::string line = trim_str(raw_line);
		if (line.empty() || line[0] == '#')
			continue;

		const std::size_t eq_pos = line.find('=');
		if (eq_pos == std::string::npos) {
			bare_lines.push_back(line);
			continue;
		}

		std::string key = trim_str(std::string_view(line).substr(0, eq_pos));
		if (key.rfind("export ", 0) == 0)
			key = trim_str(std::string_view(key).substr(7));
		std::string val = trim_str(std::string_view(line).substr(eq_pos + 1));
		while (val.size() >= 2 &&
		       ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
			val = trim_str(std::string_view(val).substr(1, val.size() - 2));
		}
		if (!val.empty() && assigned.find(key) == assigned.end())
			assigned[key] = val;
	}

	for (const auto &n : names) {
		auto it = assigned.find(n);
		if (it != assigned.end())
			return it->second;
	}
	if (auto it = assigned.find("API_KEY"); it != assigned.end())
		return it->second;
	// Eine Datei, die nur den Key enthält (eine Zeile ohne '='), ist auch zulässig.
	if (assigned.empty() && bare_lines.size() == 1 && bare_lines[0].find(' ') == std::string::npos)
		return bare_lines[0];

	err = "Kein " + (names.empty() ? std::string("API_KEY") : names.front()) + " in Datei gefunden.";
	return "";
}

std::string read_env_key(const std::string &env_file_path, std::string &err)
{
	return read_key_file(env_file_path, {"OPENROUTER_API_KEY"}, err);
}

std::string env_lookup_default(const char *name)
{
	if (!name || !*name)
		return "";
#ifdef _WIN32
	const std::wstring wname = utf8_to_wide(name);
	const DWORD needed = GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
	if (needed == 0)
		return "";
	std::wstring buf(needed, L'\0');
	const DWORD got = GetEnvironmentVariableW(wname.c_str(), buf.data(), needed);
	if (got == 0 || got >= needed)
		return "";
	buf.resize(got);
	const int len = WideCharToMultiByte(CP_UTF8, 0, buf.c_str(), static_cast<int>(buf.size()), nullptr, 0, nullptr,
					    nullptr);
	std::string out(static_cast<std::size_t>(len > 0 ? len : 0), '\0');
	if (len > 0)
		WideCharToMultiByte(CP_UTF8, 0, buf.c_str(), static_cast<int>(buf.size()), out.data(), len, nullptr,
				    nullptr);
	return trim_str(out);
#else
	const char *v = std::getenv(name);
	return v ? trim_str(v) : std::string();
#endif
}

// ---- Anbieter-Tabelle ------------------------------------------------------

const std::vector<ProviderInfo> &providers()
{
	// Standard: neuester DeepSeek-V4.1-Flash-Stand, direkt von DeepSeek bedient (OpenRouter
	// /api/v1/models, 11.12.2026: $0.045 / $0.25 pro 1M Tokens). Das undatierte
	// deepseek-v4.1-flash schwankt mit dem jeweils billigsten Fremd-Anbieter im Preis.
	static const std::vector<ProviderInfo> kProviders = {
		{"openrouter",
		 "OpenRouter",
		 "https://openrouter.ai/api/v1",
		 ApiFormat::OpenAiChat,
		 AuthStyle::Bearer,
		 true,
		 true,
		 false,
		 false,
		 "OPENROUTER_API_KEY",
		 nullptr,
		 "OPENROUTER_API_KEY",
		 "",
		 "deepseek/deepseek-v4.1-flash-1017",
		 {"deepseek/deepseek-v4.1-flash-1017", "deepseek/deepseek-v4.1-flash", "deepseek/deepseek-v4-flash",
		  "~deepseek/deepseek-flash-latest", kModelAutoFree, nullptr}},
		{"anthropic",
		 "Anthropic (Claude)",
		 "https://api.anthropic.com/v1",
		 ApiFormat::AnthropicMessages,
		 AuthStyle::XApiKey,
		 true,
		 true,
		 false,
		 false,
		 "ANTHROPIC_API_KEY",
		 nullptr,
		 "ANTHROPIC_API_KEY",
		 "",
		 "claude-haiku-5-5",
		 {"claude-haiku-5-5", "claude-sonnet-5-5", "claude-opus-5-5", nullptr, nullptr, nullptr}},
		// Gemini über den OpenAI-kompatiblen Endpunkt: gleiches Format wie OpenRouter.
		{"gemini",
		 "Google Gemini",
		 "https://generativelanguage.googleapis.com/v1beta/openai",
		 ApiFormat::OpenAiChat,
		 AuthStyle::Bearer,
		 true,
		 true,
		 false,
		 false,
		 "GEMINI_API_KEY",
		 "GOOGLE_API_KEY",
		 "GEMINI_API_KEY",
		 "",
		 "gemini-3.5-flash-lite",
		 {"gemini-3.5-flash-lite", "gemini-3.8-flash", nullptr, nullptr, nullptr, nullptr}},
		{"ollama",
		 "Ollama (lokal)",
		 "http://127.0.0.1:11434/v1",
		 ApiFormat::OpenAiChat,
		 AuthStyle::None,
		 false,
		 false,
		 true,
		 true,
		 nullptr,
		 nullptr,
		 nullptr,
		 "Ollama-App öffnen oder „ollama serve“ starten; Modelle mit „ollama pull <modell>“ laden.",
		 "",
		 {"llama3.2", "qwen2.5:7b", "gemma3", "mistral", nullptr, nullptr}},
		{"strata",
		 "Strata (lokal)",
		 "http://127.0.0.1:8080/v1",
		 ApiFormat::OpenAiChat,
		 AuthStyle::Bearer,
		 false,
		 true,
		 true,
		 true,
		 nullptr,
		 nullptr,
		 "STRATA_API_KEY",
		 "Strata-App starten oder „strata launch“ ausführen (das Modell braucht eine Weile zum Laden).",
		 "",
		 {"strata", nullptr, nullptr, nullptr, nullptr, nullptr}},
		{"openai_compat",
		 "OpenAI-kompatibel (eigene URL)",
		 "http://localhost:1234/v1",
		 ApiFormat::OpenAiChat,
		 AuthStyle::Bearer,
		 false,
		 true,
		 true,
		 true,
		 "OPENAI_API_KEY",
		 nullptr,
		 "OPENAI_API_KEY",
		 "Server starten (LM Studio: Entwickler › Server starten; llama.cpp: llama-server; vLLM: vllm serve) "
		 "und die Basis-URL prüfen.",
		 "",
		 {nullptr, nullptr, nullptr, nullptr, nullptr, nullptr}},
	};
	return kProviders;
}

const ProviderInfo *find_provider(const std::string &id)
{
	for (const auto &p : providers()) {
		if (id == p.id)
			return &p;
	}
	return nullptr;
}

const ProviderInfo &provider_or_default(const std::string &id)
{
	const ProviderInfo *p = find_provider(trim_str(id));
	return p ? *p : providers().front();
}

std::string effective_base_url(const ProviderInfo &info, const std::string &base_url)
{
	std::string u = trim_str(base_url);
	if (u.empty())
		u = info.default_base_url;
	while (!u.empty() && u.back() == '/')
		u.pop_back();
	return u;
}

std::string effective_model(const ProviderInfo &info, const std::string &model)
{
	const std::string m = trim_str(model);
	return m.empty() ? std::string(info.default_model) : m;
}

namespace {

// Host-Teil einer URL in Kleinbuchstaben (ohne Port, IPv6 ohne Klammern).
std::string url_host(const std::string &url)
{
	std::size_t start = url.find("://");
	start = (start == std::string::npos) ? 0 : start + 3;
	std::size_t end = url.find_first_of("/?#", start);
	std::string host = url.substr(start, end == std::string::npos ? std::string::npos : end - start);
	if (const std::size_t at = host.rfind('@'); at != std::string::npos)
		host.erase(0, at + 1);
	if (!host.empty() && host.front() == '[') {
		const std::size_t close = host.find(']');
		host = host.substr(1, close == std::string::npos ? std::string::npos : close - 1);
	} else if (const std::size_t colon = host.rfind(':'); colon != std::string::npos) {
		host.erase(colon);
	}
	for (auto &c : host)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return host;
}

// Host mit Port für Meldungen ("127.0.0.1:8080").
std::string url_authority(const std::string &url)
{
	std::size_t start = url.find("://");
	start = (start == std::string::npos) ? 0 : start + 3;
	std::size_t end = url.find_first_of("/?#", start);
	return url.substr(start, end == std::string::npos ? std::string::npos : end - start);
}

bool is_openai_host(const std::string &url)
{
	const std::string h = url_host(url);
	return h == "api.openai.com";
}

bool is_openrouter(const ProviderInfo &info)
{
	return std::string_view(info.id) == "openrouter";
}

// Fehlermeldung des Servers aus den gängigen Formen (OpenAI/OpenRouter
// {"error":{"message"}}, Anthropic {"type":"error","error":{...}}, Gemini
// [{"error":{...}}], Ollama {"error":"..."}, FastAPI {"detail":"..."}).
std::string server_error_message(const std::string &body)
{
	nlohmann::json j = nlohmann::json::parse(body, nullptr, false);
	if (j.is_array() && !j.empty())
		j = j[0];
	if (!j.is_object())
		return "";
	auto str_of = [](const nlohmann::json &v) -> std::string {
		return v.is_string() ? v.get<std::string>() : "";
	};
	if (j.contains("error")) {
		const auto &e = j["error"];
		if (e.is_string())
			return str_of(e);
		if (e.is_object() && e.contains("message"))
			return str_of(e["message"]);
	}
	if (j.contains("message"))
		return str_of(j["message"]);
	if (j.contains("detail"))
		return str_of(j["detail"]);
	return "";
}

std::string server_error_type(const std::string &body)
{
	nlohmann::json j = nlohmann::json::parse(body, nullptr, false);
	if (j.is_array() && !j.empty())
		j = j[0];
	if (j.is_object() && j.contains("error") && j["error"].is_object()) {
		const auto &e = j["error"];
		for (const char *k : {"type", "code", "status"}) {
			if (e.contains(k) && e[k].is_string())
				return e[k].get<std::string>();
		}
	}
	return "";
}

std::string shorten(std::string s, std::size_t max_len)
{
	for (auto &c : s) {
		if (c == '\n' || c == '\r' || c == '\t')
			c = ' ';
	}
	s = trim_str(s);
	if (s.size() > max_len) {
		std::size_t cut = max_len;
		// Nicht mitten in einer UTF-8-Sequenz schneiden.
		while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
			--cut;
		s = s.substr(0, cut) + "…";
	}
	return s;
}

bool mentions_missing_model(const std::string &msg_lower)
{
	if (msg_lower.find("model") == std::string::npos && msg_lower.find("modell") == std::string::npos)
		return false;
	for (const char *k : {"not found", "not a valid", "does not exist", "invalid model", "unknown model",
			      "no such model", "not available", "nicht gefunden", "is not supported", "no endpoints"}) {
		if (msg_lower.find(k) != std::string::npos)
			return true;
	}
	return false;
}

std::string json_number_or_string(const nlohmann::json &v, double &out)
{
	if (v.is_number()) {
		out = v.get<double>();
		return "ok";
	}
	if (v.is_string()) {
		const std::string s = v.get<std::string>();
		char *end = nullptr;
		const double d = std::strtod(s.c_str(), &end);
		if (end && end != s.c_str()) {
			out = d;
			return "ok";
		}
	}
	return "";
}

std::string format_usd(double v)
{
	char buf[32];
	std::snprintf(buf, sizeof(buf), "%.3f", v);
	std::string s(buf);
	// Auf mindestens zwei Nachkommastellen kürzen: 0.050 -> 0.05, 0.045 bleibt.
	const std::size_t dot = s.find('.');
	while (dot != std::string::npos && s.size() > dot + 3 && s.back() == '0')
		s.pop_back();
	return "$" + s;
}

} // namespace

bool is_local_url(const std::string &url)
{
	const std::string h = url_host(url);
	return h == "localhost" || h == "::1" || h.rfind("127.", 0) == 0 || h == "0.0.0.0";
}

HttpRequestSpec build_chat_request(const ProviderInfo &info, const AiConnection &conn, const std::string &system_prompt,
				   const std::string &user_text, int max_tokens, bool disable_reasoning)
{
	HttpRequestSpec r;
	r.method = "POST";
	const std::string base = effective_base_url(info, conn.base_url);
	const std::string key = trim_str(conn.api_key);
	const std::string model = effective_model(info, conn.model);
	r.headers.emplace_back("Content-Type", "application/json");
	// Lokale Modelle sind deutlich langsamer (Strata: wenige Tokens/s).
	r.timeout_ms = info.local || is_local_url(base) ? 600000 : 180000;

	if (info.format == ApiFormat::AnthropicMessages) {
		r.url = base + "/messages";
		if (!key.empty())
			r.headers.emplace_back("x-api-key", key);
		// 2026-10-21 lehnt temperature ab; das Modell-Default ist für JSON-Extraktion ausreichend.
		r.headers.emplace_back("anthropic-version", "2026-10-21");
		nlohmann::json body = {
			{"model", model},
			{"max_tokens", max_tokens},
			{"system", system_prompt},
			{"messages", nlohmann::json::array({{{"role", "user"}, {"content", user_text}}})},
		};
		r.body = body.dump();
		return r;
	}

	r.url = base + "/chat/completions";
	if (!key.empty() && info.auth != AuthStyle::None)
		r.headers.emplace_back("Authorization", "Bearer " + key);
	if (is_openrouter(info)) {
		r.headers.emplace_back("HTTP-Referer", "http://localhost");
		r.headers.emplace_back("X-Title", "OBS-Textbox");
	}
	nlohmann::json body = {
		{"model", model},
		{"messages", nlohmann::json::array({
				     {{"role", "system"}, {"content", system_prompt}},
				     {{"role", "user"}, {"content", user_text}},
			     })},
	};
	// api.openai.com: aktuelle Modelle akzeptieren nur temperature 1 und
	// max_completion_tokens; alle anderen Server erwarten max_tokens.
	if (is_openai_host(base)) {
		body["max_completion_tokens"] = max_tokens;
	} else {
		body["temperature"] = 0;
		body["max_tokens"] = max_tokens;
	}
	if (disable_reasoning && is_openrouter(info))
		body["reasoning"] = {{"enabled", false}};
	r.body = body.dump();
	return r;
}

HttpRequestSpec build_models_request(const ProviderInfo &info, const AiConnection &conn)
{
	HttpRequestSpec r;
	r.method = "GET";
	r.timeout_ms = 30000;
	const std::string base = effective_base_url(info, conn.base_url);
	const std::string key = trim_str(conn.api_key);
	if (info.format == ApiFormat::AnthropicMessages) {
		r.url = base + "/models?limit=100";
		if (!key.empty())
			r.headers.emplace_back("x-api-key", key);
		r.headers.emplace_back("anthropic-version", "2026-10-21");
		return r;
	}
	r.url = base + "/models";
	if (!key.empty() && info.auth != AuthStyle::None)
		r.headers.emplace_back("Authorization", "Bearer " + key);
	return r;
}

ChatReply parse_chat_response(const ProviderInfo &info, const std::string &body)
{
	const nlohmann::json d = nlohmann::json::parse(body, nullptr, false);
	if (!d.is_object())
		throw std::runtime_error("Ungültige Server-Antwort (kein JSON).");

	ChatReply reply;
	if (d.contains("model") && d["model"].is_string())
		reply.model = d["model"].get<std::string>();

	if (info.format == ApiFormat::AnthropicMessages) {
		if (d.contains("content") && d["content"].is_array()) {
			for (const auto &b : d["content"]) {
				// Denk-Blöcke (type "thinking") überspringen, nur Text zählt.
				if (b.is_object() && b.value("type", "") == "text" && b.contains("text") &&
				    b["text"].is_string())
					reply.content += b["text"].get<std::string>();
			}
		}
		if (d.contains("stop_reason") && d["stop_reason"].is_string())
			reply.finish_reason = d["stop_reason"].get<std::string>();
	} else if (d.contains("choices") && d["choices"].is_array() && !d["choices"].empty()) {
		const auto &c0 = d["choices"][0];
		if (c0.is_object()) {
			if (c0.contains("finish_reason") && c0["finish_reason"].is_string())
				reply.finish_reason = c0["finish_reason"].get<std::string>();
			if (c0.contains("message") && c0["message"].is_object() && c0["message"].contains("content")) {
				const auto &content = c0["message"]["content"];
				if (content.is_string()) {
					reply.content = content.get<std::string>();
				} else if (content.is_array()) {
					// Manche Server liefern Inhalts-Teile [{type:text,text:…}].
					for (const auto &part : content) {
						if (part.is_object() && part.contains("text") &&
						    part["text"].is_string())
							reply.content += part["text"].get<std::string>();
					}
				}
			}
		}
	} else if (d.contains("message") && d["message"].is_object() && d["message"].contains("content") &&
		   d["message"]["content"].is_string()) {
		// Ollama /api/chat (falls jemand die native Basis-URL einträgt).
		reply.content = d["message"]["content"].get<std::string>();
	}

	reply.content = trim_str(reply.content);
	if (reply.content.empty()) {
		if (reply.finish_reason == "length" || reply.finish_reason == "max_tokens")
			throw std::runtime_error("Antwort abgeschnitten (Token-Limit erreicht), bevor Text kam.");
		throw std::runtime_error("Leere Antwort vom Modell erhalten.");
	}
	return reply;
}

std::vector<ModelInfo> parse_models_response(const std::string &body)
{
	const nlohmann::json d = nlohmann::json::parse(body, nullptr, false);
	const nlohmann::json *list = nullptr;
	if (d.is_array()) {
		list = &d;
	} else if (d.is_object()) {
		if (d.contains("data") && d["data"].is_array())
			list = &d["data"];
		else if (d.contains("models") && d["models"].is_array())
			list = &d["models"];
	}
	if (!list)
		throw std::runtime_error("Ungültige Modell-Liste vom Server (kein JSON mit data/models).");

	std::vector<ModelInfo> out;
	for (const auto &m : *list) {
		ModelInfo mi;
		if (m.is_string()) {
			mi.id = m.get<std::string>();
		} else if (m.is_object()) {
			for (const char *k : {"id", "model", "name"}) {
				if (m.contains(k) && m[k].is_string() && !m[k].get<std::string>().empty()) {
					mi.id = m[k].get<std::string>();
					break;
				}
			}
			for (const char *k : {"display_name", "displayName", "name"}) {
				if (m.contains(k) && m[k].is_string()) {
					mi.name = m[k].get<std::string>();
					break;
				}
			}
			if (m.contains("pricing") && m["pricing"].is_object()) {
				const auto &pr = m["pricing"];
				double v = 0;
				if (pr.contains("prompt") && !json_number_or_string(pr["prompt"], v).empty())
					mi.price_in = v * 1e6;
				if (pr.contains("completion") && !json_number_or_string(pr["completion"], v).empty())
					mi.price_out = v * 1e6;
			}
			for (const char *k : {"context_length", "max_input_tokens", "inputTokenLimit"}) {
				if (m.contains(k) && m[k].is_number_integer()) {
					mi.context = m[k].get<std::int64_t>();
					break;
				}
			}
		}
		// Gemini meldet "models/gemini-…", die Chat-API erwartet die ID ohne Präfix.
		if (mi.id.rfind("models/", 0) == 0)
			mi.id.erase(0, 7);
		if (mi.name == mi.id || mi.name.rfind("models/", 0) == 0)
			mi.name.clear();
		if (!mi.id.empty())
			out.push_back(std::move(mi));
	}
	return out;
}

std::string format_model_price(const ModelInfo &m)
{
	if (m.price_in < 0 || m.price_out < 0)
		return "";
	if (m.price_in == 0 && m.price_out == 0)
		return "kostenlos";
	return format_usd(m.price_in) + " / " + format_usd(m.price_out) + " pro 1M Tokens";
}

bool is_retryable_status(unsigned status)
{
	return status == 408 || status == 429 || status == 500 || status == 502 || status == 503 || status == 504 ||
	       status == 524 || status == 529;
}

std::string missing_key_message(const ProviderInfo &info)
{
	std::string msg = std::string("Kein API-Key für ") + info.display_name +
			  ": unter Einstellungen › AI-Import eine API-Key-Datei wählen";
	if (info.env_var) {
		msg += std::string(" oder die Umgebungsvariable ") + info.env_var;
		if (info.env_var_alt)
			msg += std::string(" bzw. ") + info.env_var_alt;
		msg += " setzen";
	}
	return msg + ".";
}

std::string describe_http_error(const ProviderInfo &info, unsigned status, const std::string &body,
				const std::string &model, const std::string &url)
{
	const std::string name = info.display_name;
	const std::string server_msg = server_error_message(body);
	const std::string lower = utf8_casefold(server_msg);
	const std::string type = server_error_type(body);
	const std::string detail = server_msg.empty() ? "" : " (Server: " + shorten(server_msg, 200) + ")";
	const std::string code = " (HTTP " + std::to_string(status) + ")";

	const bool model_missing = (status == 404 || status == 400 || status == 422) &&
				   (mentions_missing_model(lower) || (status == 404 && type == "not_found_error"));
	if (model_missing) {
		return name + ": Modell „" + model + "“ nicht gefunden" + code +
		       " – Modell-ID prüfen oder „Modelle laden“ verwenden." + detail;
	}
	switch (status) {
	case 401:
		return name + ": API-Key ungültig oder abgelaufen" + code + " – Key-Datei prüfen." + detail;
	case 402:
		return name + ": Guthaben aufgebraucht" + code +
		       " – Konto aufladen oder ein kostenloses Modell wählen." + detail;
	case 403:
		return name + ": Zugriff verweigert" + code + " – der Key hat keine Berechtigung für dieses Modell." +
		       detail;
	case 404:
		return name + ": Endpunkt nicht gefunden" + code + " – Basis-URL prüfen: " + url + detail;
	case 408:
		return name + ": Zeitüberschreitung beim Server" + code + "." + detail;
	case 413:
		return name + ": Dokument zu groß für dieses Modell" + code + "." + detail;
	case 429:
		return name + ": Rate-Limit erreicht" + code + " – kurz warten oder ein anderes Modell wählen." +
		       detail;
	default:
		break;
	}
	if (status >= 500)
		return name + ": Server-Fehler" + code + " – später erneut versuchen." + detail;
	return name + ": Anfrage abgelehnt" + code + "." + detail;
}

std::string describe_network_error(const ProviderInfo &info, const std::string &url, unsigned long win_err)
{
	const std::string name = info.display_name;
	const std::string where = url_authority(url);
	const bool local = info.local || is_local_url(url);
	switch (win_err) {
	case 12029: // ERROR_WINHTTP_CANNOT_CONNECT
	case 12030: // ERROR_WINHTTP_CONNECTION_ERROR
		if (local) {
			std::string msg = name + ": keine Verbindung zu " + where + " – der lokale Server läuft nicht.";
			if (info.server_hint && *info.server_hint)
				msg += std::string(" ") + info.server_hint;
			return msg;
		}
		return name + ": keine Verbindung zu " + where + " – Internetverbindung oder Firewall prüfen.";
	case 12007: // ERROR_WINHTTP_NAME_NOT_RESOLVED
		return name + ": Server-Adresse „" + url_host(url) +
		       "“ nicht gefunden – Basis-URL bzw. Internetverbindung prüfen.";
	case 12002: // ERROR_WINHTTP_TIMEOUT
		return name + ": Zeitüberschreitung – " + where + " hat nicht rechtzeitig geantwortet.";
	case 12175: // ERROR_WINHTTP_SECURE_FAILURE
		return name + ": TLS-/Zertifikatsfehler bei " + where + ".";
	case 12005: // ERROR_WINHTTP_INVALID_URL
	case 12006: // ERROR_WINHTTP_UNRECOGNIZED_SCHEME
		return name + ": ungültige Basis-URL „" + url + "“.";
	default:
		break;
	}
	return name + ": Netzwerkfehler bei " + where + " (WinHTTP " + std::to_string(win_err) + ").";
}

KeyResolution resolve_api_key(const ProviderInfo &info, const std::string &key_path, const std::string &base_url,
			      const EnvLookup &env)
{
	KeyResolution r;
	if (!info.key_supported)
		return r;
	if (!trim_str(key_path).empty()) {
		std::vector<std::string> names;
		for (const char *n : {info.key_file_name, info.env_var, info.env_var_alt}) {
			if (n && std::find(names.begin(), names.end(), n) == names.end())
				names.emplace_back(n);
		}
		r.key = read_key_file(key_path, names, r.err);
		if (!r.key.empty())
			r.source = "Datei";
		return r;
	}
	if (!env)
		return r;
	// OPENAI_API_KEY nie an einen frei eingetragenen Fremd-Server schicken.
	if (std::string_view(info.id) == "openai_compat" && !is_openai_host(effective_base_url(info, base_url)))
		return r;
	for (const char *n : {info.env_var, info.env_var_alt}) {
		if (!n)
			continue;
		const std::string v = env(n);
		if (!v.empty()) {
			r.key = v;
			r.source = std::string("Umgebungsvariable ") + n;
			return r;
		}
	}
	return r;
}

std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err,
				  std::shared_ptr<std::atomic<bool>> cancel)
{
	err.clear();
	if (cancel && cancel->load())
		return "";

	// Feldwerte können Leerzeichen/Zeilenumbrüche enthalten (Paste) -> trimmen
	std::string path_arg = file_path;
	while (!path_arg.empty() && (path_arg.back() == ' ' || path_arg.back() == '\n' || path_arg.back() == '\r' ||
				     path_arg.back() == '	'))
		path_arg.pop_back();
	while (!path_arg.empty() && (path_arg.front() == ' ' || path_arg.front() == '\n' || path_arg.front() == '\r' ||
				     path_arg.front() == '	'))
		path_arg.erase(0, 1);

	std::string resolved_python = python_exe;
	{
		// Wenn python_exe leer oder nicht existent: Auto-Detect versuchen
		std::error_code ec;
		if (resolved_python.empty() || !std::filesystem::exists(std::filesystem::u8path(resolved_python), ec) ||
		    ec) {
			const std::string detected = detect_python_exe();
			if (!detected.empty()) {
				resolved_python = detected;
			}
		}
	}

	std::error_code ec;
	const std::filesystem::path py_path = std::filesystem::u8path(resolved_python);
	if (resolved_python.empty() || !std::filesystem::exists(py_path, ec) || ec) {
		err = "MarkItDown-Python nicht gefunden. Python installieren (z.B. winget install "
		      "Python.Python.3.12), dann 'python -m pip install markitdown', oder im Gear-Menue "
		      "MARKITDOWN-PYTHON-PFAD setzen.";
		return "";
	}

	const std::filesystem::path doc_path = std::filesystem::u8path(path_arg);
	if (path_arg.empty() || !std::filesystem::exists(doc_path, ec) || ec) {
		err = "Dokument-Extraktion fehlgeschlagen (Exit 1)";
		return "";
	}

#ifdef _WIN32
	SECURITY_ATTRIBUTES sa{};
	sa.nLength = sizeof(sa);
	sa.bInheritHandle = TRUE;
	sa.lpSecurityDescriptor = nullptr;

	HANDLE stdout_read = nullptr;
	HANDLE stdout_write = nullptr;
	if (!CreatePipe(&stdout_read, &stdout_write, &sa, 0)) {
		err = "Dokument-Extraktion fehlgeschlagen (Pipe-Fehler)";
		return "";
	}
	SetHandleInformation(stdout_read, HANDLE_FLAG_INHERIT, 0);

	HANDLE stderr_read = nullptr;
	HANDLE stderr_write = nullptr;
	if (CreatePipe(&stderr_read, &stderr_write, &sa, 0)) {
		SetHandleInformation(stderr_read, HANDLE_FLAG_INHERIT, 0);
	}

	std::wstring cmd = quote_win32_arg(utf8_to_wide(resolved_python)) + L" -X utf8 -m markitdown " +
			   quote_win32_arg(utf8_to_wide(path_arg));
	std::vector<wchar_t> cmd_buf(cmd.begin(), cmd.end());
	cmd_buf.push_back(L'\0');

	STARTUPINFOW si{};
	si.cb = sizeof(si);
	si.dwFlags = STARTF_USESTDHANDLES;
	si.hStdInput = nullptr;
	si.hStdOutput = stdout_write;
	si.hStdError = stderr_write ? stderr_write : stdout_write;

	PROCESS_INFORMATION pi{};
	const BOOL created = CreateProcessW(nullptr, cmd_buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr,
					    nullptr, &si, &pi);

	CloseHandle(stdout_write);
	if (stderr_write)
		CloseHandle(stderr_write);

	if (!created) {
		CloseHandle(stdout_read);
		if (stderr_read)
			CloseHandle(stderr_read);
		err = "Dokument-Extraktion fehlgeschlagen (Exit -1)";
		return "";
	}

	HANDLE job = CreateJobObjectW(nullptr, nullptr);
	if (job) {
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
		jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
		SetInformationJobObject(job, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
		AssignProcessToJobObject(job, pi.hProcess);
	}

	std::string out_bytes;
	std::thread reader([stdout_read, &out_bytes]() {
		char buf[4096];
		DWORD bytes_read = 0;
		while (ReadFile(stdout_read, buf, sizeof(buf), &bytes_read, nullptr) && bytes_read > 0) {
			out_bytes.append(buf, bytes_read);
		}
	});

	std::string err_bytes;
	std::thread err_reader([stderr_read, &err_bytes]() {
		if (!stderr_read)
			return;
		char buf[4096];
		DWORD bytes_read = 0;
		while (ReadFile(stderr_read, buf, sizeof(buf), &bytes_read, nullptr) && bytes_read > 0) {
			err_bytes.append(buf, bytes_read);
		}
	});

	// Auf markitdown-Kindprozess in 200-ms-Schritten bis zur 120-s-Deadline warten.
	DWORD wait_res = WAIT_TIMEOUT;
	bool cancelled = false;
	for (DWORD elapsed_ms = 0; elapsed_ms < 120000; elapsed_ms += 200) {
		if (cancel && cancel->load()) {
			cancelled = true;
			break;
		}
		wait_res = WaitForSingleObject(pi.hProcess, 200);
		if (cancel && cancel->load()) {
			cancelled = true;
			break;
		}
		if (wait_res != WAIT_TIMEOUT)
			break;
	}
	if (cancelled || wait_res == WAIT_TIMEOUT) {
		// Reihenfolge: erst Kindprozess(-baum) beenden und auf ihn warten — dann
		// schliesst das System die Schreib-Enden und die Reader-Threads kehren
		// aus ReadFile zurück. Ein evtl. noch hängendes ReadFile (Enkelprozess
		// hält das Schreib-Ende) per CancelIoEx abbrechen. Die Lese-Handles
		// werden erst NACH dem join geschlossen (kein Close unter laufendem ReadFile).
		if (!job || !TerminateJobObject(job, 1))
			TerminateProcess(pi.hProcess, 1);
		WaitForSingleObject(pi.hProcess, 5000);
		CancelIoEx(stdout_read, nullptr);
		if (stderr_read)
			CancelIoEx(stderr_read, nullptr);
	}

	reader.join();
	err_reader.join();

	DWORD exit_code = 1;
	GetExitCodeProcess(pi.hProcess, &exit_code);

	if (stdout_read)
		CloseHandle(stdout_read);
	if (stderr_read)
		CloseHandle(stderr_read);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	if (job)
		CloseHandle(job);

	if (cancelled)
		return "";

	if (wait_res == WAIT_TIMEOUT) {
		err = "Dokument-Extraktion fehlgeschlagen (Timeout)";
		return "";
	}

	if (exit_code != 0) {
		if (err_bytes.find("No module named markitdown") != std::string::npos) {
			err = "markitdown fehlt im gefundenen Python: ausfuehren: " + resolved_python +
			      " -m pip install markitdown";
		} else {
			std::string stderr_preview;
			const std::string trimmed = trim_str(err_bytes);
			if (!trimmed.empty()) {
				stderr_preview = trimmed.substr(0, 200);
				// Zeilenumbrüche zu Spaces
				for (auto &ch : stderr_preview)
					if (ch == '\n' || ch == '\r')
						ch = ' ';
				stderr_preview = trim_str(stderr_preview);
			}
			err = "Dokument-Extraktion fehlgeschlagen (Exit " + std::to_string(exit_code) + ")";
			if (!stderr_preview.empty())
				err += " (" + stderr_preview + ")";
		}
		return "";
	}

	std::string cleaned = trim_str(out_bytes);
	if (cleaned.empty()) {
		err = "Kein Text im Dokument gefunden.";
		return "";
	}

	return cleaned;
#else
	(void)cancel;
	err = "Dokument-Extraktion auf dieser Plattform nicht unterstützt.";
	return "";
#endif
}

std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err)
{
	return extract_document_text(file_path, python_exe, err, nullptr);
}

nlohmann::json parse_json_clean(const std::string &raw)
{
	std::string s = trim_str(raw);

	// ^```(json)?\s* (case-insensitive)
	if (s.rfind("```", 0) == 0) {
		std::size_t pos = 3;
		if (s.size() >= 7) {
			const std::string maybe_json = utf8_casefold(std::string_view(s).substr(3, 4));
			if (maybe_json == "json")
				pos = 7;
		}
		while (pos < s.size() && is_ascii_space(static_cast<unsigned char>(s[pos])))
			++pos;
		s.erase(0, pos);
	}

	// ```\s*$
	s = trim_str(s);
	if (s.size() >= 3 && s.compare(s.size() - 3, 3, "```") == 0) {
		s.erase(s.size() - 3);
		s = trim_str(s);
	}

	const std::size_t start = s.find('{');
	const std::size_t end = s.rfind('}');
	if (start == std::string::npos || end == std::string::npos || end < start) {
		throw std::runtime_error("Kein valides JSON im Modell-Ergebnis gefunden.");
	}

	const std::string slice = s.substr(start, end - start + 1);
	nlohmann::json parsed = nlohmann::json::parse(slice, nullptr, false);
	if (parsed.is_discarded()) {
		throw std::runtime_error("Kein valides JSON im Modell-Ergebnis gefunden.");
	}
	return parsed;
}

namespace {
// Wie parse_json_clean, aber mit Schlüsselreihenfolge der Antwort (Felder in Anzeigereihenfolge).
nlohmann::ordered_json parse_json_clean_ordered(const std::string &raw)
{
	(void)parse_json_clean(raw); // prüft und wirft mit verständlicher Meldung
	const std::size_t start = raw.find('{');
	const std::size_t end = raw.rfind('}');
	return nlohmann::ordered_json::parse(raw.substr(start, end - start + 1), nullptr, false);
}

std::string reply_value_text(const nlohmann::ordered_json &v)
{
	if (v.is_string())
		return v.get<std::string>();
	if (v.is_number() || v.is_boolean())
		return v.dump();
	if (v.is_array()) {
		std::string out;
		for (const auto &e : v) {
			const std::string t = reply_value_text(e);
			if (t.empty())
				continue;
			out += (out.empty() ? "" : ", ") + t;
		}
		return out;
	}
	return "";
}
} // namespace

std::vector<std::string> discover_free_models(const nlohmann::json &models_json)
{
	if (!models_json.is_object() || !models_json.contains("data") || !models_json["data"].is_array()) {
		return {};
	}

	struct Candidate {
		std::string id;
		int score = 100;
		std::int64_t context_length = 0;
	};

	auto is_excluded = [](const std::string &id) -> bool {
		return id.find("-vl") != std::string::npos || id.find("content-safety") != std::string::npos ||
		       id.find("2.6b") != std::string::npos;
	};

	auto calc_score = [](const std::string &id) -> int {
		constexpr std::size_t n = sizeof(kModelPriorities) / sizeof(kModelPriorities[0]);
		for (std::size_t i = 0; i < n; ++i) {
			if (id.find(kModelPriorities[i]) != std::string::npos)
				return 1000 - static_cast<int>(i) * 10;
		}
		return 100;
	};

	std::vector<Candidate> list;
	for (const auto &m : models_json["data"]) {
		if (!m.is_object() || !m.contains("id") || !m["id"].is_string())
			continue;
		const std::string id = m["id"].get<std::string>();
		if (id.size() < 5 || id.compare(id.size() - 5, 5, ":free") != 0)
			continue;
		if (is_excluded(id))
			continue;

		std::int64_t ctx = 0;
		if (m.contains("context_length") && m["context_length"].is_number())
			ctx = m["context_length"].get<std::int64_t>();

		list.push_back(Candidate{id, calc_score(id), ctx});
	}

	std::stable_sort(list.begin(), list.end(), [](const Candidate &a, const Candidate &b) {
		if (a.score != b.score)
			return a.score > b.score;
		return a.context_length > b.context_length;
	});

	std::vector<std::string> ids;
	ids.reserve(list.size());
	for (const auto &c : list)
		ids.push_back(c.id);
	return ids;
}

std::map<std::string, std::pair<std::string, std::string>> parse_reference_table(const std::string &md)
{
	std::map<std::string, std::pair<std::string, std::string>> ref_table;
	if (md.empty())
		return ref_table;

	const std::vector<std::string> lines = split_char(md, '\n');
	std::size_t start = 0;

	// Header-Zeile suchen: erste Pipe-Zelle lautet "Nr" (case-insensitiv)
	for (std::size_t h = 0; h < lines.size(); ++h) {
		const std::string line = trim_str(lines[h]);
		if (line.empty() || line[0] != '|')
			continue;
		const auto cells = split_char(std::string_view(line).substr(1), '|');
		if (!cells.empty() && utf8_casefold(trim_str(cells[0])) == "nr") {
			start = h + 1;
			break;
		}
	}

	for (std::size_t i = start; i < lines.size(); ++i) {
		const std::string line = trim_str(lines[i]);
		if (line.empty() || line[0] != '|')
			continue;

		bool only_sep = true;
		for (char c : line) {
			if (!is_ascii_space(static_cast<unsigned char>(c)) && c != '-' && c != '|') {
				only_sep = false;
				break;
			}
		}
		if (only_sep)
			continue;

		std::vector<std::string> parts = split_char(line, '|');
		for (auto &p : parts)
			p = trim_str(p);

		if (parts.size() >= 3) {
			const std::string &number = parts[1];
			std::string title = parts[2];

			// Entferne optionales Suffix \s*\([A-Za-z]+\)\s*$
			if (!title.empty() && title.back() == ')') {
				const std::size_t open_pos = title.rfind('(');
				if (open_pos != std::string::npos && open_pos + 1 < title.size() - 1) {
					bool all_alpha = true;
					for (std::size_t k = open_pos + 1; k < title.size() - 1; ++k) {
						const unsigned char ch = static_cast<unsigned char>(title[k]);
						if (!((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z'))) {
							all_alpha = false;
							break;
						}
					}
					if (all_alpha) {
						title = trim_str(std::string_view(title).substr(0, open_pos));
					}
				}
			}

			const std::string rubrik = (parts.size() >= 5) ? parts[4] : "";
			if (!number.empty()) {
				ref_table[number] = {title, rubrik};
			}
		}
	}

	return ref_table;
}

void enrich_titles_from_reference(std::vector<AiPoint> &items,
				  const std::map<std::string, std::pair<std::string, std::string>> &ref)
{
	if (items.empty() || ref.empty())
		return;

	std::map<std::string, std::string> base_lookup;
	for (const auto &kv : ref) {
		const std::string &key = kv.first;
		const std::string &title = kv.second.first;
		const std::size_t comma = key.find(',');
		const std::string base = trim_str(comma == std::string::npos ? std::string_view(key)
									     : std::string_view(key).substr(0, comma));
		if (!base.empty() && !title.empty() && base_lookup.find(base) == base_lookup.end()) {
			base_lookup[base] = title;
		}
	}

	static const std::regex kNumRe(R"(\b(\d{1,3})\b)");
	for (auto &item : items) {
		auto &vals = item.values;
		// Erster Wert ist meist Bezeichnung/Uhrzeit ("10:00" enthielte sonst "10").
		std::size_t found = vals.size();
		std::string title;
		for (std::size_t pass = 0; pass < 2 && found == vals.size(); ++pass) {
			const std::size_t from = pass == 0 ? 1 : 0;
			const std::size_t to = pass == 0 ? vals.size() : std::min<std::size_t>(1, vals.size());
			for (std::size_t i = from; i < to && found == vals.size(); ++i) {
				std::smatch m;
				if (std::regex_search(vals[i], m, kNumRe) && m.size() >= 2) {
					auto it = base_lookup.find(m[1].str());
					if (it != base_lookup.end()) {
						found = i;
						title = it->second;
					}
				}
			}
		}
		if (found == vals.size())
			continue;
		const std::size_t slot = found + 1;
		if (slot < vals.size()) {
			if (trim_str(vals[slot]).empty())
				vals[slot] = title;
		} else {
			vals.push_back(title);
			if (!item.keys.empty())
				item.keys.push_back(std::string());
		}
	}
}

std::string build_system_prompt(const std::string &user_prompt, const std::vector<std::string> &fields)
{
	const std::string task = trim_str(user_prompt);
	std::string names;
	const std::vector<std::string> def = {"zeile-1", "zeile-2", "zeile-3"};
	for (const auto &f : fields.empty() ? def : fields)
		names += (names.empty() ? "\"" : ", \"") + f + "\"";
	return (task.empty() ? std::string(kNeutralTask) : task) + "\n\n" + kOutputContract +
	       " Felder der Karten: " + names +
	       ". Verwende diese Feldnamen; zusätzliche Felder werden an das letzte Feld angehängt.";
}

std::string read_prompt_file(const std::string &path, std::string &err)
{
	err.clear();
	if (trim_str(path).empty())
		return "";
	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(path);
	const auto sz = std::filesystem::file_size(fsp, ec);
	if (ec) {
		err = "Master-Prompt-Datei nicht gefunden: " + path;
		return "";
	}
	if (sz > 1024 * 1024) {
		err = "Master-Prompt-Datei zu groß (mehr als 1 MB): " + path;
		return "";
	}
	std::string text = read_file_utf8(path);
	if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
	    static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
		text.erase(0, 3);
	if (trim_str(text).empty())
		err = "Master-Prompt-Datei ist leer: " + path;
	return text;
}

namespace {

#ifdef _WIN32
// Netzwerkfehler, bei denen ein zweiter Versuch nichts ändert.
bool is_retryable_net(unsigned long code)
{
	return code != 12029 && code != 12007 && code != 12175 && code != 12005 && code != 12006;
}

// Setzt für die Dauer des Aufrufs zusätzlich das Abbruch-Flag des Aufrufers.
struct CancelBinding {
	textbox_text::HttpCancelFlags outer;
	textbox_text::HttpCancelScope scope;
	explicit CancelBinding(const std::shared_ptr<std::atomic<bool>> &cancel)
		: outer(textbox_text::http_cancel_flags()),
		  scope(cancel ? cancel.get() : outer.a, cancel ? outer.a : outer.b)
	{
	}
};

std::vector<ModelInfo> fetch_models(const ProviderInfo &info, const AiConnection &conn, std::string &raw_body)
{
	const HttpRequestSpec spec = build_models_request(info, conn);
	const HttpResp resp = winhttp_call(spec);
	if (resp.cancelled)
		return {};
	if (!resp.net_err.empty())
		throw std::runtime_error(describe_network_error(info, spec.url, resp.net_code));
	if (resp.status != 200)
		throw std::runtime_error(describe_http_error(info, resp.status, resp.body, "", spec.url));
	raw_body = resp.body;
	return parse_models_response(resp.body);
}
#endif

std::vector<AiPoint> items_from_reply(const std::string &content)
{
	const nlohmann::ordered_json parsed = parse_json_clean_ordered(content);
	if (!parsed.is_object() || !parsed.contains("items") || !parsed["items"].is_array() || parsed["items"].empty())
		throw std::runtime_error("Antwort enthielt keine Einträge (items).");
	std::vector<AiPoint> items;
	for (const auto &it : parsed["items"]) {
		AiPoint pt;
		if (it.is_object()) {
			for (const auto &kv : it.items()) {
				if (kv.value().is_object())
					continue;
				pt.values.push_back(trim_str(reply_value_text(kv.value())));
				pt.keys.push_back(kv.key());
			}
		} else if (it.is_array()) {
			for (const auto &v : it)
				pt.values.push_back(trim_str(reply_value_text(v)));
		} else {
			continue;
		}
		items.push_back(std::move(pt));
	}
	if (items.empty())
		throw std::runtime_error("Antwort enthielt keine Einträge (items).");
	return items;
}

} // namespace

std::vector<AiPoint> parse_ai_items(const std::string &content)
{
	return items_from_reply(content);
}

std::vector<ModelInfo> list_models(const AiConnection &conn, std::shared_ptr<std::atomic<bool>> cancel)
{
#ifndef _WIN32
	(void)conn;
	(void)cancel;
	throw std::runtime_error("WinHTTP ist nur unter Windows verfügbar.");
#else
	if (cancel && cancel->load())
		return {};
	CancelBinding bind(cancel);
	const ProviderInfo &info = provider_or_default(conn.provider_id);
	// OpenRouter listet öffentlich; Anthropic und Gemini nur mit Key.
	if (info.key_required && !is_openrouter(info) && trim_str(conn.api_key).empty())
		throw std::runtime_error(missing_key_message(info));
	std::string raw;
	return fetch_models(info, conn, raw);
#endif
}

std::string test_connection(const AiConnection &conn, std::shared_ptr<std::atomic<bool>> cancel)
{
#ifndef _WIN32
	(void)conn;
	(void)cancel;
	throw std::runtime_error("WinHTTP ist nur unter Windows verfügbar.");
#else
	if (cancel && cancel->load())
		return "";
	CancelBinding bind(cancel);
	const ProviderInfo &info = provider_or_default(conn.provider_id);
	if (info.key_required && trim_str(conn.api_key).empty())
		throw std::runtime_error(missing_key_message(info));

	AiConnection c = conn;
	c.base_url = effective_base_url(info, conn.base_url);
	std::string model = effective_model(info, conn.model);
	if (model.empty() || model == kModelAutoFree) {
		std::string raw;
		const auto models = fetch_models(info, c, raw);
		if (cancel && cancel->load())
			return "";
		if (model == kModelAutoFree) {
			const auto free_models = discover_free_models(nlohmann::json::parse(raw, nullptr, false));
			if (free_models.empty())
				throw std::runtime_error("Keine kostenlosen Modelle auf OpenRouter verfügbar.");
			model = free_models.front();
		} else {
			if (models.empty())
				throw std::runtime_error(
					std::string(info.display_name) +
					": der Server meldet keine Modelle – Modell in den Einstellungen eintragen.");
			model = models.front().id;
		}
	}
	c.model = model;

	const HttpRequestSpec spec =
		build_chat_request(info, c, "Antworte nur mit OK.", "Verbindungstest", 16, is_openrouter(info));
	const auto t0 = std::chrono::steady_clock::now();
	const HttpResp resp = winhttp_call(spec);
	if (resp.cancelled || (cancel && cancel->load()))
		return "";
	if (!resp.net_err.empty())
		throw std::runtime_error(describe_network_error(info, spec.url, resp.net_code));
	if (resp.status != 200)
		throw std::runtime_error(describe_http_error(info, resp.status, resp.body, model, spec.url));
	const nlohmann::json d = nlohmann::json::parse(resp.body, nullptr, false);
	if (!d.is_object())
		throw std::runtime_error(std::string(info.display_name) + ": ungültige Server-Antwort (kein JSON).");
	std::string used = model;
	if (d.contains("model") && d["model"].is_string() && !d["model"].get<std::string>().empty())
		used = d["model"].get<std::string>();
	const auto ms =
		std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
	return std::string("Verbindung OK: ") + info.display_name + " · " + used + " antwortet (" + std::to_string(ms) +
	       " ms).";
#endif
}

AiResult process_with_provider(const AiConnection &conn, const std::string &document_text,
			       const std::string &user_prompt, const std::string &referenz_path,
			       std::function<void(const std::string &)> on_progress,
			       std::shared_ptr<std::atomic<bool>> cancel, const std::vector<std::string> &fields)
{
#ifndef _WIN32
	(void)conn;
	(void)document_text;
	(void)user_prompt;
	(void)referenz_path;
	(void)on_progress;
	(void)cancel;
	(void)fields;
	throw std::runtime_error("WinHTTP ist nur unter Windows verfügbar.");
#else
	if (cancel && cancel->load())
		return {};
	// WinHTTP-Anfragen dieses Threads brechen bei cancel sofort ab (zusätzlich
	// zu bereits vom Aufrufer gesetzten Flags).
	CancelBinding bind(cancel);

	const ProviderInfo &info = provider_or_default(conn.provider_id);
	if (info.key_required && trim_str(conn.api_key).empty())
		throw std::runtime_error(missing_key_message(info));

	AiConnection c = conn;
	c.base_url = effective_base_url(info, conn.base_url);
	const std::string model = effective_model(info, conn.model);
	const bool auto_free = (model == kModelAutoFree);
	if (auto_free && !is_openrouter(info))
		throw std::runtime_error("Die automatische Auswahl kostenloser Modelle gibt es nur bei OpenRouter.");

	std::vector<std::string> candidates;
	if (auto_free || model.empty()) {
		if (on_progress)
			on_progress(auto_free ? "Ermittle verfügbare freie Modelle..."
					      : "Frage verfügbare Modelle ab...");
		std::string raw;
		const auto models = fetch_models(info, c, raw);
		if (cancel && cancel->load())
			return {};
		if (auto_free) {
			candidates = discover_free_models(nlohmann::json::parse(raw, nullptr, false));
			if (candidates.empty())
				throw std::runtime_error("Keine kostenlosen Modelle auf OpenRouter verfügbar.");
			if (candidates.size() > 6)
				candidates.resize(6);
		} else {
			if (models.empty())
				throw std::runtime_error(
					std::string(info.display_name) +
					": der Server meldet keine Modelle – Modell in den Einstellungen eintragen.");
			candidates.push_back(models.front().id);
		}
	} else {
		candidates.push_back(model);
	}

	const std::string sys_prompt = build_system_prompt(user_prompt, fields);
	const std::string user_text = "Daten:\n" + document_text;
	// Freie Modelle wie bisher; feste Modelle bekommen Platz für lange Ablaufpläne.
	const int max_tokens = auto_free ? 3500 : (info.format == ApiFormat::AnthropicMessages ? 16000 : 8000);

	std::vector<std::string> errors;
	std::string last_error;

	for (const std::string &candidate : candidates) {
		c.model = candidate;
		for (int attempt = 1; attempt <= 2; ++attempt) {
			// Vor jedem Versuch/Retry auf kooperatives Abbruchsignal prüfen.
			if (cancel && cancel->load())
				return {};

			if (on_progress) {
				std::string msg =
					"Modell " + candidate + " (Versuch " + std::to_string(attempt) + "/2)";
				if (info.local)
					msg += " – lokale Modelle brauchen teils mehrere Minuten";
				on_progress(msg + "...");
			}

			bool retryable = false;
			std::string attempt_err;

			try {
				const HttpRequestSpec spec =
					build_chat_request(info, c, sys_prompt, user_text, max_tokens, !auto_free);
				const HttpResp resp = winhttp_call(spec);
				if (resp.cancelled || (cancel && cancel->load()))
					return {};

				if (!resp.net_err.empty()) {
					retryable = is_retryable_net(resp.net_code);
					throw std::runtime_error(describe_network_error(info, spec.url, resp.net_code));
				}
				if (resp.status != 200) {
					retryable = is_retryable_status(resp.status);
					throw std::runtime_error(
						describe_http_error(info, resp.status, resp.body, candidate, spec.url));
				}

				ChatReply reply;
				try {
					reply = parse_chat_response(info, resp.body);
				} catch (...) {
					retryable = true;
					throw;
				}

				std::vector<AiPoint> items = items_from_reply(reply.content);

				const std::string referenz_md = read_file_utf8(referenz_path);
				if (!referenz_md.empty()) {
					const auto ref_table = parse_reference_table(referenz_md);
					enrich_titles_from_reference(items, ref_table);
				}

				const std::string model_used = reply.model.empty() ? candidate : reply.model;
				AiResult res;
				res.items = std::move(items);
				res.model_label = is_openrouter(info)
							  ? model_used
							  : std::string(info.display_name) + " · " + model_used;
				return res;
			} catch (const std::exception &ex) {
				attempt_err = ex.what();
			}

			last_error = attempt_err;
			errors.push_back(candidate + " [" + std::to_string(attempt) + "]: " + attempt_err);
			if (!retryable)
				break;

			if (attempt == 1) {
				if (cancel && cancel->load())
					return {};
				if (on_progress)
					on_progress("Warte 3s vor neuem Versuch...");
				// Wartezeit vor Retry in kurzen Intervallen mit Abbruchprüfung überbrücken.
				for (int w = 0; w < 30; ++w) {
					if (cancel && cancel->load())
						return {};
					std::this_thread::sleep_for(std::chrono::milliseconds(100));
				}
			}
		}
	}

	// Ein festes Modell: die konkrete Ursache statt einer Sammelliste melden.
	if (candidates.size() == 1)
		throw std::runtime_error(last_error);

	std::string tail;
	const std::size_t start_idx = errors.size() > 4 ? (errors.size() - 4) : 0;
	for (std::size_t i = start_idx; i < errors.size(); ++i) {
		if (!tail.empty())
			tail += "\n";
		tail += errors[i];
	}
	throw std::runtime_error("Alle AI-Modelle fehlgeschlagen:\n" + tail);
#endif
}

AiResult process_with_llm(const std::string &api_key, const std::string &document_text, const std::string &user_prompt,
			  const std::string &referenz_path, std::function<void(const std::string &)> on_progress,
			  std::shared_ptr<std::atomic<bool>> cancel, const std::string &model)
{
	// Alte Semantik dieser Überladung: leeres Modell = kostenlose Modelle automatisch.
	AiConnection conn;
	conn.provider_id = kDefaultProviderId;
	conn.api_key = api_key;
	conn.model = trim_str(model).empty() ? std::string(kModelAutoFree) : model;
	return process_with_provider(conn, document_text, user_prompt, referenz_path, std::move(on_progress),
				     std::move(cancel));
}

AiResult process_with_llm(const std::string &api_key, const std::string &document_text, const std::string &user_prompt,
			  const std::string &referenz_path, std::function<void(const std::string &)> on_progress)
{
	return process_with_llm(api_key, document_text, user_prompt, referenz_path, std::move(on_progress), nullptr);
}

namespace {

constexpr const char *kPpKeywords[] = {
	"beginn",     "start",       "einführung",       "vorstellung", "agenda", "tagesordnung",    "punkt",
	"block",      "besprechung", "review",           "abstimmung",  "pause",  "zusammenfassung", "ergebnis",
	"ergebnisse", "ausblick",    "nächste schritte", "abschluss",   "ende",   "auszug",
};

bool is_header_line(std::string_view line)
{
	const std::string l = trim_str(utf8_casefold(line));
	if (l.empty())
		return true;

	static const std::regex kHdrWordsRe(R"(\b(textbox|woche|verantwortlich)\b)");
	if (std::regex_search(l, kHdrWordsRe))
		return true;

	static const std::regex kDayPrefixRe(R"(^\s*(dienstag|donnerstag|sonntag|samstag|montag|freitag)\b)");
	if (std::regex_search(l, kDayPrefixRe))
		return true;

	return false;
}

} // namespace

std::vector<AiPoint> parse_textbox_locally(const std::string &text)
{
	if (text.empty())
		return {};

	std::vector<std::string> lines;
	for (const auto &raw_line : split_char(text, '\n')) {
		std::string s = trim_str(raw_line);
		if (!s.empty())
			lines.push_back(std::move(s));
	}

	// Heuristik: Bezeichnung, Nummer, Rest (drei Werte ohne Feldnamen).
	struct LocalPoint {
		std::string zeile1, zeile2, zeile3;
	};
	std::vector<LocalPoint> items;
	static const std::regex kGlNumRe(R"(\b\d{1,3}\b(?:(?:[.,;]\s*(?:[\d+\- ]|\xE2\x80\x93)*[\d]))?)");

	for (const std::string &line : lines) {
		if (is_header_line(line))
			continue;

		std::smatch num_match;
		if (std::regex_search(line, num_match, kGlNumRe)) {
			const std::string num = num_match[0].str();
			const std::size_t idx = static_cast<std::size_t>(num_match.position(0));
			const std::string before = strip_trailing_commas_spaces(std::string_view(line).substr(0, idx));
			const std::string after =
				strip_leading_commas_spaces(std::string_view(line).substr(idx + num.size()));

			if (before.empty() && !items.empty() && items.back().zeile2.empty()) {
				items.back().zeile2 = num;
				if (!after.empty())
					items.back().zeile3 = after;
			} else {
				items.push_back(LocalPoint{before, num, after});
			}
			continue;
		}

		const std::string lower = utf8_casefold(line);
		const char *matched_kw = nullptr;
		for (const char *kw : kPpKeywords) {
			const std::string_view kw_sv(kw);
			if (lower == kw_sv ||
			    (lower.size() > kw_sv.size() && lower.compare(0, kw_sv.size(), kw_sv) == 0 &&
			     lower[kw_sv.size()] == ' ')) {
				matched_kw = kw;
				break;
			}
		}

		if (matched_kw) {
			const std::size_t kw_len = std::strlen(matched_kw);
			const std::string label = line.substr(0, kw_len);
			const std::string rest = strip_leading_commas_spaces(std::string_view(line).substr(kw_len));
			items.push_back(LocalPoint{label, "", rest});
			continue;
		}

		if (!items.empty()) {
			LocalPoint &cur = items.back();
			cur.zeile3 = cur.zeile3.empty() ? line : (cur.zeile3 + " " + line);
		}
	}

	std::vector<AiPoint> result;
	result.reserve(items.size());
	for (auto &it : items) {
		it.zeile1 = trim_str(it.zeile1);
		it.zeile2 = trim_str(it.zeile2);
		it.zeile3 = trim_str(it.zeile3);
		if (!it.zeile1.empty() || !it.zeile2.empty() || !it.zeile3.empty()) {
			AiPoint pt{it.zeile1, it.zeile2, it.zeile3};
			while (!pt.values.empty() && pt.values.back().empty())
				pt.values.pop_back();
			result.push_back(std::move(pt));
		}
	}
	return result;
}

} // namespace textbox_ai
