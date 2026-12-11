/*
 * textbox-ai.hpp — LLM-gestützte und deterministische Dokument-Extraktion (v3).
 *
 * Zweck:
 *   - Definiert AiPoint und AiResult zur Repräsentation strukturierter Kartendaten.
 *   - Deklariert Methoden für Dokument-Textextraktion (via markitdown Python-Subprozess).
 *   - Deklariert die Anbieter-Tabelle (OpenRouter, Anthropic, Gemini, Ollama, Strata,
 *     OpenAI-kompatibel), Anfrage-Bau/Antwort-Parsing je Format und die Key-Auflösung.
 *   - Deklariert die kostenlose Modell-Erkennung auf OpenRouter (:free).
 *   - Deklariert deterministischen Offline-Fallback-Parser und Referenz-Titel-Anreicherung.
 *
 * Hinweis: Qt- und libobs-frei; wird auch in Standalone-Tests (test-textbox-ai) verwendet.
 */

#pragma once

#include "textbox-profiles.hpp"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>
#include <vector>

namespace textbox_ai {

/** Ein erkannter Eintrag: beliebig viele Werte, optional mit Feldnamen (ImportEntry). */
using AiPoint = ImportEntry;

struct AiResult {
	std::vector<AiPoint> items;
	std::string model_label; // z. B. "google/gemma-…", "Offline-Fallback"
	std::string notice;      // Grund für einen Offline-Fallback (deutsch, ohne Key)
};

// ---- Anbieter (Provider) ----------------------------------------------------
// Zwei Anfrage-Formate genügen: OpenAI-Chat (OpenRouter, Gemini über seinen
// OpenAI-kompatiblen Endpunkt, Ollama, Strata, LM Studio, llama.cpp, vLLM) und
// Anthropic-Messages.
enum class ApiFormat { OpenAiChat, AnthropicMessages };
enum class AuthStyle { None, Bearer, XApiKey };

constexpr int kMaxModelPresets = 6;

struct ProviderInfo {
	const char *id;               // in den Einstellungen gespeichert, nie umbenennen
	const char *display_name;     // UI
	const char *default_base_url; // ohne abschließenden Schrägstrich
	ApiFormat format;
	AuthStyle auth;
	bool key_required;   // ohne Key kein Aufruf (Offline-Fallback)
	bool key_supported;  // Key-Datei-Feld anzeigen (lokale Server: optional)
	bool local;          // lokaler Server: Basis-URL zeigen, lange Timeouts
	bool show_base_url;  // Basis-URL im Einstellungs-Dialog zeigen
	const char *env_var; // Standard-Umgebungsvariable, nullptr = keine
	const char *env_var_alt;
	const char *key_file_name;             // bevorzugter Name in der Key-Datei (NAME=wert)
	const char *server_hint;               // was tun, wenn der lokale Server nicht antwortet
	const char *default_model;             // "" = erstes Modell, das der Server meldet
	const char *presets[kMaxModelPresets]; // nullptr-terminiert, Reihenfolge = Combo
};

// Modell-Wert für die frühere automatische Auswahl kostenloser OpenRouter-Modelle.
constexpr const char *kModelAutoFree = "auto-free";
constexpr const char *kDefaultProviderId = "openrouter";

// Tabelle aller Anbieter (erste Zeile = Standard).
const std::vector<ProviderInfo> &providers();
// nullptr bei unbekannter ID.
const ProviderInfo *find_provider(const std::string &id);
// Unbekannte oder leere ID -> OpenRouter (alte Zustände kennen nur OpenRouter).
const ProviderInfo &provider_or_default(const std::string &id);

// Laufzeit-Verbindung eines AI-Aufrufs. api_key nie loggen oder anzeigen.
struct AiConnection {
	std::string provider_id;
	std::string base_url; // leer = Standard des Anbieters
	std::string api_key;
	std::string model; // leer = Standard des Anbieters
};

// Basis-URL ohne abschließenden Schrägstrich, leer -> Standard des Anbieters.
std::string effective_base_url(const ProviderInfo &info, const std::string &base_url);
// Modell, leer -> Standard des Anbieters (kann leer bleiben: erstes Server-Modell).
std::string effective_model(const ProviderInfo &info, const std::string &model);
// true für localhost, 127.x und ::1.
bool is_local_url(const std::string &url);

struct HttpRequestSpec {
	std::string method;
	std::string url;
	std::vector<std::pair<std::string, std::string>> headers;
	std::string body;
	int timeout_ms = 120000;
};

// Chat-Anfrage im Format des Anbieters. disable_reasoning schaltet bei OpenRouter
// das Nachdenken ab: es verbraucht sonst das max_tokens-Budget, bevor JSON kommt.
HttpRequestSpec build_chat_request(const ProviderInfo &info, const AiConnection &conn, const std::string &system_prompt,
				   const std::string &user_text, int max_tokens, bool disable_reasoning);
HttpRequestSpec build_models_request(const ProviderInfo &info, const AiConnection &conn);

struct ChatReply {
	std::string content;
	std::string model;
	std::string finish_reason;
};
// Wirft std::runtime_error (deutsch) bei ungültigem JSON oder leerer Antwort.
ChatReply parse_chat_response(const ProviderInfo &info, const std::string &body);

struct ModelInfo {
	std::string id;
	std::string name;
	double price_in = -1.0;  // USD pro 1M Eingabe-Tokens, < 0 = unbekannt
	double price_out = -1.0; // USD pro 1M Ausgabe-Tokens
	std::int64_t context = 0;
};
// Versteht OpenAI-Listen (data[].id, OpenRouter mit pricing), Ollama /api/tags
// (models[].name) und Gemini (models/-Präfix). Wirft bei ungültigem JSON.
std::vector<ModelInfo> parse_models_response(const std::string &body);
// "$0.05 / $0.20 pro 1M Tokens", "kostenlos" oder "" (unbekannt).
std::string format_model_price(const ModelInfo &m);

// Deutsche, konkrete Fehlermeldungen (Key wird nie eingesetzt).
std::string describe_http_error(const ProviderInfo &info, unsigned status, const std::string &body,
				const std::string &model, const std::string &url);
std::string describe_network_error(const ProviderInfo &info, const std::string &url, unsigned long win_err);
bool is_retryable_status(unsigned status);
std::string missing_key_message(const ProviderInfo &info);

// Liest einen Key aus einer Datei: erst die Namen aus names (NAME=wert), dann
// API_KEY=, sonst eine einzelne Zeile ohne '=' (nur der Key). err bei Fehler.
std::string read_key_file(const std::string &path, const std::vector<std::string> &names, std::string &err);

using EnvLookup = std::function<std::string(const char *)>;
std::string env_lookup_default(const char *name);

struct KeyResolution {
	std::string key;    // nie loggen/anzeigen
	std::string source; // "Datei" oder "Umgebungsvariable NAME", leer = kein Key
	std::string err;    // Lesefehler der Datei (deutsch)
};
// Key-Datei hat Vorrang; ohne Datei die Standard-Umgebungsvariable. Beim
// generischen OpenAI-kompatiblen Anbieter nur für api.openai.com, damit
// OPENAI_API_KEY nie an einen fremden Server geht.
KeyResolution resolve_api_key(const ProviderInfo &info, const std::string &key_path, const std::string &base_url,
			      const EnvLookup &env = env_lookup_default);

// Kein eingebauter Master-Prompt: die inhaltliche Anweisung kommt aus der vom Nutzer
// gewählten Prompt-Datei. Fest eingebaut ist nur, was der Parser zwingend braucht
// (Ausgabeformat), plus ohne Datei eine neutrale Minimal-Aufgabe.
constexpr const char *kNeutralTask =
	"Zerlege den folgenden Dokumenttext in einzelne Einträge in Dokumentreihenfolge "
	"(z. B. Programmpunkte, Abschnitte oder Listeneinträge), je Eintrag die Felder der Karten "
	"kurz befüllen; ignoriere reine Kopf- und Metadaten.";
constexpr const char *kOutputContract =
	"Ausgabeformat (verbindlich): Antworte AUSSCHLIESSLICH mit gültigem JSON ohne Markdown in der Form "
	"{\"items\":[{\"<feld>\":\"...\"}]} — ein Objekt pro Karte, alle Werte als Zeichenketten, Felder in "
	"Anzeigereihenfolge; nicht benötigte Felder leer lassen.";

// System-Prompt eines AI-Imports: Inhalt der Prompt-Datei (leer = kNeutralTask), immer
// gefolgt von kOutputContract und den Feldnamen der Karten (fields, z. B. "zeile-1" oder
// "titel"; leer = zeile-1..3). Die Felder kommen aus den Karten, nicht aus dem Code.
std::string build_system_prompt(const std::string &user_prompt, const std::vector<std::string> &fields = {});

// Liest die Master-Prompt-Datei (UTF-8, BOM-tolerant, ≤1 MB). "" + err bei Fehler.
std::string read_prompt_file(const std::string &path, std::string &err);

constexpr const char *kModelPriorities[] = {
	"gemma-4-31b",   "gemma-4-26b", "nemotron-3-super-120b",
	"llama-3.3-70b", "llama-4",     "deepseek",
	"qwen-2.5",      "qwen3",       "mistral",
	"gemini",        "phi-4",
};

// Liest den OPENROUTER_API_KEY aus einer .env-Datei (key=value, UTF-8, BOM-tolerant).
// err enthält die Fehlermeldung, falls der Key nicht gelesen werden konnte.
std::string read_env_key(const std::string &env_file_path, std::string &err);

// Durchsucht bekannte Windows-Pfade nach einem vorhandenen Python-Interpreter (py.exe Launcher,
// Program Files, LOCALAPPDATA, PATH). Gibt den gefundenen Pfad oder einen leeren String zurück.
// Nur unter _WIN32 sinnvoll; unter anderen Plattformen immer leer.
std::string detect_python_exe();

// Extrahiert Text aus einer PDF-/DOCX-Datei via markitdown Python-Subprozess (Win32 CreateProcess).
// file_path = Pfad zum Dokument; python_exe = Python-Interpreter (mit installiertem markitdown).
// Rückgabe: extrahierter Text als UTF-8; err bei Fehlern.
std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err);

