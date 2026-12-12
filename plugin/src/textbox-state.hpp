/*
 * textbox-state.hpp — data models and state handling of the Textbox plugin (v3).
 *
 * Purpose:
 *   - Defines TextboxCard (state of a textbox/card incl. texts, colors, animation).
 *   - Defines TextboxSettings (Google Forms ID, token path, OpenRouter key, file paths).
 *   - Defines TextboxQuickProfile (saved set of cards).
 *   - Implements the TextboxState class for serialization/deserialization to JSON.
 *
 * Note: free of Qt and libobs; also used in standalone tests (test-textbox-state).
 */

#pragma once

#include "textbox-profiles.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

/** Default width of a natively rendered Textbox card in pixels. */
inline constexpr int kTextboxCardWidth = 800;

/** Default height of a natively rendered Textbox card in pixels. */
inline constexpr int kTextboxCardHeight = 400;

/**
 * State of a single Textbox card or textbox.
 */
struct TextboxCard {
	std::string id;                       // z. B. "box1"
	std::string zeile1;                   // row 1
	std::string zeile2;                   // row 2
	std::string zeile3;                   // row 3
	std::string profile = "Karte Dunkel"; // old field: colors live in the card's fields/CSS rules
	std::string text_color = "#000000";
	int text_opacity = 255;
	std::string box_color = "#ffffff";
	int box_opacity = 255;
	std::string corner_color_a = "#fce647";
	std::string corner_color_b = "#fce647";
	int corner_opacity_a = 255; // 0..255
	int corner_opacity_b = 255; // 0..255
	bool rainbow_corners = false;
	std::string anim_file = ""; // file name, absolute path or URL (raw value, as entered)
	bool show_anim = false;
	double anim_scale = 3.0;             // 1,2,3,4,6,8,10,12 (v2 options); fractional values via CSS rule too
	int anim_x = 0;                      // -1200..1200 px
	int anim_y = 0;                      // -1200..1200 px
	int box_x = 0;                       // -1200..1200 px (Box-Verschiebung horizontal)
	int box_y = 0;                       // -1200..1200 px (Box-Verschiebung vertikal)
	double box_scale = 1.0;              // 1,2,3,4,6,8,10,12 (box scale; fractional values via CSS rule)
	std::string template_id = "";        // "" = classic (CSS-Injektion in index.html)
	std::vector<TextboxRow> rows;        // dynamic rows (max kMaxCardRows); empty = legacy zeile1..3
	std::vector<TextboxStyleRule> style; // general CSS rules (--name: value)
	// "Clear": the browser source stays empty until "To scene" is sent again or the card is
	// edited (optional in the JSON, default false — old files load unchanged).
	bool cleared = false;

	bool operator==(const TextboxCard &other) const
	{
		return id == other.id && zeile1 == other.zeile1 && zeile2 == other.zeile2 && zeile3 == other.zeile3 &&
		       profile == other.profile && text_color == other.text_color &&
		       text_opacity == other.text_opacity && box_color == other.box_color &&
		       box_opacity == other.box_opacity && corner_color_a == other.corner_color_a &&
		       corner_color_b == other.corner_color_b && corner_opacity_a == other.corner_opacity_a &&
		       corner_opacity_b == other.corner_opacity_b && rainbow_corners == other.rainbow_corners &&
		       anim_file == other.anim_file && show_anim == other.show_anim && anim_scale == other.anim_scale &&
		       anim_x == other.anim_x && anim_y == other.anim_y && box_x == other.box_x &&
		       box_y == other.box_y && box_scale == other.box_scale && template_id == other.template_id &&
		       rows == other.rows && style == other.style && cleared == other.cleared;
	}
};
/**
 * Card rows: rows if set, otherwise the legacy fallback from zeile1..3 with
 * default labels (always exactly 3 rows). Always non-empty for render/UI.
 */
std::vector<TextboxRow> effective_rows(const TextboxCard &card);

// Title for the card search: value of the row with the label "--zeile-3" — after
// reordering it is no longer at position 3 (zeile3 mirrors the position). Without a row
// named like that: the third row, otherwise empty.
std::string card_search_title(const TextboxCard &card);

// Two deliberately separate "card has text" checks; they differ as soon as rows are set
// and zeile1..3 still carry other (old) text. According to effective_rows (rows,
// otherwise zeile1..3): scene reconciliation after undo/restore.
bool card_rows_have_text(const TextboxCard &card);
// Any text field filled (zeile1..3 OR rows): duplicate and rename.
bool card_any_text_field(const TextboxCard &card);

