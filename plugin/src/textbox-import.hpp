/*
 * textbox-import.hpp — import functions: form exports (Google Forms, CSV, XLSX,
 * ZIP) and generic data (JSON, CSV/TSV, text/Markdown) from files or URLs.
 *
 * Purpose:
 *   - Defines TextboxPoint and TextboxImportResult for form submissions.
 *   - Declares parsers for Google Forms API JSON responses and CSV/table exports.
 *   - Generic path (GenericImport): any lists/tables/texts -> card rows.
 *   - HTTP calls (OAuth token refresh, URL fetch) via WinHTTP.
 *
 * Note: free of Qt and libobs; also used in standalone tests (test-textbox-import).
 */

#pragma once

#include <array>
#include "textbox-state.hpp"
#include <filesystem>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace textbox_import {

/** The 12 blocks of the old form layout ("Block N - Feld" / "N. Name - Feld"), only kept
 *  for its compatibility mapping; other forms go via the question titles. */
inline constexpr std::array<std::string_view, 12> PROGRAM_POINTS = {
	"Block 1", "Block 2", "Block 3", "Block 4",  "Block 5",  "Block 6",
	"Block 7", "Block 8", "Block 9", "Block 10", "Block 11", "Block 12",
};

// Runtime defaults instead of hard-coded user paths (portability); the same resolution as
// textbox-state.hpp.
inline std::filesystem::path default_token_path()
{
	return std::filesystem::u8path(default_google_token_path());
}
inline std::string default_token_path_str()
{
	return default_google_token_path();
}
inline std::filesystem::path default_client_secret_path()
{
	const char *env = std::getenv("LOCALAPPDATA");
	if (env && env[0] != '\0') {
		std::string val(env);
		while (!val.empty() && (val.back() == '\\' || val.back() == '/'))
			val.pop_back();
		if (!val.empty()) {
#ifdef _WIN32
			return std::filesystem::u8path(val + "\\textbox-studio\\google_client_secret.json");
#else
			return std::filesystem::u8path(val + "/textbox-studio/google_client_secret.json");
#endif
		}
	}
	return std::filesystem::path();
}

struct TextboxPoint {
	std::string nr;     // number/code of the block (e.g. "101")
	std::string zeilen; // line range (e.g. "1-3"), optional
	std::string titel;  // title/label of the block

	bool operator==(const TextboxPoint &other) const
	{
		return nr == other.nr && zeilen == other.zeilen && titel == other.titel;
	}
};

// A single submitted response: header data, generic fields and the card rows.
struct TextboxService {
	std::string woche;
	std::string tag;
	std::string verantwortlich;
	std::string zeitstempel;
	std::vector<TextboxPoint> punkte;                        // old block layout: 12 entries, otherwise empty
	std::vector<std::pair<std::string, std::string>> fields; // ordered header data / non-item columns
	std::vector<ImportEntry> lines;                          // one card per block or question (group)

	bool operator==(const TextboxService &other) const
	{
		return woche == other.woche && tag == other.tag && verantwortlich == other.verantwortlich &&
		       zeitstempel == other.zeitstempel && punkte == other.punkte && fields == other.fields &&
		       lines == other.lines;
	}
};

struct TextboxImportResult {
	std::string woche;
	std::string tag;
	std::string verantwortlich;
	std::string zeitstempel;
	std::vector<TextboxPoint> punkte;     // exactly 12 entries (missing ones empty)
	TextboxService service;               // newest submission (backward compatibility)
	std::vector<TextboxService> services; // all submissions, newest first

	bool operator==(const TextboxImportResult &other) const
	{
		return woche == other.woche && tag == other.tag && verantwortlich == other.verantwortlich &&
		       zeitstempel == other.zeitstempel && punkte == other.punkte;
	}
};

using ImportResult = TextboxImportResult;

enum class ImportError { None, Format, NoResponses, File };

struct Record : std::map<std::string, std::string> {
	using std::map<std::string, std::string>::map;
	std::vector<std::pair<std::string, std::string>> fields;
};

// Column header normalization and mapping
std::string normalize_header(std::string_view raw);
std::optional<std::string> header_key(std::string_view raw);

// XML entity decoding (for XLSX sharedStrings / inlineStr)
std::string decode_xml_entities(std::string_view raw);

// CSV parser: splits text into rows/fields with automatic separator detection (; vs ,)
// and quoted fields ("" escaping). Returns the table as vector<vector<string>>.
std::vector<std::vector<std::string>> parse_csv(const std::string &text);

// Parses header rows + data rows into records: maps columns via header_key(). out_records
// is empty on error (ImportError != None).
ImportError parse_records(const std::vector<std::string> &header, const std::vector<std::vector<std::string>> &rows,
			  std::vector<Record> &out_records, std::string *out_error = nullptr);

// Converts a record of the old block layout into a TextboxService structure (12 blocks;
// lines = number, rows, title per block).
TextboxService to_service(const Record &record);

