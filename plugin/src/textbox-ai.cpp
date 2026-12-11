/*
 * textbox-ai.cpp — Implementierung der KI- und Offline-Dokument-Analyse (v3).
 *
 * Zweck:
 *   - Ruft markitdown als Python-Subprozess auf, um Text aus PDF/Word/Bild-Dateien zu extrahieren.
 *   - Fragt OpenRouter nach kostenlosen Modellen ab (:free) und steuert Abfrage-Wiederholungen.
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
#include <cstring>
#include <filesystem>
#include <fstream>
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
};

HttpResp winhttp_call(const std::string &method, const std::string &url, const std::wstring &headers,
		      const std::string &req_body, int timeout_ms)
{
	HttpResp result;
	const std::wstring wurl = utf8_to_wide(url);
	URL_COMPONENTS uc{};
	uc.dwStructSize = sizeof(uc);
	wchar_t host_buf[256]{};
	wchar_t path_buf[2048]{};
	uc.lpszHostName = host_buf;
	uc.dwHostNameLength = static_cast<DWORD>(std::size(host_buf));
	uc.lpszUrlPath = path_buf;
	uc.dwUrlPathLength = static_cast<DWORD>(std::size(path_buf));

	if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
		result.net_err = "Ungültige URL: " + url;
		return result;
	}

	WinHttpHandle session(WinHttpOpen(L"OBS-Textbox/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
					  WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session) {
		result.net_err = "WinHttpOpen fehlgeschlagen (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	WinHttpSetTimeouts(session, 10000, 15000, 30000, timeout_ms);

	const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
	const std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
	WinHttpHandle connect(WinHttpConnect(session, host.c_str(), uc.nPort, 0));
	if (!connect) {
		result.net_err = "WinHttpConnect fehlgeschlagen (" + std::to_string(GetLastError()) + ")";
		return result;
	}

	const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
	const std::wstring wmethod = utf8_to_wide(method);
	WinHttpHandle request(WinHttpOpenRequest(connect, wmethod.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
						 WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
	if (!request) {
		result.net_err = "WinHttpOpenRequest fehlgeschlagen (" + std::to_string(GetLastError()) + ")";
		return result;
	}
	// Abbruch (Dialog zu / Dock-Shutdown) schliesst den Request sofort.
	if (textbox_text::http_cancel_requested()) {
		result.net_err = "Abgebrochen";
		return result;
	}
	textbox_text::WinHttpCancelWatch cancel_watch(request);

	LPCWSTR hdr_ptr = headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str();
	DWORD hdr_len = headers.empty() ? 0 : static_cast<DWORD>(headers.size());
	LPVOID body_ptr = req_body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char *>(req_body.data());
	DWORD body_len = static_cast<DWORD>(req_body.size());

	if (!WinHttpSendRequest(request, hdr_ptr, hdr_len, body_ptr, body_len, body_len, 0) ||
	    !WinHttpReceiveResponse(request, nullptr)) {
		result.net_err = cancel_watch.cancelled()
					 ? std::string("Abgebrochen")
					 : "Netzwerkfehler/Timeout (" + std::to_string(GetLastError()) + ")";
		return result;
	}
	if (cancel_watch.cancelled()) {
		result.net_err = "Abgebrochen";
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

std::string read_env_key(const std::string &env_file_path, std::string &err)
{
	err.clear();
	if (env_file_path.empty()) {
		err = "Kein Pfad zur API-Key-Datei angegeben.";
		return "";
	}

	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(env_file_path);
	if (!std::filesystem::exists(fsp, ec) || ec) {
		err = "API-Key-Datei nicht gefunden: " + env_file_path;
		return "";
	}

	std::ifstream in(fsp, std::ios::binary);
	if (!in.is_open()) {
		err = "API-Key-Datei konnte nicht geöffnet werden: " + env_file_path;
		return "";
	}

	std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	std::string_view sv(content);
	if (sv.size() >= 3 && static_cast<unsigned char>(sv[0]) == 0xEF && static_cast<unsigned char>(sv[1]) == 0xBB &&
	    static_cast<unsigned char>(sv[2]) == 0xBF) {
		sv.remove_prefix(3);
	}

	for (const auto &raw_line : split_char(sv, '\n')) {
		const std::string line = trim_str(raw_line);
		if (line.empty() || line[0] == '#')
			continue;

		const std::size_t eq_pos = line.find('=');
		if (eq_pos == std::string::npos)
			continue;

		const std::string key = trim_str(std::string_view(line).substr(0, eq_pos));
		std::string val = trim_str(std::string_view(line).substr(eq_pos + 1));
		while (val.size() >= 2 &&
		       ((val.front() == '"' && val.back() == '"') || (val.front() == '\'' && val.back() == '\''))) {
			val = trim_str(std::string_view(val).substr(1, val.size() - 2));
		}

		if (key == "OPENROUTER_API_KEY" && !val.empty()) {
			return val;
		}
	}

	err = "Kein OPENROUTER_API_KEY in Datei gefunden.";
	return "";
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
		if (trim_str(item.zeile3).empty()) {
			std::smatch m;
			if (std::regex_search(item.zeile2, m, kNumRe) && m.size() >= 2) {
				auto it = base_lookup.find(m[1].str());
				if (it != base_lookup.end()) {
					item.zeile3 = it->second;
				}
			}
		}
	}
}

std::string build_system_prompt(const std::string &user_prompt)
{
	const std::string task = trim_str(user_prompt);
	return (task.empty() ? std::string(kNeutralTask) : task) + "\n\n" + kOutputContract;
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

AiResult process_with_llm(const std::string &api_key, const std::string &document_text, const std::string &user_prompt,
			  const std::string &referenz_path, std::function<void(const std::string &)> on_progress,
			  std::shared_ptr<std::atomic<bool>> cancel, const std::string &model)
{
#ifndef _WIN32
	(void)api_key;
	(void)document_text;
	(void)user_prompt;
	(void)model;
	(void)referenz_path;
	(void)on_progress;
	(void)cancel;
	throw std::runtime_error("WinHTTP ist nur unter Windows verfügbar.");
#else
	if (cancel && cancel->load())
		return {};
	// WinHTTP-Anfragen dieses Threads brechen bei cancel sofort ab (zusätzlich
	// zu bereits vom Aufrufer gesetzten Flags).
	const textbox_text::HttpCancelFlags outer = textbox_text::http_cancel_flags();
	textbox_text::HttpCancelScope cancel_scope(cancel ? cancel.get() : outer.a, cancel ? outer.a : outer.b);

	// Fest eingestelltes Modell: keine Modellliste, nur dieses Modell (mit Retry).
	std::vector<std::string> free_models;
	if (const std::string fixed = trim_str(model); !fixed.empty()) {
		free_models.push_back(fixed);
	} else {
		if (on_progress)
			on_progress("Ermittle verfügbare freie Modelle...");

		const std::wstring auth_hdr = L"Authorization: Bearer " + utf8_to_wide(api_key) + L"\r\n";
		const HttpResp models_resp =
			winhttp_call("GET", "https://openrouter.ai/api/v1/models", auth_hdr, "", 30000);
		if (cancel && cancel->load())
			return {};
		if (!models_resp.net_err.empty()) {
			throw std::runtime_error("Konnte Modellliste nicht abrufen (" + models_resp.net_err + ")");
		}
		if (models_resp.status != 200) {
			throw std::runtime_error("Konnte Modellliste nicht abrufen (HTTP " +
						 std::to_string(models_resp.status) + ")");
		}

		const nlohmann::json models_json = nlohmann::json::parse(models_resp.body, nullptr, false);
		free_models = discover_free_models(models_json);
		if (free_models.empty()) {
			throw std::runtime_error("Keine kostenlosen Modelle auf OpenRouter verfügbar.");
		}
		if (free_models.size() > 6)
			free_models.resize(6);
	}

	const std::string sys_prompt = build_system_prompt(user_prompt);
	const std::string user_text = "Daten:\n" + document_text;
	const std::wstring post_hdrs =
		L"Authorization: Bearer " + utf8_to_wide(api_key) +
		L"\r\nContent-Type: application/json\r\nHTTP-Referer: http://localhost\r\nX-Title: OBS-Textbox\r\n";

	std::vector<std::string> errors;

	for (const std::string &candidate : free_models) {
		for (int attempt = 1; attempt <= 2; ++attempt) {
			// Vor jedem Versuch/Retry auf kooperatives Abbruchsignal prüfen.
			if (cancel && cancel->load())
				return {};

			if (on_progress) {
				on_progress("Modell " + candidate + " (Versuch " + std::to_string(attempt) + "/2)...");
			}

			bool retryable = false;
			std::string attempt_err;

			try {
				nlohmann::json req_json = {
					{"model", candidate},
					{"messages", nlohmann::json::array({
							     {{"role", "system"}, {"content", sys_prompt}},
							     {{"role", "user"}, {"content", user_text}},
						     })},
					{"temperature", 0},
					{"max_tokens", 3500},
				};

				const HttpResp resp = winhttp_call("POST",
								   "https://openrouter.ai/api/v1/chat/completions",
								   post_hdrs, req_json.dump(), 70000);
				if (cancel && cancel->load())
					return {};

				if (!resp.net_err.empty()) {
					retryable = true;
					throw std::runtime_error(resp.net_err);
				}

				if (resp.status != 200) {
					const DWORD st = resp.status;
					retryable = (st == 429 || st == 502 || st == 503 || st == 504 || st == 524 ||
						     st == 529);
					std::string msg = "HTTP " + std::to_string(st);
					const nlohmann::json err_j = nlohmann::json::parse(resp.body, nullptr, false);
					if (err_j.is_object() && err_j.contains("error") &&
					    err_j["error"].is_object() && err_j["error"].contains("message") &&
					    err_j["error"]["message"].is_string()) {
						const std::string m = err_j["error"]["message"].get<std::string>();
						if (!m.empty())
							msg = m;
					}
					throw std::runtime_error(msg);
				}

				const nlohmann::json data = nlohmann::json::parse(resp.body, nullptr, false);
				if (!data.is_object()) {
					retryable = true;
					throw std::runtime_error("Ungültige Server-Antwort.");
				}

				std::string content;
				if (data.contains("choices") && data["choices"].is_array() &&
				    !data["choices"].empty()) {
					const auto &c0 = data["choices"][0];
					if (c0.is_object() && c0.contains("message") && c0["message"].is_object() &&
					    c0["message"].contains("content") && c0["message"]["content"].is_string()) {
						content = c0["message"]["content"].get<std::string>();
					}
				}

				content = trim_str(content);
				if (content.empty()) {
					retryable = true;
					throw std::runtime_error("Leere Antwort vom Modell erhalten.");
				}

				std::string model_used = candidate;
				if (data.contains("model") && data["model"].is_string()) {
					const std::string mu = data["model"].get<std::string>();
					if (!mu.empty())
						model_used = mu;
				}

				const nlohmann::json parsed = parse_json_clean(content);
				if (!parsed.is_object() || !parsed.contains("items") || !parsed["items"].is_array() ||
				    parsed["items"].empty()) {
					throw std::runtime_error("Antwort enthielt keine Einträge (items).");
				}

				std::vector<AiPoint> items;
				for (const auto &it : parsed["items"]) {
					if (!it.is_object())
						continue;
					AiPoint pt;
					if (it.contains("zeile1") && it["zeile1"].is_string())
						pt.zeile1 = it["zeile1"].get<std::string>();
					if (it.contains("zeile2") && it["zeile2"].is_string())
						pt.zeile2 = it["zeile2"].get<std::string>();
					if (it.contains("zeile3") && it["zeile3"].is_string())
						pt.zeile3 = it["zeile3"].get<std::string>();
					items.push_back(std::move(pt));
				}

				if (items.empty()) {
					throw std::runtime_error("Antwort enthielt keine Einträge (items).");
				}

				const std::string referenz_md = read_file_utf8(referenz_path);
				if (!referenz_md.empty()) {
					const auto ref_table = parse_reference_table(referenz_md);
					enrich_titles_from_reference(items, ref_table);
				}

				return AiResult{std::move(items), std::move(model_used)};
			} catch (const std::exception &ex) {
				attempt_err = ex.what();
			}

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

	std::vector<AiPoint> items;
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
				items.push_back(AiPoint{before, num, after});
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
			items.push_back(AiPoint{label, "", rest});
			continue;
		}

		if (!items.empty()) {
			AiPoint &cur = items.back();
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
			result.push_back(std::move(it));
		}
	}
	return result;
}

} // namespace textbox_ai