// Überladung mit kooperativem Abbruch-Flag für den markitdown-Subprozess.
std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err,
				  std::shared_ptr<std::atomic<bool>> cancel);

// Parst eine JSON-Zeichenkette aus einer LLM-Antwort: entfernt Markdown-Code-Blöcke,
// sucht das erste {…}-Objekt. Wirft std::runtime_error bei ungültigem JSON.
nlohmann::json parse_json_clean(const std::string &raw);

// Durchsucht die OpenRouter-Modell-Liste nach :free-Modellen, bewertet sie nach
// kModelPriorities + Kontextlänge, und gibt sortierte IDs zurück (beste zuerst).
std::vector<std::string> discover_free_models(const nlohmann::json &models_json);

AiResult process_with_llm(const std::string &api_key, const std::string &document_text,
			  const std::string &system_prompt, const std::string &referenz_path,
			  std::function<void(const std::string &)> on_progress = nullptr);

// Überladung mit kooperativem Abbruch-Flag für OpenRouter-Anfragen und Retries.
// user_prompt = Inhalt der Prompt-Datei (wird per build_system_prompt ergänzt).
// model leer = kostenlose Modelle automatisch wählen, sonst genau dieses Modell.
AiResult process_with_llm(const std::string &api_key, const std::string &document_text, const std::string &user_prompt,
			  const std::string &referenz_path, std::function<void(const std::string &)> on_progress,
			  std::shared_ptr<std::atomic<bool>> cancel, const std::string &model = "");