// Converts a (single) service → ImportResult (fills woche, tag, verantwortlich, punkte).
TextboxImportResult to_import_result(const TextboxService &service);
// Converts a single record → ImportResult (via to_service).
TextboxImportResult to_import_result(const Record &record);
// Converts several records → ImportResult (sorted newest first by timestamp).
TextboxImportResult to_import_result(const std::vector<Record> &records);

// Parses CSV text directly: calls parse_csv + parse_records + to_import_result. out_count
// gives the number of response records found.
ImportError parse_csv_string(const std::string &text, TextboxImportResult &out_result, std::size_t *out_count = nullptr,
			     std::string *out_error = nullptr);

// Reads a CSV file (≤50 MB) and calls parse_csv_string.
ImportError parse_csv_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			   std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// XLSX import (mini ZIP + mini XML): parses the worksheet sheet1.xml + sharedStrings.xml.
// data = raw XLSX bytes. out_count = number of response records.
ImportError parse_xlsx_bytes(std::string_view data, TextboxImportResult &out_result, std::size_t *out_count = nullptr,
			     std::string *out_error = nullptr);

// Reads an XLSX file (≤50 MB) and calls parse_xlsx_bytes.
ImportError parse_xlsx_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			    std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// ZIP import (mini ZIP + zlib store/deflate): finds the first CSV in the archive and
// parses it. data = raw ZIP bytes. out_count = number of response records.
ImportError parse_zip_bytes(std::string_view data, TextboxImportResult &out_result, std::size_t *out_count = nullptr,
			    std::string *out_error = nullptr);

