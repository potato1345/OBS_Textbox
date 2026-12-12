/*
 * textbox-scene.hpp — management of OBS scene sources for Textbox cards (v3).
 *
 * Purpose:
 *   - Creates and updates browser sources (browser_source) in OBS scenes and groups.
 *   - Syncs card data (texts, colors, opacity) into active and inactive scenes.
 *   - Removes deleted cards cleanly from all scenes.
 */

#pragma once

#include "textbox-state.hpp"

#include <obs.hpp>
#include <string>
#include <vector>

namespace textbox_scene {

/** Source name in OBS: "Textbox " + card_id (e.g. "Textbox box1"). */
std::string source_name(const std::string &card_id);

/** Creates obs_data_t with the settings for a browser source. */
OBSDataAutoRelease make_settings(const std::string &local_file);

/** Saved placement of a card item (for undoing a delete). */
struct SourcePlacement {
	std::string scene_name;
	obs_transform_info info{};
	obs_sceneitem_crop crop{};
	bool visible = true;
	int order = -1;
};

/** Creates the text source in the current scene or updates it there.
 * make_visible=true (only an explicit "To scene" click) shows an existing
 * hidden item; newly created items are always visible and centered.
 * false if there is no scene or the name belongs to a foreign source. */
bool send_to_current_scene(const TextboxCard &card, const TextboxSettings &settings = TextboxSettings(),
			   bool make_visible = false);

/** Updates all already placed copies of this card in all scenes. */
void update_everywhere(const TextboxCard &card, bool clear, const TextboxSettings &settings = TextboxSettings());

/** Pushes card updates via javascript_event into all browser sources of all
 * scenes (live text/color without reload). */
void push_all_scenes(const TextboxCard &card, const TextboxSettings &settings);

/** Like push_all_scenes, but without the events_listen heal (live push while typing). */
void push_live(const TextboxCard &card, const TextboxSettings &settings);

/** Rewrites the card HTML and reloads all browser sources of this card
 * in all scenes (template change = document recreation). */
void reload_everywhere(const TextboxCard &card, const TextboxSettings &settings = TextboxSettings());

/** Removes all scene items of this card from all scenes and groups; only own
 * sources (browser source with card HTML), foreign ones with the same name stay.
 * Returns the previous placements (scene/transform/crop/visibility/layer). */
std::vector<SourcePlacement> remove_everywhere(const std::string &card_id);

/** Recreates the card source in the saved scenes with the saved placement
 * (undoing a delete). Returns the number of restored items.
 * replace_existing: items of an already existing own source with the same name in
 * these scenes are removed first (rename fallback: the renamed card
 * wins), otherwise such scenes are skipped. */
int restore_source(const TextboxCard &card, const TextboxSettings &settings,
		   const std::vector<SourcePlacement> &placements, bool replace_existing = false);

/** Renames the source "Textbox <old_id>" to "Textbox <card.id>" and switches it
 * to the new HTML file; all scene items (transform, filters, crop) stay.
 * false if no source exists or the new name is taken. */
bool rename_source(const std::string &old_id, const TextboxCard &card, const TextboxSettings &settings);

/** True if our own source "Textbox <card_id>" lies in any scene or group. */
bool source_exists(const std::string &card_id);

/** True if a foreign source (not created by the plugin) is called "Textbox <card_id>". */
bool name_taken_by_foreign(const std::string &card_id);

/** Current placements of our own card source in all scenes and groups
 * (nothing is changed). */
std::vector<SourcePlacement> current_placements(const std::string &card_id);

/** Conversion for the scene records in the state (stored free of libobs). */
TextboxScenePlacement to_record(const SourcePlacement &p);
SourcePlacement from_record(const TextboxScenePlacement &r);

/** True if a scene or group with this name exists. */
bool scene_exists(const std::string &scene_name);

/** Names of the scenes/groups that contain our own card source. */
std::vector<std::string> scenes_with_card(const std::string &card_id);

/** Card ID from a source name "Textbox <id>"; otherwise empty. Does not check whether the
 * source belongs to the plugin. */
std::string card_id_from_source_name(const char *name);

/** Name of the loaded scene collection (empty without a frontend). */
std::string current_collection();

} // namespace textbox_scene