// Assessment of a load (file access stays in the dock).
struct LoadVerdict {
	bool suspect = false;    // damaged: create a .corrupt copy, try .bak
	bool skip_prune = false; // skip the orphan prune (card list not reliable)
};
// read_raw reads the file content and is only called if a non-empty file loaded without
// errors but without cards.
LoadVerdict assess_load(const std::string &err, bool file_exists, std::uintmax_t file_size, bool cards_empty,
			const std::function<std::string()> &read_raw);

// Determines the default path for google_token.json via %LOCALAPPDATA%/textbox-studio/google_token.json
// with a fallback to the existing developer path.
std::string default_google_token_path();

// Determines the default path of the optional lookup table (obs_module_file resolution if
// available, otherwise empty).
std::string default_referenz_path();
void textbox_set_module_referenz_path(const std::string &path);

// Settings of an AI provider. The key itself is never saved, only the path to the key
// file.
struct AiProviderSettings {
	std::string base_url; // empty = provider default URL
	std::string key_path;
	std::string model; // empty = provider default model

	bool empty() const { return base_url.empty() && key_path.empty() && model.empty(); }
	bool operator==(const AiProviderSettings &other) const
	{
		return base_url == other.base_url && key_path == other.key_path && model == other.model;
	}
};

struct TextboxSettings {
	std::string google_form_id = "";
	std::string token_path = default_google_token_path();
	// No user-specific absolute paths as defaults — on other machines they would be
	// broken and leak the user's folder structure. Values persisted in textbox-state.json
	// are taken over unchanged.
	std::string openrouter_key_path = "";
	std::string markitdown_python = "";
	std::string referenz_path = default_referenz_path();
	std::string textbox_path = ""; // empty = obs_module_file("index.html") -> dev fallback kRepoTextboxPath
	// Legacy: prompt formerly edited in the import dialog; migrated into a prompt file on
	// load (migrate_legacy_ai_prompt) and not used afterwards.
	std::string ai_system_prompt = "";
	std::string ai_prompt_file = "";   // master prompt file; empty = neutral default instructions
	std::string openrouter_model = ""; // empty = default model (DeepSeek), "auto-free" = free ones
	// AI provider: empty = "openrouter". For OpenRouter,
	// openrouter_key_path/openrouter_model still apply (old states load unchanged);
	// ai_providers holds the other providers and the OpenRouter base URL.
	std::string ai_provider = "";
	std::map<std::string, AiProviderSettings> ai_providers;
	std::string data_url = "";            // source "Data from URL" (http/https/file)
	std::string url_source = "";          // "url" or "google"; empty = derive from old data
	std::string data_url_key_file = "";   // optional key file for data URLs (path only)
	std::vector<std::string> kopf_fields; // empty = show all available fields

	bool operator==(const TextboxSettings &other) const
	{
		return google_form_id == other.google_form_id && token_path == other.token_path &&
		       openrouter_key_path == other.openrouter_key_path &&
		       markitdown_python == other.markitdown_python && referenz_path == other.referenz_path &&
		       textbox_path == other.textbox_path && ai_system_prompt == other.ai_system_prompt &&
		       ai_prompt_file == other.ai_prompt_file && openrouter_model == other.openrouter_model &&
		       data_url == other.data_url && url_source == other.url_source &&
		       data_url_key_file == other.data_url_key_file && kopf_fields == other.kopf_fields &&
		       ai_provider == other.ai_provider && ai_providers == other.ai_providers;
	}
};

// Effective URL source: the saved choice, otherwise "google" if only a form ID exists
// (existing users), otherwise the general URL source.
std::string effective_url_source(const TextboxSettings &s);
// Google Forms fields in the settings only if the source is used or a form ID is already
// entered (otherwise they confuse with purely generic imports).
bool google_forms_in_use(const TextboxSettings &s);

// Chosen AI provider, empty -> "openrouter".
std::string effective_ai_provider(const TextboxSettings &s);
// Settings of a provider; "openrouter" reads the key path/model from the old fields.
AiProviderSettings ai_provider_settings(const TextboxSettings &s, const std::string &provider_id);
// Counterpart: "openrouter" writes into the old fields, empty entries are dropped.
void set_ai_provider_settings(TextboxSettings &s, const std::string &provider_id, const AiProviderSettings &v);

// Migrates an old ai_system_prompt into <config_dir>/master-prompt.txt if no prompt file is
// set yet. true = settings changed (save afterwards). If writing fails, the old text stays
// untouched so nothing is lost.
bool migrate_legacy_ai_prompt(TextboxSettings &s, const std::string &config_dir, std::string &written_path);

struct TextboxQuickProfile {
	std::string name;
	std::vector<TextboxCard> cards;

	bool operator==(const TextboxQuickProfile &other) const { return name == other.name && cards == other.cards; }
};

