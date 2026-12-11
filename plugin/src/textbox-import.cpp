/*
 * textbox-import.cpp — Implementierung des Textbox-Imports (Forms-API, CSV, XLSX, ZIP) (v3).
 *
 * Zweck:
 *   - Parst Antworten aus Google Forms API JSON-Objekten.
 *   - Entpackt und liest ZIP-Archive und XLSX-Dateien über zlib / unz.
 *   - Parst CSV-Dateien mit robuster Erkennung von Trennzeichen, Anführungszeichen und Spalten.
 *   - Führt OAuth-Token-Erneuerung (Refresh Token) über WinHTTP durch (ohne externe Abhängigkeiten).
 *
 * Hinweis: Qt- und libobs-frei; wird auch in Standalone-Tests (test-textbox-import) verwendet.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-import.hpp"
#include "textbox-state.hpp"
#include "textbox-text-util.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <zlib.h>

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

namespace textbox_import {

namespace {

// Text-Helfer (trim_str/utf8_casefold/...) und WinHTTP-RAII kommen aus
// textbox-text-util.hpp (gemeinsam mit textbox-ai.cpp).
using textbox_text::is_ascii_space;
using textbox_text::split_char;
using textbox_text::trim_str;
using textbox_text::utf8_casefold;
#ifdef _WIN32
using textbox_text::utf8_to_wide;
using textbox_text::WinHttpHandle;
#endif

constexpr const char *kFormatErrorMsg =
	"Unbekanntes Dateiformat: keine Datenspalten gefunden (erwartet Tabellen-Columns mit Antworten).";
constexpr const char *kNoResponsesCsvMsg = "Die Datei enthält keine Antworten (nur die Kopfzeile).";
constexpr const char *kEmptyCsvMsg = "Die CSV-Datei ist leer.";
constexpr const char *kNoResponsesApiMsg = "Die JSON-Quelle liefert noch keine Antworten.";

bool row_has_content(const std::vector<std::string> &row)
{
	for (const auto &cell : row) {
		if (!trim_str(cell).empty())
			return true;
	}
	return false;
}

std::string get_record_trimmed(const Record &rec, const std::string &key)
{
	auto it = rec.find(key);
	if (it == rec.end())
		return {};
	return trim_str(it->second);
}

// Normalisiert deutsche (DD.MM.YYYY ...) und ISO-Zeitstempel für lexikographische Sortierung (neueste zuerst).
std::string sortable_timestamp_key(std::string_view raw_ts)
{
	const std::string ts = trim_str(raw_ts);
	if (ts.empty())
		return {};

	std::size_t p = 0;
	int day = 0;
	int day_digits = 0;
	while (p < ts.size() && std::isdigit(static_cast<unsigned char>(ts[p])) && day_digits < 2) {
		day = day * 10 + (ts[p] - '0');
		++p;
		++day_digits;
	}
	if (day_digits > 0 && p < ts.size() && ts[p] == '.') {
		++p;
		int month = 0;
		int month_digits = 0;
		while (p < ts.size() && std::isdigit(static_cast<unsigned char>(ts[p])) && month_digits < 2) {
			month = month * 10 + (ts[p] - '0');
			++p;
			++month_digits;
		}
		if (month_digits > 0 && p < ts.size() && ts[p] == '.') {
			++p;
			int year = 0;
			int year_digits = 0;
			while (p < ts.size() && std::isdigit(static_cast<unsigned char>(ts[p])) && year_digits < 4) {
				year = year * 10 + (ts[p] - '0');
				++p;
				++year_digits;
			}
			if (year_digits == 4) {
				char buf[16]{};
				std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", year, month, day);
				std::string rest = trim_str(std::string_view(ts).substr(p));
				if (rest.size() >= 2 && std::isdigit(static_cast<unsigned char>(rest[0])) &&
				    rest[1] == ':') {
					rest.insert(rest.begin(), '0');
				}
				return rest.empty() ? std::string(buf) : (std::string(buf) + " " + rest);
			}
		}
	}
	return ts;
}

#ifdef _WIN32

std::string url_encode(std::string_view sv)
{
	std::string out;
	out.reserve(sv.size() * 3);
	constexpr const char *hex = "0123456789ABCDEF";
	for (unsigned char c : sv) {
		if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' ||
		    c == '_' || c == '.' || c == '~') {
			out.push_back(static_cast<char>(c));
		} else {
			out.push_back('%');
			out.push_back(hex[(c >> 4) & 0x0F]);
			out.push_back(hex[c & 0x0F]);
		}
	}
	return out;
}

std::string format_http_error(DWORD status)
{
	if (status == 401)
		return "Google-API-Fehler 401 — Token abgelaufen oder ungültig";
	if (status == 403)
		return "Google-API-Fehler 403 — Zugriff verweigert";
	if (status == 404)
		return "Google-API-Fehler 404 — Formular nicht gefunden";
	// Rate-Limit und Serverfehler unterscheidbar machen.
	if (status == 429)
		return "Google-API-Fehler 429 — Rate Limit erreicht, erneut nach wenigen Sekunden";
	if (status >= 500)
		return "Google-API-Fehler " + std::to_string(status) + " — Serverfehler bei Google, erneut versuchen";
	return "Google-API-Fehler " + std::to_string(status) + " — Anfrage fehlgeschlagen";
}

struct HttpResponse {
	DWORD status = 0;
	std::string body;
	std::string content_type;
};

// generic = Abruf einer frei eingegebenen Daten-URL (Meldungen ohne "Google-API",
// Antwort hoechstens max_bytes gross; 0 = unbegrenzt).
std::optional<HttpResponse> winhttp_request(const std::string &method, const std::string &url,
					    const std::wstring &headers, const std::string &req_body,
					    std::string *out_error, bool require_https = false, bool generic = false,
					    std::size_t max_bytes = 0)
{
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
		if (out_error)
			*out_error = (generic ? "Ungültige URL: " : "Ungültige Google-API-URL: ") + url;
		return std::nullopt;
	}

	WinHttpHandle session(WinHttpOpen(L"OBS-Textbox/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
					  WINHTTP_NO_PROXY_BYPASS, 0));
	if (!session) {
		if (out_error)
			*out_error = "Netzwerkfehler: WinHttpOpen fehlgeschlagen (Fehler " +
				     std::to_string(GetLastError()) + ").";
		return std::nullopt;
	}

	WinHttpSetTimeouts(session, 10000, 10000, 10000, 30000);

	const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
	const std::wstring path(uc.lpszUrlPath, uc.dwUrlPathLength);
	WinHttpHandle connect(WinHttpConnect(session, host.c_str(), uc.nPort, 0));
	if (!connect) {
		if (out_error)
			*out_error = "Netzwerkfehler: Verbindung zu " + url + " fehlgeschlagen (Fehler " +
				     std::to_string(GetLastError()) + ").";
		return std::nullopt;
	}

	// Token-/OAuth-Endpunkte verlangen HTTPS — ein downgrade auf http
	// wäre Credential-Klartext im Netz.
	if (require_https && uc.nScheme != INTERNET_SCHEME_HTTPS) {
		if (out_error)
			*out_error = "HTTPS für diese Anfrage erforderlich — Anfrage abgebrochen.";
		return std::nullopt;
	}
	const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
	const std::wstring wmethod = utf8_to_wide(method);
	WinHttpHandle request(WinHttpOpenRequest(connect, wmethod.c_str(), path.c_str(), nullptr, WINHTTP_NO_REFERER,
						 WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
	if (!request) {
		if (out_error)
			*out_error = "Netzwerkfehler: WinHttpOpenRequest fehlgeschlagen (Fehler " +
				     std::to_string(GetLastError()) + ").";
		return std::nullopt;
	}
	// Abbruch (Dialog zu / Dock-Shutdown) schliesst den Request sofort.
	if (textbox_text::http_cancel_requested()) {
		if (out_error)
			*out_error = "Import abgebrochen.";
		return std::nullopt;
	}
	textbox_text::WinHttpCancelWatch cancel_watch(request);

	LPCWSTR hdr_ptr = headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str();
	DWORD hdr_len = headers.empty() ? 0 : static_cast<DWORD>(headers.size());
	LPVOID body_ptr = req_body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char *>(req_body.data());
	DWORD body_len = static_cast<DWORD>(req_body.size());

	if (!WinHttpSendRequest(request, hdr_ptr, hdr_len, body_ptr, body_len, body_len, 0) ||
	    !WinHttpReceiveResponse(request, nullptr)) {
		if (out_error)
			*out_error =
				cancel_watch.cancelled()
					? std::string("Import abgebrochen.")
					: std::string(
						  generic ? "Netzwerkfehler oder Zeitüberschreitung beim Abruf der URL (Fehler "
							  : "Netzwerkfehler oder Zeitüberschreitung bei der Google-API-Anfrage (Fehler ") +
						  std::to_string(GetLastError()) + ").";
		return std::nullopt;
	}

	DWORD status_code = 0;
	DWORD status_size = sizeof(status_code);
	WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
			    WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &status_size, WINHTTP_NO_HEADER_INDEX);

	std::string content_type;
	{
		DWORD ct_size = 0;
		WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX, nullptr,
				    &ct_size, WINHTTP_NO_HEADER_INDEX);
		if (ct_size > 0 && ct_size < 4096) {
			std::wstring wct(ct_size / sizeof(wchar_t) + 1, L'\0');
			if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX,
						wct.data(), &ct_size, WINHTTP_NO_HEADER_INDEX)) {
				wct.resize(ct_size / sizeof(wchar_t));
				for (wchar_t ch : wct)
					content_type.push_back(ch < 0x80 ? static_cast<char>(ch) : '?');
			}
		}
	}

	std::string resp_body;
	while (true) {
		DWORD avail = 0;
		if (cancel_watch.cancelled()) {
			if (out_error)
				*out_error = "Import abgebrochen.";
			return std::nullopt;
		}
		if (!WinHttpQueryDataAvailable(request, &avail))
			break;
		if (avail == 0)
			break;
		std::string chunk(avail, '\0');
		DWORD read = 0;
		if (!WinHttpReadData(request, chunk.data(), avail, &read))
			break;
		chunk.resize(read);
		resp_body.append(chunk);
		if (max_bytes > 0 && resp_body.size() > max_bytes) {
			if (out_error)
				*out_error = "Antwort zu groß (mehr als " + std::to_string(max_bytes / (1024 * 1024)) +
					     " MB).";
			return std::nullopt;
		}
	}

	return HttpResponse{status_code, std::move(resp_body), std::move(content_type)};
}

#endif // _WIN32

} // namespace

std::string normalize_header(std::string_view raw)
{
	std::string temp;
	temp.reserve(raw.size());

	for (std::size_t i = 0; i < raw.size();) {
		const unsigned char b0 = static_cast<unsigned char>(raw[i]);
		// U+FEFF BOM: EF BB BF -> entfernen
		if (b0 == 0xEF && i + 2 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xBB &&
		    static_cast<unsigned char>(raw[i + 2]) == 0xBF) {
			i += 3;
			continue;
		}
		// U+2012..U+2015: E2 80 92..95 -> '-'
		if (b0 == 0xE2 && i + 2 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0x80) {
			const unsigned char b2 = static_cast<unsigned char>(raw[i + 2]);
			if (b2 >= 0x92 && b2 <= 0x95) {
				temp.push_back('-');
				i += 3;
				continue;
			}
		}
		// U+2212 (Minus Sign): E2 88 92 -> '-'
		if (b0 == 0xE2 && i + 2 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0x88 &&
		    static_cast<unsigned char>(raw[i + 2]) == 0x92) {
			temp.push_back('-');
			i += 3;
			continue;
		}
		// U+00A0 (NBSP): C2 A0 -> ' '
		if (b0 == 0xC2 && i + 1 < raw.size() && static_cast<unsigned char>(raw[i + 1]) == 0xA0) {
			temp.push_back(' ');
			i += 2;
			continue;
		}
		temp.push_back(raw[i]);
		++i;
	}

	// Whitespace-Ketten -> ein Leerzeichen + trimmen
	std::string out;
	out.reserve(temp.size());
	bool in_space = false;
	for (std::size_t i = 0; i < temp.size(); ++i) {
		if (is_ascii_space(static_cast<unsigned char>(temp[i]))) {
			if (!out.empty())
				in_space = true;
		} else {
			if (in_space) {
				out.push_back(' ');
				in_space = false;
			}
			out.push_back(temp[i]);
		}
	}
	return out;
}

std::optional<std::string> header_key(std::string_view raw)
{
	const std::string title = normalize_header(raw);
	if (title.empty())
		return std::nullopt;

	const std::string lower = utf8_casefold(title);
	if (lower == "zeitstempel" || lower == "timestamp")
		return std::string("zeitstempel");
	if (lower == "woche")
		return std::string("woche");
	if (lower == "tag")
		return std::string("tag");
	if (lower == "verantwortlich")
		return std::string("verantwortlich");
	// Live-Formular (API): Kopffragen heißen „Datum“ und „Uhrzeit“
	if (lower == "datum")
		return std::string("woche");
	if (lower == "uhrzeit")
		return std::string("tag");

	// Block-Pattern: "^Block N - <Feld>" (z. B. "Block 1 - Nr", "Block 12 – Titel")
	// oder "^N. <Name> - <Feld>" (z. B. "1. Eröffnung - GL-Nummer").
	// normalize_header hat alle Bindestrich-Varianten auf '-' und Whitespace-Ketten
	// auf genau ein Leerzeichen normiert, daher ist der Trenner exakt " - ".
	const std::size_t sep = title.find(" - ");
	if (sep == std::string::npos || sep == 0)
		return std::nullopt;

	const std::string name = trim_str(std::string_view(title).substr(0, sep));
	const std::string field = trim_str(std::string_view(title).substr(sep + 3));
	if (name.empty() || field.empty())
		return std::nullopt;

	int index = 0;
	// (a) Bevorzugt: "Block N"-Match gegen PROGRAM_POINTS
	for (std::size_t i = 0; i < PROGRAM_POINTS.size(); ++i) {
		if (utf8_casefold(name) == utf8_casefold(PROGRAM_POINTS[i])) {
			index = static_cast<int>(i) + 1;
			break;
		}
	}
	// (b) Falls kein Block-Match: Digit-Prefix "^\d{1,2}\." erkennen
	//     (z. B. "1. Eröffnung" -> index=1)
	if (index == 0 && !name.empty() && std::isdigit(static_cast<unsigned char>(name[0]))) {
		const std::size_t dot_pos = name.find('.');
		if (dot_pos != std::string::npos && dot_pos >= 1 && dot_pos <= 2) {
			bool all_digits = true;
			for (std::size_t j = 0; j < dot_pos; ++j) {
				if (!std::isdigit(static_cast<unsigned char>(name[j]))) {
					all_digits = false;
					break;
				}
			}
			if (all_digits) {
				const int n = std::stoi(std::string(name.substr(0, dot_pos)));
				if (n >= 1 && n <= static_cast<int>(PROGRAM_POINTS.size())) {
					index = n;
				}
			}
		}
	}
	if (index == 0)
		return std::nullopt;

	const std::string field_lower = utf8_casefold(field);
	std::string_view field_key;
	if (field_lower == "nr" || field_lower == "nummer" || field_lower == "gl-nummer" ||
	    field_lower == "gl nummer") {
		field_key = "nr";
	} else if (field_lower == "zeilen" || field_lower == "verse" || field_lower == "vers") {
		field_key = "zeilen";
	} else if (field_lower == "titel" || field_lower == "lied" || field_lower == "liedtitel") {
		field_key = "titel";
	} else {
		return std::nullopt;
	}

	return std::to_string(index) + "." + std::string(field_key);
}

std::vector<std::vector<std::string>> parse_csv(const std::string &text)
{
	std::string_view sv(text);
	// Optionaler UTF-8 BOM am Dateianfang entfernen
	if (sv.size() >= 3 && static_cast<unsigned char>(sv[0]) == 0xEF && static_cast<unsigned char>(sv[1]) == 0xBB &&
	    static_cast<unsigned char>(sv[2]) == 0xBF) {
		sv.remove_prefix(3);
	}

	// Erste nicht-leere Zeile für Trennzeichen-Erkennung (wie Python text.lstrip().splitlines()[0])
	std::size_t lstrip_pos = 0;
	while (lstrip_pos < sv.size() && is_ascii_space(static_cast<unsigned char>(sv[lstrip_pos])))
		++lstrip_pos;

	if (lstrip_pos >= sv.size())
		return {};

	std::size_t line_end = lstrip_pos;
	while (line_end < sv.size() && sv[line_end] != '\r' && sv[line_end] != '\n')
		++line_end;

	const std::string_view first_line = sv.substr(lstrip_pos, line_end - lstrip_pos);
	std::size_t semi_count = 0;
	std::size_t comma_count = 0;
	for (char c : first_line) {
		if (c == ';')
			++semi_count;
		else if (c == ',')
			++comma_count;
	}
	const char delimiter = (semi_count > comma_count) ? ';' : ',';

	std::vector<std::vector<std::string>> table;
	std::vector<std::string> current_row;
	std::string current_field;
	bool in_quotes = false;
	bool at_field_start = true;

	for (std::size_t i = 0; i < sv.size(); ++i) {
		const char c = sv[i];
		if (in_quotes) {
			if (c == '"') {
				if (i + 1 < sv.size() && sv[i + 1] == '"') {
					current_field.push_back('"');
					++i;
				} else {
					in_quotes = false;
				}
			} else {
				current_field.push_back(c);
			}
		} else if (at_field_start) {
			if (c == '"') {
				in_quotes = true;
				at_field_start = false;
			} else if (c == delimiter) {
				current_row.push_back(std::move(current_field));
				current_field.clear();
				at_field_start = true;
			} else if (c == '\r' || c == '\n') {
				if (c == '\r' && i + 1 < sv.size() && sv[i + 1] == '\n')
					++i;
				current_row.push_back(std::move(current_field));
				current_field.clear();
				if (row_has_content(current_row))
					table.push_back(std::move(current_row));
				current_row.clear();
				at_field_start = true;
			} else {
				current_field.push_back(c);
				at_field_start = false;
			}
		} else {
			if (c == delimiter) {
				current_row.push_back(std::move(current_field));
				current_field.clear();
				at_field_start = true;
			} else if (c == '\r' || c == '\n') {
				if (c == '\r' && i + 1 < sv.size() && sv[i + 1] == '\n')
					++i;
				current_row.push_back(std::move(current_field));
				current_field.clear();
				if (row_has_content(current_row))
					table.push_back(std::move(current_row));
				current_row.clear();
				at_field_start = true;
			} else {
				current_field.push_back(c);
			}
		}
	}

	if (!current_field.empty() || !current_row.empty()) {
		current_row.push_back(std::move(current_field));
		if (row_has_content(current_row))
			table.push_back(std::move(current_row));
	}

	return table;
}

ImportError parse_records(const std::vector<std::string> &header, const std::vector<std::vector<std::string>> &rows,
			  std::vector<Record> &out_records, std::string *out_error)
{
	out_records.clear();
	std::map<std::string, std::size_t> columns;
	for (std::size_t pos = 0; pos < header.size(); ++pos) {
		auto key = header_key(header[pos]);
		if (key && columns.find(*key) == columns.end()) {
			columns[*key] = pos;
		}
	}

	bool has_point_1 = false;
	for (const auto &kv : columns) {
		if (kv.first.rfind("1.", 0) == 0) {
			has_point_1 = true;
			break;
		}
	}

	if (!has_point_1) {
		if (out_error)
			*out_error = kFormatErrorMsg;
		return ImportError::Format;
	}

	for (const auto &row : rows) {
		if (!row_has_content(row))
			continue;
		Record rec;
		for (const auto &kv : columns) {
			const std::string &key = kv.first;
			const std::size_t pos = kv.second;
			rec[key] = (pos < row.size()) ? trim_str(row[pos]) : std::string{};
		}
		for (std::size_t pos = 0; pos < header.size(); ++pos) {
			const auto key = header_key(header[pos]);
			const bool is_point = key.has_value() && !key->empty() &&
					      std::isdigit(static_cast<unsigned char>(key->front()));
			if (is_point)
				continue;
			std::string_view hdr_sv(header[pos]);
			if (hdr_sv.size() >= 3 && static_cast<unsigned char>(hdr_sv[0]) == 0xEF &&
			    static_cast<unsigned char>(hdr_sv[1]) == 0xBB &&
			    static_cast<unsigned char>(hdr_sv[2]) == 0xBF) {
				hdr_sv.remove_prefix(3);
			}
			const std::string col_name = trim_str(hdr_sv);
			const std::string val = (pos < row.size()) ? trim_str(row[pos]) : std::string{};
			if (!col_name.empty() && !val.empty())
				rec.fields.emplace_back(col_name, val);
		}
		out_records.push_back(std::move(rec));
	}

	if (out_records.empty()) {
		if (out_error)
			*out_error = kNoResponsesCsvMsg;
		return ImportError::NoResponses;
	}

	if (out_error)
		out_error->clear();
	return ImportError::None;
}

// Konvertiert einen einzelnen Record in eine TextboxService-Struktur (12 Einträge).
TextboxService to_service(const Record &record)
{
	TextboxService svc;
	svc.woche = get_record_trimmed(record, "woche");
	svc.tag = get_record_trimmed(record, "tag");
	svc.verantwortlich = get_record_trimmed(record, "verantwortlich");
	svc.zeitstempel = get_record_trimmed(record, "zeitstempel");
	svc.punkte.resize(PROGRAM_POINTS.size());

	for (std::size_t i = 0; i < PROGRAM_POINTS.size(); ++i) {
		const std::string prefix = std::to_string(i + 1) + ".";
		svc.punkte[i].nr = get_record_trimmed(record, prefix + "nr");
		svc.punkte[i].zeilen = get_record_trimmed(record, prefix + "zeilen");
		svc.punkte[i].titel = get_record_trimmed(record, prefix + "titel");
		svc.lines.push_back(ImportEntry({svc.punkte[i].nr, svc.punkte[i].zeilen, svc.punkte[i].titel},
						{"Nr", "Zeilen", "Titel"}));
	}
	svc.fields = record.fields;
	if (svc.fields.empty()) {
		if (!svc.zeitstempel.empty())
			svc.fields.emplace_back("Zeitstempel", svc.zeitstempel);
		if (!svc.woche.empty())
			svc.fields.emplace_back("Woche", svc.woche);
		if (!svc.tag.empty())
			svc.fields.emplace_back("Tag", svc.tag);
		if (!svc.verantwortlich.empty())
			svc.fields.emplace_back("Verantwortlich", svc.verantwortlich);
	}
	return svc;
}

// Baut ein TextboxImportResult aus einer einzelnen Einreichung (inkl. service und services).
TextboxImportResult to_import_result(const TextboxService &service)
{
	TextboxImportResult res;
	res.woche = service.woche;
	res.tag = service.tag;
	res.verantwortlich = service.verantwortlich;
	res.zeitstempel = service.zeitstempel;
	res.punkte = service.punkte;
	res.service = service;
	res.services.push_back(service);
	return res;
}

TextboxImportResult to_import_result(const Record &record)
{
	return to_import_result(to_service(record));
}

TextboxImportResult to_import_result(const std::vector<Record> &records)
{
	if (records.empty())
		return to_import_result(Record{});

	// Alle gefundenen Einreichungen sammeln und neueste zuerst nach Zeitstempel sortieren.
	std::vector<TextboxService> services;
	services.reserve(records.size());
	for (auto it = records.rbegin(); it != records.rend(); ++it) {
		services.push_back(to_service(*it));
	}
	std::stable_sort(services.begin(), services.end(), [](const TextboxService &a, const TextboxService &b) {
		return sortable_timestamp_key(a.zeitstempel) > sortable_timestamp_key(b.zeitstempel);
	});

	TextboxImportResult res;
	res.services = std::move(services);
	res.service = res.services.front();
	res.woche = res.service.woche;
	res.tag = res.service.tag;
	res.verantwortlich = res.service.verantwortlich;
	res.zeitstempel = res.service.zeitstempel;
	res.punkte = res.service.punkte;
	return res;
}

ImportError parse_csv_string(const std::string &text, TextboxImportResult &out_result, std::size_t *out_count,
			     std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	const auto table = parse_csv(text);
	if (table.empty()) {
		if (out_error)
			*out_error = kEmptyCsvMsg;
		return ImportError::Format;
	}

	const std::vector<std::string> &header = table.front();
	const std::vector<std::vector<std::string>> data_rows(table.begin() + 1, table.end());

	std::vector<Record> records;
	const ImportError err = parse_records(header, data_rows, records, out_error);
	if (err != ImportError::None)
		return err;

	if (out_count)
		*out_count = records.size();
	out_result = to_import_result(records);
	return ImportError::None;
}

ImportError parse_csv_file(const std::filesystem::path &path, TextboxImportResult &out_result, std::size_t *out_count,
			   std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	std::ifstream in(path, std::ios::binary);
	if (!in) {
		if (out_error)
			*out_error = "CSV-Datei konnte nicht gelesen werden: " + path.u8string();
		return ImportError::File;
	}
	// Harte Size-Cap — sonst OOM bei pathologisch großen Dateien.
	{
		std::error_code sz_ec;
		const auto sz = std::filesystem::file_size(path, sz_ec);
		if (!sz_ec && sz > 50u * 1024u * 1024u) {
			if (out_error)
				*out_error = "CSV-Datei zu groß (>50 MB): " + path.u8string();
			return ImportError::File;
		}
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	return parse_csv_string(ss.str(), out_result, out_count, out_error);
}

namespace {

std::uint16_t read_le16(std::string_view data, std::size_t pos)
{
	return static_cast<std::uint16_t>(static_cast<unsigned char>(data[pos])) |
	       (static_cast<std::uint16_t>(static_cast<unsigned char>(data[pos + 1])) << 8);
}

std::uint32_t read_le32(std::string_view data, std::size_t pos)
{
	return static_cast<std::uint32_t>(static_cast<unsigned char>(data[pos])) |
	       (static_cast<std::uint32_t>(static_cast<unsigned char>(data[pos + 1])) << 8) |
	       (static_cast<std::uint32_t>(static_cast<unsigned char>(data[pos + 2])) << 16) |
	       (static_cast<std::uint32_t>(static_cast<unsigned char>(data[pos + 3])) << 24);
}

// M4-T1: write_le16/write_le32 + build_zip_archive wurden in die Test-Translation
// verschoben — die Produktions-DLL exportiert keinen ZIP-Writer mehr.

struct ZipMember {
	std::string name;
	std::uint16_t compression_method = 0;
	std::uint32_t compressed_size = 0;
	std::uint32_t uncompressed_size = 0;
	std::uint32_t local_header_offset = 0;
};

bool parse_zip_directory(std::string_view data, std::vector<ZipMember> &out_members)
{
	out_members.clear();
	if (data.size() < 22)
		return false;

	const std::size_t max_back = std::min<std::size_t>(data.size(), 65557);
	const std::size_t min_pos = data.size() - max_back;
	std::size_t eocd_pos = std::string_view::npos;

	for (std::size_t pos = data.size() - 22;; --pos) {
		if (static_cast<unsigned char>(data[pos]) == 0x50 &&
		    static_cast<unsigned char>(data[pos + 1]) == 0x4B &&
		    static_cast<unsigned char>(data[pos + 2]) == 0x05 &&
		    static_cast<unsigned char>(data[pos + 3]) == 0x06) {
			const std::uint16_t comment_len = read_le16(data, pos + 20);
			if (pos + 22 + comment_len <= data.size()) {
				eocd_pos = pos;
				break;
			}
		}
		if (pos == min_pos)
			break;
	}

	if (eocd_pos == std::string_view::npos)
		return false;

	const std::uint16_t total_entries = read_le16(data, eocd_pos + 10);
	const std::uint32_t cd_size = read_le32(data, eocd_pos + 12);
	const std::uint32_t cd_offset = read_le32(data, eocd_pos + 16);

	if (static_cast<std::uint64_t>(cd_offset) + static_cast<std::uint64_t>(cd_size) > data.size())
		return false;

	std::size_t pos = cd_offset;
	const std::size_t cd_end = cd_offset + cd_size;

	for (std::uint16_t i = 0; i < total_entries && pos < cd_end; ++i) {
		if (pos + 46 > data.size())
			return false;
		if (static_cast<unsigned char>(data[pos]) != 0x50 ||
		    static_cast<unsigned char>(data[pos + 1]) != 0x4B ||
		    static_cast<unsigned char>(data[pos + 2]) != 0x01 ||
		    static_cast<unsigned char>(data[pos + 3]) != 0x02) {
			return false;
		}

		ZipMember m;
		m.compression_method = read_le16(data, pos + 10);
		m.compressed_size = read_le32(data, pos + 20);
		m.uncompressed_size = read_le32(data, pos + 24);
		const std::uint16_t name_len = read_le16(data, pos + 28);
		const std::uint16_t extra_len = read_le16(data, pos + 30);
		const std::uint16_t comment_len = read_le16(data, pos + 32);
		m.local_header_offset = read_le32(data, pos + 42);

		const std::size_t next_pos = pos + 46 + name_len + extra_len + comment_len;
		if (next_pos > data.size())
			return false;

		m.name = std::string(data.substr(pos + 46, name_len));
		out_members.push_back(std::move(m));
		pos = next_pos;
	}

	return true;
}

// Hartes Decompress-Cap (64 MB) gegen Zip-Bomben pro Eintrag und über das gesamte Archiv.
constexpr size_t kMaxInflateBytes = 64 * 1024 * 1024;

std::optional<std::string> inflate_data_impl(std::string_view compressed, std::size_t uncompressed_hint,
					     int window_bits, bool *out_limit_exceeded)
{
	if (out_limit_exceeded)
		*out_limit_exceeded = false;

	z_stream zs{};
	zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(compressed.data()));
	zs.avail_in = static_cast<uInt>(compressed.size());

	if (inflateInit2(&zs, window_bits) != Z_OK)
		return std::nullopt;

	std::string out;
	if (uncompressed_hint > 0 && uncompressed_hint <= kMaxInflateBytes)
		out.reserve(uncompressed_hint);

	char buf[16384];
	int ret = Z_OK;
	while (ret == Z_OK) {
		zs.next_out = reinterpret_cast<Bytef *>(buf);
		zs.avail_out = static_cast<uInt>(sizeof(buf));
		ret = inflate(&zs, Z_NO_FLUSH);
		if (ret != Z_OK && ret != Z_STREAM_END) {
			inflateEnd(&zs);
			return std::nullopt;
		}
		const std::size_t have = sizeof(buf) - zs.avail_out;
		if (out.size() + have > kMaxInflateBytes) {
			if (out_limit_exceeded)
				*out_limit_exceeded = true;
			inflateEnd(&zs);
			return std::nullopt;
		}
		out.append(buf, have);
	}
	inflateEnd(&zs);
	return out;
}

} // namespace

std::optional<std::string> inflate_data(std::string_view compressed, std::size_t uncompressed_hint, int window_bits)
{
	return inflate_data_impl(compressed, uncompressed_hint, window_bits, nullptr);
}

namespace {

std::optional<std::string> extract_zip_member(std::string_view data, const ZipMember &m,
					      bool *out_limit_exceeded = nullptr)
{
	if (out_limit_exceeded)
		*out_limit_exceeded = false;

	const std::uint64_t lhoff = m.local_header_offset;
	if (lhoff + 30 > data.size())
		return std::nullopt;

	if (static_cast<unsigned char>(data[static_cast<std::size_t>(lhoff)]) != 0x50 ||
	    static_cast<unsigned char>(data[static_cast<std::size_t>(lhoff + 1)]) != 0x4B ||
	    static_cast<unsigned char>(data[static_cast<std::size_t>(lhoff + 2)]) != 0x03 ||
	    static_cast<unsigned char>(data[static_cast<std::size_t>(lhoff + 3)]) != 0x04) {
		return std::nullopt;
	}

	const std::uint16_t lf_name_len = read_le16(data, static_cast<std::size_t>(lhoff + 26));
	const std::uint16_t lf_extra_len = read_le16(data, static_cast<std::size_t>(lhoff + 28));
	const std::uint64_t data_offset = lhoff + 30 + lf_name_len + lf_extra_len;

	if (data_offset + m.compressed_size > data.size())
		return std::nullopt;

	const std::string_view comp_slice = data.substr(static_cast<std::size_t>(data_offset), m.compressed_size);

	if (m.compression_method == 0) {
		if (comp_slice.size() > kMaxInflateBytes) {
			if (out_limit_exceeded)
				*out_limit_exceeded = true;
			return std::nullopt;
		}
		return std::string(comp_slice);
	}
	if (m.compression_method == 8) {
		if (comp_slice.empty() && m.uncompressed_size == 0)
			return std::string{};
		bool limit_raw = false;
		if (auto res = inflate_data_impl(comp_slice, m.uncompressed_size, -MAX_WBITS, &limit_raw))
			return res;
		if (limit_raw) {
			if (out_limit_exceeded)
				*out_limit_exceeded = true;
			return std::nullopt;
		}
		return inflate_data_impl(comp_slice, m.uncompressed_size, MAX_WBITS, out_limit_exceeded);
	}
	return std::nullopt;
}

// Entpackt alle ZIP-Einträge unter Einhaltung eines gemeinsamen 64-MB-Gesamtbudgets.
bool extract_zip_entries(std::string_view data, const std::vector<ZipMember> &members,
			 std::unordered_map<std::string, std::string> &out_entries, std::string *out_error)
{
	out_entries.clear();
	std::size_t total_uncompressed = 0;
	for (const auto &m : members) {
		if (m.uncompressed_size > kMaxInflateBytes ||
		    total_uncompressed + m.uncompressed_size > kMaxInflateBytes) {
			if (out_error)
				*out_error = "ZIP-Archiv zu groß (Zip-Bomb-Schutz)";
			return false;
		}
		bool limit_exceeded = false;
		auto extracted = extract_zip_member(data, m, &limit_exceeded);
		if (!extracted) {
			if (limit_exceeded && out_error)
				*out_error = "ZIP-Archiv zu groß (Zip-Bomb-Schutz)";
			return false;
		}
		if (total_uncompressed + extracted->size() > kMaxInflateBytes) {
			if (out_error)
				*out_error = "ZIP-Archiv zu groß (Zip-Bomb-Schutz)";
			return false;
		}
		total_uncompressed += extracted->size();
		out_entries[m.name] = std::move(*extracted);
	}
	return true;
}

std::string normalize_zip_entry_name(std::string_view name)
{
	std::string out;
	out.reserve(name.size());
	for (char c : name) {
		out.push_back(c == '\\' ? '/' : c);
	}
	while (!out.empty() && out.front() == '/')
		out.erase(out.begin());
	return out;
}

void append_utf8_codepoint(std::string &out, std::uint32_t cp)
{
	// UTF-16-Surrogate-Codepoints (U+D800..U+DFFF) sind in UTF-8 ungültig -> U+FFFD (EF BF BD)
	if (cp >= 0xD800 && cp <= 0xDFFF) {
		cp = 0xFFFD;
	}
	if (cp <= 0x7F) {
		out.push_back(static_cast<char>(cp));
	} else if (cp <= 0x7FF) {
		out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp <= 0xFFFF) {
		out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	} else if (cp <= 0x10FFFF) {
		out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
		out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
	}
}

bool is_tag_delim(char c)
{
	return c == '>' || c == '/' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

std::size_t find_xml_tag(std::string_view xml, std::string_view tag_name, std::size_t start_pos)
{
	const std::string needle = "<" + std::string(tag_name);
	std::size_t pos = start_pos;
	while (true) {
		pos = xml.find(needle, pos);
		if (pos == std::string_view::npos)
			return std::string_view::npos;
		const std::size_t after = pos + needle.size();
		if (after < xml.size() && is_tag_delim(xml[after]))
			return pos;
		pos += 1;
	}
}

std::string extract_xml_attr(std::string_view tag_header, std::string_view attr_name)
{
	std::size_t pos = 0;
	while (pos < tag_header.size()) {
		pos = tag_header.find(attr_name, pos);
		if (pos == std::string_view::npos)
			return {};
		const bool valid_before = (pos == 0) || is_ascii_space(static_cast<unsigned char>(tag_header[pos - 1]));
		std::size_t eq_pos = pos + attr_name.size();
		while (eq_pos < tag_header.size() && is_ascii_space(static_cast<unsigned char>(tag_header[eq_pos])))
			++eq_pos;
		if (valid_before && eq_pos < tag_header.size() && tag_header[eq_pos] == '=') {
			std::size_t q_pos = eq_pos + 1;
			while (q_pos < tag_header.size() &&
			       is_ascii_space(static_cast<unsigned char>(tag_header[q_pos])))
				++q_pos;
			if (q_pos < tag_header.size() && (tag_header[q_pos] == '"' || tag_header[q_pos] == '\'')) {
				const char quote = tag_header[q_pos];
				const std::size_t end_q = tag_header.find(quote, q_pos + 1);
				if (end_q != std::string_view::npos)
					return std::string(tag_header.substr(q_pos + 1, end_q - (q_pos + 1)));
			}
		}
		pos += attr_name.size();
	}
	return {};
}

std::string extract_all_t_elements(std::string_view xml)
{
	std::string result;
	std::size_t pos = 0;
	while (true) {
		const std::size_t t_start = find_xml_tag(xml, "t", pos);
		if (t_start == std::string_view::npos)
			break;
		const std::size_t t_gt = xml.find('>', t_start + 2);
		if (t_gt == std::string_view::npos)
			break;
		if (t_gt > t_start && xml[t_gt - 1] == '/') {
			pos = t_gt + 1;
			continue;
		}
		const std::size_t t_close = xml.find("</t>", t_gt + 1);
		if (t_close == std::string_view::npos)
			break;
		result += decode_xml_entities(xml.substr(t_gt + 1, t_close - (t_gt + 1)));
		pos = t_close + 4;
	}
	return result;
}

std::string extract_first_v_element(std::string_view xml)
{
	const std::size_t v_start = find_xml_tag(xml, "v", 0);
	if (v_start == std::string_view::npos)
		return {};
	const std::size_t v_gt = xml.find('>', v_start + 2);
	if (v_gt == std::string_view::npos || (v_gt > v_start && xml[v_gt - 1] == '/'))
		return {};
	const std::size_t v_close = xml.find("</v>", v_gt + 1);
	if (v_close == std::string_view::npos)
		return {};
	return decode_xml_entities(xml.substr(v_gt + 1, v_close - (v_gt + 1)));
}

std::vector<std::string> parse_shared_strings_xml(std::string_view xml)
{
	std::vector<std::string> strings;
	std::size_t pos = 0;
	while (true) {
		const std::size_t si_start = find_xml_tag(xml, "si", pos);
		if (si_start == std::string_view::npos)
			break;
		const std::size_t si_gt = xml.find('>', si_start + 3);
		if (si_gt == std::string_view::npos)
			break;
		if (si_gt > si_start && xml[si_gt - 1] == '/') {
			strings.emplace_back();
			pos = si_gt + 1;
			continue;
		}
		const std::size_t si_close = xml.find("</si>", si_gt + 1);
		if (si_close == std::string_view::npos)
			break;
		strings.push_back(extract_all_t_elements(xml.substr(si_gt + 1, si_close - (si_gt + 1))));
		pos = si_close + 5;
	}
	return strings;
}

int parse_col_index_from_ref(std::string_view r_attr)
{
	// Excel-Referenzen haben max. 3 Buchstaben; längere refs in präparierten
	// XLSX laufen sonst in signed-Overflow -> riesige/negative col_idx -> bad_alloc.
	int col = 0;
	bool has_letters = false;
	int letters = 0;
	for (char c : r_attr) {
		if (letters >= 3)
			return -1; // unreferenzierte/defekte Ref -> Zellblock wird verworfen
		if (c >= 'A' && c <= 'Z') {
			col = col * 26 + (c - 'A' + 1);
			has_letters = true;
		} else if (c >= 'a' && c <= 'z') {
			col = col * 26 + (c - 'a' + 1);
			has_letters = true;
		} else {
			break;
		}
		letters++;
	}
	if (!has_letters)
		return -1;
	if (col > 16384) // Excel-Spaltenlimit
		return 16383;
	return col - 1;
}

std::vector<std::vector<std::string>> parse_sheet_xml(std::string_view xml,
						      const std::vector<std::string> &shared_strings)
{
	std::vector<std::vector<std::string>> rows;
	std::size_t pos = 0;
	while (true) {
		const std::size_t row_start = find_xml_tag(xml, "row", pos);
		if (row_start == std::string_view::npos)
			break;
		const std::size_t row_gt = xml.find('>', row_start + 4);
		if (row_gt == std::string_view::npos)
			break;
		if (row_gt > row_start && xml[row_gt - 1] == '/') {
			pos = row_gt + 1;
			continue;
		}
		const std::size_t row_close = xml.find("</row>", row_gt + 1);
		if (row_close == std::string_view::npos)
			break;

		const std::string_view row_inner = xml.substr(row_gt + 1, row_close - (row_gt + 1));
		std::vector<std::string> row_cells;
		int next_col = 0;
		std::size_t c_pos = 0;

		while (true) {
			const std::size_t c_start = find_xml_tag(row_inner, "c", c_pos);
			if (c_start == std::string_view::npos)
				break;
			const std::size_t c_gt = row_inner.find('>', c_start + 2);
			if (c_gt == std::string_view::npos)
				break;

			const std::string_view c_header = row_inner.substr(c_start + 2, c_gt - (c_start + 2));
			const std::string r_attr = extract_xml_attr(c_header, "r");
			const std::string t_attr = extract_xml_attr(c_header, "t");

			int col_idx = parse_col_index_from_ref(r_attr);
			if (col_idx < 0)
				col_idx = next_col;
			next_col = col_idx + 1;

			std::string cell_val;
			if (c_gt > c_start && row_inner[c_gt - 1] == '/') {
				c_pos = c_gt + 1;
			} else {
				const std::size_t c_close = row_inner.find("</c>", c_gt + 1);
				if (c_close == std::string_view::npos)
					break;
				const std::string_view c_inner = row_inner.substr(c_gt + 1, c_close - (c_gt + 1));

				if (t_attr == "s") {
					const std::string idx_str = trim_str(extract_first_v_element(c_inner));
					if (!idx_str.empty()) {
						try {
							const std::size_t s_idx = std::stoull(idx_str);
							if (s_idx < shared_strings.size())
								cell_val = shared_strings[s_idx];
						} catch (...) {
						}
					}
				} else if (t_attr == "inlineStr") {
					cell_val = extract_all_t_elements(c_inner);
				} else {
					cell_val = extract_first_v_element(c_inner);
					if (cell_val.empty() &&
					    find_xml_tag(c_inner, "is", 0) != std::string_view::npos) {
						cell_val = extract_all_t_elements(c_inner);
					}
				}
				c_pos = c_close + 4;
			}

			if (static_cast<std::size_t>(col_idx) >= row_cells.size())
				row_cells.resize(static_cast<std::size_t>(col_idx) + 1);
			row_cells[static_cast<std::size_t>(col_idx)] = std::move(cell_val);
		}

		if (row_has_content(row_cells))
			rows.push_back(std::move(row_cells));

		pos = row_close + 6;
	}
	return rows;
}

} // namespace

std::string decode_xml_entities(std::string_view raw)
{
	std::string out;
	out.reserve(raw.size());

	for (std::size_t i = 0; i < raw.size(); ++i) {
		if (raw[i] == '&') {
			const std::size_t semi = raw.find(';', i + 1);
			if (semi != std::string_view::npos && semi > i + 1 && (semi - i) <= 12) {
				const std::string_view ent = raw.substr(i + 1, semi - (i + 1));
				if (ent == "amp") {
					out.push_back('&');
					i = semi;
					continue;
				}
				if (ent == "lt") {
					out.push_back('<');
					i = semi;
					continue;
				}
				if (ent == "gt") {
					out.push_back('>');
					i = semi;
					continue;
				}
				if (ent == "quot") {
					out.push_back('"');
					i = semi;
					continue;
				}
				if (ent == "apos") {
					out.push_back('\'');
					i = semi;
					continue;
				}
				if (ent.size() >= 2 && ent[0] == '#') {
					std::uint32_t cp = 0;
					bool valid = true;
					if (ent[1] == 'x' || ent[1] == 'X') {
						if (ent.size() < 3)
							valid = false;
						for (std::size_t k = 2; k < ent.size(); ++k) {
							const char hc = ent[k];
							if (hc >= '0' && hc <= '9')
								cp = (cp << 4) | static_cast<std::uint32_t>(hc - '0');
							else if (hc >= 'a' && hc <= 'f')
								cp = (cp << 4) |
								     static_cast<std::uint32_t>(hc - 'a' + 10);
							else if (hc >= 'A' && hc <= 'F')
								cp = (cp << 4) |
								     static_cast<std::uint32_t>(hc - 'A' + 10);
							else {
								valid = false;
								break;
							}
						}
					} else {
						for (std::size_t k = 1; k < ent.size(); ++k) {
							const char dc = ent[k];
							if (dc >= '0' && dc <= '9')
								cp = cp * 10 + static_cast<std::uint32_t>(dc - '0');
							else {
								valid = false;
								break;
							}
						}
					}
					if (valid && cp > 0 && cp <= 0x10FFFF) {
						append_utf8_codepoint(out, cp);
						i = semi;
						continue;
					}
				}
			}
		}
		out.push_back(raw[i]);
	}

	return out;
}

ImportError read_xlsx_rows(std::string_view data, std::vector<std::vector<std::string>> &out_rows,
			   std::string *out_error)
{
	std::vector<ZipMember> members;
	if (!parse_zip_directory(data, members)) {
		if (out_error)
			*out_error = "Die XLSX-Datei ist beschädigt oder kein gültiges Archiv.";
		return ImportError::Format;
	}

	const ZipMember *sheet_member = nullptr;
	const ZipMember *sst_member = nullptr;
	for (const auto &m : members) {
		const std::string norm = normalize_zip_entry_name(m.name);
		if (norm == "xl/worksheets/sheet1.xml")
			sheet_member = &m;
		else if (norm == "xl/sharedStrings.xml")
			sst_member = &m;
	}

	if (!sheet_member) {
		if (out_error)
			*out_error = "Die XLSX-Datei enthält kein Arbeitsblatt (xl/worksheets/sheet1.xml).";
		return ImportError::Format;
	}

	std::unordered_map<std::string, std::string> extracted_entries;
	std::string zip_err;
	if (!extract_zip_entries(data, members, extracted_entries, &zip_err)) {
		if (out_error) {
			*out_error = !zip_err.empty() ? zip_err : "Die XLSX-Datei konnte nicht entpackt werden.";
		}
		return ImportError::Format;
	}

	std::vector<std::string> shared_strings;
	if (sst_member) {
		auto sst_it = extracted_entries.find(sst_member->name);
		if (sst_it == extracted_entries.end()) {
			if (out_error)
				*out_error = "sharedStrings.xml in der XLSX-Datei konnte nicht entpackt werden.";
			return ImportError::Format;
		}
		shared_strings = parse_shared_strings_xml(sst_it->second);
	}

	auto sheet_it = extracted_entries.find(sheet_member->name);
	if (sheet_it == extracted_entries.end()) {
		if (out_error)
			*out_error = "sheet1.xml in der XLSX-Datei konnte nicht entpackt werden.";
		return ImportError::Format;
	}

	out_rows = parse_sheet_xml(sheet_it->second, shared_strings);
	if (out_rows.empty()) {
		if (out_error)
			*out_error = "Die XLSX-Datei ist leer.";
		return ImportError::Format;
	}
	return ImportError::None;
}

ImportError parse_xlsx_bytes(std::string_view data, TextboxImportResult &out_result, std::size_t *out_count,
			     std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	std::vector<std::vector<std::string>> rows;
	if (const ImportError e = read_xlsx_rows(data, rows, out_error); e != ImportError::None)
		return e;

	const std::vector<std::string> &header = rows.front();
	const std::vector<std::vector<std::string>> data_rows(rows.begin() + 1, rows.end());

	std::vector<Record> records;
	const ImportError err = parse_records(header, data_rows, records, out_error);
	if (err != ImportError::None)
		return err;

	if (out_count)
		*out_count = records.size();
	out_result = to_import_result(records);
	return ImportError::None;
}

ImportError parse_xlsx_file(const std::filesystem::path &path, TextboxImportResult &out_result, std::size_t *out_count,
			    std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	std::ifstream in(path, std::ios::binary);
	if (!in) {
		if (out_error)
			*out_error = "XLSX-Datei konnte nicht gelesen werden: " + path.u8string();
		return ImportError::File;
	}
	// Size-Cap gegen pathologisch große Dateien (OOM).
	{
		std::error_code sz_ec;
		const auto sz = std::filesystem::file_size(path, sz_ec);
		if (!sz_ec && sz > 50u * 1024u * 1024u) {
			if (out_error)
				*out_error = "XLSX-Datei zu groß (>50 MB): " + path.u8string();
			return ImportError::File;
		}
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	const std::string bytes = ss.str();
	return parse_xlsx_bytes(bytes, out_result, out_count, out_error);
}

ImportError read_zip_first_csv(std::string_view data, std::string &out_csv, std::string *out_error)
{
	std::vector<ZipMember> members;
	if (!parse_zip_directory(data, members)) {
		if (out_error)
			*out_error = "Die ZIP-Datei ist beschädigt oder kein gültiges Archiv.";
		return ImportError::Format;
	}

	std::vector<std::string> candidate_names;
	for (const auto &m : members) {
		const std::string lower_name = utf8_casefold(m.name);
		if (lower_name.size() < 4 || lower_name.substr(lower_name.size() - 4) != ".csv") {
			continue;
		}
		std::string basename = m.name;
		const std::size_t slash = basename.find_last_of("/\\");
		if (slash != std::string::npos)
			basename = basename.substr(slash + 1);
		if (basename.empty() || basename.rfind(".", 0) == 0 || basename.rfind("__", 0) == 0)
			continue;
		candidate_names.push_back(m.name);
	}

	std::sort(candidate_names.begin(), candidate_names.end());
	if (candidate_names.empty()) {
		if (out_error)
			*out_error = "Die ZIP-Datei enthält keine CSV-Datei.";
		return ImportError::Format;
	}

	const std::string &chosen_name = candidate_names.front();
	const ZipMember *chosen_member = nullptr;
	for (const auto &m : members) {
		if (m.name == chosen_name) {
			chosen_member = &m;
			break;
		}
	}

	if (!chosen_member) {
		if (out_error)
			*out_error = "Die ZIP-Datei enthält keine CSV-Datei.";
		return ImportError::Format;
	}

	std::unordered_map<std::string, std::string> extracted_entries;
	std::string zip_err;
	if (!extract_zip_entries(data, members, extracted_entries, &zip_err)) {
		if (out_error) {
			*out_error = !zip_err.empty() ? zip_err
						      : "Die CSV-Datei im ZIP-Archiv konnte nicht entpackt werden.";
		}
		return ImportError::Format;
	}

	auto csv_it = extracted_entries.find(chosen_member->name);
	if (csv_it == extracted_entries.end()) {
		if (out_error)
			*out_error = "Die CSV-Datei im ZIP-Archiv konnte nicht entpackt werden.";
		return ImportError::Format;
	}

	out_csv = std::move(csv_it->second);
	return ImportError::None;
}

ImportError parse_zip_bytes(std::string_view data, TextboxImportResult &out_result, std::size_t *out_count,
			    std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	std::string csv;
	if (const ImportError e = read_zip_first_csv(data, csv, out_error); e != ImportError::None)
		return e;
	return parse_csv_string(csv, out_result, out_count, out_error);
}

ImportError parse_zip_file(const std::filesystem::path &path, TextboxImportResult &out_result, std::size_t *out_count,
			   std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	std::ifstream in(path, std::ios::binary);
	if (!in) {
		if (out_error)
			*out_error = "ZIP-Datei konnte nicht gelesen werden: " + path.u8string();
		return ImportError::File;
	}
	// Size-Cap gegen pathologisch große Dateien (OOM).
	{
		std::error_code sz_ec;
		const auto sz = std::filesystem::file_size(path, sz_ec);
		if (!sz_ec && sz > 100u * 1024u * 1024u) {
			if (out_error)
				*out_error = "ZIP-Datei zu groß (>100 MB): " + path.u8string();
			return ImportError::File;
		}
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	const std::string bytes = ss.str();
	return parse_zip_bytes(bytes, out_result, out_count, out_error);
}

ImportError parse_answers(std::string_view data, std::string_view filename, TextboxImportResult &out_result,
			  std::size_t *out_count, std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	const std::filesystem::path p = std::filesystem::u8path(std::string(filename));
	const std::string ext = utf8_casefold(p.extension().u8string());

	if (ext == ".csv")
		return parse_csv_string(std::string(data), out_result, out_count, out_error);
	if (ext == ".xlsx")
		return parse_xlsx_bytes(data, out_result, out_count, out_error);
	if (ext == ".zip")
		return parse_zip_bytes(data, out_result, out_count, out_error);

	if (out_error) {
		*out_error = "Nicht unterstütztes Format „" + (ext.empty() ? std::string("?") : ext) +
			     "“. Bitte CSV, XLSX oder ZIP hochladen.";
	}
	return ImportError::Format;
}

ImportError parse_answers_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			       std::size_t *out_count, std::string *out_error)
{
	if (out_count)
		*out_count = 0;

	const std::string ext = utf8_casefold(path.extension().u8string());
	if (ext == ".csv")
		return parse_csv_file(path, out_result, out_count, out_error);
	if (ext == ".xlsx")
		return parse_xlsx_file(path, out_result, out_count, out_error);
	if (ext == ".zip")
		return parse_zip_file(path, out_result, out_count, out_error);

	if (out_error) {
		*out_error = "Nicht unterstütztes Format „" + (ext.empty() ? std::string("?") : ext) +
			     "“. Bitte CSV, XLSX oder ZIP hochladen.";
	}
	return ImportError::Format;
}

namespace {

// Mehrfachantworten (Kontrollkästchen) als "a, b" — wie bisher im Block-Layout.
std::string api_answer_text(const nlohmann::json &answer)
{
	std::string joined;
	if (answer.is_object() && answer.contains("textAnswers") && answer["textAnswers"].is_object()) {
		const auto &ta = answer["textAnswers"];
		if (ta.contains("answers") && ta["answers"].is_array()) {
			for (const auto &a : ta["answers"]) {
				if (a.is_object() && a.contains("value") && a["value"].is_string()) {
					const std::string val = a["value"].get<std::string>();
					if (!val.empty()) {
						if (!joined.empty())
							joined += ", ";
						joined += val;
					}
				}
			}
		}
	}
	return joined;
}

std::string api_response_time(const nlohmann::json &r)
{
	if (!r.is_object())
		return {};
	if (r.contains("lastSubmittedTime") && r["lastSubmittedTime"].is_string()) {
		const std::string s = r["lastSubmittedTime"].get<std::string>();
		if (!s.empty())
			return s;
	}
	if (r.contains("createTime") && r["createTime"].is_string())
		return r["createTime"].get<std::string>();
	return {};
}

// Formular-Metadaten, die keine Programmpunkte sind (Google-Exporte deutsch/englisch).
bool is_form_meta_title(const std::string &folded)
{
	static constexpr std::string_view kMeta[] = {"zeitstempel",  "timestamp",      "e-mail-adresse",
						     "emailadresse", "e-mail address", "email address",
						     "e-mail",       "email",          "punktzahl",
						     "score"};
	for (std::string_view m : kMeta) {
		if (folded == m)
			return true;
	}
	return false;
}

TextboxImportResult services_to_result(std::vector<TextboxService> services)
{
	TextboxImportResult res;
	if (services.empty())
		return res;
	res.services = std::move(services);
	res.service = res.services.front();
	res.woche = res.service.woche;
	res.tag = res.service.tag;
	res.verantwortlich = res.service.verantwortlich;
	res.zeitstempel = res.service.zeitstempel;
	res.punkte = res.service.punkte;
	return res;
}

} // namespace

Record api_response_to_record(const nlohmann::json &response, const nlohmann::json &title_map)
{
	Record record;
	std::string ts;
	if (response.is_object()) {
		if (response.contains("lastSubmittedTime") && response["lastSubmittedTime"].is_string()) {
			ts = response["lastSubmittedTime"].get<std::string>();
		}
		if (ts.empty() && response.contains("createTime") && response["createTime"].is_string()) {
			ts = response["createTime"].get<std::string>();
		}
	}
	record["zeitstempel"] = ts;
	const std::string trimmed_ts = trim_str(ts);
	if (!trimmed_ts.empty())
		record.fields.emplace_back("Zeitstempel", trimmed_ts);

	if (!response.is_object() || !response.contains("answers") || !response["answers"].is_object()) {
		return record;
	}

	for (auto it = response["answers"].begin(); it != response["answers"].end(); ++it) {
		const std::string &question_id = it.key();
		const nlohmann::json &answer = it.value();

		std::string raw_title;
		if (title_map.is_object() && title_map.contains(question_id) && title_map[question_id].is_string()) {
			raw_title = title_map[question_id].get<std::string>();
		}
		const auto key = header_key(raw_title);

		std::string joined = api_answer_text(answer);
		const bool is_point = key.has_value() && !key->empty() &&
				      std::isdigit(static_cast<unsigned char>(key->front()));
		if (!is_point) {
			const std::string clean_title = trim_str(raw_title);
			const std::string clean_val = trim_str(joined);
			if (!clean_title.empty() && !clean_val.empty())
				record.fields.emplace_back(clean_title, clean_val);
		}
		if (key)
			record[*key] = std::move(joined);
	}

	return record;
}

std::vector<FormQuestion> form_questions(const nlohmann::json &form)
{
	std::vector<FormQuestion> out;
	if (!form.is_object() || !form.contains("items") || !form["items"].is_array())
		return out;
	for (const auto &item : form["items"]) {
		if (!item.is_object() || !item.contains("questionItem"))
			continue;
		const auto &qi = item["questionItem"];
		if (!qi.is_object() || !qi.contains("question"))
			continue;
		const auto &q = qi["question"];
		if (!q.is_object() || !q.contains("questionId") || !q["questionId"].is_string())
			continue;
		const std::string title = item.contains("title") && item["title"].is_string()
						  ? item["title"].get<std::string>()
						  : std::string{};
		out.push_back(FormQuestion{q["questionId"].get<std::string>(), title});
	}
	return out;
}

bool is_block_layout(const std::vector<std::string> &titles)
{
	for (const auto &t : titles) {
		const auto key = header_key(t);
		if (key && !key->empty() && std::isdigit(static_cast<unsigned char>(key->front())))
			return true;
	}
	return false;
}

TextboxService form_answers_to_service(const std::string &timestamp,
				       const std::vector<std::pair<std::string, std::string>> &answers)
{
	TextboxService svc;
	svc.zeitstempel = trim_str(timestamp);
	if (!svc.zeitstempel.empty())
		svc.fields.emplace_back("Zeitstempel", svc.zeitstempel);

	struct Group {
		std::string key;
		std::vector<std::string> values;
		std::vector<std::string> names; // Feldteil des Fragetitels ("Lied - Nummer" -> "Nummer")
	};
	std::vector<Group> groups;
	for (std::size_t i = 0; i < answers.size(); ++i) {
		const std::string title = normalize_header(answers[i].first);
		const std::string value = trim_str(answers[i].second);
		const std::string folded = utf8_casefold(title);
		if (title.empty())
			continue;
		if (is_form_meta_title(folded)) {
			if ((folded == "zeitstempel" || folded == "timestamp") && svc.zeitstempel.empty())
				svc.zeitstempel = value;
			if (!value.empty())
				svc.fields.emplace_back(trim_str(answers[i].first), value);
			continue;
		}
		if (const auto key = header_key(title);
		    key && !std::isdigit(static_cast<unsigned char>(key->front()))) {
			std::string *slot = *key == "woche"            ? &svc.woche
					    : *key == "tag"            ? &svc.tag
					    : *key == "verantwortlich" ? &svc.verantwortlich
								       : &svc.zeitstempel;
			if (slot->empty())
				*slot = value;
			if (!value.empty())
				svc.fields.emplace_back(trim_str(answers[i].first), value);
			continue;
		}
		const std::size_t sep = title.find(" - ");
		const std::string key = (sep != std::string::npos && sep > 0)
						? "g:" + utf8_casefold(trim_str(std::string_view(title).substr(0, sep)))
						: "q:" + std::to_string(i);
		auto it = std::find_if(groups.begin(), groups.end(), [&](const Group &g) { return g.key == key; });
		if (it == groups.end()) {
			groups.push_back(Group{key, {}});
			it = std::prev(groups.end());
		}
		it->values.push_back(value);
		it->names.push_back(sep != std::string::npos && sep > 0
					    ? trim_str(std::string_view(title).substr(sep + 3))
					    : title);
	}
	svc.lines.reserve(groups.size());
	for (const auto &g : groups)
		svc.lines.push_back(values_to_entry(g.values, g.names));
	return svc;
}

TextboxImportResult form_responses_to_result(std::vector<nlohmann::json> responses,
					     const std::vector<FormQuestion> &questions)
{
	std::vector<std::string> titles;
	nlohmann::json title_map = nlohmann::json::object();
	for (const auto &q : questions) {
		titles.push_back(q.title);
		title_map[q.id] = q.title;
	}
	const bool block_layout = is_block_layout(titles);

	std::sort(responses.begin(), responses.end(), [](const nlohmann::json &a, const nlohmann::json &b) {
		return api_response_time(a) > api_response_time(b);
	});

	std::vector<TextboxService> services;
	services.reserve(responses.size());
	for (const auto &resp : responses) {
		if (block_layout) {
			// Altes Formular: unverändert über die Block-Abbildung.
			services.push_back(to_service(api_response_to_record(resp, title_map)));
			continue;
		}
		const nlohmann::json *ans =
			(resp.is_object() && resp.contains("answers") && resp["answers"].is_object()) ? &resp["answers"]
												      : nullptr;
		std::vector<std::pair<std::string, std::string>> pairs;
		pairs.reserve(questions.size());
		for (const auto &q : questions) {
			std::string val;
			if (ans && ans->contains(q.id))
				val = api_answer_text((*ans)[q.id]);
			pairs.emplace_back(q.title, std::move(val));
		}
		services.push_back(form_answers_to_service(api_response_time(resp), pairs));
	}
	return services_to_result(std::move(services));
}

ImportError parse_form_export(std::string_view data, std::string_view filename, TextboxImportResult &out_result,
			      std::size_t *out_count, std::string *out_error)
{
	if (out_count)
		*out_count = 0;
	std::string ext;
	if (const std::size_t dot = filename.rfind('.'); dot != std::string_view::npos)
		ext = utf8_casefold(trim_str(filename.substr(dot)));

	std::vector<std::vector<std::string>> table;
	if (ext == ".csv") {
		table = parse_csv(std::string(data));
	} else if (ext == ".xlsx") {
		const ImportError e = read_xlsx_rows(data, table, out_error);
		if (e != ImportError::None)
			return e;
	} else if (ext == ".zip") {
		std::string csv;
		const ImportError e = read_zip_first_csv(data, csv, out_error);
		if (e != ImportError::None)
			return e;
		table = parse_csv(csv);
	} else {
		if (out_error)
			*out_error = kFormatErrorMsg;
		return ImportError::Format;
	}

	// Nur echte Formular-Exporte (Zeitstempel vorn); andere Tabellen bleiben generisch.
	const bool form_export = !table.empty() && !table.front().empty() && [&] {
		const std::string first = utf8_casefold(normalize_header(table.front().front()));
		return first == "zeitstempel" || first == "timestamp";
	}();
	if (!form_export) {
		if (out_error)
			*out_error = kFormatErrorMsg;
		return ImportError::Format;
	}

	const auto &header = table.front();
	std::vector<TextboxService> services;
	for (std::size_t r = table.size(); r-- > 1;) {
		const auto &row = table[r];
		if (!row_has_content(row))
			continue;
		std::vector<std::pair<std::string, std::string>> pairs;
		pairs.reserve(header.size());
		for (std::size_t c = 0; c < header.size(); ++c)
			pairs.emplace_back(header[c], c < row.size() ? row[c] : std::string());
		services.push_back(form_answers_to_service(std::string(), pairs));
	}
	if (services.empty()) {
		if (out_error)
			*out_error = kNoResponsesCsvMsg;
		return ImportError::NoResponses;
	}
	std::stable_sort(services.begin(), services.end(), [](const TextboxService &a, const TextboxService &b) {
		return sortable_timestamp_key(a.zeitstempel) > sortable_timestamp_key(b.zeitstempel);
	});
	if (out_count)
		*out_count = services.size();
	out_result = services_to_result(std::move(services));
	if (out_error)
		out_error->clear();
	return ImportError::None;
}

namespace {
bool read_local_file(const std::filesystem::path &path, std::string &out, std::string *out_error);
} // namespace

ImportError parse_form_export_file(const std::filesystem::path &path, TextboxImportResult &out_result,
				   std::size_t *out_count, std::string *out_error)
{
	std::string data;
	if (!read_local_file(path, data, out_error))
		return ImportError::File;
	return parse_form_export(data, path.filename().u8string(), out_result, out_count, out_error);
}

std::optional<std::string> get_access_token(const std::filesystem::path &token_path,
					    const std::filesystem::path &cache_path, std::string *out_error)
{
#ifndef _WIN32
	(void)token_path;
	(void)cache_path;
	if (out_error)
		*out_error = "Google-API wird nur unter Windows (WinHTTP) unterstützt.";
	return std::nullopt;
#else
	const auto now_epoch =
		std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
			.count();

	// 1. Access-Token-Cache prüfen (nur wiederverwenden, wenn expiry_unix - 60 > now())
	if (!cache_path.empty()) {
		std::error_code ec;
		if (std::filesystem::exists(cache_path, ec)) {
			std::ifstream cache_in(cache_path, std::ios::binary);
			if (cache_in) {
				nlohmann::json cj = nlohmann::json::parse(cache_in, nullptr, false);
				if (cj.is_object()) {
					const std::string cached_tok = cj.value("token", std::string{});
					const long long expiry = cj.value("expiry_unix", 0LL);
					if (!cached_tok.empty() && (expiry - 60 > now_epoch)) {
						return cached_tok;
					}
				}
			}
		}
	}

	// 2. Token-Datei NUR LESEN
	std::error_code ec;
	if (!std::filesystem::exists(token_path, ec)) {
		if (out_error)
			*out_error = "Google-Token-Datei nicht gefunden: " + token_path.u8string();
		return std::nullopt;
	}

	std::ifstream in(token_path, std::ios::binary);
	if (!in) {
		if (out_error)
			*out_error = "Google-Token-Datei konnte nicht gelesen werden: " + token_path.u8string();
		return std::nullopt;
	}

	const nlohmann::json tj = nlohmann::json::parse(in, nullptr, false);
	if (!tj.is_object()) {
		if (out_error)
			*out_error = "Google-Token-Datei enthält ungültiges JSON: " + token_path.u8string();
		return std::nullopt;
	}

	const std::string refresh_token = tj.value("refresh_token", std::string{});
	std::string client_id = tj.value("client_id", std::string{});
	std::string client_secret = tj.value("client_secret", std::string{});
	std::string token_uri = tj.value("token_uri", std::string{});
	if (token_uri.empty())
		token_uri = "https://oauth2.googleapis.com/token";

	// Fallback für client_id / client_secret (NUR LESEN)
	if (client_id.empty() || client_secret.empty()) {
		const std::filesystem::path fb_path = default_client_secret_path();
		std::ifstream fb_in(fb_path, std::ios::binary);
		if (fb_in) {
			const nlohmann::json fbj = nlohmann::json::parse(fb_in, nullptr, false);
			if (fbj.is_object() && fbj.contains("installed") && fbj["installed"].is_object()) {
				const auto &inst = fbj["installed"];
				if (client_id.empty())
					client_id = inst.value("client_id", std::string{});
				if (client_secret.empty())
					client_secret = inst.value("client_secret", std::string{});
			}
		}
	}

	if (refresh_token.empty() || client_id.empty() || client_secret.empty()) {
		if (out_error)
			*out_error = "Google-Token unvollständig (refresh_token, client_id oder client_secret fehlt).";
		return std::nullopt;
	}

	const std::string post_body = "grant_type=refresh_token&refresh_token=" + url_encode(refresh_token) +
				      "&client_id=" + url_encode(client_id) +
				      "&client_secret=" + url_encode(client_secret);

	const std::wstring headers = L"Content-Type: application/x-www-form-urlencoded\r\n";
	// Token-Refresh nur über HTTPS — Credential-Klartext im POST-Body.
	auto resp = winhttp_request("POST", token_uri, headers, post_body, out_error, true);
	if (!resp)
		return std::nullopt;

	if (resp->status < 200 || resp->status >= 300) {
		if (out_error) {
			std::string detail;
			const nlohmann::json ej = nlohmann::json::parse(resp->body, nullptr, false);
			if (ej.is_object()) {
				const std::string err = ej.value("error", std::string{});
				const std::string desc = ej.value("error_description", std::string{});
				if (!err.empty())
					detail = " (" + err + (desc.empty() ? "" : ": " + desc) + ")";
			}
			*out_error = format_http_error(resp->status) + detail;
			if (resp->status == 400 && detail.find("invalid_grant") != std::string::npos)
				*out_error += " — Google-Token abgelaufen/revoked, OAuth-Re-Authorisierung nötig.";
		}
		return std::nullopt;
	}

	const nlohmann::json rj = nlohmann::json::parse(resp->body, nullptr, false);
	if (!rj.is_object() || !rj.contains("access_token") || !rj["access_token"].is_string()) {
		if (out_error)
			*out_error = "Ungültige OAuth-Antwort vom Google-Token-Server.";
		return std::nullopt;
	}

	const std::string access_token = rj["access_token"].get<std::string>();
	const long long expires_in = rj.value("expires_in", 3600LL);

	// 3. Cache-Datei im Plugin-Datenverzeichnis aktualisieren
	if (!cache_path.empty() && !access_token.empty()) {
		std::error_code dir_ec;
		if (cache_path.has_parent_path())
			std::filesystem::create_directories(cache_path.parent_path(), dir_ec);
		std::ofstream cache_out(cache_path, std::ios::binary | std::ios::trunc);
		if (cache_out) {
			nlohmann::json out_j;
			out_j["token"] = access_token;
			out_j["expiry_unix"] = now_epoch + expires_in;
			cache_out << out_j.dump(2);
		}
	}

	return access_token;
#endif
}

std::optional<nlohmann::json> fetch_titles(const std::string &form_id, const std::string &access_token,
					   std::string *out_error, std::string *out_sheet_id,
					   std::vector<FormQuestion> *out_questions)
{
#ifndef _WIN32
	(void)form_id;
	(void)access_token;
	(void)out_sheet_id;
	(void)out_questions;
	if (out_error)
		*out_error = "Google-API wird nur unter Windows (WinHTTP) unterstützt.";
	return std::nullopt;
#else
	const std::string url = "https://forms.googleapis.com/v1/forms/" + url_encode(form_id);
	const std::wstring headers = L"Authorization: Bearer " + utf8_to_wide(access_token) + L"\r\n";

	auto resp = winhttp_request("GET", url, headers, {}, out_error, true);
	if (!resp)
		return std::nullopt;

	if (resp->status < 200 || resp->status >= 300) {
		if (out_error)
			*out_error = format_http_error(resp->status);
		return std::nullopt;
	}

	const nlohmann::json form = nlohmann::json::parse(resp->body, nullptr, false);
	if (!form.is_object()) {
		if (out_error)
			*out_error = "Ungültige JSON-Antwort bei forms.get.";
		return std::nullopt;
	}

	if (out_sheet_id)
		*out_sheet_id = form.value("linkedSheetId", std::string{});

	const auto questions = form_questions(form);
	nlohmann::json title_map = nlohmann::json::object();
	for (const auto &q : questions)
		title_map[q.id] = q.title;
	if (out_questions)
		*out_questions = questions;

	return title_map;
#endif
}

std::optional<std::vector<nlohmann::json>> fetch_responses(const std::string &form_id, const std::string &access_token,
							   std::string *out_error)
{
#ifndef _WIN32
	(void)form_id;
	(void)access_token;
	if (out_error)
		*out_error = "Google-API wird nur unter Windows (WinHTTP) unterstützt.";
	return std::nullopt;
#else
	std::vector<nlohmann::json> all_responses;
	std::string page_token;
	const std::wstring headers = L"Authorization: Bearer " + utf8_to_wide(access_token) + L"\r\n";

	while (true) {
		std::string url =
			"https://forms.googleapis.com/v1/forms/" + url_encode(form_id) + "/responses?pageSize=100";
		if (!page_token.empty())
			url += "&pageToken=" + url_encode(page_token);

		auto resp = winhttp_request("GET", url, headers, {}, out_error, true);
		if (!resp)
			return std::nullopt;

		if (resp->status < 200 || resp->status >= 300) {
			if (out_error)
				*out_error = format_http_error(resp->status);
			return std::nullopt;
		}

		const nlohmann::json body = nlohmann::json::parse(resp->body, nullptr, false);
		if (!body.is_object()) {
			if (out_error)
				*out_error = "Ungültige JSON-Antwort bei responses.list.";
			return std::nullopt;
		}

		if (body.contains("responses") && body["responses"].is_array()) {
			for (const auto &r : body["responses"]) {
				all_responses.push_back(r);
			}
		}

		page_token = body.value("nextPageToken", std::string{});
		if (page_token.empty())
			break;
	}

	return all_responses;
#endif
}

// Fallback-Route: Formular-Antworten ueber verknuepftes Google Sheets abrufen,
// wenn die Forms-Responses-API 403 zurueckgibt (Cloud-Projekt ohne Forms-API-Zugriff).
// Baut pro Tabellenzeile ein JSON im Shape der Forms-API fuer api_response_to_record.
std::optional<std::vector<nlohmann::json>> fetch_responses_via_sheet(const std::string &sheet_id,
								     const std::string &access_token,
								     const nlohmann::json &title_map,
								     std::string *out_error)
{
#ifndef _WIN32
	(void)sheet_id;
	(void)access_token;
	(void)title_map;
	if (out_error)
		*out_error = "Google-API wird nur unter Windows (WinHTTP) unterstützt.";
	return std::nullopt;
#else
	const std::string url =
		"https://sheets.googleapis.com/v4/spreadsheets/" + url_encode(sheet_id) + "/values/A1:ZZ10000";
	const std::wstring headers = L"Authorization: Bearer " + utf8_to_wide(access_token) + L"\r\n";

	auto resp = winhttp_request("GET", url, headers, {}, out_error, true);
	if (!resp)
		return std::nullopt;

	if (resp->status < 200 || resp->status >= 300) {
		if (out_error)
			*out_error = format_http_error(resp->status);
		return std::nullopt;
	}

	const nlohmann::json body = nlohmann::json::parse(resp->body, nullptr, false);
	if (!body.is_object() || !body.contains("values") || !body["values"].is_array()) {
		if (out_error)
			*out_error = "Ungueltige Sheets-API-Antwort: kein 'values'-Array.";
		return std::nullopt;
	}

	const auto &values = body["values"];
	if (values.empty()) {
		if (out_error)
			*out_error = kNoResponsesApiMsg;
		return std::nullopt;
	}

	// Zeile 0 = Header-Spalten (Fragen-Titel plus 'Zeitstempel', 'Emailadresse')
	const auto &header_row = values[0];
	if (!header_row.is_array()) {
		if (out_error)
			*out_error = "Ungueltige Sheets-API-Antwort: Header-Zeile kein Array.";
		return std::nullopt;
	}

	// Inverse Map: Frage-Titel -> questionId
	std::unordered_map<std::string, std::string> title_to_qid;
	if (title_map.is_object()) {
		for (auto it = title_map.begin(); it != title_map.end(); ++it) {
			if (it.value().is_string()) {
				const std::string folded = utf8_casefold(trim_str(it.value().get<std::string>()));
				if (!folded.empty())
					title_to_qid[folded] = it.key();
			}
		}
	}

	// Header parsen: pro Spalte die questionId bestimmen, Zeitstempel-Spalte merken
	std::vector<std::string> header_qids;
	std::size_t timestamp_col = std::string::npos;

	for (const auto &cell : header_row) {
		const std::string raw = cell.is_string() ? cell.get<std::string>() : std::string{};
		const std::string title = trim_str(raw);
		const std::string lower = utf8_casefold(title);

		if (title.empty() || lower == "zeitstempel" || lower == "timestamp") {
			if (lower == "zeitstempel" || lower == "timestamp")
				timestamp_col = header_qids.size();
			header_qids.push_back({});
			continue;
		}
		if (lower == "emailadresse" || lower == "email address" || lower == "e-mail address" ||
		    lower == "e-mail") {
			header_qids.push_back({});
			continue;
		}

		// Inverse-Lookup ueber die gefaltete Titel-Map
		auto it = title_to_qid.find(lower);
		if (it != title_to_qid.end())
			header_qids.push_back(it->second);
		else
			header_qids.push_back({});
	}

	// Datenzeilen in Forms-API-Responses verwandeln
	std::vector<nlohmann::json> all_responses;
	for (std::size_t ri = 1; ri < values.size(); ++ri) {
		const auto &row = values[ri];
		if (!row.is_array())
			continue;

		// Zeile ohne Feldantworten (ausser Zeitstempel) ueberspringen
		bool has_content = false;
		for (std::size_t ci = 0; ci < row.size() && ci < header_qids.size(); ++ci) {
			if (!header_qids[ci].empty() && row[ci].is_string() &&
			    !trim_str(row[ci].get<std::string>()).empty()) {
				has_content = true;
				break;
			}
		}
		if (!has_content)
			continue;

		nlohmann::json resp_obj = nlohmann::json::object();

		// Zeitstempel
		std::string ts;
		if (timestamp_col < row.size() && row[timestamp_col].is_string())
			ts = trim_str(row[timestamp_col].get<std::string>());
		if (!ts.empty())
			resp_obj["lastSubmittedTime"] = ts;

		// Antworten als fieldValues -> answers
		nlohmann::json answers = nlohmann::json::object();
		for (std::size_t ci = 0; ci < row.size() && ci < header_qids.size(); ++ci) {
			if (header_qids[ci].empty())
				continue;
			if (!row[ci].is_string())
				continue;
			const std::string val = trim_str(row[ci].get<std::string>());
			if (val.empty())
				continue;

			nlohmann::json ans;
			ans["textAnswers"]["answers"] = nlohmann::json::array();
			ans["textAnswers"]["answers"].push_back({{"value", val}});
			answers[header_qids[ci]] = std::move(ans);
		}

		const bool has_answers = !answers.empty();
		if (has_answers)
			resp_obj["answers"] = std::move(answers);

		// Vorher wurde answers nach dem move geprüft (immer leer): Zeilen ohne Zeitstempel
		// fielen dann trotz Antworten weg.
		if (ts.empty() && !has_answers)
			continue;

		all_responses.push_back(std::move(resp_obj));
	}

	if (all_responses.empty()) {
		if (out_error)
			*out_error = kNoResponsesApiMsg;
		return std::nullopt;
	}

	return all_responses;
#endif
}

std::optional<TextboxImportResult> import_from_api(std::string *out_error, const std::filesystem::path &cache_path,
						   const std::filesystem::path &token_path, const std::string &form_id)
{
	if (trim_str(form_id).empty()) {
		if (out_error)
			*out_error = "Bitte zuerst eine FORM-ID eintragen";
		return std::nullopt;
	}

	auto token = get_access_token(token_path, cache_path, out_error);
	if (!token)
		return std::nullopt;

	std::string linked_sheet;
	std::vector<FormQuestion> questions;
	auto title_map = fetch_titles(form_id, *token, out_error, &linked_sheet, &questions);
	if (!title_map)
		return std::nullopt;

	auto responses = fetch_responses(form_id, *token, out_error);
	if (!responses && !linked_sheet.empty()) {
		std::string err2;
		responses = fetch_responses_via_sheet(linked_sheet, *token, *title_map, &err2);
		if (responses) {
			if (out_error)
				out_error->clear();
		}
	}
	if (!responses) {
		if (out_error)
			*out_error =
				"Keine Antwortquelle: Forms-API blockiert und kein Google-Sheets verknuepft — in Google Forms unter Antworten ein Sheets verknuepfen.";
		return std::nullopt;
	}

	if (responses->empty()) {
		if (out_error)
			*out_error = kNoResponsesApiMsg;
		return std::nullopt;
	}

	// Fragetitel sind die Felder; das alte Block-Layout erkennt form_responses_to_result.
	TextboxImportResult res = form_responses_to_result(std::move(*responses), questions);
	if (out_error)
		out_error->clear();
	return res;
}

// ── Generischer Import (Datei / URL): Tabellen, JSON, Text -> Kartenzeilen ──────

namespace {

constexpr std::size_t kGenericMaxBytes = 20u * 1024u * 1024u;
constexpr const char *kGenericSep = " · ";

bool ieq_ascii(std::string_view a, std::string_view b)
{
	return utf8_casefold(a) == utf8_casefold(b);
}

std::string strip_bom(std::string_view sv)
{
	if (sv.size() >= 3 && static_cast<unsigned char>(sv[0]) == 0xEF && static_cast<unsigned char>(sv[1]) == 0xBB &&
	    static_cast<unsigned char>(sv[2]) == 0xBF)
		sv.remove_prefix(3);
	return std::string(sv);
}

// Endung des Namens bzw. des URL-Pfads (ohne Query/Fragment), klein, mit Punkt.
std::string name_extension(std::string_view name)
{
	const std::size_t cut = name.find_first_of("?#");
	if (cut != std::string_view::npos)
		name = name.substr(0, cut);
	const std::size_t slash = name.find_last_of("/\\");
	if (slash != std::string_view::npos)
		name = name.substr(slash + 1);
	const std::size_t dot = name.rfind('.');
	if (dot == std::string_view::npos)
		return "";
	return utf8_casefold(name.substr(dot));
}

std::string json_scalar_text(const nlohmann::ordered_json &v)
{
	if (v.is_string())
		return trim_str(v.get<std::string>());
	if (v.is_number_integer())
		return std::to_string(v.get<long long>());
	if (v.is_number_unsigned())
		return std::to_string(v.get<unsigned long long>());
	if (v.is_number_float() || v.is_boolean())
		return v.dump();
	if (v.is_array()) {
		// Liste von Einzelwerten in einer Zelle ("tags": ["a","b"]) -> "a, b"
		std::string out;
		for (const auto &e : v) {
			if (e.is_structured())
				continue;
			const std::string t = json_scalar_text(e);
			if (t.empty())
				continue;
			if (!out.empty())
				out += ", ";
			out += t;
		}
		return out;
	}
	return ""; // null und verschachtelte Objekte tragen keinen Kartentext
}

bool is_title_key(std::string_view key)
{
	static constexpr std::string_view kTitleKeys[] = {"title",        "titel",       "name",
							  "label",        "heading",     "überschrift",
							  "ueberschrift", "bezeichnung", "programmpunkt"};
	for (std::string_view k : kTitleKeys) {
		if (ieq_ascii(key, k))
			return true;
	}
	return false;
}

// Werte eines JSON-Eintrags samt Schlüsseln (die Schlüssel ordnen Werte beim Übernehmen
// den gleichnamigen Kartenzeilen zu, z. B. "zeile1" -> "--zeile-1", "titel" -> "--titel").
ImportEntry json_item_values(const nlohmann::ordered_json &item)
{
	ImportEntry e;
	if (item.is_object()) {
		// Titel-Feld zuerst: ohne gleichnamige Kartenzeile landet es in der ersten Zeile.
		const bool card_format = item.contains("zeile1") || item.contains("zeile2") || item.contains("zeile3");
		std::string title_key;
		if (!card_format) {
			for (const auto &kv : item.items()) {
				if (title_key.empty() && is_title_key(kv.key()) && !kv.value().is_object())
					title_key = kv.key();
			}
		}
		if (!title_key.empty()) {
			e.values.push_back(json_scalar_text(item[title_key]));
			e.keys.push_back(title_key);
		}
		for (const auto &kv : item.items()) {
			if (kv.key() == title_key || kv.value().is_object())
				continue;
			// Leere Werte behalten ihren Platz: sonst rutscht bei einem leeren
			// zweiten Feld das dritte nach vorn und die Spalten wären je Karte verschieden.
			e.values.push_back(json_scalar_text(kv.value()));
			e.keys.push_back(kv.key());
		}
		return e;
	}
	if (item.is_array()) {
		for (const auto &v : item)
			e.values.push_back(v.is_structured() && !v.is_array() ? std::string() : json_scalar_text(v));
		return e;
	}
	e.values.push_back(json_scalar_text(item));
	return e;
}

bool push_entry(GenericImport &out, ImportEntry entry)
{
	entry = values_to_entry(entry.values, entry.keys);
	if (!entry.has_text())
		return true;
	if (out.lines.size() >= kGenericMaxCards) {
		out.truncated = true;
		return false;
	}
	out.lines.push_back(std::move(entry));
	return true;
}

bool push_values(GenericImport &out, const std::vector<std::string> &vals, const std::vector<std::string> &keys = {})
{
	return push_entry(out, ImportEntry(vals, keys));
}

void table_to_import(const std::vector<std::vector<std::string>> &rows, bool has_header, GenericImport &out)
{
	const std::vector<std::string> header = has_header && !rows.empty() ? rows.front() : std::vector<std::string>{};
	for (std::size_t i = has_header ? 1 : 0; i < rows.size(); ++i) {
		if (!push_values(out, rows[i], header))
			break;
	}
}

ImportError parse_generic_json(std::string_view body, GenericImport &out, std::string *out_error)
{
	const nlohmann::ordered_json root = nlohmann::ordered_json::parse(body, nullptr, false);
	if (root.is_discarded()) {
		if (out_error)
			*out_error = "Ungültiges JSON.";
		return ImportError::Format;
	}
	const nlohmann::ordered_json *list = nullptr;
	if (root.is_array()) {
		list = &root;
	} else if (root.is_object()) {
		static constexpr std::string_view kListKeys[] = {"items",   "cards", "karten",  "data", "entries",
								 "results", "rows",  "records", "list"};
		for (std::string_view k : kListKeys) {
			for (const auto &kv : root.items()) {
				if (!list && kv.value().is_array() && ieq_ascii(kv.key(), k))
					list = &kv.value();
			}
		}
		for (const auto &kv : root.items()) {
			if (!list && kv.value().is_array())
				list = &kv.value();
		}
	}
	if (list) {
		for (const auto &item : *list) {
			if (!push_entry(out, json_item_values(item)))
				break;
		}
	} else {
		push_entry(out, json_item_values(root));
	}
	return ImportError::None;
}

// ASCII-Buchstabe/Ziffer oder UTF-8-Byte (Umlaute zählen als Wortzeichen).
bool is_word_byte(char c)
{
	const auto u = static_cast<unsigned char>(c);
	return u >= 0x80 || std::isalnum(u) != 0;
}

// Ab pos "<br>", "<br/>" oder "<br />" (beliebige Schreibweise)? Liefert die Länge, sonst 0.
std::size_t br_tag_length(std::string_view s, std::size_t pos)
{
	if (pos + 3 > s.size() || s[pos] != '<' || (s[pos + 1] != 'b' && s[pos + 1] != 'B') ||
	    (s[pos + 2] != 'r' && s[pos + 2] != 'R'))
		return 0;
	std::size_t i = pos + 3;
	while (i < s.size() && (s[i] == ' ' || s[i] == '/'))
		++i;
	return (i < s.size() && s[i] == '>') ? i - pos + 1 : 0;
}

// Eine Tabellenzeile "| a | b \| c |" in Zellen; "\|" gehört zur Zelle (Escape bleibt bis
// strip_inline_markdown stehen).
std::vector<std::string> split_md_row(std::string_view line)
{
	std::vector<std::string> cells;
	std::string cur;
	for (std::size_t i = 0; i < line.size(); ++i) {
		if (line[i] == '\\' && i + 1 < line.size()) {
			cur += line[i];
			cur += line[++i];
		} else if (line[i] == '|') {
			cells.push_back(std::move(cur));
			cur.clear();
		} else {
			cur += line[i];
		}
	}
	cells.push_back(std::move(cur));
	// Text vor dem ersten und nach dem letzten '|' gehört nicht zur Tabelle.
	if (!cells.empty())
		cells.erase(cells.begin());
	if (!cells.empty() && trim_str(cells.back()).empty())
		cells.pop_back();
	for (auto &c : cells)
		c = trim_str(c);
	return cells;
}

bool is_md_separator_row(const std::vector<std::string> &cells)
{
	bool any = false;
	for (const auto &c : cells) {
		if (c.empty())
			continue;
		any = true;
		for (char ch : c) {
			if (ch != '-' && ch != ':' && ch != ' ')
				return false;
		}
	}
	return any;
}

// Zelle komplett fett (**x** / __x__)? Kennzeichnet Kopfzeilen aus Word-Tabellen, die
// MarkItDown nicht als Kopf erkennt.
bool is_bold_cell(std::string_view c)
{
	if (c.size() < 5)
		return false;
	const std::string_view d = c.substr(0, 2);
	return (d == "**" || d == "__") && c.substr(c.size() - 2) == d;
}

bool is_bold_row(const std::vector<std::string> &cells)
{
	std::size_t n = 0;
	for (const auto &c : cells) {
		if (c.empty())
			continue;
		if (!is_bold_cell(c))
			return false;
		++n;
	}
	return n >= 2;
}

// Absätze einer Zelle (MarkItDown: <br> oder mehrere Leerzeichen) mit " · " trennen,
// Inline-Markdown entfernen.
std::string clean_md_cell(std::string_view raw)
{
	std::string s;
	for (std::size_t i = 0; i < raw.size();) {
		if (const std::size_t n = br_tag_length(raw, i); n > 0) {
			s += "  ";
			i += n;
		} else {
			s += raw[i++];
		}
	}
	s = strip_inline_markdown(s);
	std::string out;
	std::size_t start = 0;
	while (start < s.size()) {
		std::size_t gap = s.find("  ", start);
		if (gap == std::string::npos)
			gap = s.size();
		const std::string part = trim_str(std::string_view(s).substr(start, gap - start));
		if (!part.empty()) {
			if (!out.empty())
				out += kGenericSep;
			out += part;
		}
		start = gap;
		while (start < s.size() && is_ascii_space(static_cast<unsigned char>(s[start])))
			++start;
	}
	return out;
}

// Ein zusammenhängender Markdown-Tabellenabschnitt -> Datenzeilen (ohne Kopf und Trennzeile).
// merged_cells: Zeilen mit weniger Zellen stammen aus verbundenen Zellen (rowspan), die
// MarkItDown weglässt; die fehlenden vorderen Spalten gelten dann wie in der Zeile darüber.
std::vector<std::vector<std::string>> md_table_rows(const std::vector<std::string> &lines, bool merged_cells,
						    std::vector<std::string> *out_header = nullptr)
{
	std::vector<std::vector<std::string>> raw;
	for (const auto &l : lines) {
		std::vector<std::string> cells = split_md_row(l);
		if (!is_md_separator_row(cells))
			raw.push_back(std::move(cells));
	}
	if (raw.empty())
		return {};
	const std::size_t width = raw.front().size();
	std::size_t first = 1;
	const bool empty_header =
		std::all_of(raw.front().begin(), raw.front().end(), [](const std::string &c) { return c.empty(); });
	// Leerer Kopf + fette erste Zeile: Word-Tabelle ohne Kopfzeilen-Markierung. Ohne
	// Fettdruck bleibt die Zeile Daten — lieber eine Karte zu viel als eine verlorene.
	if (empty_header && raw.size() > 2 && is_bold_row(raw[1]) && !is_bold_row(raw[2]))
		first = 2;
	if (out_header) {
		out_header->clear();
		for (const auto &c : raw[first - 1])
			out_header->push_back(clean_md_cell(c));
	}
	std::vector<std::vector<std::string>> rows;
	for (std::size_t i = first; i < raw.size(); ++i) {
		std::vector<std::string> cells;
		cells.reserve(raw[i].size());
		for (const auto &c : raw[i])
			cells.push_back(clean_md_cell(c));
		if (merged_cells && !rows.empty() && cells.size() < width) {
			const std::vector<std::string> &prev = rows.back();
			const std::size_t missing = std::min(width - cells.size(), prev.size());
			cells.insert(cells.begin(), prev.begin(), prev.begin() + static_cast<std::ptrdiff_t>(missing));
		}
		rows.push_back(std::move(cells));
	}
	return rows;
}

// Markdown-Zeilen von Ueberschrift-/Aufzaehlungszeichen und Inline-Markdown befreien.
std::string clean_text_line(std::string_view raw)
{
	std::string line = trim_str(raw);
	std::size_t i = 0;
	while (i < line.size() && line[i] == '#')
		++i;
	if (i > 0 && (i == line.size() || line[i] == ' '))
		line = trim_str(std::string_view(line).substr(i));
	if (line.size() >= 2 && (line[0] == '-' || line[0] == '*') && line[1] == ' ')
		line = trim_str(std::string_view(line).substr(2));
	else if (line.rfind("\xE2\x80\xA2", 0) == 0) // "•"
		line = trim_str(std::string_view(line).substr(3));
	return trim_str(strip_inline_markdown(line));
}

ImportError parse_generic_text(std::string_view body, GenericImport &out, bool merged_cells)
{
	std::vector<std::string> raw_lines = split_char(body, '\n');
	for (auto &l : raw_lines) {
		if (!l.empty() && l.back() == '\r')
			l.pop_back();
	}
	// Einträge in Dokumentreihenfolge: Textblöcke (an Leerzeilen getrennt) und
	// Tabellenzeilen (je Zeile ein Eintrag); first = stammt aus einer Tabelle.
	struct TextEntry {
		bool table;
		std::vector<std::string> values;
		std::vector<std::string> keys; // Tabellenkopf (Text: leer)
	};
	std::vector<TextEntry> entries;
	std::vector<std::string> block;
	auto flush = [&]() {
		if (!block.empty())
			entries.push_back(TextEntry{false, std::move(block), {}});
		block.clear();
	};
	std::size_t non_empty = 0, pipe_rows = 0;
	for (std::size_t i = 0; i < raw_lines.size(); ++i) {
		const std::string t = trim_str(raw_lines[i]);
		if (t.empty()) {
			flush();
			continue;
		}
		if (t.front() == '|') {
			flush();
			std::vector<std::string> table_lines;
			for (; i < raw_lines.size(); ++i) {
				std::string tl = trim_str(raw_lines[i]);
				if (tl.empty() || tl.front() != '|')
					break;
				table_lines.push_back(std::move(tl));
			}
			--i;
			non_empty += table_lines.size();
			pipe_rows += table_lines.size();
			std::vector<std::string> header;
			for (auto &row : md_table_rows(table_lines, merged_cells, &header))
				entries.push_back(TextEntry{true, std::move(row), header});
			continue;
		}
		++non_empty;
		std::string c = clean_text_line(t);
		if (c.empty()) { // z. B. reine Bildzeile
			flush();
			continue;
		}
		block.push_back(std::move(c));
	}
	flush();

	// Überwiegend Tabelle (z. B. MarkItDown-Ablaufplan): umgebender Text ist Kopf/Notiz.
	const bool table_mode = pipe_rows >= 2 && pipe_rows * 2 >= non_empty;
	out.table = table_mode;
	// Ein einziger Textblock mit vielen Zeilen ist eine Liste: eine Karte je Zeile.
	if (!table_mode && entries.size() == 1 && !entries.front().table && entries.front().values.size() > 3) {
		for (const auto &line : entries.front().values) {
			if (!push_values(out, {line}))
				break;
		}
		return ImportError::None;
	}
	for (const auto &e : entries) {
		if (table_mode && !e.table)
			continue;
		if (!push_values(out, e.values, e.keys))
			break;
	}
	return ImportError::None;
}

std::string percent_decode(std::string_view sv)
{
	auto hexval = [](char c) -> int {
		if (c >= '0' && c <= '9')
			return c - '0';
		if (c >= 'a' && c <= 'f')
			return c - 'a' + 10;
		if (c >= 'A' && c <= 'F')
			return c - 'A' + 10;
		return -1;
	};
	std::string out;
	out.reserve(sv.size());
	for (std::size_t i = 0; i < sv.size(); ++i) {
		if (sv[i] == '%' && i + 2 < sv.size() && hexval(sv[i + 1]) >= 0 && hexval(sv[i + 2]) >= 0) {
			out.push_back(static_cast<char>(hexval(sv[i + 1]) * 16 + hexval(sv[i + 2])));
			i += 2;
		} else {
			out.push_back(sv[i]);
		}
	}
	return out;
}

bool read_local_file(const std::filesystem::path &path, std::string &out, std::string *out_error)
{
	std::error_code ec;
	const auto sz = std::filesystem::file_size(path, ec);
	if (ec) {
		if (out_error)
			*out_error = "Datei nicht gefunden: " + path.u8string();
		return false;
	}
	if (sz > kGenericMaxBytes) {
		if (out_error)
			*out_error = "Datei zu groß (mehr als 20 MB): " + path.u8string();
		return false;
	}
	std::ifstream in(path, std::ios::binary);
	if (!in) {
		if (out_error)
			*out_error = "Datei konnte nicht gelesen werden: " + path.u8string();
		return false;
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	out = ss.str();
	return true;
}

} // namespace

ImportEntry values_to_entry(const std::vector<std::string> &values, const std::vector<std::string> &keys)
{
	ImportEntry e;
	e.values.reserve(values.size());
	for (const auto &v : values)
		e.values.push_back(trim_str(v));
	if (!keys.empty()) {
		e.keys.reserve(values.size());
		for (std::size_t i = 0; i < values.size(); ++i)
			e.keys.push_back(i < keys.size() ? trim_str(keys[i]) : std::string());
	}
	// Leere Werte am Ende tragen nichts (Namen bleiben passend gekürzt).
	while (!e.values.empty() && e.values.back().empty()) {
		e.values.pop_back();
		if (!e.keys.empty())
			e.keys.pop_back();
	}
	return e;
}

std::string strip_inline_markdown(std::string_view s)
{
	struct Tok {
		std::string text;
		char delim = 0; // '*', '_', '`' oder 0 (Text)
		bool can_open = false;
		bool can_close = false;
		bool removed = false;
	};
	std::vector<Tok> toks;
	auto add_text = [&toks](std::string_view t) {
		if (toks.empty() || toks.back().delim != 0)
			toks.emplace_back();
		toks.back().text.append(t);
	};
	for (std::size_t i = 0; i < s.size();) {
		const char c = s[i];
		if (c == '\\' && i + 1 < s.size() && std::ispunct(static_cast<unsigned char>(s[i + 1]))) {
			add_text(s.substr(i + 1, 1));
			i += 2;
			continue;
		}
		// Bild ![alt](ziel) trägt keinen Kartentext; Link [text](ziel) -> text.
		if (c == '[' || (c == '!' && i + 1 < s.size() && s[i + 1] == '[')) {
			const std::size_t lb = c == '!' ? i + 1 : i;
			const std::size_t rb = s.find("](", lb + 1);
			const std::size_t rp = rb == std::string_view::npos ? rb : s.find(')', rb + 2);
			if (rp != std::string_view::npos) {
				const std::string_view label = s.substr(lb + 1, rb - lb - 1);
				const std::string_view target = s.substr(rb + 2, rp - rb - 2);
				const bool plain_target = std::none_of(target.begin(), target.end(), [](char ch) {
					return is_ascii_space(static_cast<unsigned char>(ch));
				});
				if (plain_target && label.find('[') == std::string_view::npos) {
					if (c == '[')
						add_text(strip_inline_markdown(label));
					i = rp + 1;
					continue;
				}
			}
		}
		if (c == '*' || c == '_' || c == '`') {
			std::size_t j = i;
			while (j < s.size() && s[j] == c)
				++j;
			Tok t;
			t.text = std::string(s.substr(i, j - i));
			t.delim = c;
			const bool prev_space = i == 0 || is_ascii_space(static_cast<unsigned char>(s[i - 1]));
			const bool next_space = j >= s.size() || is_ascii_space(static_cast<unsigned char>(s[j]));
			if (c == '`') {
				t.can_open = t.can_close = true;
			} else if (j - i <= 3) {
				t.can_open = !next_space;
				t.can_close = !prev_space;
				// "datei_name_neu": Unterstriche im Wort sind Text, keine Betonung.
				if (c == '_') {
					const bool prev_word = i > 0 && is_word_byte(s[i - 1]);
					const bool next_word = j < s.size() && is_word_byte(s[j]);
					t.can_open = t.can_open && !prev_word;
					t.can_close = t.can_close && !next_word;
				}
			}
			toks.push_back(std::move(t));
			i = j;
			continue;
		}
		add_text(s.substr(i, 1));
		++i;
	}
	// Nur gepaarte Begrenzer entfallen: ein einzelnes "*" (Fußnote) oder "5 * 3" bleibt.
	std::vector<std::size_t> open;
	for (std::size_t k = 0; k < toks.size(); ++k) {
		Tok &t = toks[k];
		if (t.delim == 0)
			continue;
		bool matched = false;
		if (t.can_close) {
			for (std::size_t m = open.size(); m-- > 0;) {
				Tok &o = toks[open[m]];
				if (o.delim == t.delim && o.text.size() == t.text.size()) {
					o.removed = t.removed = true;
					open.resize(m);
					matched = true;
					break;
				}
			}
		}
		if (!matched && t.can_open)
			open.push_back(k);
	}
	std::string out;
	for (const auto &t : toks) {
		if (!t.removed)
			out += t.text;
	}
	return out;
}

GenericFormat detect_generic_format(std::string_view body, std::string_view content_type, std::string_view name)
{
	const std::string ct = utf8_casefold(content_type);
	if (ct.find("json") != std::string::npos)
		return GenericFormat::Json;
	if (ct.find("csv") != std::string::npos || ct.find("comma-separated") != std::string::npos)
		return GenericFormat::Csv;
	const std::string ext = name_extension(name);
	if (ext == ".json")
		return GenericFormat::Json;
	if (ext == ".csv" || ext == ".tsv")
		return GenericFormat::Csv;
	if (ext == ".txt" || ext == ".md" || ext == ".markdown")
		return GenericFormat::Text;
	// Ohne Hinweis: am Inhalt erkennen (text/plain liefern viele Server auch fuer CSV/JSON).
	const std::string text = strip_bom(body);
	const std::string trimmed = trim_str(text);
	if (!trimmed.empty() && (trimmed.front() == '{' || trimmed.front() == '[') &&
	    !nlohmann::json::parse(trimmed, nullptr, false).is_discarded())
		return GenericFormat::Json;
	const auto table = parse_csv(text);
	if (table.size() >= 2 && table[0].size() >= 2 && table[1].size() == table[0].size())
		return GenericFormat::Csv;
	return GenericFormat::Text;
}

ImportError parse_generic(std::string_view body, GenericFormat format, GenericImport &out, std::string *out_error)
{
	out = GenericImport{};
	const std::string text = strip_bom(body);
	if (format == GenericFormat::Auto)
		format = detect_generic_format(text, "", "");
	ImportError err = ImportError::None;
	switch (format) {
	case GenericFormat::Json:
		out.format = "JSON";
		err = parse_generic_json(text, out, out_error);
		break;
	case GenericFormat::Csv:
		out.format = "CSV";
		table_to_import(parse_csv(text), true, out);
		break;
	default:
		out.format = "Text";
		err = parse_generic_text(text, out, format == GenericFormat::Document);
		break;
	}
	if (err != ImportError::None)
		return err;
	if (out.lines.empty()) {
		if (out_error)
			*out_error = "Keine Einträge gefunden (" + out.format + ").";
		return ImportError::NoResponses;
	}
	return ImportError::None;
}

ImportError parse_generic_table(const std::vector<std::vector<std::string>> &rows, GenericImport &out,
				std::string *out_error)
{
	out = GenericImport{};
	out.format = "Tabelle";
	table_to_import(rows, true, out);
	if (out.lines.empty()) {
		if (out_error)
			*out_error = "Keine Einträge gefunden (Tabelle ohne Datenzeilen).";
		return ImportError::NoResponses;
	}
	return ImportError::None;
}

ImportError parse_generic_file(const std::filesystem::path &path, GenericImport &out, std::string *out_error)
{
	const std::string ext = utf8_casefold(path.extension().u8string());
	std::string data;
	if (!read_local_file(path, data, out_error))
		return ImportError::File;
	if (ext == ".xlsx") {
		std::vector<std::vector<std::string>> rows;
		if (const ImportError e = read_xlsx_rows(data, rows, out_error); e != ImportError::None)
			return e;
		return parse_generic_table(rows, out, out_error);
	}
	if (ext == ".zip") {
		std::string csv;
		if (const ImportError e = read_zip_first_csv(data, csv, out_error); e != ImportError::None)
			return e;
		return parse_generic(csv, GenericFormat::Csv, out, out_error);
	}
	return parse_generic(data, detect_generic_format(data, "", path.filename().u8string()), out, out_error);
}

std::string file_url_to_path(std::string_view url)
{
	if (url.size() < 7 || !ieq_ascii(url.substr(0, 7), "file://"))
		return "";
	std::string rest = percent_decode(url.substr(7));
	const std::size_t q = rest.find_first_of("?#");
	if (q != std::string::npos)
		rest.resize(q);
	if (rest.rfind("localhost/", 0) == 0)
		rest = rest.substr(9);
	if (!rest.empty() && rest.front() != '/')
		return "//" + rest; // file://server/share/x -> UNC
	// file:///C:/x -> C:/x (Laufwerksbuchstabe ohne fuehrenden Schraegstrich)
	if (rest.size() >= 3 && rest[0] == '/' && std::isalpha(static_cast<unsigned char>(rest[1])) && rest[2] == ':')
		return rest.substr(1);
	return rest;
}

namespace {

std::vector<std::string> split_path_segments(std::string_view path)
{
	std::vector<std::string> segs;
	std::size_t pos = 0;
	while (pos <= path.size()) {
		const std::size_t slash = path.find('/', pos);
		const std::size_t stop = slash == std::string_view::npos ? path.size() : slash;
		if (stop > pos)
			segs.emplace_back(path.substr(pos, stop - pos));
		if (slash == std::string_view::npos)
			break;
		pos = slash + 1;
	}
	return segs;
}

// Wert eines Parameters aus "a=1&b=2" (auch Fragmente wie "gid=0").
std::string query_param(std::string_view qs, std::string_view key)
{
	std::size_t pos = 0;
	while (pos <= qs.size()) {
		const std::size_t amp = qs.find('&', pos);
		const std::string_view part =
			qs.substr(pos, amp == std::string_view::npos ? qs.size() - pos : amp - pos);
		const std::size_t eq = part.find('=');
		if (eq != std::string_view::npos && part.substr(0, eq) == key)
			return std::string(part.substr(eq + 1));
		if (amp == std::string_view::npos)
			break;
		pos = amp + 1;
	}
	return "";
}

// Parameter key setzen/ersetzen; andere Parameter bleiben in ihrer Reihenfolge.
std::string with_query_param(std::string_view qs, std::string_view key, std::string_view value)
{
	std::string out;
	std::size_t pos = 0;
	while (pos <= qs.size() && !qs.empty()) {
		const std::size_t amp = qs.find('&', pos);
		const std::string_view part =
			qs.substr(pos, amp == std::string_view::npos ? qs.size() - pos : amp - pos);
		const std::size_t eq = part.find('=');
		if (!part.empty() && part.substr(0, eq) != key) {
			if (!out.empty())
				out.push_back('&');
			out.append(part);
		}
		if (amp == std::string_view::npos)
			break;
		pos = amp + 1;
	}
	if (!out.empty())
		out.push_back('&');
	out.append(key).append("=").append(value);
	return out;
}

bool ends_with(std::string_view s, std::string_view suffix)
{
	return s.size() >= suffix.size() && s.substr(s.size() - suffix.size()) == suffix;
}

bool is_header_name(std::string_view name)
{
	if (name.empty())
		return false;
	return std::all_of(name.begin(), name.end(),
			   [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_'; });
}

// Hinweis, wenn ein Freigabelink statt Daten eine (Login-)Webseite liefert.
[[maybe_unused]] std::string share_hint(const ShareLink &link)
{
	if (link.service == "Google Tabellen")
		return "Die Google-Tabelle ist nicht öffentlich lesbar. In Google Tabellen „Teilen“ → "
		       "„Allgemeiner Zugriff: Jeder mit dem Link“ wählen oder „Datei → Freigeben → Im Web "
		       "veröffentlichen“ nutzen. Private Daten: Apps-Script-Vorlage (siehe README).";
	if (link.service == "Google Docs")
		return "Das Google-Dokument ist nicht öffentlich lesbar. „Teilen“ → „Allgemeiner Zugriff: Jeder "
		       "mit dem Link“ wählen oder „Datei → Freigeben → Im Web veröffentlichen“ nutzen.";
	if (link.service == "Google Drive")
		return "Die Drive-Datei ist nicht für „Jeder mit dem Link“ freigegeben.";
	if (!link.service.empty())
		return link.service + ": Die Adresse liefert eine Webseite statt Daten. Bitte einen öffentlichen "
				      "Freigabelink auf die Datei selbst verwenden.";
	return "Die Adresse liefert eine Webseite (HTML) statt Daten. Erwartet werden JSON, CSV, Excel oder "
	       "Text; bei Freigabelinks den Download-Link verwenden.";
}

} // namespace

ShareLink resolve_share_link(std::string_view url_in)
{
	ShareLink out;
	const std::string url = trim_str(url_in);
	out.url = url;
	const std::string lower = utf8_casefold(url);
	const std::size_t scheme_end = lower.find("://");
	if (scheme_end == std::string::npos)
		return out;
	const std::string scheme = lower.substr(0, scheme_end);
	if (scheme != "http" && scheme != "https")
		return out;
	const std::size_t host_start = scheme_end + 3;
	std::size_t host_end = url.find_first_of("/?#", host_start);
	if (host_end == std::string::npos)
		host_end = url.size();
	const std::string host = lower.substr(host_start, host_end - host_start);
	std::string rest = url.substr(host_end);
	std::string fragment;
	if (const std::size_t h = rest.find('#'); h != std::string::npos) {
		fragment = rest.substr(h + 1);
		rest.resize(h);
	}
	std::string query;
	if (const std::size_t q = rest.find('?'); q != std::string::npos) {
		query = rest.substr(q + 1);
		rest.resize(q);
	}
	const std::vector<std::string> segs = split_path_segments(rest);
	const std::string origin = scheme + "://" + url.substr(host_start, host_end - host_start);
	const std::string without_fragment = origin + rest + (query.empty() ? "" : "?" + query);
	const auto has_seg = [&segs](std::string_view s) {
		return std::find(segs.begin(), segs.end(), s) != segs.end();
	};

	if (host == "docs.google.com" && segs.size() >= 3 && segs[1] == "d") {
		const bool published = segs[2] == "e" && segs.size() >= 4;
		const std::string base =
			"https://docs.google.com/" + segs[0] + "/d/" + (published ? "e/" + segs[3] : segs[2]);
		if (segs[0] == "spreadsheets") {
			out.service = "Google Tabellen";
			std::string gid = query_param(query, "gid");
			if (gid.empty())
				gid = query_param(fragment, "gid");
			if (has_seg("export") || has_seg("gviz") ||
			    (published && !query_param(query, "output").empty()))
				out.url = without_fragment;
			else
				out.url = base + (published ? "/pub?output=csv" : "/export?format=csv") +
					  (gid.empty() ? "" : "&gid=" + gid);
		} else if (segs[0] == "document") {
			out.service = "Google Docs";
			if (has_seg("export") || (published && !query_param(query, "output").empty()))
				out.url = without_fragment;
			else
				out.url = base + (published ? "/pub?output=txt" : "/export?format=txt");
		} else if (segs[0] == "forms") {
			out.service = "Google Forms";
			out.form_page = true;
		}
		return out;
	}
	if (host == "docs.google.com" && !segs.empty() && segs[0] == "forms") {
		out.service = "Google Forms";
		out.form_page = true;
		return out;
	}
	if (host == "forms.gle") {
		out.service = "Google Forms";
		out.form_page = true;
		return out;
	}
	if (host == "drive.google.com") {
		std::string id;
		if (segs.size() >= 3 && segs[0] == "file" && segs[1] == "d")
			id = segs[2];
		else if (!segs.empty() && (segs[0] == "open" || segs[0] == "uc"))
			id = query_param(query, "id");
		if (!id.empty()) {
			out.service = "Google Drive";
			out.url = "https://drive.google.com/uc?export=download&id=" + id;
		}
		return out;
	}
	if (host == "dropbox.com" || host == "www.dropbox.com") {
		out.service = "Dropbox";
		out.url = origin + rest + "?" + with_query_param(query, "dl", "1");
		return out;
	}
	if (host == "github.com" && segs.size() >= 5 && segs[2] == "blob") {
		out.service = "GitHub";
		std::string raw = "https://raw.githubusercontent.com/" + segs[0] + "/" + segs[1];
		for (std::size_t i = 3; i < segs.size(); ++i)
			raw += "/" + segs[i];
		out.url = raw;
		return out;
	}
	if (ends_with(host, ".sharepoint.com") || host == "onedrive.live.com") {
		out.service = "OneDrive/SharePoint";
		out.url = origin + rest + "?" + with_query_param(query, "download", "1");
		return out;
	}
	if (host == "1drv.ms") {
		out.service = "OneDrive";
		return out;
	}
	// Nextcloud/ownCloud-Freigabe: .../s/<token> -> .../s/<token>/download
	const std::size_t n = segs.size();
	if (n >= 2 && segs[n - 2] == "s" && (n == 2 || (n == 3 && segs[0] == "index.php")) && query.empty()) {
		out.service = "Nextcloud";
		out.url = origin + rest + (ends_with(rest, "/") ? "download" : "/download");
		return out;
	}
	return out;
}

std::string auth_header_line(std::string_view secret_in)
{
	const std::string secret = trim_str(secret_in);
	if (secret.empty())
		return "";
	const std::size_t colon = secret.find(':');
	if (colon != std::string::npos && is_header_name(secret.substr(0, colon)) &&
	    !trim_str(std::string_view(secret).substr(colon + 1)).empty())
		return secret.substr(0, colon) + ": " + trim_str(std::string_view(secret).substr(colon + 1));
	return "Authorization: Bearer " + secret;
}

std::string read_secret_file(const std::filesystem::path &path, std::string *out_error)
{
	std::string data;
	if (!read_local_file(path, data, out_error))
		return "";
	const std::string text = strip_bom(data);
	std::size_t pos = 0;
	while (pos < text.size()) {
		std::size_t nl = text.find('\n', pos);
		if (nl == std::string::npos)
			nl = text.size();
		const std::string line = trim_str(std::string_view(text).substr(pos, nl - pos));
		pos = nl + 1;
		if (line.empty() || line[0] == '#')
			continue;
		// "Header: wert" bleibt ganz; "NAME=wert" (z. B. aus einer .env) -> wert.
		const std::size_t colon = line.find(':');
		const std::size_t eq = line.find('=');
		if (eq != std::string::npos && (colon == std::string::npos || eq < colon) &&
		    is_header_name(trim_str(std::string_view(line).substr(0, eq)))) {
			std::string val = trim_str(std::string_view(line).substr(eq + 1));
			if (val.size() >= 2 && (val.front() == '"' || val.front() == '\'') && val.back() == val.front())
				val = val.substr(1, val.size() - 2);
			if (!val.empty())
				return val;
			continue;
		}
		return line;
	}
	if (out_error)
		*out_error = "Die Schlüsseldatei ist leer: " + path.u8string();
	return "";
}

bool looks_like_html(std::string_view body)
{
	std::string head = utf8_casefold(trim_str(strip_bom(body.substr(0, 512))));
	return head.rfind("<!doctype html", 0) == 0 || head.rfind("<html", 0) == 0 ||
	       (head.rfind("<", 0) == 0 && head.find("<head") != std::string::npos);
}

ImportError parse_fetched(const FetchedData &data, TextboxImportResult &form, GenericImport &gi, bool &is_form,
			  std::string *out_error)
{
	is_form = false;
	const std::string_view body = data.body;
	const bool zip = body.size() >= 4 && body.substr(0, 4) == std::string_view("PK\x03\x04", 4);
	std::string kind;
	if (zip)
		kind = body.find("xl/workbook") != std::string_view::npos ? ".xlsx" : ".zip";
	else if (detect_generic_format(body, data.content_type, data.name) == GenericFormat::Csv)
		kind = ".csv";
	if (!kind.empty()) {
		// Formular-Tabellen (altes Block-Layout oder Zeitstempel vorn) gehen in die
		// Einreichungs-Auswahl, wie beim Datei-Import.
		const std::string pseudo = "daten" + kind;
		std::string err;
		ImportError r = parse_answers(body, pseudo, form, nullptr, &err);
		if (r == ImportError::Format) {
			err.clear();
			r = parse_form_export(body, pseudo, form, nullptr, &err);
		}
		if (r == ImportError::None) {
			is_form = true;
			return r;
		}
		if (r == ImportError::NoResponses) {
			if (out_error)
				*out_error = err;
			return r;
		}
	}
	if (kind == ".xlsx") {
		std::vector<std::vector<std::string>> rows;
		if (const ImportError e = read_xlsx_rows(body, rows, out_error); e != ImportError::None)
			return e;
		return parse_generic_table(rows, gi, out_error);
	}
	if (kind == ".zip") {
		std::string csv;
		if (const ImportError e = read_zip_first_csv(body, csv, out_error); e != ImportError::None)
			return e;
		return parse_generic(csv, GenericFormat::Csv, gi, out_error);
	}
	return parse_generic(body, detect_generic_format(body, data.content_type, data.name), gi, out_error);
}

std::optional<FetchedData> fetch_url(const std::string &url_in, std::string *out_error, const std::string &secret)
{
	const std::string url = trim_str(url_in);
	if (url.empty()) {
		if (out_error)
			*out_error = "Bitte zuerst eine URL eintragen.";
		return std::nullopt;
	}
	const std::string lower = utf8_casefold(url);
	FetchedData out;
	if (lower.rfind("file://", 0) == 0) {
		const std::string local = file_url_to_path(url);
		if (local.empty() || !read_local_file(std::filesystem::u8path(local), out.body, out_error))
			return std::nullopt;
		out.name = local;
		return out;
	}
	if (lower.rfind("http://", 0) != 0 && lower.rfind("https://", 0) != 0) {
		if (out_error)
			*out_error = "Nur http://-, https://- und file://-Adressen werden unterstützt.";
		return std::nullopt;
	}
	const ShareLink link = resolve_share_link(url);
	out.service = link.service;
	if (link.form_page) {
		if (out_error)
			*out_error =
				"Das ist der Link zum Formular selbst; er liefert keine Antworten. In Google Forms "
				"unter „Antworten“ → „In Tabellen verknüpfen“ wählen, die Tabelle über „Teilen“ für "
				"„Jeder mit dem Link“ freigeben und den Tabellen-Link hier eintragen.";
		return std::nullopt;
	}
	const std::string auth = auth_header_line(secret);
	if (!auth.empty() && utf8_casefold(link.url).rfind("https://", 0) != 0) {
		if (out_error)
			*out_error = "Zugangsschlüssel werden nur über https:// gesendet.";
		return std::nullopt;
	}
#ifdef _WIN32
	std::wstring headers = L"Accept: application/json, text/csv, text/plain;q=0.9, */*;q=0.5\r\n";
	if (!auth.empty())
		headers += utf8_to_wide(auth) + L"\r\n";
	auto resp = winhttp_request("GET", link.url, headers, {}, out_error, false, true, kGenericMaxBytes);
	if (!resp)
		return std::nullopt;
	if (resp->status == 401 || resp->status == 403) {
		if (out_error)
			*out_error = link.service.empty() || link.service == "GitHub"
					     ? "Zugriff verweigert (HTTP " + std::to_string(resp->status) +
						       "). Ist die Datei freigegeben, oder braucht der Dienst einen "
						       "Zugangsschlüssel?"
					     : share_hint(link);
		return std::nullopt;
	}
	if (resp->status < 200 || resp->status >= 300) {
		if (out_error)
			*out_error = "HTTP-Fehler " + std::to_string(resp->status) + " beim Abruf der URL.";
		return std::nullopt;
	}
	if (looks_like_html(resp->body)) {
		if (out_error)
			*out_error = share_hint(link);
		return std::nullopt;
	}
	out.body = std::move(resp->body);
	out.content_type = std::move(resp->content_type);
	out.name = link.url;
	return out;
#else
	if (out_error)
		*out_error = "URL-Abruf ist nur unter Windows verfügbar.";
	return std::nullopt;
#endif
}

} // namespace textbox_import
