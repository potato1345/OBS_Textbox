/*
 * textbox-ai.hpp — LLM-based and deterministic document extraction (v3).
 *
 * Purpose:
 *   - Defines AiPoint and AiResult to represent structured card data.
 *   - Declares functions for document text extraction (via a markitdown Python subprocess).
 *   - Declares the provider table (OpenRouter, Anthropic, Gemini, Ollama, Strata,
 *     OpenAI-compatible), request building/response parsing per format and key resolution.
 *   - Declares free model detection on OpenRouter (:free).
 *   - Declares the deterministic offline fallback parser and lookup title enrichment.
 *
 * Note: free of Qt and libobs; also used in standalone tests (test-textbox-ai).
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

/** A detected entry: any number of values, optionally with field names (ImportEntry). */
using AiPoint = ImportEntry;

struct AiResult {
	std::vector<AiPoint> items;
	std::string model_label; // z. B. "google/gemma-…", "Offline-Fallback"
	std::string notice;      // reason for an offline fallback (localized, without the key)
};

// ---- Providers ----------------------------------------------------------------
// Two request formats are enough: OpenAI chat (OpenRouter, Gemini via its OpenAI-compatible
// endpoint, Ollama, Strata, LM Studio, llama.cpp, vLLM) and Anthropic Messages.
enum class ApiFormat { OpenAiChat, AnthropicMessages };
enum class AuthStyle { None, Bearer, XApiKey };

constexpr int kMaxModelPresets = 6;

struct ProviderInfo {
	const char *id;               // stored in the settings, never rename
	const char *display_name;     // UI
	const char *default_base_url; // without trailing slash
	ApiFormat format;
	AuthStyle auth;
	bool key_required;   // no call without a key (offline fallback)
	bool key_supported;  // show the key file field (local servers: optional)
	bool local;          // local server: show the base URL, long timeouts
	bool show_base_url;  // show the base URL in the settings dialog
	const char *env_var; // default environment variable, nullptr = none
	const char *env_var_alt;
	const char *key_file_name;             // preferred name in the key file (NAME=value)
	const char *server_hint;               // what to do if the local server does not respond
	const char *default_model;             // "" = first model the server reports
	const char *presets[kMaxModelPresets]; // nullptr-terminated, order = combo
};

// Model value for the former automatic selection of free OpenRouter models.
constexpr const char *kModelAutoFree = "auto-free";
constexpr const char *kDefaultProviderId = "openrouter";

// Table of all providers (first row = default).
const std::vector<ProviderInfo> &providers();
// nullptr for an unknown ID.
const ProviderInfo *find_provider(const std::string &id);
// Unknown or empty ID -> OpenRouter (old states only know OpenRouter).
const ProviderInfo &provider_or_default(const std::string &id);

// Runtime connection of an AI call. Never log or show api_key.
struct AiConnection {
	std::string provider_id;
	std::string base_url; // empty = provider default
	std::string api_key;
	std::string model; // empty = provider default
};

// Base URL without trailing slash, empty -> provider default.
std::string effective_base_url(const ProviderInfo &info, const std::string &base_url);
// Model, empty -> provider default (may stay empty: first server model).
std::string effective_model(const ProviderInfo &info, const std::string &model);
// true for localhost, 127.x and ::1.
bool is_local_url(const std::string &url);

struct HttpRequestSpec {
	std::string method;
	std::string url;
	std::vector<std::pair<std::string, std::string>> headers;
	std::string body;
	int timeout_ms = 120000;
};

// Chat request in the provider's format. disable_reasoning turns off thinking on
// OpenRouter: otherwise it uses up the max_tokens budget before the JSON comes.
HttpRequestSpec build_chat_request(const ProviderInfo &info, const AiConnection &conn, const std::string &system_prompt,
				   const std::string &user_text, int max_tokens, bool disable_reasoning);
HttpRequestSpec build_models_request(const ProviderInfo &info, const AiConnection &conn);

struct ChatReply {
	std::string content;
	std::string model;
	std::string finish_reason;
};
// Throws std::runtime_error (localized) on invalid JSON or an empty response.
ChatReply parse_chat_response(const ProviderInfo &info, const std::string &body);

struct ModelInfo {
	std::string id;
	std::string name;
	double price_in = -1.0;  // USD per 1M input tokens, < 0 = unknown
	double price_out = -1.0; // USD per 1M output tokens
	std::int64_t context = 0;
};
// Understands OpenAI lists (data[].id, OpenRouter with pricing), Ollama /api/tags
// (models[].name) and Gemini (models/ prefix). Throws on invalid JSON.
std::vector<ModelInfo> parse_models_response(const std::string &body);
// "$0.05 / $0.20 per 1M tokens", "free" or "" (unknown).
std::string format_model_price(const ModelInfo &m);

// Localized, specific error messages (the key is never included).
std::string describe_http_error(const ProviderInfo &info, unsigned status, const std::string &body,
				const std::string &model, const std::string &url);
std::string describe_network_error(const ProviderInfo &info, const std::string &url, unsigned long win_err);
bool is_retryable_status(unsigned status);
std::string missing_key_message(const ProviderInfo &info);

// Reads a key from a file: first the names from names (NAME=value), then API_KEY=,
// otherwise a single line without '=' (just the key). err on error.
std::string read_key_file(const std::string &path, const std::vector<std::string> &names, std::string &err);

using EnvLookup = std::function<std::string(const char *)>;
std::string env_lookup_default(const char *name);

