/*
 * test-textbox-ai.cpp — Unit-Tests für Textbox-AI- und Offline-Parser-Funktionen (v3).
 *
 * Zweck:
 *   - Testet das Bereinigen und Parsen von Modell-JSON-Ausgaben (parse_json_clean).
 *   - Testet den deterministischen Regex-basierten Offline-Parser (parse_textbox_locally).
 *   - Testet das Einlesen und Anwenden einer optionalen Referenztabelle (referenz.md).
 *   - Testet das Lesen von API-Keys aus .env-Dateien.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "../textbox-ai.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <vector>

namespace {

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

// Hilfsfunktion: Legt ein temporäres Testverzeichnis an (vorher gelöscht).
// Wird für .env-Dateien, extract_document_text-Output und andere Fixtures verwendet.
std::filesystem::path make_temp_dir()
{
	std::filesystem::path dir = std::filesystem::temp_directory_path() / "textbox_m5_ai_tests";
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);
	return dir;
}

} // namespace

int main()
{
	using namespace textbox_ai;
	const std::filesystem::path temp_dir = make_temp_dir();

	// 1. parse_textbox_locally(sampleText) (JS-Fixtur 1:1)
	{
		const std::string sampleText = R"(
Textbox Studio KW 42
Woche vom 20.10.2026
Montag
Beginn 101, 1-3 Kickoff
Review 205, 1-2 Workshop
Punkt 310
Abschluss Protokoll
)";
		const std::vector<AiPoint> items = parse_textbox_locally(sampleText);
		const bool ok = items.size() >= 4 && items[0] == AiPoint{"Beginn", "101, 1-3", "Kickoff"};
		check(ok, "1. parse_textbox_locally(sampleText): >=4 Einträge und items[0] exakt",
		      "size=" + std::to_string(items.size()));
	}

	// 2. parse_reference_table(referenzSample) (JS-Fixtur mit "Nr"-Header)
	std::map<std::string, std::pair<std::string, std::string>> refTable;
	{
		const std::string referenzSample = R"(# Referenztabelle

| Nr    | Titel | alt | Kategorie | Unterkategorie | Hinweis |
| ----- | ----- | --- | --------- | -------------- | ------- |
| 31,1  | Eintrag Alpha (Nr 1) | 710,1 | Übersicht | Start |  |
| 101   | Kickoff und Start |       | Planung | Beginn |  |
)";
		refTable = parse_reference_table(referenzSample);
		const bool ok = refTable.size() == 2 && refTable.find("Nr") == refTable.end() &&
				refTable.count("31,1") == 1 && refTable.count("101") == 1 &&
				refTable["31,1"].first == "Eintrag Alpha (Nr 1)" &&
				refTable["31,1"].second == "Übersicht" && refTable["101"].first == "Kickoff und Start";
		check(ok, "2. parse_reference_table(referenzSample): exakt 2 Keys (31,1 / 101), kein Key 'Nr'");
	}

	// 3. parse_reference_table(referenzNoHeader) (JS-Fixtur ohne Header)
	{
		const std::string referenzNoHeader = R"(Kleine Testliste
| 5 | Eintrag Alpha |  | Kategorie A |  |  |
| --- | --- | --- | --- | --- | --- |
| 6 | Eintrag Beta |  | Kategorie A |  |  |
)";
		const auto refTable2 = parse_reference_table(referenzNoHeader);
		const bool ok = refTable2.size() == 2 && refTable2.count("5") == 1 && refTable2.count("6") == 1 &&
				refTable2.at("5").first == "Eintrag Alpha" && refTable2.at("6").first == "Eintrag Beta";
		check(ok, "3. parse_reference_table(referenzNoHeader): 2 Keys (5 / 6), Separator übersprungen");
	}

	// 4. enrich_titles_from_reference
	{
		std::vector<AiPoint> items = {
			{"Beginn", "101, 1-3", ""},
			{"Review", "999", ""},
			{"Punkt", "101", "Bereits gesetzt"},
		};
		enrich_titles_from_reference(items, refTable);
		const bool ok = items[0][2] == "Kickoff und Start" && items[1][2].empty() &&
				items[2][2] == "Bereits gesetzt";
		check(ok,
		      "4. enrich_titles_from_reference: bekannter Eintrag ergänzt, unbekannter leer, vorhandener unverändert",
		      items[0][2]);
	}

	// 5. parse_json_clean
	{
		const nlohmann::json j_a = parse_json_clean(
			"```json\n{\"items\":[{\"zeile1\":\"Review\",\"zeile2\":\"205\",\"zeile3\":\"\"}]}\n```");
		const nlohmann::json j_b = parse_json_clean(
			"Hier der Plan: {\"items\":[{\"zeile1\":\"Punkt\",\"zeile2\":\"310\",\"zeile3\":\"\"}]} Ende");
		bool threw_c = false;
		try {
			(void)parse_json_clean("kein json ohne klammern");
		} catch (const std::exception &) {
			threw_c = true;
		}
		const bool ok = j_a.is_object() && j_a["items"].is_array() && j_a["items"].size() == 1 &&
				j_b.is_object() && j_b["items"].is_array() && j_b["items"].size() == 1 && threw_c;
		check(ok, "5. parse_json_clean: (a) Code-Fence, (b) Präfix/Suffix, (c) kein JSON -> throw");
	}

	// 6. discover_free_models (statische Fixtur, KEIN Netzwerk — simuliert OpenRouter-API-Antwort)
	// Die Fixture enthält Modelle mit Ausschlusskriterien (-vl, content-safety, 2.6b), die gefiltert werden müssen.
	{
		const nlohmann::json fixture = nlohmann::json::parse(R"({
			"data": [
				{"id": "google/gemma-4-31b-it:free", "context_length": 1000},
				{"id": "nvidia/nemotron-3-super-120b:free", "context_length": 2000},
				{"id": "x/y-vl:free", "context_length": 9000},
				{"id": "a/b-content-safety:free", "context_length": 8000},
				{"id": "c/d-2.6b-instruct:free", "context_length": 7000},
				{"id": "mistralai/m:free", "context_length": 3000}
			]
		})");
		const std::vector<std::string> models = discover_free_models(fixture);
		bool has_excluded = false;
		for (const auto &m : models) {
			if (m.find("-vl") != std::string::npos || m.find("content-safety") != std::string::npos ||
			    m.find("2.6b") != std::string::npos) {
				has_excluded = true;
			}
		}
		const bool ok = !has_excluded && models.size() == 3 && models[0] == "google/gemma-4-31b-it:free" &&
				models[1] == "nvidia/nemotron-3-super-120b:free" && models[2] == "mistralai/m:free";
		check(ok, "6. discover_free_models: Ausschlüsse (-vl/content-safety/2.6b) und Prioritätsreihung");
	}

	// 7. read_env_key
	{
		const std::filesystem::path env_ok = temp_dir / "dummy_api.env";
		{
			std::ofstream out(env_ok, std::ios::binary | std::ios::trunc);
			out << "# Kommentar\nOPENROUTER_API_KEY=sk-or-dummy-test-123\n";
		}
		std::string err1;
		const std::string key1 = read_env_key(env_ok.u8string(), err1);

		std::string err2;
		const std::string key2 = read_env_key((temp_dir / "nicht_vorhanden.env").u8string(), err2);

		const std::filesystem::path env_empty = temp_dir / "no_key.env";
		{
			std::ofstream out(env_empty, std::ios::binary | std::ios::trunc);
			out << "OTHER_VAR=abc\n";
		}
		std::string err3;
		const std::string key3 = read_env_key(env_empty.u8string(), err3);

		const bool ok = (key1 == "sk-or-dummy-test-123" && err1.empty()) && (key2.empty() && !err2.empty()) &&
				key3.empty();
		check(ok, "7. read_env_key: Dummy-Key gelesen, fehlende Datei -> err, Datei ohne Key -> leer");
	}

	// 8. parse_textbox_locally("") und nur Kopfzeilen -> leer
	{
		const auto empty1 = parse_textbox_locally("");
		const auto empty2 = parse_textbox_locally("Textbox X\nWoche Y\nMontag\nVerantwortlich Z");
		check(empty1.empty() && empty2.empty(),
		      "8. parse_textbox_locally: leerer String und reine Kopfzeilen liefern leere Liste");
	}

	// 9. parse_textbox_locally: mehrzeilig "Punkt\n310, 1-2" und einzeilig "Beginn 101, 1-3 Kickoff"
	{
		const std::vector<AiPoint> multi = parse_textbox_locally("Punkt\n310, 1-2");
		const bool ok_multi = multi.size() == 1 && multi[0][0] == "Punkt" && multi[0][1] == "310, 1-2" &&
				      multi[0][2].empty();
		check(ok_multi,
		      "9a. parse_textbox_locally(\"Punkt\\n310, 1-2\"): 1 Punkt zeile1=Punkt, zeile2=310, 1-2",
		      "size=" + std::to_string(multi.size()));

		const std::vector<AiPoint> single = parse_textbox_locally("Beginn 101, 1-3 Kickoff");
		const bool ok_single = single.size() == 1 && single[0][0] == "Beginn" && single[0][1] == "101, 1-3" &&
				       single[0][2] == "Kickoff";
		check(ok_single, "9b. parse_textbox_locally(\"Beginn 101, 1-3 Kickoff\"): zeile3=\"Kickoff\"",
		      "size=" + std::to_string(single.size()));
	}

	// 10. detect_python_exe: muss leer oder ein existierender Pfad sein
	{
		const std::string py = detect_python_exe();
		bool ok = true;
		if (py.empty()) {
			// auf Systemen ohne Python: OK
			ok = true;
		} else {
			std::error_code ec;
			ok = std::filesystem::exists(std::filesystem::u8path(py), ec);
		}
		check(ok, "10. detect_python_exe: leer oder existierender Pfad",
		      py.empty() ? "Kein Python gefunden (OK)" : "Gefunden: " + py);
	}

	// 12. Sidecar extract_document_text
	{
#ifdef TEXTBOX_REPO_ROOT
		const std::filesystem::path py_exe =
			std::filesystem::u8path(TEXTBOX_REPO_ROOT) / ".venv" / "Scripts" / "python.exe";
#else
		const std::filesystem::path py_exe =
			"C:/Users/Johann/Desktop/GitHub/OBS_Textbox/.venv/Scripts/python.exe";
#endif
		// M5-2: ohne Repo-Venv (markitdown installiert) ist 12a maschinenabhängig
		// -> sauber übersprungen statt rot. 12b (fehlende Exe -> Fehler) läuft immer.
		const bool venv_present = std::filesystem::exists(py_exe) &&
					  std::filesystem::exists(py_exe.parent_path());
		if (!venv_present)
			std::cout << "[SKIP] 12a. extract_document_text (Repo-Venv nicht vorhanden)\n";
		const std::filesystem::path doc_txt = temp_dir / "test_doc.txt";
		{
			std::ofstream out(doc_txt, std::ios::binary | std::ios::trunc);
			out << "Wochenplan Test 101, 1-3\n";
		}

		if (venv_present) {
			std::string err_ok;
			const std::string extracted =
				extract_document_text(doc_txt.u8string(), py_exe.u8string(), err_ok);
			check(err_ok.empty() && extracted.find("101") != std::string::npos,
			      "12a. extract_document_text mit Repo-Venv: extrahiert '101' aus test_doc.txt", err_ok);
		}

		std::string err_missing;
		const std::string ext_missing = extract_document_text(
			doc_txt.u8string(), (temp_dir / "no_such_python.exe").u8string(), err_missing);
		// Ungueltiger Gear-Pfad -> Auto-Detect: entweder Extraktion erfolgreich
		// (Python + markitdown gefunden) oder deutscher Fehler
		// ("nicht gefunden" ohne Python, "markitdown fehlt" ohne Modul).
		check((ext_missing.find("101") != std::string::npos) ||
			      (ext_missing.empty() &&
			       (err_missing.find("MarkItDown-Python nicht gefunden") != std::string::npos ||
				err_missing.find("markitdown fehlt") != std::string::npos)),
		      "12b. extract_document_text mit nicht existenter Python-Exe: Auto-Detect oder deutscher Fehler",
		      err_missing);

		// 12c. extract_document_text mit leerem python_exe -> Auto-Detect und neuer Fehlertext
		// Diese Variante testet den Pfad, dass detect_python_exe aufgerufen wird.
		// Wenn gar kein Python am System ist, erwarten wir den neuen auto-detect Fehlertext.
		std::string err_empty;
		const std::string ext_empty = extract_document_text(doc_txt.u8string(), "", err_empty);
		if (err_empty.find("MarkItDown-Python nicht gefunden. Python installieren") != std::string::npos) {
			check(ext_empty.empty(),
			      "12c. extract_document_text mit leerem python_exe: Auto-Detect-Fehlermeldung", "");
		} else {
			// Wenn Python gefunden wurde und das Dokument existiert, kann es auch
			// einen anderen Fehler geben (z.B. markitdown nicht installiert) — das ist OK
			std::cout << "[INFO] 12c. extract_document_text mit leerem python_exe: "
				  << (err_empty.empty() ? "erfolgreich" : err_empty) << "\n";
		}
	}

	// 13. System-Prompt: Prompt-Datei (oder neutrale Aufgabe) + immer das Ausgabeformat.
	{
		const std::string neutral = build_system_prompt("  \n ");
		const std::string custom = build_system_prompt("Nur Lieder extrahieren.");
		const bool ok = neutral.rfind(kNeutralTask, 0) == 0 &&
				neutral.find(kOutputContract) != std::string::npos &&
				custom.rfind("Nur Lieder extrahieren.", 0) == 0 &&
				custom.find(kOutputContract) != std::string::npos &&
				custom.find(kNeutralTask) == std::string::npos;
		check(ok, "13. build_system_prompt: Datei-Inhalt bzw. neutral, Ausgabeformat immer angehängt", custom);
	}

	// 14. read_prompt_file: BOM entfernt, leer/fehlend -> Fehler, leerer Pfad -> kein Fehler.
	{
		const auto pf = temp_dir / "prompt.md";
		{
			std::ofstream out(pf, std::ios::binary);
			out << "\xEF\xBB\xBF"
			       "Anweisung äöü";
		}
		const auto empty_pf = temp_dir / "leer.txt";
		{
			std::ofstream out(empty_pf, std::ios::binary);
			out << "  \n";
		}
		std::string e1, e2, e3, e4;
		const std::string t1 = read_prompt_file(pf.u8string(), e1);
		const std::string t2 = read_prompt_file((temp_dir / "fehlt.md").u8string(), e2);
		read_prompt_file(empty_pf.u8string(), e3);
		const std::string t4 = read_prompt_file("", e4);
		const bool ok = t1 == "Anweisung äöü" && e1.empty() && t2.empty() &&
				e2.find("nicht gefunden") != std::string::npos &&
				e3.find("leer") != std::string::npos && t4.empty() && e4.empty();
		check(ok, "14. read_prompt_file: BOM, fehlende/leere Datei, leerer Pfad", t1 + " | " + e2 + " | " + e3);
	}

	// 15. Anbieter-Tabelle: IDs eindeutig, Standard OpenRouter mit DeepSeek, lokale ohne Key.
	{
		std::set<std::string> ids;
		bool urls_ok = true;
		for (const auto &p : providers()) {
			ids.insert(p.id);
			const std::string u = p.default_base_url;
			urls_ok = urls_ok && !u.empty() && u.back() != '/' && u.rfind("http", 0) == 0;
		}
		const ProviderInfo *ol = find_provider("ollama");
		const ProviderInfo *stp = find_provider("strata");
		const ProviderInfo *an = find_provider("anthropic");
		const ProviderInfo *ge = find_provider("gemini");
		const ProviderInfo *oc = find_provider("openai_compat");
		const ProviderInfo def = provider_or_default("");
		const bool ok =
			ids.size() == providers().size() && ids.size() == 6 && urls_ok &&
			std::string(providers().front().id) == "openrouter" && std::string(def.id) == "openrouter" &&
			std::string(provider_or_default("unbekannt").id) == "openrouter" &&
			find_provider("unbekannt") == nullptr &&
			std::string(def.default_model) == "deepseek/deepseek-v4.1-flash-1017" &&
			std::string(def.default_base_url) == "https://openrouter.ai/api/v1" && ol &&
			!ol->key_required && !ol->key_supported && ol->local &&
			std::string(ol->default_base_url) == "http://127.0.0.1:11434/v1" && stp && !stp->key_required &&
			stp->key_supported && std::string(stp->default_base_url) == "http://127.0.0.1:8080/v1" && an &&
			an->format == ApiFormat::AnthropicMessages && an->key_required && ge &&
			ge->format == ApiFormat::OpenAiChat && std::string(ge->env_var_alt) == "GOOGLE_API_KEY" && oc &&
			oc->show_base_url && !oc->key_required &&
			effective_base_url(*ol, "http://host:1/v1///") == "http://host:1/v1" &&
			effective_base_url(*ol, "  ") == "http://127.0.0.1:11434/v1" &&
			effective_model(def, "") == "deepseek/deepseek-v4.1-flash-1017" &&
			effective_model(*ol, "").empty() && is_local_url("http://127.0.0.1:8080/v1") &&
			is_local_url("http://LOCALHOST:11434") && is_local_url("http://[::1]:8080/v1") &&
			!is_local_url("https://openrouter.ai/api/v1");
		bool presets_ok = false;
		for (const char *pr : def.presets) {
			if (pr && std::string(pr) == kModelAutoFree)
				presets_ok = true;
		}
		check(ok && presets_ok,
		      "15. Anbieter-Tabelle: Standards, lokale Anbieter ohne Key, Auto-Free als Option");
	}

	// 16. Anfrage-Bau OpenAI-Format (OpenRouter mit Reasoning aus, Ollama ohne Auth).
	{
		const ProviderInfo orp = provider_or_default("openrouter");
		const AiConnection c{"openrouter", "", "sk-test", ""};
		const HttpRequestSpec r = build_chat_request(orp, c, "SYS", "USER", 8000, true);
		const nlohmann::json b = nlohmann::json::parse(r.body);
		auto header = [](const HttpRequestSpec &spec, const std::string &name) -> std::string {
			for (const auto &h : spec.headers) {
				if (h.first == name)
					return h.second;
			}
			return "<fehlt>";
		};
		const ProviderInfo ol = provider_or_default("ollama");
		const HttpRequestSpec r2 = build_chat_request(ol, {"ollama", "", "", "llama3.2"}, "S", "U", 100, true);
		const nlohmann::json b2 = nlohmann::json::parse(r2.body);
		const HttpRequestSpec r3 = build_chat_request(provider_or_default("openai_compat"),
							      {"openai_compat", "https://api.openai.com/v1", "k", "m"},
							      "S", "U", 100, false);
		const nlohmann::json b3 = nlohmann::json::parse(r3.body);
		const HttpRequestSpec m = build_models_request(ol, {"ollama", "", "", ""});
		const bool ok =
			r.method == "POST" && r.url == "https://openrouter.ai/api/v1/chat/completions" &&
			header(r, "Authorization") == "Bearer sk-test" && header(r, "X-Title") == "OBS-Textbox" &&
			b["model"] == "deepseek/deepseek-v4.1-flash-1017" && b["messages"][0]["role"] == "system" &&
			b["messages"][0]["content"] == "SYS" && b["messages"][1]["content"] == "USER" &&
			b["max_tokens"] == 8000 && b["temperature"] == 0 && b["reasoning"]["enabled"] == false &&
			r.timeout_ms == 180000 && r2.url == "http://127.0.0.1:11434/v1/chat/completions" &&
			header(r2, "Authorization") == "<fehlt>" && !b2.contains("reasoning") &&
			b2["model"] == "llama3.2" && r2.timeout_ms == 600000 && !b3.contains("temperature") &&
			b3["max_completion_tokens"] == 100 && !b3.contains("max_tokens") && m.method == "GET" &&
			m.url == "http://127.0.0.1:11434/v1/models" && m.headers.empty();
		check(ok, "16. build_chat_request/build_models_request: OpenAI-Format, Header, Timeouts", r.body);
	}

	// 17. Anfrage-Bau Anthropic-Messages: x-api-key, anthropic-version, system-Feld, kein temperature.
	{
		const ProviderInfo an = provider_or_default("anthropic");
		const HttpRequestSpec r =
			build_chat_request(an, {"anthropic", "", "ak", ""}, "SYS", "USER", 16000, true);
		const nlohmann::json b = nlohmann::json::parse(r.body);
		bool key_hdr = false, ver_hdr = false, auth_hdr = false;
		for (const auto &h : r.headers) {
			key_hdr = key_hdr || (h.first == "x-api-key" && h.second == "ak");
			ver_hdr = ver_hdr || (h.first == "anthropic-version" && h.second == "2026-10-21");
			auth_hdr = auth_hdr || h.first == "Authorization";
		}
		const HttpRequestSpec m = build_models_request(an, {"anthropic", "", "ak", ""});
		const bool ok = r.url == "https://api.anthropic.com/v1/messages" && key_hdr && ver_hdr && !auth_hdr &&
				b["system"] == "SYS" && b["messages"].size() == 1 &&
				b["messages"][0]["role"] == "user" && b["model"] == "claude-haiku-5-5" &&
				b["max_tokens"] == 16000 && !b.contains("temperature") &&
				m.url == "https://api.anthropic.com/v1/models?limit=100";
		check(ok, "17. build_chat_request: Anthropic-Messages-Format", r.body);
	}

	// 18. Antwort-Parsing beider Formate (aufgezeichnete Formen, gekürzt).
	{
		const ProviderInfo orp = provider_or_default("openrouter");
		const ProviderInfo an = provider_or_default("anthropic");
		const std::string openai_body =
			R"({"id":"gen-1","model":"deepseek/deepseek-v4.1-flash","choices":[{"index":0,"finish_reason":"stop",)"
			R"("message":{"role":"assistant","content":"{\"items\":[{\"zeile1\":\"Eingang\",\"zeile2\":\"\",\"zeile3\":\"\"}]}"}}],)"
			R"("usage":{"prompt_tokens":10,"completion_tokens":5}})";
		const ChatReply r1 = parse_chat_response(orp, openai_body);
		const std::string parts_body =
			R"({"choices":[{"message":{"content":[{"type":"text","text":"Hallo "},{"type":"text","text":"Welt"}]}}]})";
		const ChatReply r2 = parse_chat_response(orp, parts_body);
		const std::string anthropic_body =
			R"({"id":"msg_1","type":"message","role":"assistant","model":"claude-haiku-5-5",)"
			R"("content":[{"type":"thinking","thinking":""},{"type":"text","text":"OK"}],"stop_reason":"end_turn"})";
		const ChatReply r3 = parse_chat_response(an, anthropic_body);
		std::string e_len, e_empty, e_json;
		try {
			parse_chat_response(orp,
					    R"({"choices":[{"finish_reason":"length","message":{"content":""}}]})");
		} catch (const std::exception &ex) {
			e_len = ex.what();
		}
		try {
			parse_chat_response(an, R"({"content":[],"stop_reason":"end_turn"})");
		} catch (const std::exception &ex) {
			e_empty = ex.what();
		}
		try {
			parse_chat_response(orp, "<html>Bad Gateway</html>");
		} catch (const std::exception &ex) {
			e_json = ex.what();
		}
		const bool ok = r1.model == "deepseek/deepseek-v4.1-flash" && r1.finish_reason == "stop" &&
				parse_json_clean(r1.content)["items"][0]["zeile1"] == "Eingang" &&
				r2.content == "Hallo Welt" && r3.content == "OK" && r3.model == "claude-haiku-5-5" &&
				r3.finish_reason == "end_turn" && e_len.find("abgeschnitten") != std::string::npos &&
				e_empty.find("Leere Antwort") != std::string::npos &&
				e_json.find("kein JSON") != std::string::npos;
		check(ok, "18. parse_chat_response: OpenAI, Inhalts-Teile, Anthropic (Thinking übersprungen), Fehler",
		      e_len + " | " + e_empty + " | " + e_json);
	}

	// 19. Modell-Listen: OpenRouter mit Preisen, Ollama /api/tags, Gemini-Präfix, Anthropic.
	{
		const auto orl = parse_models_response(
			R"({"data":[{"id":"deepseek/deepseek-v4.1-flash","name":"DeepSeek: DeepSeek V4.1 Flash",)"
			R"("context_length":1048576,"pricing":{"prompt":"0.0000000498","completion":"0.0000001992"}},)"
			R"({"id":"x/frei:free","name":"Frei","pricing":{"prompt":"0","completion":"0"}},{"id":"ohne/preis"}]})");
		const auto oll = parse_models_response(
			R"({"models":[{"name":"llama3.2:latest","model":"llama3.2:latest","size":2019393189}]})");
		const auto gem = parse_models_response(
			R"({"object":"list","data":[{"id":"models/gemini-3.5-flash-lite","object":"model","owned_by":"google"}]})");
		const auto ant = parse_models_response(
			R"({"data":[{"type":"model","id":"claude-haiku-5-5","display_name":"Claude Haiku 5.5"}],"has_more":false})");
		std::string bad;
		try {
			parse_models_response(R"({"foo":1})");
		} catch (const std::exception &ex) {
			bad = ex.what();
		}
		const bool ok = orl.size() == 3 && orl[0].id == "deepseek/deepseek-v4.1-flash" &&
				orl[0].context == 1048576 && std::abs(orl[0].price_in - 0.0498) < 1e-9 &&
				format_model_price(orl[0]) == "$0.05 / $0.199 pro 1M Tokens" &&
				format_model_price(orl[1]) == "kostenlos" && format_model_price(orl[2]).empty() &&
				oll.size() == 1 && oll[0].id == "llama3.2:latest" && gem.size() == 1 &&
				gem[0].id == "gemini-3.5-flash-lite" && ant.size() == 1 &&
				ant[0].id == "claude-haiku-5-5" && ant[0].name == "Claude Haiku 5.5" && !bad.empty();
		check(ok, "19. parse_models_response/format_model_price: vier Listen-Formen",
		      orl.empty() ? std::string("leer") : format_model_price(orl[0]));
	}

	// 20. Fehler-Zuordnung: deutsch, konkret, ohne Key.
	{
		const ProviderInfo orp = provider_or_default("openrouter");
		const ProviderInfo ol = provider_or_default("ollama");
		const ProviderInfo stp = provider_or_default("strata");
		const ProviderInfo an = provider_or_default("anthropic");
		const std::string u = "https://openrouter.ai/api/v1/chat/completions";
		const std::string e401 = describe_http_error(
			orp, 401, R"({"error":{"message":"No auth credentials found","code":401}})", "m", u);
		const std::string e400 = describe_http_error(
			orp, 400, R"({"error":{"message":"foo/bar is not a valid model ID","code":400}})", "foo/bar",
			u);
		const std::string e404m =
			describe_http_error(ol, 404, R"({"error":"model \"llama9\" not found, try pulling it first"})",
					    "llama9", "http://localhost:11434/v1/chat/completions");
		const std::string e404a = describe_http_error(
			an, 404, R"({"type":"error","error":{"type":"not_found_error","message":"model: claude-x"}})",
			"claude-x", "https://api.anthropic.com/v1/messages");
		const std::string e404u = describe_http_error(stp, 404, "Not Found", "strata",
							      "http://127.0.0.1:8080/v2/chat/completions");
		const std::string e429 =
			describe_http_error(orp, 429, R"({"error":{"message":"Rate limit exceeded"}})", "m", u);
		const std::string e402 = describe_http_error(orp, 402, "{}", "m", u);
		const std::string e503 = describe_http_error(orp, 503, "", "m", u);
		const std::string n_local =
			describe_network_error(ol, "http://localhost:11434/v1/chat/completions", 12029);
		const std::string n_strata = describe_network_error(stp, "http://127.0.0.1:8080/v1/models", 12029);
		const std::string n_remote = describe_network_error(orp, u, 12029);
		const std::string n_dns = describe_network_error(orp, u, 12007);
		const std::string n_to = describe_network_error(orp, u, 12002);
		const std::string nokey = missing_key_message(provider_or_default("gemini"));
		const bool ok =
			e401.find("API-Key ungültig") != std::string::npos &&
			e401.find("HTTP 401") != std::string::npos &&
			e400.find("Modell „foo/bar“ nicht gefunden") != std::string::npos &&
			e404m.find("Modell „llama9“ nicht gefunden") != std::string::npos &&
			e404a.find("Modell „claude-x“ nicht gefunden") != std::string::npos &&
			e404u.find("Endpunkt nicht gefunden") != std::string::npos &&
			e404u.find("/v2/") != std::string::npos && e429.find("Rate-Limit") != std::string::npos &&
			e429.find("HTTP 429") != std::string::npos && e402.find("Guthaben") != std::string::npos &&
			e503.find("Server-Fehler") != std::string::npos &&
			n_local.find("lokale Server läuft nicht") != std::string::npos &&
			n_local.find("localhost:11434") != std::string::npos &&
			n_local.find("ollama serve") != std::string::npos &&
			n_strata.find("Strata") != std::string::npos &&
			n_strata.find("127.0.0.1:8080") != std::string::npos &&
			n_remote.find("Internetverbindung") != std::string::npos &&
			n_dns.find("nicht gefunden") != std::string::npos &&
			n_to.find("Zeitüberschreitung") != std::string::npos &&
			nokey.find("GEMINI_API_KEY") != std::string::npos &&
			nokey.find("GOOGLE_API_KEY") != std::string::npos && is_retryable_status(429) &&
			is_retryable_status(503) && !is_retryable_status(401) && !is_retryable_status(404);
		check(ok, "20. describe_http_error/describe_network_error: 401/400/404/429/402/5xx, Server läuft nicht",
		      e400 + " | " + e404m + " | " + n_local);
	}

	// 21. Key-Auflösung: Datei vor Umgebungsvariable, generischer Anbieter nur für api.openai.com,
	//     lokale Anbieter ohne Key; Key-Datei mit mehreren Keys, nur dem Key oder "export".
	{
		const auto multi = temp_dir / "multi.env";
		{
			std::ofstream out(multi, std::ios::binary);
			out << "OPENROUTER_API_KEY=or-1\nANTHROPIC_API_KEY=\"an-2\"\nexport GOOGLE_API_KEY=go-3\n";
		}
		const auto bare = temp_dir / "bare.txt";
		{
			std::ofstream out(bare, std::ios::binary);
			out << "\xEF\xBB\xBF  nur-der-key  \n";
		}
		const auto fake_env = [](const char *n) -> std::string {
			const std::string s = n;
			if (s == "OPENROUTER_API_KEY")
				return "env-or";
			if (s == "GOOGLE_API_KEY")
				return "env-google";
			if (s == "OPENAI_API_KEY")
				return "env-openai";
			return "";
		};
		const ProviderInfo orp = provider_or_default("openrouter");
		const ProviderInfo an = provider_or_default("anthropic");
		const ProviderInfo ge = provider_or_default("gemini");
		const ProviderInfo oc = provider_or_default("openai_compat");
		const ProviderInfo ol = provider_or_default("ollama");
		const ProviderInfo stp = provider_or_default("strata");
		const KeyResolution k1 = resolve_api_key(orp, multi.u8string(), "", fake_env);
		const KeyResolution k2 = resolve_api_key(an, multi.u8string(), "", fake_env);
		const KeyResolution k3 = resolve_api_key(ge, multi.u8string(), "", fake_env);
		const KeyResolution k4 = resolve_api_key(orp, "", "", fake_env);
		const KeyResolution k5 = resolve_api_key(ge, "", "", fake_env);
		const KeyResolution k6 = resolve_api_key(oc, "", "http://localhost:1234/v1", fake_env);
		const KeyResolution k7 = resolve_api_key(oc, "", "https://api.openai.com/v1", fake_env);
		const KeyResolution k8 = resolve_api_key(ol, multi.u8string(), "", fake_env);
		const KeyResolution k9 = resolve_api_key(stp, bare.u8string(), "", fake_env);
		const KeyResolution k10 = resolve_api_key(an, "", "", fake_env);
		const KeyResolution k11 = resolve_api_key(an, (temp_dir / "fehlt.env").u8string(), "", fake_env);
		const bool ok = k1.key == "or-1" && k1.source == "Datei" && k2.key == "an-2" && k3.key == "go-3" &&
				k4.key == "env-or" && k4.source == "Umgebungsvariable OPENROUTER_API_KEY" &&
				k5.key == "env-google" && k6.key.empty() && k7.key == "env-openai" && k8.key.empty() &&
				k8.source.empty() && k9.key == "nur-der-key" && k10.key.empty() && k10.err.empty() &&
				k11.key.empty() && k11.err.find("nicht gefunden") != std::string::npos;
		check(ok,
		      "21. resolve_api_key/read_key_file: Datei, Umgebungsvariable, nur api.openai.com, lokal ohne Key",
		      k3.key + "|" + k5.key + "|" + k9.key + "|" + k11.err);
	}

	// 22. Das im Einstellungs-Hinweis beschriebene Format der Nachschlagetabelle wird gelesen
	//     und ergänzt nur eine leere Zeile 3 anhand der Nummer in Zeile 2.
	{
		const auto ref = parse_reference_table("| Nr | Titel |\n|---|---|\n| 123 | Gro\xC3\x9F"
						       "er Gott |\n");
		std::vector<AiPoint> items = {{"Lied", "123", ""}, {"Lied", "123", "Eigener Titel"}, {"Lied", "9", ""}};
		enrich_titles_from_reference(items, ref);
		check(ref.size() == 1 &&
			      items[0][2] == "Gro\xC3\x9F"
					     "er Gott" &&
			      items[1][2] == "Eigener Titel" && items[2][2].empty(),
		      "22. Nachschlagetabelle im Hinweis-Format: Titel nur bei leerer Zeile 3 ergänzt");
	}

	{
		// Felder kommen aus den Karten; Antwort mit eigenen Feldnamen in Antwort-Reihenfolge.
		const std::string sp = build_system_prompt("", {"titel", "sprecher"});
		const std::string def = build_system_prompt("");
		const auto items =
			parse_ai_items("```json\n{\"items\":[{\"zeit\":\"10:00\",\"titel\":\"Begrüßung\",\"nr\":3,"
				       "\"tags\":[\"a\",\"b\"]},[\"x\",\"y\"],{\"zeile1\":\"Lied\"}]}\n```");
		const bool ok = sp.find("\"titel\", \"sprecher\"") != std::string::npos &&
				sp.find(kOutputContract) != std::string::npos &&
				def.find("\"zeile-1\", \"zeile-2\", \"zeile-3\"") != std::string::npos &&
				items.size() == 3 &&
				items[0].values == std::vector<std::string>{"10:00", "Begrüßung", "3", "a, b"} &&
				items[0].keys == std::vector<std::string>{"zeit", "titel", "nr", "tags"} &&
				items[1].values == std::vector<std::string>{"x", "y"} && items[1].keys.empty() &&
				items[2].keys == std::vector<std::string>{"zeile1"};
		check(ok, "23. AI: Feldnamen der Karten im Prompt, Antwort-Felder mit Namen in Reihenfolge", sp);
	}
	{
		// 24. Lookup table: English heading "No" is a header row, not an entry.
		const auto en_tab = parse_reference_table("| No | Title |\n|----|-------|\n| 5 | Opening |\n");
		const auto de_tab = parse_reference_table("| Nr | Titel |\n|---|---|\n| 7 | Start |\n");
		const bool ok = en_tab.size() == 1 && en_tab.count("5") && en_tab.at("5").first == "Opening" &&
				de_tab.size() == 1 && de_tab.count("7");
		check(ok, "24. Nachschlagetabelle: Kopfzeile No/Nr wird erkannt", std::to_string(en_tab.size()));
	}

	std::error_code ec;
	std::filesystem::remove_all(temp_dir, ec);

	if (g_failures > 0) {
		std::cerr << g_failures << " test(s) failed.\n";
		return 1;
	}
	std::cout << "All AI module checks passed.\n";
	return 0;
}
