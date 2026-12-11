/*
 * textbox-import.hpp — Import-Funktionen: Formular-Exporte (Google Forms, CSV, XLSX,
 * ZIP) und generische Daten (JSON, CSV/TSV, Text/Markdown) aus Dateien oder URLs.
 *
 * Zweck:
 *   - Definiert TextboxPoint und TextboxImportResult für Formular-Einreichungen.
 *   - Deklariert Parser für Google Forms API JSON-Antworten und CSV-/Tabellenexporte.
 *   - Generischer Weg (GenericImport): beliebige Listen/Tabellen/Texte -> Kartenzeilen.
 *   - HTTP-Aufrufe (OAuth-Token-Refresh, URL-Abruf) via WinHTTP.
 *
 * Hinweis: Qt- und libobs-frei; wird auch in Standalone-Tests (test-textbox-import) verwendet.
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

/** Die 12 Blöcke des alten Formular-Layouts ("Block N - Feld" / "N. Name - Feld"), nur noch
 *  für dessen Kompatibilitäts-Abbildung; andere Formulare gehen über die Fragetitel. */
inline constexpr std::array<std::string_view, 12> PROGRAM_POINTS = {
	"Block 1", "Block 2", "Block 3", "Block 4",  "Block 5",  "Block 6",
	"Block 7", "Block 8", "Block 9", "Block 10", "Block 11", "Block 12",
};

// Laufzeit-Defaults statt hartkodierter Benutzerpfade (Portabilität);
// dieselbe Auflösung wie textbox-state.hpp.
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
	std::string nr;     // Nummer/Kürzel des Blocks (z. B. "101")
	std::string zeilen; // Zeilenangabe (z. B. "1-3"), optional
	std::string titel;  // Titel/Bezeichnung des Blocks

	bool operator==(const TextboxPoint &other) const
	{
		return nr == other.nr && zeilen == other.zeilen && titel == other.titel;
	}
};

