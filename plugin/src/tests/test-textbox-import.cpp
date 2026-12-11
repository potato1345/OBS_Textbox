/*
 * test-textbox-import.cpp — Unit-Tests für Textbox-Import-Funktionen (v3).
 *
 * Zweck:
 *   - Testet das Parsen von JSON-Antworten (Tabellen-/Formular-URL).
 *   - Testet CSV-Parser mit verschiedenen Trennzeichen, Anführungszeichen und Zeilenumbrüchen.
 *   - Testet das Entpacken und Einlesen von XLSX- und ZIP-Dateien aus den Test-Samples.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "../textbox-import.hpp"
#include "../textbox-i18n.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <zlib.h>

namespace textbox_import {
std::optional<std::string> inflate_data(std::string_view compressed, std::size_t uncompressed_hint = 0,
					int window_bits = MAX_WBITS);
} // namespace textbox_import

namespace {

#ifdef TEXTBOX_REPO_ROOT
const char *kSamplesDir = TEXTBOX_REPO_ROOT "/plugin/src/tests/samples/";
#else
const char *kSamplesDir = "plugin/src/tests/samples/";
#endif

int g_failures = 0;

// Test-Auswerter: zählt Fehler in g_failures, gibt [PASS]/[FAIL] mit optionalem Detail auf stdout/stderr aus.
void check(bool cond, const char *name, const std::string &detail = "")
{
	if (cond) {
		std::cout << "[PASS] " << name << "\n";
	} else {
		std::cerr << "[FAIL] " << name;
		if (!detail.empty())
			std::cerr << " — " << detail;
		std::cerr << "\n";
		++g_failures;
	}
}

// M4-T1: ZIP-Archiv-Builder (Store oder Deflate) — nur für Tests dieser Suite;
// zuvor öffentlich in textbox-import.hpp deklariert und aus der Produktions-DLL
// exportiert. write_le16/write_le32 sind hier lokal kopiert (Original-Helpers
// waren namespace-lokal in textbox-import.cpp).
// Die komprimierten/deflate-Archive dienen als Fixture für parse_zip_file/parse_zip_bytes.
void write_le16(std::string &out, std::uint16_t val)
{
	out.push_back(static_cast<char>(val & 0xFF));
	out.push_back(static_cast<char>((val >> 8) & 0xFF));
}

void write_le32(std::string &out, std::uint32_t val)
{
	out.push_back(static_cast<char>(val & 0xFF));
	out.push_back(static_cast<char>((val >> 8) & 0xFF));
	out.push_back(static_cast<char>((val >> 16) & 0xFF));
	out.push_back(static_cast<char>((val >> 24) & 0xFF));
}

std::string build_zip_archive(const std::vector<std::pair<std::string, std::string>> &entries, bool use_deflate)
{
	struct BuiltEntry {
		std::string name;
		std::uint16_t method = 0;
		std::uint32_t crc = 0;
		std::uint32_t comp_size = 0;
		std::uint32_t uncomp_size = 0;
		std::uint32_t local_offset = 0;
	};

	std::string archive;
	std::vector<BuiltEntry> dir;
	dir.reserve(entries.size());

	for (const auto &kv : entries) {
		const std::string &name = kv.first;
		const std::string &raw = kv.second;

		BuiltEntry be;
		be.name = name;
		be.uncomp_size = static_cast<std::uint32_t>(raw.size());
		be.crc = static_cast<std::uint32_t>(
			crc32(0L, reinterpret_cast<const Bytef *>(raw.data()), static_cast<uInt>(raw.size())));
		be.local_offset = static_cast<std::uint32_t>(archive.size());

		std::string payload;
		if (use_deflate) {
			z_stream zs{};
			if (deflateInit2(&zs, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) ==
			    Z_OK) {
				zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(raw.data()));
				zs.avail_in = static_cast<uInt>(raw.size());
				char buf[16384];
				int ret = Z_OK;
				while (ret == Z_OK) {
					zs.next_out = reinterpret_cast<Bytef *>(buf);
					zs.avail_out = static_cast<uInt>(sizeof(buf));
					ret = deflate(&zs, Z_FINISH);
					if (ret != Z_OK && ret != Z_STREAM_END)
						break;
					payload.append(buf, sizeof(buf) - zs.avail_out);
				}
				deflateEnd(&zs);
				be.method = 8;
			} else {
				payload = raw;
				be.method = 0;
			}
		} else {
			payload = raw;
			be.method = 0;
		}
		be.comp_size = static_cast<std::uint32_t>(payload.size());

		// Local file header (PK\x03\x04)
		archive.append("PK\x03\x04", 4);
		write_le16(archive, 20); // version needed
		write_le16(archive, 0);  // flags
		write_le16(archive, be.method);
		write_le16(archive, 0); // mod time
		write_le16(archive, 0); // mod date
		write_le32(archive, be.crc);
		write_le32(archive, be.comp_size);
		write_le32(archive, be.uncomp_size);
		write_le16(archive, static_cast<std::uint16_t>(be.name.size()));
		write_le16(archive, 0); // extra len
		archive.append(be.name);
		archive.append(payload);

		dir.push_back(std::move(be));
	}

	const std::uint32_t cd_offset = static_cast<std::uint32_t>(archive.size());
	for (const auto &be : dir) {
		// Central directory header (PK\x01\x02)
		archive.append("PK\x01\x02", 4);
		write_le16(archive, 20); // version made by
		write_le16(archive, 20); // version needed
		write_le16(archive, 0);  // flags
		write_le16(archive, be.method);
		write_le16(archive, 0); // mod time
		write_le16(archive, 0); // mod date
		write_le32(archive, be.crc);
		write_le32(archive, be.comp_size);
		write_le32(archive, be.uncomp_size);
		write_le16(archive, static_cast<std::uint16_t>(be.name.size()));
		write_le16(archive, 0); // extra len
		write_le16(archive, 0); // comment len
		write_le16(archive, 0); // disk number
		write_le16(archive, 0); // internal attrs
		write_le32(archive, 0); // external attrs
		write_le32(archive, be.local_offset);
		archive.append(be.name);
	}
	const std::uint32_t cd_size = static_cast<std::uint32_t>(archive.size()) - cd_offset;

	// EOCD (PK\x05\x06)
	archive.append("PK\x05\x06", 4);
	write_le16(archive, 0); // disk number
	write_le16(archive, 0); // start disk
	write_le16(archive, static_cast<std::uint16_t>(dir.size()));
	write_le16(archive, static_cast<std::uint16_t>(dir.size()));
	write_le32(archive, cd_size);
	write_le32(archive, cd_offset);
	write_le16(archive, 0); // comment len

	return archive;
}

} // namespace

// Wie ein Eintrag auf einer Karte mit den drei Standard-Zeilen erscheint: zwei Werte
// einzeln, alle weiteren (nicht leeren) mit " · " in der dritten Zeile.
ImportEntry as3(const ImportEntry &e)
{
	std::string third;
	for (std::size_t i = 2; i < e.values.size(); ++i) {
		if (e.values[i].empty())
			continue;
		third += (third.empty() ? "" : " · ") + e.values[i];
	}
	return ImportEntry{e[0], e[1], third};
}

int main()
{
	using namespace textbox_import;

	// 1. normalize_header("  Block 1  –  Nr ") == "Block 1 - Nr"
	{
		const std::string got = normalize_header("  Block 1   \xE2\x80\x93   Nr ");
		check(got == "Block 1 - Nr", "1. normalize_header mit Spaces und Gedankenstrich", got);
	}

	// 2. normalize_header("Woche\u2013Tag") == "Woche-Tag"
	{
		const std::string got = normalize_header("Woche\xE2\x80\x93Tag");
		check(got == "Woche-Tag", "2. normalize_header Woche\\u2013Tag == Woche-Tag", got);
	}

	// 3. header_key
	{
		const auto k_zs = header_key("Zeitstempel");
		const auto k_ts = header_key("Timestamp");
		const auto k_wo = header_key("Woche");
		const auto k_tg = header_key("Tag");
		const auto k_va = header_key("Verantwortlich");
		const auto k_b1_nr = header_key("Block 1 - Nr");
		const auto k_b1_z = header_key("Block 1 \xE2\x80\x93 Zeilen");
		const auto k_b1_t = header_key("Block 1 - Titel");
		const auto k_b12_t = header_key("Block 12 \xE2\x80\x93 Titel");
		const auto k_unk = header_key("Unbekannte Spalte");
		// Neue Google-Forms-Item-Titel mit Digit-Prefix und erweiterten Feld-Aliasen
		const auto k_forms_1_nr = header_key("1. Eröffnung \xE2\x80\x93 GL-Nummer");
		const auto k_forms_7_zl = header_key("7. Gabenbereitung \xE2\x80\x93 Verse");
		const auto k_forms_12_t = header_key("12. Schlusslied \xE2\x80\x93 Liedtitel");

		const bool ok = (k_zs && *k_zs == "zeitstempel") && (k_ts && *k_ts == "zeitstempel") &&
				(k_wo && *k_wo == "woche") && (k_tg && *k_tg == "tag") &&
				(k_va && *k_va == "verantwortlich") && (k_b1_nr && *k_b1_nr == "1.nr") &&
				(k_b1_z && *k_b1_z == "1.zeilen") && (k_b1_t && *k_b1_t == "1.titel") &&
				(k_b12_t && *k_b12_t == "12.titel") && (k_forms_1_nr && *k_forms_1_nr == "1.nr") &&
				(k_forms_7_zl && *k_forms_7_zl == "7.zeilen") &&
				(k_forms_12_t && *k_forms_12_t == "12.titel") && (!k_unk.has_value());
		check(ok, "3. header_key Simple-Keys, Blöcke 1..12, Google-Forms-Item-Titel und Unbekannte Spalte");
	}

	// 4. antwort_comma.csv
	{
		const std::filesystem::path p = std::filesystem::u8path(std::string(kSamplesDir) + "antwort_comma.csv");
		TextboxImportResult res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_csv_file(p, res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) && (res.tag == "Montag") &&
				(res.verantwortlich == "A. Muster") && (res.punkte.size() == 12) &&
				(res.punkte[0].nr == "101") && (res.punkte[0].zeilen == "1-3") &&
				(res.punkte[0].titel == "Kickoff") && (res.punkte[1].titel == "Review, Sprint 1");
		check(ok, "4. antwort_comma.csv inkl. Komma im quoteden Titel", err_msg);
	}

	// 5. antwort_semicolon.csv
	{
		const std::filesystem::path p =
			std::filesystem::u8path(std::string(kSamplesDir) + "antwort_semicolon.csv");
		TextboxImportResult res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_csv_file(p, res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) && (res.tag == "Montag") &&
				(res.punkte.size() == 12) && (res.punkte[0].nr == "101");
		check(ok, "5. antwort_semicolon.csv Block1.nr == 101", err_msg);
	}

	// 6. antwort_bom.csv
	{
		const std::filesystem::path p = std::filesystem::u8path(std::string(kSamplesDir) + "antwort_bom.csv");
		TextboxImportResult res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_csv_file(p, res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) && (res.punkte.size() == 12) &&
				(res.punkte[0].nr == "101");
		check(ok, "6. antwort_bom.csv Block1.nr == 101", err_msg);
	}

	// 7. antwort_timestamp_en.csv
	{
		const std::filesystem::path p =
			std::filesystem::u8path(std::string(kSamplesDir) + "antwort_timestamp_en.csv");
		TextboxImportResult res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_csv_file(p, res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) &&
				(res.zeitstempel == "20.10.2026 09:15:32");
		check(ok, "7. antwort_timestamp_en.csv zeitstempel == 20.10.2026 09:15:32", err_msg);
	}

	// 8. Extra: Inline-CSV mit ""-Escapes ("He""llo" -> He"llo) und leeren Zeilen zwischen Daten
	{
		const std::string csv_text = "Woche,Block 1 – Nr,Block 1 – Titel\r\n"
					     "\r\n"
					     "KW 1,100,Erster Eintrag\r\n"
					     "   ,   ,   \r\n"
					     "KW 2,200,\"He\"\"llo\"\r\n"
					     "\n";
		TextboxImportResult res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_csv_string(csv_text, res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 2) && (res.woche == "KW 2") &&
				(res.punkte.size() == 12) && (res.punkte[0].nr == "200") &&
				(res.punkte[0].titel == "He\"llo");
		check(ok, "8. Inline-CSV mit \"\"-Escapes und leeren Zeilen zwischen Daten", err_msg);
	}

	// 9. Extra: Header ohne Block-Spalten -> Fehler Format
	{
		const std::string csv_text = "Zeitstempel,Woche,Tag,Verantwortlich,Unbekannt\n"
					     "20.10.2026,KW 42,Montag,M. Muster,Wert\n";
		TextboxImportResult res;
		std::string err_msg;
		const ImportError err = parse_csv_string(csv_text, res, nullptr, &err_msg);
		const bool ok = (err == ImportError::Format) && !err_msg.empty();
		check(ok, "9. Header ohne Block-Spalten liefert ImportError::Format", err_msg);
	}

	// 10. Extra: nur Kopfzeile -> Fehler NoResponses
	{
		const std::string csv_text = "Zeitstempel,Woche,Tag,Verantwortlich,Block 1 – Nr\n";
		TextboxImportResult res;
		std::string err_msg;
		const ImportError err = parse_csv_string(csv_text, res, nullptr, &err_msg);
		const bool ok = (err == ImportError::NoResponses) && !err_msg.empty();
		check(ok, "10. Nur Kopfzeile liefert ImportError::NoResponses", err_msg);
	}

	// 11. API-Fixture (offline)
	{
		const nlohmann::json title_map = {
			{"q_woche", "Woche"},
			{"q_tag", "Tag"},
			{"q_verantwortlich", "Verantwortlich"},
			{"q_b1_nr", "Block 1 \xE2\x80\x93 Nr"},
			{"q_b1_zeilen", "Block 1 \xE2\x80\x93 Zeilen"},
			{"q_b1_titel", "Block 1 \xE2\x80\x93 Titel"},
			{"q_unbekannt", "Sonstige Bemerkungen"},
		};
		const nlohmann::json response = {
			{"createTime", "2026-10-20T08:00:00Z"},
			{"lastSubmittedTime", "2026-10-20T09:15:32Z"},
			{"answers",
			 {
				 {"q_woche", {{"textAnswers", {{"answers", {{{"value", "KW 42"}}}}}}}},
				 {"q_tag", {{"textAnswers", {{"answers", {{{"value", "Montag"}}}}}}}},
				 {"q_verantwortlich", {{"textAnswers", {{"answers", {{{"value", "A. Muster"}}}}}}}},
				 {"q_b1_nr", {{"textAnswers", {{"answers", {{{"value", "101"}}}}}}}},
				 {"q_b1_zeilen", {{"textAnswers", {{"answers", {{{"value", "1-3"}}}}}}}},
				 {"q_b1_titel", {{"textAnswers", {{"answers", {{{"value", "Kickoff"}}}}}}}},
				 {"q_unbekannt", {{"textAnswers", {{"answers", {{{"value", "Ignorieren"}}}}}}}},
			 }},
		};

		const Record rec = api_response_to_record(response, title_map);
		const bool ok = (rec.at("zeitstempel") == "2026-10-20T09:15:32Z") && (rec.at("woche") == "KW 42") &&
				(rec.at("tag") == "Montag") && (rec.at("verantwortlich") == "A. Muster") &&
				(rec.at("1.nr") == "101") && (rec.at("1.zeilen") == "1-3") &&
				(rec.at("1.titel") == "Kickoff") && (rec.find("q_unbekannt") == rec.end()) &&
				(rec.size() == 7);
		check(ok, "11. API-Fixture (offline): Mapping + q_unbekannt ignoriert");
	}

	// 12. API-Multi: zwei textAnswers.answers[]-Werte -> joined "a, b"
	{
		const nlohmann::json title_map = {
			{"q_b1_zeilen", "Block 1 \xE2\x80\x93 Zeilen"},
		};
		const nlohmann::json response = {
			{"lastSubmittedTime", "2026-10-20T09:15:32Z"},
			{"answers",
			 {
				 {"q_b1_zeilen", {{"textAnswers", {{"answers", {{{"value", "a"}}, {{"value", "b"}}}}}}}},
			 }},
		};

		const Record rec = api_response_to_record(response, title_map);
		const bool ok = (rec.find("1.zeilen") != rec.end()) && (rec.at("1.zeilen") == "a, b");
		check(ok, "12. API-Multi: zwei textAnswers.answers[]-Werte -> joined \"a, b\"");
	}

	// Temporäres Verzeichnis für ZIP/XLSX-Tests: wird pro Suite gelöscht und neu angelegt.
	const std::filesystem::path temp_dir = std::filesystem::temp_directory_path() / "textbox_m4_import_tests";
	{
		std::error_code ec;
		std::filesystem::remove_all(temp_dir, ec);
		std::filesystem::create_directories(temp_dir, ec);
	}

	// Referenz-Ergebnis aus antwort_comma.csv laden — dient als Sollwert für XLSX-/ZIP-Vergleiche.
	// Die Roh-Bytes werden zusätzlich für ZIP-Archive (Deflate/Store) verwendet.
	TextboxImportResult ref_csv_res;
	std::string ref_csv_bytes;
	{
		const std::filesystem::path csv_path =
			std::filesystem::u8path(std::string(kSamplesDir) + "antwort_comma.csv");
		std::ifstream in(csv_path, std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		ref_csv_bytes = ss.str();
		parse_csv_file(csv_path, ref_csv_res);
	}

	// 13. (M4 #1) XLSX: parse_xlsx_file auf antwort.xlsx == antwort_comma.csv
	{
		const std::filesystem::path xlsx_path =
			std::filesystem::u8path(std::string(kSamplesDir) + "antwort.xlsx");
		TextboxImportResult xlsx_res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_xlsx_file(xlsx_path, xlsx_res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) && (xlsx_res == ref_csv_res) &&
				(xlsx_res.punkte.size() == 12) && (xlsx_res.punkte[0].nr == "101") &&
				(xlsx_res.punkte[0].zeilen == "1-3") && (xlsx_res.punkte[0].titel == "Kickoff") &&
				(xlsx_res.punkte[4].nr == "520") && (xlsx_res.punkte[4].titel == "Pause");
		check(ok, "13. XLSX: antwort.xlsx == antwort_comma.csv (inkl. Block 1 & Block 5 Pause)", err_msg);
	}

	// 14. (M4 #2) ZIP-Deflate: antwort.zip (Deflate) -> parse_zip_file == antwort_comma.csv
	{
		const std::string zip_deflate_bytes =
			build_zip_archive({{"._ignored.csv", "muss ignoriert werden"},
					   {"__ignored.csv", "muss ebenfalls ignoriert werden"},
					   {"antwort.csv", ref_csv_bytes}},
					  true);
		const std::filesystem::path zip_path = temp_dir / "antwort.zip";
		{
			std::ofstream out(zip_path, std::ios::binary | std::ios::trunc);
			out.write(zip_deflate_bytes.data(), static_cast<std::streamsize>(zip_deflate_bytes.size()));
		}
		TextboxImportResult zip_res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_zip_file(zip_path, zip_res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) && (zip_res == ref_csv_res);
		check(ok, "14. ZIP-Deflate: antwort.zip == antwort_comma.csv", err_msg);
	}

	// 15. (M4 #3) ZIP-Store: antwort_store.zip (Store/unkomprimiert) -> parse_zip_file == antwort_comma.csv
	{
		const std::string zip_store_bytes = build_zip_archive({{"antwort.csv", ref_csv_bytes}}, false);
		const std::filesystem::path zip_path = temp_dir / "antwort_store.zip";
		{
			std::ofstream out(zip_path, std::ios::binary | std::ios::trunc);
			out.write(zip_store_bytes.data(), static_cast<std::streamsize>(zip_store_bytes.size()));
		}
		TextboxImportResult zip_res;
		std::size_t count = 0;
		std::string err_msg;
		const ImportError err = parse_zip_file(zip_path, zip_res, &count, &err_msg);
		const bool ok = (err == ImportError::None) && (count == 1) && (zip_res == ref_csv_res);
		check(ok, "15. ZIP-Store: unkomprimiertes ZIP == antwort_comma.csv", err_msg);
	}

	// 16. (M4 #4) ZIP ohne CSV: ZIP mit nur foo.txt -> ImportError::Format
	{
		const std::string zip_no_csv = build_zip_archive({{"foo.txt", "Kein CSV hier"}}, true);
		TextboxImportResult res;
		std::string err_msg;
		const ImportError err = parse_zip_bytes(zip_no_csv, res, nullptr, &err_msg);
		const bool ok = (err == ImportError::Format) && !err_msg.empty();
		check(ok, "16. ZIP ohne CSV liefert ImportError::Format", err_msg);
	}

	// 17. (M4 #5) XLSX leer (nur Header): -> ImportError::NoResponses
	{
		const std::string sheet_only_header = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
						      "<worksheet><sheetData>"
						      "<row r=\"1\">"
						      "<c r=\"A1\" t=\"inlineStr\"><is><t>Woche</t></is></c>"
						      "<c r=\"B1\" t=\"inlineStr\"><is><t>Block 1 – Nr</t></is></c>"
						      "</row>"
						      "</sheetData></worksheet>";
		const std::string xlsx_header_only =
			build_zip_archive({{"xl/worksheets/sheet1.xml", sheet_only_header}}, true);
		TextboxImportResult res;
		std::string err_msg;
		const ImportError err = parse_xlsx_bytes(xlsx_header_only, res, nullptr, &err_msg);
		const bool ok = (err == ImportError::NoResponses) && !err_msg.empty();
		check(ok, "17. XLSX leer (nur Header) liefert ImportError::NoResponses", err_msg);
	}

	// 18. (M4 #6) Falsche Endung: parse_answers-Dispatch auf .txt -> ImportError::Format
	{
		TextboxImportResult res;
		std::string err_msg;
		const ImportError err1 = parse_answers("beliebiger inhalt", "notizen.txt", res, nullptr, &err_msg);
		std::string err_msg2;
		const ImportError err2 = parse_answers_file(temp_dir / "notizen.txt", res, nullptr, &err_msg2);
		const bool ok = (err1 == ImportError::Format) && !err_msg.empty() && (err2 == ImportError::Format) &&
				!err_msg2.empty();
		check(ok, "18. Falsche Endung (.txt) bei parse_answers liefert ImportError::Format", err_msg);
	}

	// 19. (M4 #7) Shared-Strings-Entity: hand-konstruiertes XLSX mit sharedStrings.xml (&amp;, &#x41;, &lt;, &gt;, &quot;, &apos;)
	{
		const std::string sst_xml =
			"<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
			"<sst count=\"4\" uniqueCount=\"4\">"
			"<si><t>Woche</t></si>"
			"<si><t>Block 1 &#8211; Nr</t></si>"
			"<si><t>Block 1 &#8211; Titel</t></si>"
			"<si><t xml:space=\"preserve\">Text &amp; &#x41;nfang &lt;Markierung&gt; &quot;1&quot; &apos;A&apos;</t></si>"
			"<si><t>KW 42 &amp; &#x42;</t></si>"
			"</sst>";
		const std::string sheet_xml = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>"
					      "<worksheet><sheetData>"
					      "<row r=\"1\">"
					      "<c r=\"A1\" t=\"s\"><v>0</v></c>"
					      "<c r=\"B1\" t=\"s\"><v>1</v></c>"
					      "<c r=\"C1\" t=\"s\"><v>2</v></c>"
					      "</row>"
					      "<row r=\"2\">"
					      "<c r=\"A2\" t=\"s\"><v>4</v></c>"
					      "<c r=\"B2\"><v>101</v></c>"
					      "<c r=\"C2\" t=\"s\"><v>3</v></c>"
					      "</row>"
					      "</sheetData></worksheet>";
		const std::string xlsx_bytes = build_zip_archive(
			{{"xl/sharedStrings.xml", sst_xml}, {"xl/worksheets/sheet1.xml", sheet_xml}}, true);
		TextboxImportResult res;
		std::string err_msg;
		const ImportError err = parse_xlsx_bytes(xlsx_bytes, res, nullptr, &err_msg);
		const bool ok = (err == ImportError::None) && (res.woche == "KW 42 & B") && (res.punkte.size() == 12) &&
				(res.punkte[0].nr == "101") &&
				(res.punkte[0].titel == "Text & Anfang <Markierung> \"1\" 'A'");
		check(ok,
		      "19. Shared-Strings-Entity (&amp;, &#x41;, &lt;, &gt;, &quot;, &apos;) in XLSX korrekt dekodiert",
		      err_msg);
	}

	// 20. Zip-Bomb-Cap (#2): ~100 MB Null-Bytes mit compress2 komprimieren -> inflate_data liefert std::nullopt
	{
		constexpr std::size_t kBombSize = 100ULL * 1024 * 1024;
		std::string raw_zeros(kBombSize, '\0');
		uLongf comp_len = compressBound(static_cast<uLong>(kBombSize));
		std::string compressed(static_cast<std::size_t>(comp_len), '\0');
		const int zrc = compress2(reinterpret_cast<Bytef *>(compressed.data()), &comp_len,
					  reinterpret_cast<const Bytef *>(raw_zeros.data()),
					  static_cast<uLong>(kBombSize), Z_BEST_COMPRESSION);
		compressed.resize(static_cast<std::size_t>(comp_len));
		std::optional<std::string> inflated = inflate_data(compressed, kBombSize, MAX_WBITS);
		const bool ok = (zrc == Z_OK) && !inflated.has_value();
		check(ok, "20. Zip-Bomb-Cap: ~100 MB Null-Bytes via compress2 -> inflate_data == std::nullopt");
	}

	// 21. Mehrere Einreichungen (#1): CSV und ZIP mit 2 Services liefern services.size()==2, newest first, service == neuester
	{
		const std::string multi_csv = "Zeitstempel,Woche,Tag,Verantwortlich,Block 1 – Nr,Block 1 – Titel\n"
					      "19.10.2026 18:00:00,KW 42,Montag,A. Muster,100,Erster Block\n"
					      "20.10.2026 09:15:32,KW 42,Dienstag,E. Beispiel,101,Zweiter Block\n";

		ImportResult csv_res;
		std::size_t csv_count = 0;
		std::string csv_err;
		const ImportError err1 = parse_csv_string(multi_csv, csv_res, &csv_count, &csv_err);

		const std::string zip_bytes = build_zip_archive({{"antworten.csv", multi_csv}}, true);
		ImportResult zip_res;
		std::size_t zip_count = 0;
		std::string zip_err;
		const ImportError err2 = parse_zip_bytes(zip_bytes, zip_res, &zip_count, &zip_err);

		const bool ok =
			(err1 == ImportError::None) && (csv_count == 2) && (csv_res.services.size() == 2) &&
			(csv_res.services[0].zeitstempel == "20.10.2026 09:15:32") &&
			(csv_res.services[0].tag == "Dienstag") && (csv_res.services[0].punkte[0].nr == "101") &&
			(csv_res.services[1].zeitstempel == "19.10.2026 18:00:00") &&
			(csv_res.services[1].tag == "Montag") && (csv_res.services[1].punkte[0].nr == "100") &&
			(csv_res.service == csv_res.services[0]) && (csv_res.tag == "Dienstag") &&
			(err2 == ImportError::None) && (zip_count == 2) && (zip_res.services.size() == 2) &&
			(zip_res.services[0] == csv_res.services[0]) && (zip_res.services[1] == csv_res.services[1]) &&
			(zip_res.service == zip_res.services[0]);
		check(ok,
		      "21. Mehrere Einreichungen: CSV und ZIP mit 2 Services liefern services.size()==2, newest first, service == neuester",
		      csv_err + " " + zip_err);
	}

	// 22. CSV mit generischen Spalten + Block-Schema befüllt fields in Quellreihenfolge (ohne Block-Spalten / leere Werte)
	{
		const std::string csv_gen =
			"Zeitstempel,Woche,Tag,Verantwortlich,Raum,Technik,LeerSpalte,Block 1 – Nr,Block 1 – Titel\n"
			"20.10.2026 09:15:32,KW 42,Montag,A. Muster,Halle A,Licht,,101,Kickoff\n";
		ImportResult gen_res;
		std::size_t gen_count = 0;
		std::string gen_err;
		const ImportError err = parse_csv_string(csv_gen, gen_res, &gen_count, &gen_err);
		const std::vector<std::pair<std::string, std::string>> expected_fields = {
			{"Zeitstempel", "20.10.2026 09:15:32"}, {"Woche", "KW 42"},  {"Tag", "Montag"},
			{"Verantwortlich", "A. Muster"},        {"Raum", "Halle A"}, {"Technik", "Licht"},
		};
		const bool ok = (err == ImportError::None) && (gen_count == 1) &&
				(gen_res.service.fields == expected_fields) && (gen_res.services.size() == 1) &&
				(gen_res.services[0].fields == expected_fields);
		check(ok, "22. IMP-X4 CSV fields: Quellreihenfolge inkl. generischer Spalten, ohne Block-/Leerspalten",
		      gen_err);
	}

	// 23. API-Response fields: Zeitstempel + Fragetitel inkl. generischer Frage, ohne Block-Fragen
	{
		const nlohmann::json title_map = {
			{"q_woche", "Woche"},
			{"q_tag", "Tag"},
			{"q_verantwortlich", "Verantwortlich"},
			{"q_b1_nr", "Block 1 \xE2\x80\x93 Nr"},
			{"q_unbekannt", "Sonstige Bemerkungen"},
		};
		const nlohmann::json response = {
			{"lastSubmittedTime", "2026-10-20T09:15:32Z"},
			{"answers",
			 {
				 {"q_woche", {{"textAnswers", {{"answers", {{{"value", "KW 42"}}}}}}}},
				 {"q_tag", {{"textAnswers", {{"answers", {{{"value", "Montag"}}}}}}}},
				 {"q_verantwortlich", {{"textAnswers", {{"answers", {{{"value", "A. Muster"}}}}}}}},
				 {"q_b1_nr", {{"textAnswers", {{"answers", {{{"value", "101"}}}}}}}},
				 {"q_unbekannt", {{"textAnswers", {{"answers", {{{"value", "Wichtig"}}}}}}}},
			 }},
		};
		const Record rec = api_response_to_record(response, title_map);
		const TextboxService svc = to_service(rec);
		bool has_zs = false, has_bem = false, has_block = false;
		for (const auto &kv : svc.fields) {
			if (kv.first == "Zeitstempel" && kv.second == "2026-10-20T09:15:32Z")
				has_zs = true;
			if (kv.first == "Sonstige Bemerkungen" && kv.second == "Wichtig")
				has_bem = true;
			if (kv.first.find("Block 1") != std::string::npos)
				has_block = true;
		}
		const bool ok = (svc.fields.size() == 5) && has_zs && has_bem && !has_block;
		check(ok, "23. IMP-X4 API fields: Zeitstempel + Fragetitel (inkl. generisch), ohne Block-Fragen");
	}

	// 24. fields in XLSX & ZIP + import_from_api mit leerer form_id liefert Pflichthinweis
	{
		const std::filesystem::path xlsx_path =
			std::filesystem::u8path(std::string(kSamplesDir) + "antwort.xlsx");
		ImportResult xlsx_res;
		const ImportError xerr = parse_xlsx_file(xlsx_path, xlsx_res);
		const std::string zip_bytes = build_zip_archive({{"antwort.csv", ref_csv_bytes}}, true);
		ImportResult zip_res;
		const ImportError zerr = parse_zip_bytes(zip_bytes, zip_res);

		std::string api_err;
		const auto api_opt = import_from_api(&api_err, temp_dir, temp_dir, "");
#ifdef _WIN32
		// WinHTTP-Aufruf (Windows). Der Pflichtfeld-Check greift vor dem Netzwerkzugriff.
		const bool api_ok = !api_opt.has_value() && (api_err == "Bitte zuerst eine FORM-ID eintragen");
#else
		// WinHTTP ist nur unter Windows verfügbar; der Pflichtfeld-Check läuft trotzdem.
		std::cout << "[SKIP] 24. import_from_api (WinHTTP nur unter Windows)\n";
		(void)api_opt;
		const bool api_ok = true;
#endif

		const bool ok = (xerr == ImportError::None) && !xlsx_res.service.fields.empty() &&
				(xlsx_res.service.fields == ref_csv_res.service.fields) &&
				(zerr == ImportError::None) && (zip_res.service.fields == ref_csv_res.service.fields) &&
				api_ok;
		check(ok, "24. IMP-X4/X2 fields in XLSX/ZIP identisch + leere FORM-ID Fehlermeldung", api_err);
	}

	// 25. Generisch: JSON-Liste von Objekten -> Titel zuerst, Rest in Dateireihenfolge
	{
		GenericImport gi;
		std::string err;
		const auto e = parse_generic(R"({"meta": {"x": 1}, "items": [
  {"nr": 101, "title": "Beginn", "info": "Begrüßung", "extra": "A", "tags": ["x", "y"]},
  {"name": "Predigt", "sprecher": "Gast", "dauer": 25.5},
  {"zeile1": "Lied", "zeile2": "", "zeile3": "Titel"},
  {"title": null, "nested": {"a": 1}},
  {"title": "Ende", "nr": "", "info": "Gamma"},
  "Schluss"
]})",
					     GenericFormat::Auto, gi, &err);
		const bool ok = e == ImportError::None && gi.format == "JSON" && gi.lines.size() == 5 &&
				as3(gi.lines[0]) == ImportEntry{"Beginn", "101", "Begrüßung · A · x, y"} &&
				as3(gi.lines[1]) == ImportEntry{"Predigt", "Gast", "25.5"} &&
				as3(gi.lines[2]) == ImportEntry{"Lied", "", "Titel"} &&
				as3(gi.lines[3]) == ImportEntry{"Ende", "", "Gamma"} &&
				as3(gi.lines[4]) == ImportEntry{"Schluss", "", ""};
		check(ok,
		      "25. Generisch JSON: Objekte (Titel zuerst), zeile1..3, Einzelwerte; leere Werte behalten Position, leere Einträge übersprungen",
		      err + " n=" + std::to_string(gi.lines.size()));
	}

	// 26. Generisch: CSV-Zeilen (Kopfzeile übersprungen, Semikolon, Positionen bleiben)
	{
		GenericImport gi;
		std::string err;
		const auto e = parse_generic(
			"\xEF\xBB\xBFPunkt;Nr;Titel;Notiz\nBeginn;;Willkommen;\nLied;144;Lobet;laut\n;;;\n",
			GenericFormat::Auto, gi, &err);
		check(e == ImportError::None && gi.format == "CSV" && gi.lines.size() == 2 &&
			      as3(gi.lines[0]) == ImportEntry{"Beginn", "", "Willkommen"} &&
			      as3(gi.lines[1]) == ImportEntry{"Lied", "144", "Lobet · laut"} &&
			      gi.lines[1].values == std::vector<std::string>{"Lied", "144", "Lobet", "laut"} &&
			      gi.lines[1].keys == std::vector<std::string>{"Punkt", "Nr", "Titel", "Notiz"},
		      "26. Generisch CSV: eine Karte je Datenzeile, Spalte 1/2 positionsgenau, Rest verbunden", err);
	}

	// 27. Generisch: Text — Blöcke an Leerzeilen; einzelner langer Block = Liste; Markdown-Tabelle
	{
		GenericImport blocks, list, md;
		const auto e1 = parse_generic("# Beginn\nWillkommen\n\nPredigt\nThema\nGast\nNotiz\r\n\n\n- Schluss\n",
					      GenericFormat::Text, blocks);
		const auto e2 = parse_generic("Eins\nZwei\nDrei\nVier\n", GenericFormat::Text, list);
		const auto e3 = parse_generic("| A | B | C |\n|---|:-:|---|\n| a1 | b1 | c1 |\n| a2 |  | c2 |\n",
					      GenericFormat::Auto, md);
		const bool ok1 = e1 == ImportError::None && blocks.lines.size() == 3 &&
				 as3(blocks.lines[0]) == ImportEntry{"Beginn", "Willkommen", ""} &&
				 as3(blocks.lines[1]) == ImportEntry{"Predigt", "Thema", "Gast · Notiz"} &&
				 as3(blocks.lines[2]) == ImportEntry{"Schluss", "", ""};
		const bool ok2 = e2 == ImportError::None && list.lines.size() == 4 && list.lines[3][0] == "Vier";
		const bool ok3 = e3 == ImportError::None && md.lines.size() == 2 &&
				 as3(md.lines[1]) == ImportEntry{"a2", "", "c2"};
		check(ok1 && ok2 && ok3, "27. Generisch Text: Blöcke, Liste je Zeile, Markdown-Tabelle");
	}

	// 28. Format-Erkennung: Content-Type > Endung > Inhalt; leere Daten -> Fehler; Kappung
	{
		const bool det =
			detect_generic_format("a,b\n1,2", "application/json; charset=utf-8", "") ==
				GenericFormat::Json &&
			detect_generic_format("{}", "text/csv", "") == GenericFormat::Csv &&
			detect_generic_format("x", "text/plain", "https://h/x.json?raw=1") == GenericFormat::Json &&
			detect_generic_format("[1,2]", "text/plain", "https://h/data") == GenericFormat::Json &&
			detect_generic_format("a;b\n1;2\n", "", "") == GenericFormat::Csv &&
			detect_generic_format("Hallo Welt\nZweite Zeile", "", "") == GenericFormat::Text;
		GenericImport empty;
		std::string err;
		const bool empty_err = parse_generic("[]", GenericFormat::Json, empty, &err) ==
					       ImportError::NoResponses &&
				       !err.empty();
		GenericImport bad;
		const bool bad_err = parse_generic("{kaputt", GenericFormat::Json, bad, &err) == ImportError::Format;
		std::string many = "[";
		for (int i = 0; i < 150; ++i)
			many += (i ? ",\"" : "\"") + std::to_string(i) + "\"";
		many += "]";
		GenericImport capped;
		const bool cap_ok = parse_generic(many, GenericFormat::Json, capped) == ImportError::None &&
				    capped.lines.size() == kGenericMaxCards && capped.truncated;
		check(det && empty_err && bad_err && cap_ok,
		      "28. Format-Erkennung, Fehlerfälle und Kappung auf 100 Karten");
	}

	// 29. file://-Adressen und fetch_url für lokale Dateien; fremde Schemata abgelehnt
	{
		check(file_url_to_path("file:///C:/Daten/a%20b.json") == "C:/Daten/a b.json" &&
			      file_url_to_path("file://server/share/x.csv") == "//server/share/x.csv" &&
			      file_url_to_path("file://localhost/C:/x.txt") == "C:/x.txt" &&
			      file_url_to_path("https://x") == "",
		      "29a. file_url_to_path: Laufwerk, UNC, localhost, Prozent-Dekodierung");
		const std::filesystem::path f = temp_dir / "generic data.json";
		{
			std::ofstream out(f, std::ios::binary | std::ios::trunc);
			out << R"([{"titel": "Beginn"}, {"titel": "Ende"}])";
		}
		std::string url = "file:///" + f.generic_u8string();
		for (std::size_t p = 0; (p = url.find(' ', p)) != std::string::npos;)
			url.replace(p, 1, "%20");
		std::string err;
		const auto got = fetch_url(url, &err);
		GenericImport gi;
		const bool ok = got &&
				parse_generic(got->body, detect_generic_format(got->body, got->content_type, got->name),
					      gi) == ImportError::None &&
				gi.lines.size() == 2 && gi.lines[1][0] == "Ende";
		std::string err2, err3;
		const bool rej = !fetch_url("ftp://x/y", &err2) && !err2.empty() && !fetch_url("  ", &err3) &&
				 !err3.empty();
		check(ok && rej, "29b. fetch_url: file:// liest lokal, ftp/leer abgelehnt", err + " | " + url);
	}

	// 30. Generische Datei: CSV ohne Formular-Spalten und XLSX-Sample als Tabelle
	{
		const std::filesystem::path f = temp_dir / "plan.csv";
		{
			std::ofstream out(f, std::ios::binary | std::ios::trunc);
			out << "Programmpunkt,Info\nBeginn,Glocken\nPredigt,Thema\n";
		}
		TextboxImportResult form_res;
		const auto form_err = parse_answers_file(f, form_res);
		GenericImport gi;
		std::string err;
		const auto e = parse_generic_file(f, gi, &err);
		GenericImport gx;
		const auto ex =
			parse_generic_file(std::filesystem::u8path(std::string(kSamplesDir) + "antwort.xlsx"), gx);
		check(form_err == ImportError::Format && e == ImportError::None && gi.lines.size() == 2 &&
			      as3(gi.lines[1]) == ImportEntry{"Predigt", "Thema", ""} && ex == ImportError::None &&
			      !gx.lines.empty() && gx.format == "Table",
		      "30. Generische Datei: CSV ohne Formularspalten -> Karten; XLSX als Tabelle", err);
	}

	// 31. MarkItDown-Ausgabe eines Word-Ablaufplans (samples/ablaufplan_markitdown.md):
	//     leere Kopfzeile + fette Kopfzeile, **fett**/*kursiv*, Absätze in Zellen, verbundene Zellen.
	{
		std::string md;
		{
			std::ifstream in(std::filesystem::u8path(std::string(kSamplesDir) + "ablaufplan_markitdown.md"),
					 std::ios::binary);
			std::ostringstream ss;
			ss << in.rdbuf();
			md = ss.str();
		}
		std::string md_crlf; // MarkItDown schreibt unter Windows CRLF
		for (char ch : md) {
			if (ch == '\n')
				md_crlf += '\r';
			md_crlf += ch;
		}
		GenericImport doc, doc_crlf, text;
		std::string err;
		const auto e = parse_generic(md, GenericFormat::Document, doc, &err);
		const auto e2 = parse_generic(md_crlf, GenericFormat::Document, doc_crlf);
		const auto e3 = parse_generic(md, GenericFormat::Text, text);
		bool clean = true;
		for (const auto &l : doc.lines) {
			for (const auto &v : l.values) {
				if (v.find("**") != std::string::npos || v.find('|') != std::string::npos ||
				    v.find('*') != std::string::npos || v.find("  ") != std::string::npos)
					clean = false;
			}
		}
		using L = ImportEntry;
		const bool ok =
			e == ImportError::None && e2 == ImportError::None && doc.lines.size() == 15 && doc.table &&
			doc.lines == doc_crlf.lines && clean &&
			as3(doc.lines[0]) ==
				L{"10:00", "Beginn", "Moderation (Lena) · Glockengeläut, Countdown-Video läuft aus"} &&
			as3(doc.lines[2]) ==
				L{"10:05", "Anbetung",
				  "Lobpreisteam (Jonas) · „Lobe den Herren“ – Joachim Neander (1680) · Str. 1–3"} &&
			as3(doc.lines[3]) ==
				L{"10:05", "Anbetung",
				  "Lobpreisteam (Jonas) · „Licht über der Stadt“ – Text & Melodie: Anna Beispiel (2024)"} &&
			as3(doc.lines[4])[2] ==
				"Lobpreisteam (Jonas) · „Großer Gott, wir loben dich“ – Ignaz Franz (1771) · Str. 1, 2 und 4" &&
			as3(doc.lines[7]) ==
				L{"10:30", "Predigt",
				  "Pastor Daniel M. · „Wenn das Licht kommt“ · Bibelstelle: Jesaja 60,1–3"} &&
			as3(doc.lines[10]) == L{"Kollekte während des Liedes – Körbe am Ausgang", "", ""} &&
			as3(doc.lines[14]) == L{"11:25", "Schluss", "Technik · Abspann, Stream endet 11:30"};
		// Ohne Dokument-Kennung gelten kurze Zeilen wie in GFM als rechts aufgefüllt.
		const bool ok_text = e3 == ImportError::None && text.lines.size() == 15 &&
				     text.lines[3][0] ==
					     "„Licht über der Stadt“ – Text & Melodie: Anna Beispiel (2024)";
		check(ok && ok_text,
		      "31. MarkItDown-Ablaufplan: Kopf erkannt, kein Markdown-Rest, Zellen-Absätze, verbundene Zellen",
		      err + " n=" + std::to_string(doc.lines.size()) +
			      (doc.lines.size() > 3 ? " l3=" + doc.lines[3][0] + "|" + doc.lines[3][2]
						    : std::string()));
	}

	// 32. Inline-Markdown: nur gepaarte Begrenzer, Escapes, Links, Bilder
	{
		const bool ok = strip_inline_markdown("**Beginn**") == "Beginn" &&
				strip_inline_markdown("*Kollekte* und __mehr__") == "Kollekte und mehr" &&
				strip_inline_markdown("***beides***") == "beides" &&
				strip_inline_markdown("**a *b* c**") == "a b c" &&
				strip_inline_markdown("5 * 3 * 2") == "5 * 3 * 2" &&
				strip_inline_markdown("Lied 12*") == "Lied 12*" &&
				strip_inline_markdown("datei_name_neu") == "datei_name_neu" &&
				strip_inline_markdown("\\*nicht fett\\*") == "*nicht fett*" &&
				strip_inline_markdown("[Ablauf](https://x.y/a)") == "Ablauf" &&
				strip_inline_markdown("![](data:image/png;base64...)Text") == "Text" &&
				strip_inline_markdown("`code`") == "code" &&
				strip_inline_markdown("[1] (Fußnote)") == "[1] (Fußnote)";
		check(ok, "32. strip_inline_markdown: Betonung, Escapes, Links, Bilder; einzelne * bleiben");
	}

	// 33. Text mit eingebetteter Tabelle: Tabellenzeilen ohne Pipes, Kopf/Trennzeile entfallen
	{
		GenericImport gi;
		const auto e =
			parse_generic("# Titel\n**Hinweis:** bitte lesen\n\nAbsatz\nzwei\n\n| A | B |\n|---|---|\n"
				      "| x \\| y | a<br>b |\n\nSchluss\n",
				      GenericFormat::Text, gi);
		using L = ImportEntry;
		check(e == ImportError::None && gi.lines.size() == 4 && !gi.table &&
			      gi.lines[0] == L{"Titel", "Hinweis: bitte lesen", ""} &&
			      gi.lines[1] == L{"Absatz", "zwei", ""} && gi.lines[2] == L{"x | y", "a · b", ""} &&
			      gi.lines[3] == L{"Schluss", "", ""},
		      "33. Text mit Tabelle: Reihenfolge, keine Pipes, <br> als Trenner, Escape \\|",
		      "n=" + std::to_string(gi.lines.size()));
	}

	// 34. Mehrere Tabellen mit eigenem Kopf; leerer Kopf ohne fette Zeile verliert keine Daten
	{
		GenericImport gi;
		const auto e = parse_generic("| | |\n|---|---|\n| 10:00 | Beginn |\n| 10:05 | Lied |\n\n"
					     "| Name | Rolle |\n|---|---|\n| Anna | Moderation |\n",
					     GenericFormat::Document, gi);
		using L = ImportEntry;
		check(e == ImportError::None && gi.lines.size() == 3 && gi.lines[0] == L{"10:00", "Beginn", ""} &&
			      gi.lines[2] == L{"Anna", "Moderation", ""},
		      "34. Mehrere Tabellen: je eigener Kopf; leerer Kopf ohne Fettzeile behält erste Zeile",
		      "n=" + std::to_string(gi.lines.size()));
	}

	// Formular-Fixtures: {"form": forms.get-Antwort, "responses": [...]}
	auto load_fixture = [](const char *name) {
		std::ifstream in(std::filesystem::u8path(std::string(kSamplesDir) + name), std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		return nlohmann::json::parse(ss.str(), nullptr, false);
	};
	using L = ImportEntry;

	// 35. Altes Block-Layout ("N. Name – Feld") über den neuen Formular-Weg: dasselbe Ergebnis
	//     wie die bisherige Abbildung (to_service(api_response_to_record)) je Antwort.
	{
		const auto fx = load_fixture("form_api_block_layout.json");
		const auto questions = form_questions(fx["form"]);
		// Bisheriger Weg: title_map wie fetch_titles, Antworten neueste zuerst, dann Block-Abbildung.
		nlohmann::json title_map = nlohmann::json::object();
		for (const auto &item : fx["form"]["items"])
			title_map[item["questionItem"]["question"]["questionId"].get<std::string>()] =
				item["title"].get<std::string>();
		std::vector<nlohmann::json> sorted = fx["responses"].get<std::vector<nlohmann::json>>();
		std::sort(sorted.begin(), sorted.end(), [](const nlohmann::json &a, const nlohmann::json &b) {
			return a["lastSubmittedTime"].get<std::string>() > b["lastSubmittedTime"].get<std::string>();
		});
		std::vector<TextboxService> before;
		for (const auto &r : sorted)
			before.push_back(to_service(api_response_to_record(r, title_map)));

		const auto res =
			form_responses_to_result(fx["responses"].get<std::vector<nlohmann::json>>(), questions);
		std::vector<std::string> titles;
		for (const auto &q : questions)
			titles.push_back(q.title);
		const bool same = res.services.size() == 2 && res.services == before && res.service == before.front() &&
				  res.punkte == before.front().punkte;
		const auto &older = res.services.size() == 2 ? res.services[1] : TextboxService{};
		const auto &newer = res.services.size() == 2 ? res.services[0] : TextboxService{};
		bool rest_empty = older.lines.size() == 12;
		for (std::size_t i = 3; rest_empty && i < older.lines.size(); ++i)
			rest_empty = older.lines[i] == L{"", "", ""};
		const bool has_bem = std::find(older.fields.begin(), older.fields.end(),
					       std::pair<std::string, std::string>{"Bemerkungen", "Kerze"}) !=
				     older.fields.end();
		check(questions.size() == 13 && is_block_layout(titles) && same && newer.punkte.size() == 12 &&
			      newer.lines[0] == L{"310", "", "Tochter Zion"} && newer.woche == "06.12.2026" &&
			      older.lines[0] == L{"101", "1-3", "Macht hoch die Tür"} &&
			      older.lines[1] == L{"Jes 60", "", ""} && older.lines[2] == L{"205", "1, 4", ""} &&
			      rest_empty && older.tag == "10:00" && older.verantwortlich == "A. Muster" && has_bem,
		      "35. Altes Block-Formular: gleiches Ergebnis wie bisher, 12 Karten (Nr/Zeilen/Titel), neueste zuerst");
	}

	// 36. Beliebiges Formular: Fragetitel sind die Felder, "Gruppe - Feld" bildet eine Karte,
	//     Kopfdaten (Datum) nur in fields, unbeantwortet = leere Karte an fester Position.
	{
		const auto fx = load_fixture("form_api_generic.json");
		const auto questions = form_questions(fx["form"]);
		std::vector<std::string> titles;
		for (const auto &q : questions)
			titles.push_back(q.title);
		const auto res =
			form_responses_to_result(fx["responses"].get<std::vector<nlohmann::json>>(), questions);
		const auto &newer = res.services.size() == 2 ? res.services[0] : TextboxService{};
		const auto &older = res.services.size() == 2 ? res.services[1] : TextboxService{};
		const std::vector<std::pair<std::string, std::string>> older_fields = {{"Zeitstempel",
											"2026-12-01T09:00:00Z"},
										       {"Datum", "01.12.2026"}};
		check(!is_block_layout(titles) && res.services.size() == 2 &&
			      newer.zeitstempel == "2026-12-08T09:00:00Z" &&
			      newer.lines ==
				      std::vector<L>{{"Jonas", "", ""}, {"45", "", ""}, {"", "", ""}, {"", "", ""}} &&
			      older.lines == std::vector<L>{{"Lena", "", ""},
							    {"123", "Lobe den Herren", ""},
							    {"Pastor M.", "", ""},
							    {"Mikro 2, Beamer", "", ""}} &&
			      older.fields == older_fields && older.woche == "01.12.2026" && older.punkte.empty() &&
			      res.punkte.empty(),
		      "36. Beliebiges Formular: Fragen -> Karten in Formularreihenfolge, Kopfdaten nur als Felder");
	}

	// 37. Export eines beliebigen Formulars (CSV, Zeitstempel vorn) -> Einreichungen; andere
	//     Tabellen bleiben generisch (Format), das alte Block-CSV bleibt beim bisherigen Weg.
	{
		std::ifstream in(std::filesystem::u8path(std::string(kSamplesDir) + "form_export_generic.csv"),
				 std::ios::binary);
		std::ostringstream ss;
		ss << in.rdbuf();
		TextboxImportResult res;
		std::size_t count = 0;
		std::string err;
		const auto e = parse_form_export(ss.str(), "form_export_generic.csv", res, &count, &err);
		const auto &older = res.services.size() == 2 ? res.services[1] : TextboxService{};
		const bool email_field =
			std::find(older.fields.begin(), older.fields.end(),
				  std::pair<std::string, std::string>{"E-Mail-Adresse", "a@example.org"}) !=
			older.fields.end();
		TextboxImportResult other;
		const auto e_other = parse_form_export("Titel;Info\nA;1\n", "x.csv", other);
		TextboxImportResult block;
		const auto e_block =
			parse_csv_file(std::filesystem::u8path(std::string(kSamplesDir) + "antwort_comma.csv"), block);
		bool block_lines = block.service.lines.size() == block.service.punkte.size() &&
				   block.service.lines.size() == 12;
		for (std::size_t i = 0; block_lines && i < 12; ++i) {
			const auto &pt = block.service.punkte[i];
			block_lines = block.service.lines[i] == L{pt.nr, pt.zeilen, pt.titel};
		}
		check(e == ImportError::None && count == 2 && res.service.zeitstempel == "08.12.2026 09:00:00" &&
			      res.service.lines == std::vector<L>{{"Jonas", "", ""}, {"45", "", ""}, {"", "", ""}} &&
			      older.lines == std::vector<L>{{"Lena", "", ""},
							    {"123", "Lobe den Herren", ""},
							    {"Pastor M.", "", ""}} &&
			      email_field && e_other == ImportError::Format && e_block == ImportError::None &&
			      block_lines,
		      "37. Formular-Export: Einreichungen je Zeile, Nicht-Formular -> Format, Block-CSV unverändert",
		      err);
	}

	{
		// 38. Freigabelinks -> direkte Download-/Export-Links
		const auto r = [](const char *u) {
			return resolve_share_link(u);
		};
		const ShareLink sheet = r("https://docs.google.com/spreadsheets/d/AbC_12-x/edit#gid=42");
		const ShareLink sheet0 = r("https://docs.google.com/spreadsheets/d/AbC/edit?usp=sharing");
		const ShareLink pub = r("https://docs.google.com/spreadsheets/d/e/2PACX-1v/pubhtml?gid=7&single=true");
		const ShareLink exp = r("https://docs.google.com/spreadsheets/d/AbC/export?format=xlsx");
		const ShareLink doc = r("https://docs.google.com/document/d/DocId/edit");
		const ShareLink form = r("https://docs.google.com/forms/d/e/1FAIpQL/viewform");
		const ShareLink gle = r("https://forms.gle/xyz");
		const ShareLink drive = r("https://drive.google.com/file/d/FileId/view?usp=sharing");
		const ShareLink drive2 = r("https://drive.google.com/open?id=FileId");
		const ShareLink dbx = r("https://www.dropbox.com/scl/fi/abc/plan.csv?rlkey=k1&dl=0");
		const ShareLink dbx2 = r("https://www.dropbox.com/s/abc/plan.csv");
		const ShareLink gh = r("https://github.com/o/r/blob/main/data/plan.json");
		const ShareLink sp = r("https://contoso.sharepoint.com/:x:/g/personal/a/EAbc?e=xyz");
		const ShareLink nc = r("https://cloud.example.org/index.php/s/Tok3n");
		const ShareLink nc2 = r("https://cloud.example.org/s/Tok3n/");
		const ShareLink plain = r("https://example.org/api/items?x=1");
		const ShareLink deep = r("https://example.org/a/s/b/c");
		const bool ok = sheet.url ==
					"https://docs.google.com/spreadsheets/d/AbC_12-x/export?format=csv&gid=42" &&
				sheet.service == "Google Sheets" &&
				sheet0.url == "https://docs.google.com/spreadsheets/d/AbC/export?format=csv" &&
				pub.url == "https://docs.google.com/spreadsheets/d/e/2PACX-1v/pub?output=csv&gid=7" &&
				exp.url == "https://docs.google.com/spreadsheets/d/AbC/export?format=xlsx" &&
				doc.url == "https://docs.google.com/document/d/DocId/export?format=txt" &&
				form.form_page && gle.form_page && !sheet.form_page &&
				drive.url == "https://drive.google.com/uc?export=download&id=FileId" &&
				drive2.url == drive.url &&
				dbx.url == "https://www.dropbox.com/scl/fi/abc/plan.csv?rlkey=k1&dl=1" &&
				dbx2.url == "https://www.dropbox.com/s/abc/plan.csv?dl=1" &&
				gh.url == "https://raw.githubusercontent.com/o/r/main/data/plan.json" &&
				sp.url == "https://contoso.sharepoint.com/:x:/g/personal/a/EAbc?e=xyz&download=1" &&
				nc.url == "https://cloud.example.org/index.php/s/Tok3n/download" &&
				nc2.url == "https://cloud.example.org/s/Tok3n/download" &&
				plain.url == "https://example.org/api/items?x=1" && plain.service.empty() &&
				deep.url == "https://example.org/a/s/b/c";
		check(ok, "38. resolve_share_link: Google/Drive/Dropbox/GitHub/SharePoint/Nextcloud, sonst unverändert",
		      sheet.url + " | " + pub.url + " | " + dbx.url + " | " + sp.url + " | " + nc2.url);
	}

	{
		// 39. Schlüssel -> Kopfzeile, Schlüsseldatei, HTML-Erkennung
		const std::filesystem::path f1 = temp_dir / "key1.txt";
		const std::filesystem::path f2 = temp_dir / "key2.env";
		const std::filesystem::path f3 = temp_dir / "key3.txt";
		const std::filesystem::path f4 = temp_dir / "key4.txt";
		{
			std::ofstream(f1, std::ios::binary) << "\xEF\xBB\xBF  abc123  \r\n";
			std::ofstream(f2, std::ios::binary) << "# Kommentar\nexport_ignored\nAPI_TOKEN=\"tok=en\"\n";
			std::ofstream(f3, std::ios::binary) << "X-API-Key: geheim\n";
			std::ofstream(f4, std::ios::binary) << "\n# nur Kommentar\n";
		}
		std::string e4;
		const bool ok = auth_header_line("abc") == "Authorization: Bearer abc" &&
				auth_header_line(" X-API-Key:  k ") == "X-API-Key: k" &&
				auth_header_line("Bearer x") == "Authorization: Bearer Bearer x" &&
				auth_header_line("").empty() && read_secret_file(f1) == "abc123" &&
				read_secret_file(f2) == "export_ignored" &&
				read_secret_file(f3) == "X-API-Key: geheim" && read_secret_file(f4, &e4).empty() &&
				!e4.empty() && looks_like_html("\n<!DOCTYPE html><html>") &&
				looks_like_html("<HTML lang=de>") && looks_like_html("<meta x><head>") &&
				!looks_like_html("a,b\n1,2") && !looks_like_html("[{\"a\":1}]") &&
				!looks_like_html("<b>fett</b> Text");
		check(ok, "39. auth_header_line, read_secret_file, looks_like_html", read_secret_file(f2));
	}

	{
		// 40. parse_fetched: Formular-Tabelle -> Einreichungen, sonst generisch
		FetchedData form_csv;
		form_csv.body = "Zeitstempel,Name,Lied\n08.12.2026 09:00:00,Jonas,45\n07.12.2026 10:00:00,Lena,123\n";
		form_csv.content_type = "text/csv";
		form_csv.name = "https://docs.google.com/spreadsheets/d/x/export?format=csv";
		TextboxImportResult res;
		GenericImport gi;
		bool is_form = false;
		std::string err;
		const ImportError e1 = parse_fetched(form_csv, res, gi, is_form, &err);
		const bool form_ok = e1 == ImportError::None && is_form && res.services.size() == 2 &&
				     res.service.zeitstempel == "08.12.2026 09:00:00";

		FetchedData plain_csv;
		plain_csv.body = "Zeit,Programm\n10:00,Beginn\n10:05,Lied\n";
		plain_csv.content_type = "text/csv";
		TextboxImportResult res2;
		GenericImport gi2;
		bool is_form2 = true;
		const ImportError e2 = parse_fetched(plain_csv, res2, gi2, is_form2, &err);
		const bool plain_ok = e2 == ImportError::None && !is_form2 && gi2.lines.size() == 2 &&
				      gi2.lines[0][0] == "10:00";

		FetchedData json;
		json.body = "{\"items\":[{\"title\":\"A\"},{\"title\":\"B\"}]}";
		TextboxImportResult res3;
		GenericImport gi3;
		bool is_form3 = true;
		const ImportError e3 = parse_fetched(json, res3, gi3, is_form3, &err);

		FetchedData empty_form;
		empty_form.body = "Zeitstempel,Name\n";
		empty_form.content_type = "text/csv";
		TextboxImportResult res4;
		GenericImport gi4;
		bool is_form4 = false;
		std::string err4;
		const ImportError e4 = parse_fetched(empty_form, res4, gi4, is_form4, &err4);
		check(form_ok && plain_ok && e3 == ImportError::None && !is_form3 && gi3.lines.size() == 2 &&
			      e4 != ImportError::None && !is_form4,
		      "40. parse_fetched: Formular-CSV -> Einreichungen, Tabelle/JSON generisch", err);
	}

	{
		// 41. Locale files: same keys in en-US and de-DE, no empty text, no inner straight quotes.
		const std::string dir = std::string(TEXTBOX_REPO_ROOT) + "/plugin/data/locale/";
		const auto en = tb_i18n::parse_ini(dir + "en-US.ini");
		const auto de = tb_i18n::parse_ini(dir + "de-DE.ini");
		std::string diff;
		for (const auto &kv : en) {
			if (!de.count(kv.first))
				diff += " de missing " + kv.first;
			if (kv.second.empty() || kv.second.find('"') != std::string::npos)
				diff += " bad en " + kv.first;
		}
		for (const auto &kv : de) {
			if (!en.count(kv.first))
				diff += " en missing " + kv.first;
			if (kv.second.empty() || kv.second.find('"') != std::string::npos)
				diff += " bad de " + kv.first;
		}
		check(en.size() > 100 && diff.empty() && std::string(tb_text("Import.FromLink")) == "Daten von URL",
		      "41. Locale: en-US/de-DE mit gleichen Schlüsseln, Test-Lookup liest de-DE", diff);
	}

	{
		std::error_code ec;
		std::filesystem::remove_all(temp_dir, ec);
	}

	if (g_failures > 0) {
		std::cerr << g_failures << " test(s) failed.\n";
		return 1;
	}
	std::cout << "All checks passed.\n";
	return 0;
}