struct KeyResolution {
	std::string key;    // never log/show
	std::string source; // "file" or "environment variable NAME", empty = no key
	std::string err;    // read error of the file (localized)
};
// The key file takes precedence; without a file the default environment variable. For the
// generic OpenAI-compatible provider only for api.openai.com, so OPENAI_API_KEY never
// goes to a foreign server.
KeyResolution resolve_api_key(const ProviderInfo &info, const std::string &key_path, const std::string &base_url,
			      const EnvLookup &env = env_lookup_default);

// No built-in master prompt: the instructions come from the prompt file chosen by the
// user. Built in is only what the parser strictly needs (output format), plus a neutral
// minimal task when there is no file.
constexpr const char *kNeutralTask =
	"Split the following document text into separate entries in document order "
	"(e.g. agenda items, sections or list items) and fill the card fields briefly for each entry; "
	"ignore pure header and metadata.";
constexpr const char *kOutputContract =
	"Output format (mandatory): reply ONLY with valid JSON without Markdown in the form "
	"{\"items\":[{\"<field>\":\"...\"}]}, one object per card, all values as strings, fields in "
	"display order; leave unused fields empty.";

// System prompt of an AI import: content of the prompt file (empty = kNeutralTask),
// always followed by kOutputContract and the field names of the cards (fields, e.g.
// "zeile-1" or "titel"; empty = zeile-1..3). The fields come from the cards, not from the
// code.
std::string build_system_prompt(const std::string &user_prompt, const std::vector<std::string> &fields = {});

// Reads the master prompt file (UTF-8, BOM-tolerant, ≤1 MB). "" + err on error.
std::string read_prompt_file(const std::string &path, std::string &err);

constexpr const char *kModelPriorities[] = {
	"gemma-4-31b",   "gemma-4-26b", "nemotron-3-super-120b",
	"llama-3.3-70b", "llama-4",     "deepseek",
	"qwen-2.5",      "qwen3",       "mistral",
	"gemini",        "phi-4",
};

// Reads OPENROUTER_API_KEY from a .env file (key=value, UTF-8, BOM-tolerant). err
// contains the error message if the key could not be read.
std::string read_env_key(const std::string &env_file_path, std::string &err);

// Searches known Windows paths for an existing Python interpreter (py.exe launcher, Program
// Files, LOCALAPPDATA, PATH). Returns the found path or an empty string. Only meaningful under
// _WIN32; always empty on other platforms.
std::string detect_python_exe();

// Extracts text from a PDF/DOCX file via a markitdown Python subprocess (Win32 CreateProcess).
// file_path = path to the document; python_exe = Python interpreter (with markitdown installed).
// Returns: extracted text as UTF-8; err on errors.
std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err);

// Overload with a cooperative cancel flag for the markitdown subprocess.
std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err,
				  std::shared_ptr<std::atomic<bool>> cancel);

// Parses a JSON string from an LLM response: removes Markdown code blocks, looks for the
// first {…} object. Throws std::runtime_error on invalid JSON.
nlohmann::json parse_json_clean(const std::string &raw);

// Searches the OpenRouter model list for :free models, rates them by kModelPriorities +
// context length and returns sorted IDs (best first).
std::vector<std::string> discover_free_models(const nlohmann::json &models_json);

AiResult process_with_llm(const std::string &api_key, const std::string &document_text,
			  const std::string &system_prompt, const std::string &referenz_path,
			  std::function<void(const std::string &)> on_progress = nullptr);

// Overload with a cooperative cancel flag for OpenRouter requests and retries.
// user_prompt = content of the prompt file (completed via build_system_prompt). Empty
// model = pick free models automatically, otherwise exactly this model.
AiResult process_with_llm(const std::string &api_key, const std::string &document_text, const std::string &user_prompt,
			  const std::string &referenz_path, std::function<void(const std::string &)> on_progress,
			  std::shared_ptr<std::atomic<bool>> cancel, const std::string &model = "");

// AI import via any provider. Throws std::runtime_error with a localized message (no key,
// server not running, HTTP 401/404/429, model missing).
AiResult process_with_provider(const AiConnection &conn, const std::string &document_text,
			       const std::string &user_prompt, const std::string &referenz_path,
			       std::function<void(const std::string &)> on_progress,
			       std::shared_ptr<std::atomic<bool>> cancel, const std::vector<std::string> &fields = {});

// Model list of the provider (network). Throws with a localized message.
std::vector<ModelInfo> list_models(const AiConnection &conn, std::shared_ptr<std::atomic<bool>> cancel);

// Smallest chat request; returns a localized success message, otherwise throws.
std::string test_connection(const AiConnection &conn, std::shared_ptr<std::atomic<bool>> cancel);

// Entries from the model response {"items":[{field: value, ...}]}: field names and order
// as answered; numbers/lists become text. Throws without entries.
std::vector<AiPoint> parse_ai_items(const std::string &content);

// Parses an optional Markdown lookup table (number | title) from referenz.md. Result:
// map<number, (title, category)>. Empty map for a missing/invalid file.
std::map<std::string, std::pair<std::string, std::string>> parse_reference_table(const std::string &md);

// Extends entries with titles from the optional lookup table: the first value (from the
// second on, otherwise the first) with a known number gets the title in the value after it,
// if that is missing or empty. Existing values stay unchanged.
void enrich_titles_from_reference(std::vector<AiPoint> &items,
				  const std::map<std::string, std::pair<std::string, std::string>> &ref);

// Deterministic offline parser: walks the text line by line, detects numbers and block
// keywords, returns up to three values per entry (label, number, rest) without field
// names. Used without an API key or as a fallback after a failed LLM call.
std::vector<AiPoint> parse_textbox_locally(const std::string &text);

} // namespace textbox_ai