// Undo-relevant part of the state (everything persisted except next_id: card IDs are
// never reused, so next_id never goes back).
struct TextboxUndoData {
	std::vector<TextboxCard> cards;
	std::string active_profile;
	TextboxSettings settings;
	std::vector<TextboxQuickProfile> quick_profiles;
	std::map<std::string, std::vector<TextboxStyleRule>> pending_style;

	bool operator==(const TextboxUndoData &other) const
	{
		return cards == other.cards && active_profile == other.active_profile && settings == other.settings &&
		       quick_profiles == other.quick_profiles && pending_style == other.pending_style;
	}
};

// Scene item of a card source as it last lay in the scene collection (transform, crop,
// visibility, layer). Basis for recreating a source that is missing on load.
struct TextboxScenePlacement {
	std::string scene; // scene or group
	double pos_x = 0.0;
	double pos_y = 0.0;
	double rot = 0.0;
	double scale_x = 1.0;
	double scale_y = 1.0;
	std::uint32_t alignment = 5; // OBS_ALIGN_LEFT | OBS_ALIGN_TOP
	int bounds_type = 0;
	std::uint32_t bounds_alignment = 0;
	double bounds_x = 0.0;
	double bounds_y = 0.0;
	bool crop_to_bounds = false;
	int crop_left = 0;
	int crop_top = 0;
	int crop_right = 0;
	int crop_bottom = 0;
	bool visible = true;
	int order = -1;

	bool operator==(const TextboxScenePlacement &o) const
	{
		return scene == o.scene && pos_x == o.pos_x && pos_y == o.pos_y && rot == o.rot &&
		       scale_x == o.scale_x && scale_y == o.scale_y && alignment == o.alignment &&
		       bounds_type == o.bounds_type && bounds_alignment == o.bounds_alignment &&
		       bounds_x == o.bounds_x && bounds_y == o.bounds_y && crop_to_bounds == o.crop_to_bounds &&
		       crop_left == o.crop_left && crop_top == o.crop_top && crop_right == o.crop_right &&
		       crop_bottom == o.crop_bottom && visible == o.visible && order == o.order;
	}
};

// Card ID -> scene collection -> placements. Per collection, because a source in another
// collection was never missing there, it was just never placed.
using TextboxSceneRecords = std::map<std::string, std::map<std::string, std::vector<TextboxScenePlacement>>>;

class TextboxState {
public:
	std::vector<TextboxCard> cards;
	int next_id = 1;            // ID counter; IDs "box1","box2",... are NEVER reused
	std::string active_profile; // name of the most recently applied quick profile
	TextboxSettings settings;
	std::vector<TextboxQuickProfile> quick_profiles;
	// Where the card sources last lay (only written if not empty). Deliberately not part
	// of undo: it describes the scene collection, not the cards.
	TextboxSceneRecords scene_records;
	// Card ID -> still unnamed CSS rule rows (freshly added via "+"). Not in card.style
	// (no invalid CSS) and never in the JSON, but part of undo: otherwise an undo brought
	// back the card state while the row simply stayed in the dock.
	std::map<std::string, std::vector<TextboxStyleRule>> pending_style;
	// Single-step undo for destructive actions in the dock (delete/clear/rename/duplicate cards,
	// rule rows +/-, import, quick profile, restore). undo_pre_ is the state BEFORE the action,
	// undo_post_ the state directly after it (recorded on the first save after undo_capture()). If
	// the current state later deviates from undo_post_ (unrelated edit), the undo expires —
	// otherwise it would silently revert that edit as well.
	TextboxUndoData undo_data() const; // current undo-relevant state
	void undo_capture();               // save the before state, enable undo
	// Like undo_capture, but with a before state saved earlier (restore replaces the
	// state before the undo can be enabled).
	void undo_capture_from(TextboxUndoData pre);
	bool undo_available() const { return undo_available_; }
	bool undo_post_recorded() const { return undo_post_recorded_; }
	const TextboxUndoData &undo_pre() const { return undo_pre_; }
	void undo_record_post();         // record the after state (once per action)
	bool undo_valid() const;         // undo available and unchanged since the action
	bool undo_invalidate_if_stale(); // true = undo was available and has now expired
	void undo_clear();
	bool undo_apply(); // restores undo_pre_; next_id is never reset
	// On every save: the first one after undo_capture() records the after state, every
	// later one checks for expiry. true = undo just expired.
	bool undo_note_save();

	void reset();
	std::string load(const std::string &path); // "" = ok; otherwise an error description
	// Atomic (tmp + rename). After a successful replace, the previous valid file content
	// is stored as <path>.bak (rotated: always exactly one previous version). "" = ok;
	// otherwise an error description (the file stays unchanged).
	std::string save(const std::string &path) const;
	std::string restore_backup(const std::string &path); // "" = ok; on error the state stays unchanged