// AI-Import über einen beliebigen Anbieter. Wirft std::runtime_error mit
// deutscher Meldung (kein Key, Server läuft nicht, HTTP 401/404/429, Modell fehlt).
AiResult process_with_provider(const AiConnection &conn, const std::string &document_text,
			       const std::string &user_prompt, const std::string &referenz_path,
			       std::function<void(const std::string &)> on_progress,
			       std::shared_ptr<std::atomic<bool>> cancel, const std::vector<std::string> &fields = {});

// Modell-Liste des Anbieters (Netzwerk). Wirft mit deutscher Meldung.
std::vector<ModelInfo> list_models(const AiConnection &conn, std::shared_ptr<std::atomic<bool>> cancel);

// Kleinste Chat-Anfrage; liefert eine deutsche Erfolgsmeldung, wirft sonst.
std::string test_connection(const AiConnection &conn, std::shared_ptr<std::atomic<bool>> cancel);

// Einträge aus der Modell-Antwort {"items":[{feld: wert, ...}]}: Feldnamen und
// Reihenfolge wie geantwortet; Zahlen/Listen werden Text. Wirft ohne Einträge.
std::vector<AiPoint> parse_ai_items(const std::string &content);

// Parst eine optionale Markdown-Referenztabelle (Nummer | Titel) aus referenz.md.
// Ergebnis: Map<Nummer, (Titel, Rubrik)>. Leere Map bei fehlender/ungültiger Datei.
std::map<std::string, std::pair<std::string, std::string>> parse_reference_table(const std::string &md);

// Erweitert Einträge um Titel aus der optionalen Referenztabelle: der erste Wert (ab dem
// zweiten, sonst der erste) mit einer bekannten Nummer bekommt den Titel in den Wert danach,
// wenn dieser fehlt oder leer ist. Vorhandene Werte bleiben unverändert.
void enrich_titles_from_reference(std::vector<AiPoint> &items,
				  const std::map<std::string, std::pair<std::string, std::string>> &ref);

// Deterministischer Offline-Parser: durchläuft Text zeilenweise, erkennt
// Nummern und Block-Schlüsselwörter, liefert je Eintrag bis zu drei Werte (Bezeichnung,
// Nummer, Rest) ohne Feldnamen.
// Ohne API-Key oder als Fallback nach fehlgeschlagenem LLM-Aufruf.
std::vector<AiPoint> parse_textbox_locally(const std::string &text);

} // namespace textbox_ai