// Einzelne eingereichte Antwort: Kopfdaten, generische Felder und die Kartenzeilen.
struct TextboxService {
	std::string woche;
	std::string tag;
	std::string verantwortlich;
	std::string zeitstempel;
	std::vector<TextboxPoint> punkte;                        // altes Block-Layout: 12 Einträge, sonst leer
	std::vector<std::pair<std::string, std::string>> fields; // geordnete Kopfdaten-/Nicht-Punkt-Spalten
	std::vector<ImportEntry> lines;                          // eine Karte je Block bzw. Frage(-gruppe)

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
	std::vector<TextboxPoint> punkte;     // exakt 12 Einträge (fehlende leer)
	TextboxService service;               // neueste Einreichung (Abwärtskompatibilität)
	std::vector<TextboxService> services; // alle Einreichungen, neueste zuerst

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

// Spaltenkopf-Normalisierung und Mapping
std::string normalize_header(std::string_view raw);
std::optional<std::string> header_key(std::string_view raw);

// XML-Entity-Dekodierung (für XLSX sharedStrings / inlineStr)
std::string decode_xml_entities(std::string_view raw);

// CSV-Parser: zerlegt Text in Zeilen/Felder mit automatischer Trennzeichen-Erkennung
// (; vs ,) und gequoteten Feldern (""-Escaping). Gibt Tabelle als vector<vector<string>>.
std::vector<std::vector<std::string>> parse_csv(const std::string &text);

// Parst Header-Zeilen + Datenzeilen in Records: mapped Spalten via header_key().
// out_records ist leer bei Fehler (ImportError != None).
ImportError parse_records(const std::vector<std::string> &header, const std::vector<std::vector<std::string>> &rows,
			  std::vector<Record> &out_records, std::string *out_error = nullptr);

// Konvertiert einen Record des alten Block-Layouts in eine TextboxService-Struktur
// (12 Blöcke; lines = Nummer, Zeilen, Titel je Block).
TextboxService to_service(const Record &record);

// Konvertiert (einzelner) Service → ImportResult (füllt woche, tag, verantwortlich, punkte).
TextboxImportResult to_import_result(const TextboxService &service);
// Konvertiert einen einzelnen Record → ImportResult (via to_service).
TextboxImportResult to_import_result(const Record &record);
// Konvertiert mehrere Records → ImportResult (neueste zuerst nach Zeitstempel sortiert).
TextboxImportResult to_import_result(const std::vector<Record> &records);

// Parst CSV-Text direkt: ruft parse_csv + parse_records + to_import_result auf.
// out_count zeigt die Anzahl gefundener Antwort-Datensätze.
ImportError parse_csv_string(const std::string &text, TextboxImportResult &out_result, std::size_t *out_count = nullptr,
			     std::string *out_error = nullptr);

// Liest CSV-Datei (≤50 MB) und ruft parse_csv_string auf.
ImportError parse_csv_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			   std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// XLSX-Import (Mini-ZIP + Mini-XML): parst das Arbeitsblatt sheet1.xml + sharedStrings.xml.
// data = rohe XLSX-Bytes. out_count = Anzahl Antwort-Datensätze.
ImportError parse_xlsx_bytes(std::string_view data, TextboxImportResult &out_result, std::size_t *out_count = nullptr,
			     std::string *out_error = nullptr);

// Liest XLSX-Datei (≤50 MB) und ruft parse_xlsx_bytes auf.
ImportError parse_xlsx_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			    std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// ZIP-Import (Mini-ZIP + zlib Store/Deflate): sucht erste CSV im Archiv und parst sie.
// data = rohe ZIP-Bytes. out_count = Anzahl Antwort-Datensätze.
ImportError parse_zip_bytes(std::string_view data, TextboxImportResult &out_result, std::size_t *out_count = nullptr,
			    std::string *out_error = nullptr);

// Liest ZIP-Datei (≤100 MB) und ruft parse_zip_bytes auf.
ImportError parse_zip_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			   std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Dispatch: erkennt Format (.csv, .xlsx, .zip) an filename und ruft entsprechenden Parser.
// data = rohe Bytes der Datei.
ImportError parse_answers(std::string_view data, std::string_view filename, TextboxImportResult &out_result,
			  std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Dispatch: öffnet Datei an path, liest Bytes, ruft parse_answers auf.
ImportError parse_answers_file(const std::filesystem::path &path, TextboxImportResult &out_result,
			       std::size_t *out_count = nullptr, std::string *out_error = nullptr);

// Google-Forms-API JSON->Record Mapping (offline testbar)
Record api_response_to_record(const nlohmann::json &response, const nlohmann::json &title_map);

// ── Formulare allgemein ─────────────────────────────────────────────────────
// Die Fragetitel sind die Felder. Altes Block-Layout (Titel "Block N - Feld" oder
// "N. Name - Feld" mit Nr/Zeilen/Titel) wird erkannt und wie bisher abgebildet. Sonst:
//   - Kopfdaten-Fragen (Zeitstempel, E-Mail, Punktzahl, Datum, Uhrzeit, Woche, Tag,
//     Verantwortlich) landen nur in fields (Einreichungs-Auswahl), nicht auf Karten;
//   - Fragen "Gruppe - Feld" mit gleichem Präfix bilden zusammen eine Karte,
//     jede andere Frage eine eigene; Reihenfolge wie im Formular;
//   - je Karte alle Werte der Gruppe, benannt nach dem Feldteil ("Lied - Nummer" -> "Nummer");
//     die Verteilung auf Kartenzeilen regelt fill_card_from_entry.
//     Unbeantwortet = leere Karte (Positionen bleiben stabil).
struct FormQuestion {
	std::string id;
	std::string title;
};
// Fragen eines forms.get-Ergebnisses in Formularreihenfolge.
std::vector<FormQuestion> form_questions(const nlohmann::json &form);
// true, wenn die Titel dem alten Block-Layout folgen (Kompatibilitäts-Abbildung).
bool is_block_layout(const std::vector<std::string> &titles);
// Eine Einreichung aus (Fragetitel, Antwort)-Paaren in Formularreihenfolge.
TextboxService form_answers_to_service(const std::string &timestamp,
				       const std::vector<std::pair<std::string, std::string>> &answers);
// Antworten der Forms-API (oder der Sheets-Ersatzroute) -> Ergebnis, neueste zuerst.
TextboxImportResult form_responses_to_result(std::vector<nlohmann::json> responses,
					     const std::vector<FormQuestion> &questions);
// Export eines beliebigen Formulars (CSV/XLSX/ZIP, erste Spalte Zeitstempel/Timestamp).
// ImportError::Format, wenn die Datei kein Formular-Export ist (dann gilt der generische Weg).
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

// ── Generischer Import ──────────────────────────────────────────────────────
// Beliebige Tabellen, JSON-Listen und Texte auf Karten abbilden (nicht nur
// Formular-Exporte). Je Eintrag ein ImportEntry mit allen Werten und ihren Namen
// (Spaltenkopf/Schlüssel); welche Kartenzeile was bekommt, entscheidet die Karte
// (fill_card_from_entry in textbox-state.hpp), nicht der Parser.
//   JSON: Liste (Wurzel-Array oder erstes Array-Feld, bevorzugt items/data/...);
//         Objekte: Titel-Feld (title/titel/name/label/...) zuerst, dann die
//         übrigen Felder in Dateireihenfolge, jeweils mit ihrem Schlüssel.
//   CSV/Tabelle: erste Zeile = Kopfzeile, jede weitere Zeile eine Karte.
//   Text: Blöcke durch Leerzeilen getrennt (Zeilen des Blocks = Kartenzeilen);
//         ein einziger Block mit mehr als 3 Zeilen = eine Karte je Zeile;
//         Markdown-Tabellen wie CSV (je Tabelle eigener Kopf; überwiegt die Tabelle,
//         entfällt der umgebende Text); Inline-Markdown (**fett**, Links) wird entfernt.
//   Document: Text aus MarkItDown (PDF/DOCX). Wie Text, zusätzlich: kürzere
//         Tabellenzeilen stammen aus verbundenen Zellen und übernehmen die fehlenden
//         vorderen Spalten aus der Zeile darüber.
enum class GenericFormat { Auto, Json, Csv, Text, Document };

inline constexpr std::size_t kGenericMaxCards = 100;

struct GenericImport {
	std::vector<ImportEntry> lines; // je Eintrag alle Werte (mit Spalten-/Schlüsselnamen)
	std::string format;             // "JSON", "CSV", "Text", "Tabelle"
	bool truncated = false;         // mehr als kGenericMaxCards Einträge
	bool table = false;             // Text/Dokument: Einträge stammen aus Markdown-Tabellen
};

struct FetchedData {
	std::string body;
	std::string content_type; // leer bei file://
	std::string name;         // URL bzw. lokaler Pfad (Format-Erkennung per Endung)
	std::string service;      // erkannter Dienst des Freigabelinks, sonst leer
};

// Freigabelinks bekannter Dienste -> direkter Download-/Export-Link:
//   Google Tabellen  .../spreadsheets/d/<id>/edit#gid=N -> .../export?format=csv&gid=N
//                    veröffentlicht .../d/e/<id>/pubhtml -> .../pub?output=csv
//   Google Docs      .../document/d/<id>/edit -> .../export?format=txt
//   Google Drive     /file/d/<id>/view, /open?id= -> /uc?export=download&id=<id>
//   Dropbox          dl=1;  OneDrive/SharePoint download=1;  GitHub blob -> raw;
//   Nextcloud        .../s/<token> -> .../s/<token>/download
// Google-Formular-Links selbst liefern keine Antworten (form_page). Sonst unverändert.
struct ShareLink {
	std::string url;
	std::string service;
	bool form_page = false;
};
ShareLink resolve_share_link(std::string_view url);
// Zugangsschlüssel -> HTTP-Kopfzeile: "Header: wert" bleibt, sonst "Authorization: Bearer <schlüssel>".
std::string auth_header_line(std::string_view secret);
// Schlüssel aus einer Textdatei: erste Zeile ohne # ("NAME=wert" -> wert, "Header: wert" ganz).
std::string read_secret_file(const std::filesystem::path &path, std::string *out_error = nullptr);
// Antwort ist eine HTML-Seite (Login-/Vorschauseite statt Daten).
bool looks_like_html(std::string_view body);
// Abgerufene Daten: Formular-Tabelle (Block-Layout/Zeitstempel vorn) -> form + is_form,
// sonst generisch (CSV/XLSX/ZIP/JSON/Text) -> gi.
ImportError parse_fetched(const FetchedData &data, TextboxImportResult &form, GenericImport &gi, bool &is_form,
			  std::string *out_error = nullptr);

// Werte (getrimmt, leere am Ende entfernt) mit optionalen Namen als Import-Eintrag.
ImportEntry values_to_entry(const std::vector<std::string> &values, const std::vector<std::string> &keys = {});
// Inline-Markdown entfernen: gepaarte **, __, *, _, `-Begrenzer, Backslash-Escapes,
// Links ([Text](url) -> Text) und Bilder (entfallen). Einzelne "*" bleiben stehen.
std::string strip_inline_markdown(std::string_view text);
// Format aus Content-Type, Endung des Namens/URL-Pfads oder Inhalt.
GenericFormat detect_generic_format(std::string_view body, std::string_view content_type, std::string_view name);
ImportError parse_generic(std::string_view body, GenericFormat format, GenericImport &out,
			  std::string *out_error = nullptr);
ImportError parse_generic_table(const std::vector<std::vector<std::string>> &rows, GenericImport &out,
				std::string *out_error = nullptr);
// Datei (CSV/TSV/XLSX/ZIP/JSON/TXT/MD) generisch lesen, ≤20 MB.
ImportError parse_generic_file(const std::filesystem::path &path, GenericImport &out, std::string *out_error = nullptr);
// "file:///C:/a%20b.json" -> "C:/a b.json"; "file://server/x" -> "//server/x"; sonst "".
std::string file_url_to_path(std::string_view url);
// http(s) per WinHTTP (≤20 MB, 2xx) oder file:// lokal. Freigabelinks werden über
// resolve_share_link umgesetzt; secret (optional) geht nur über https als Kopfzeile mit.
std::optional<FetchedData> fetch_url(const std::string &url, std::string *out_error = nullptr,
				     const std::string &secret = {});

// Rohtabellen der Formate (fuer den generischen Weg).
ImportError read_xlsx_rows(std::string_view data, std::vector<std::vector<std::string>> &out_rows,
			   std::string *out_error = nullptr);
ImportError read_zip_first_csv(std::string_view data, std::string &out_csv, std::string *out_error = nullptr);

} // namespace textbox_import