	std::string serialize_json() const;
	std::string deserialize_json(const std::string &json_str);

	const TextboxCard *find(const std::string &id) const;

	// Raises next_id above every numeric "boxN" ID of the cards (e.g. after a rename).
	void sync_next_id();
	TextboxCard &add_card(); // always assigns an ID that no existing card has
	bool remove_card(const std::string &id);

	void save_quick_profile(const std::string &name);
	bool apply_quick_profile(std::size_t index);
	bool apply_quick_profile(const std::string &name);
	bool remove_quick_profile(std::size_t index);

	bool operator==(const TextboxState &other) const
	{
		return cards == other.cards && next_id == other.next_id && active_profile == other.active_profile &&
		       settings == other.settings && quick_profiles == other.quick_profiles &&
		       scene_records == other.scene_records;
	}

private:
	TextboxUndoData undo_pre_;
	TextboxUndoData undo_post_;
	bool undo_available_ = false;
	bool undo_post_recorded_ = false;
};

// Where an import is written: from card start (0-based, cards before it stay untouched).
// clear_rest clears the cards after the imported range; off is the default, so a partial
// import does not delete the rest of the run sheet.
struct ImportPlacement {
	std::size_t start = 0;
	bool clear_rest = false;
};

// Distribute the values of an import entry over the rows of a card. The card's structure
// (row names, count, template, CSS rules) stays unchanged:
//   1. values with names go into the row of the same name ("Titel" -> "--titel"),
//   2. the rest in order into the free rows (an empty value keeps its place),
//   3. whatever no longer fits is appended to the last row with " · ".
// Unused rows are cleared. Cards without their own rows keep zeile1..3.
void fill_card_from_entry(TextboxCard &card, const ImportEntry &entry);

// Empty card with the structure of tpl (row names, template, CSS rules, colors, animation),
// without text; the caller sets the ID.
TextboxCard card_structure_copy(const TextboxCard &tpl);

// Apply an import/AI result to the cards — one rule for all paths: card start+i gets
// entries[i] (fill_card_from_entry; "Clear" cancelled). Missing cards are created (IDs from
// next_id) and take over the structure of the last existing card. With clear_rest the cards
// after it are cleared (row names stay); their zeile1 only stays if keep_zeile1(card, index)
// applies. start > card count appends.
void apply_lines_to_cards(TextboxState &state, const std::vector<ImportEntry> &entries,
			  const ImportPlacement &placement,
			  const std::function<bool(const TextboxCard &, std::size_t)> &keep_zeile1);

// Former behavior: from card 1, surplus cards cleared.
void apply_points_to_cards(TextboxState &state, const std::vector<ImportEntry> &entries,
			   const std::function<bool(const TextboxCard &, std::size_t)> &keep_zeile1);

// Row names of the cards (without "--", in order of first appearance), e.g. as the field
// list for the AI. Without cards: the three default rows.
std::vector<std::string> card_field_names(const std::vector<TextboxCard> &cards);

// Scene records. Rule: when a collection loads, a card source is only recreated where the
// record says it was and where it is now missing. The record follows the actual state
// while the collection is loaded (saving the collection, removing an item): if the user
// removes an item themselves, it disappears from the record and does not come back. If it
// is only missing on load (collection changed outside OBS, crash, third-party tool), it
// is still in the record. Deleting the card or removing it via the plugin discards the
// record; "Clear" removes nothing and leaves it in place.

// Sets the card's record for a collection; empty list = remove the entry. true = changed.
bool scene_record_set(TextboxState &state, const std::string &card_id, const std::string &collection,
		      const std::vector<TextboxScenePlacement> &placements);
// Discard all records of the card (card deleted, source removed via the plugin).
bool scene_record_forget(TextboxState &state, const std::string &card_id);
// Records move along with the card (ID rename); an existing target record is replaced.
bool scene_record_rename_card(TextboxState &state, const std::string &old_id, const std::string &new_id);
// Collection renamed in OBS.
bool scene_record_rename_collection(TextboxState &state, const std::string &old_name, const std::string &new_name);
// Discard records of cards that no longer exist.
bool scene_records_prune(TextboxState &state);
// Record placements to recreate: the scene still exists and the card source is not in it.
// Nothing without a record.
std::vector<TextboxScenePlacement>
scene_placements_to_recreate(const std::vector<TextboxScenePlacement> &recorded,
			     const std::function<bool(const std::string &)> &scene_exists,
			     const std::function<bool(const std::string &)> &card_in_scene);