// Reads a ZIP file (≤100 MB) and calls parse_zip_bytes.
ImportError parse_zip_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			   std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Dispatch: detects the format (.csv, .xlsx, .zip) from filename and calls the matching
// parser. data = raw bytes of the file.
ImportError parse_answers(std::string_view data, std::string_view filename, TextboxImportResult &out_result,
			  std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Dispatch: opens the file at path, reads the bytes, calls parse_answers.
ImportError parse_answers_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			       std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Google-Forms-API JSON->Record Mapping (offline testbar)
Record api_response_to_record(const nlohmann::json &response, const nlohmann::json &title_map);

// ── Forms in general ─────────────────────────────────────────────────────
// The question titles are the fields. The old block layout (titles "Block N - Feld" or
// "N. Name - Feld" with Nr/Zeilen/Titel) is detected and mapped as before. Otherwise:
//   - header questions (timestamp, e-mail, score, date, time, week, day,
//     responsible) only go into fields (submission selection), not onto cards;
//   - questions "Group - Field" with the same prefix together form one card,
//     every other question its own; order as in the form;
//   - per card all values of the group, named after the field part ("Lied - Nummer" -> "Nummer");
//     fill_card_from_entry handles the distribution onto card rows.
//     Unanswered = empty card (positions stay stable).
struct FormQuestion {
	std::string id;
	std::string title;
};
// Questions of a forms.get result in form order.
std::vector<FormQuestion> form_questions(const nlohmann::json &form);
// true if the titles follow the old block layout (compatibility mapping).
bool is_block_layout(const std::vector<std::string> &titles);
// One submission from (question title, answer) pairs in form order.
TextboxService form_answers_to_service(const std::string &timestamp,
				       const std::vector<std::pair<std::string, std::string>> &answers);
// Responses of the Forms API (or the Sheets fallback route) -> result, newest first.
TextboxImportResult form_responses_to_result(std::vector<nlohmann::json> responses,
					     const std::vector<FormQuestion> &questions);
// Export of any form (CSV/XLSX/ZIP, first column Zeitstempel/Timestamp). ImportError::Format
// if the file is not a form export (then the generic path applies).
ImportError parse_form_export(std::string_view data, std::string_view filename, TextboxImportResult &out_result,
			      std::size_t *out_count = nullptr, std::string *out_error = nullptr);
ImportError parse_form_export_file(const std::filesystem::path &path, TextboxImportResult &out_result,
				   std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Google-Forms-API (WinHTTP)
std::optional<std::string> get_access_token(const std::filesystem::path &token_path = default_token_path(),
					    const std::filesystem::path &cache_path = {},
					    std::string *out_error = nullptr);

std::optional<nlohmann::json> fetch_titles(const std::string &form_id, const std::string &access_token,
					   std::string *out_error = nullptr);

std::optional<std::vector<nlohmann::json>> fetch_responses(const std::string &form_id, const std::string &access_token,
							   std::string *out_error = nullptr);

std::optional<TextboxImportResult> import_from_api(std::string *out_error = nullptr,
						   const std::filesystem::path &cache_path = {},
						   const std::filesystem::path &token_path = default_token_path(),
						   const std::string &form_id = "");

// ── Generic import ──────────────────────────────────────────────────────
// Map any tables, JSON lists and texts onto cards (not only form exports). One ImportEntry
// per entry with all values and their names (column header/key); which card row gets what is
// decided by the card (fill_card_from_entry in textbox-state.hpp), not by the parser.
//   JSON: list (root array or first array field, preferably items/data/...);
//         objects: title field (title/titel/name/label/...) first, then the
//         remaining fields in file order, each with its key.
//   CSV/table: first row = header row, every further row one card.
//   Text: blocks separated by empty lines (lines of the block = card rows);
//         a single block with more than 3 lines = one card per line;
//         Markdown tables like CSV (each table with its own header; if the table dominates,
//         the surrounding text is dropped); inline Markdown (**bold**, links) is removed.
//   Document: text from MarkItDown (PDF/DOCX). Like text, additionally: shorter
//         table rows come from merged cells and take the missing
//         leading columns from the row above.
enum class GenericFormat { Auto, Json, Csv, Text, Document };

inline constexpr std::size_t kGenericMaxCards = 100;

struct GenericImport {
	std::vector<ImportEntry> lines; // per entry all values (with column/key names)
	std::string format;             // "JSON", "CSV", "Text", "Tabelle"
	bool truncated = false;         // more than kGenericMaxCards entries
	bool table = false;             // text/document: entries come from Markdown tables
};

struct FetchedData {
	std::string body;
	std::string content_type; // empty for file://
	std::string name;         // URL or local path (format detection by extension)
	std::string service;      // detected service of the share link, otherwise empty
};

// Share links of known services -> direct download/export link:
//   Google Sheets    .../spreadsheets/d/<id>/edit#gid=N -> .../export?format=csv&gid=N
//                    published .../d/e/<id>/pubhtml -> .../pub?output=csv
//   Google Docs      .../document/d/<id>/edit -> .../export?format=txt
//   Google Drive     /file/d/<id>/view, /open?id= -> /uc?export=download&id=<id>
//   Dropbox          dl=1;  OneDrive/SharePoint download=1;  GitHub blob -> raw;
//   Nextcloud        .../s/<token> -> .../s/<token>/download
// Google Forms links themselves return no responses (form_page). Otherwise unchanged.
struct ShareLink {
	std::string url;
	std::string service;
	bool form_page = false;
};
ShareLink resolve_share_link(std::string_view url);
// Access key -> HTTP header line: "Header: value" stays, otherwise "Authorization: Bearer <key>".
std::string auth_header_line(std::string_view secret);
// Key from a text file: first line without # ("NAME=value" -> value, "Header: value" whole).
std::string read_secret_file(const std::filesystem::path &path, std::string *out_error = nullptr);
// The response is an HTML page (login/preview page instead of data).
bool looks_like_html(std::string_view body);
// Fetched data: form table (block layout/timestamp first) -> form + is_form, otherwise
// generic (CSV/XLSX/ZIP/JSON/text) -> gi.
ImportError parse_fetched(const FetchedData &data, TextboxImportResult &form, GenericImport &gi, bool &is_form,
			  std::string *out_error = nullptr);

// Values (trimmed, empty ones at the end removed) with optional names as an import entry.
ImportEntry values_to_entry(const std::vector<std::string> &values, const std::vector<std::string> &keys = {});
// Remove inline Markdown: paired **, __, *, _, ` delimiters, backslash escapes, links
// ([text](url) -> text) and images (dropped). Single "*" stay.
std::string strip_inline_markdown(std::string_view text);
// Format from Content-Type, extension of the name/URL path, or content.
GenericFormat detect_generic_format(std::string_view body, std::string_view content_type, std::string_view name);
ImportError parse_generic(std::string_view body, GenericFormat format, GenericImport &out,
			  std::string *out_error = nullptr);
ImportError parse_generic_table(const std::vector<std::vector<std::string>> &rows, GenericImport &out,
				std::string *out_error = nullptr);
// Read a file (CSV/TSV/XLSX/ZIP/JSON/TXT/MD) generically, ≤20 MB.
ImportError parse_generic_file(const std::filesystem::path &path, GenericImport &out, std::string *out_error = nullptr);
// "file:///C:/a%20b.json" -> "C:/a b.json"; "file://server/x" -> "//server/x"; otherwise
// "".
std::string file_url_to_path(std::string_view url);
// http(s) via WinHTTP (≤20 MB, 2xx) or file:// locally. Share links are converted via
// resolve_share_link; secret (optional) is only sent as a header over https.
std::optional<FetchedData> fetch_url(const std::string &url, std::string *out_error = nullptr,
				     const std::string &secret = {});

// Raw tables of the formats (for the generic path).
ImportError read_xlsx_rows(std::string_view data, std::vector<std::vector<std::string>> &out_rows,
			   std::string *out_error = nullptr);
ImportError read_zip_first_csv(std::string_view data, std::string &out_csv, std::string *out_error = nullptr);

} // namespace textbox_import
