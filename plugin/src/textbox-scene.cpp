/*
 * textbox-scene.cpp — OBS scene integration for Textbox cards (v3).
 *
 * Purpose:
 *   - Manages OBS browser sources for Textbox cards in the current or all scenes.
 *   - Creates the sources with CEF-friendly default parameters (width, height, FPS).
 *   - Only touches its own sources (browser source with card HTML), in groups too.
 *   - Updates card contents (HTML/CSS) or hides them on clear/delete.
 */

#include "textbox-scene.hpp"
#include "textbox-html.hpp"
#include "textbox-log.hpp"

#include <plugin-support.h>

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#endif

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <set>
#include <vector>

namespace textbox_scene {

namespace {

constexpr const char *kBrowserSourceId = "browser_source";
constexpr int kBrowserCardHeight = 600;
constexpr int kBrowserFps = 30;

// Detects OBS browser sources (type "browser_source").
bool is_browser_source(const obs_source_t *src)
{
	if (!src)
		return false;
	const char *id = obs_source_get_unversioned_id(src);
	if (!id)
		id = obs_source_get_id(src);
	return id && std::strcmp(id, kBrowserSourceId) == 0;
}

// Only browser sources with a card HTML of the plugin belong to the plugin; the user's
// sources with the same name are never changed or removed.
bool is_plugin_card_source(obs_source_t *src, const std::string &dir)
{
	if (!is_browser_source(src))
		return false;
	OBSDataAutoRelease sd = obs_source_get_settings(src);
	if (!sd || !obs_data_get_bool(sd, "is_local_file"))
		return false;
	const char *file = obs_data_get_string(sd, "local_file");
	return textbox_html::is_card_html_path(file ? file : "", dir);
}

// Callback for obs_enum_scenes: collects scenes AND groups with their own reference —
// items in groups are not in the parent scene's item list. The enumeration holds its
// reference only during the callback.
bool collect_scene_cb(void *param, obs_source_t *source)
{
	if (obs_scene_t *scene = obs_group_or_scene_from_source(source)) {
		if (obs_scene_t *ref = obs_scene_get_ref(scene))
			static_cast<std::vector<OBSSceneAutoRelease> *>(param)->emplace_back(ref);
	}
	return true;
}

std::vector<OBSSceneAutoRelease> collect_all_scenes()
{
	std::vector<OBSSceneAutoRelease> scenes;
	obs_enum_scenes(collect_scene_cb, &scenes);
	return scenes;
}

struct CardItem {
	OBSSceneAutoRelease scene;
	OBSSceneItemAutoRelease item;
};

// All items of our own card source in all scenes and groups, also several copies per
// scene; items and scenes with their own reference.
std::vector<CardItem> find_card_items(const std::string &name, const std::string &dir)
{
	struct Ctx {
		const std::string *name;
		const std::string *dir;
		std::vector<OBSSceneItemAutoRelease> items;
	};
	std::vector<CardItem> out;
	for (const OBSSceneAutoRelease &scene : collect_all_scenes()) {
		Ctx ctx{&name, &dir, {}};
		obs_scene_enum_items(
			scene,
			[](obs_scene_t *, obs_sceneitem_t *it, void *param) {
				auto *c = static_cast<Ctx *>(param);
				obs_source_t *src = obs_sceneitem_get_source(it);
				const char *n = src ? obs_source_get_name(src) : nullptr;
				if (n && *c->name == n && is_plugin_card_source(src, *c->dir)) {
					obs_sceneitem_addref(it);
					c->items.emplace_back(it);
				}
				return true;
			},
			&ctx);
		for (OBSSceneItemAutoRelease &it : ctx.items)
			out.push_back({OBSSceneAutoRelease(obs_scene_get_ref(scene)), std::move(it)});
	}
	return out;
}

// Calls fn once for our own card source if it lies in a scene/group — source names are
// unique, all copies share the same source.
template<typename Fn> void with_placed_card_source(const std::string &name, Fn &&fn)
{
	const std::vector<CardItem> items = find_card_items(name, textbox_html::cards_dir());
	if (!items.empty())
		fn(obs_sceneitem_get_source(items.front().item));
}

// Self-heal older sources without "Listen for events", otherwise the live push
// (javascript_event) stays a no-op. obs_source_update reloads the source.
void ensure_events_listen(obs_source_t *src, const std::string &name)
{
	OBSDataAutoRelease sd = obs_source_get_settings(src);
	if (sd && !obs_data_get_bool(sd, "events_listen")) {
		obs_data_set_bool(sd, "events_listen", true);
		obs_source_update(src, sd);
		blog(LOG_INFO, "[textbox] events_listen enabled for '%s'", name.c_str());
	}
}

} // namespace

// Earlier versions had their own v1 name prefix; it is identical to today's name, so a
// second lookup finds nothing new.
std::string source_name(const std::string &card_id)
{
	return "Textbox " + card_id;
}

OBSDataAutoRelease make_settings(const std::string &local_file)
{
	OBSDataAutoRelease settings = obs_data_create();

	obs_data_set_bool(settings, "is_local_file", true);
	obs_data_set_string(settings, "local_file", local_file.c_str());
	obs_data_set_int(settings, "width", kTextboxCardWidth);
	obs_data_set_int(settings, "height", kBrowserCardHeight);
	obs_data_set_int(settings, "fps", kBrowserFps);
	// "Listen for events" — without this setting the javascript_event proc is a no-op and
	// live pushes never reach the render.
	obs_data_set_bool(settings, "events_listen", true);
	// IMPORTANT: do not set a "shutdown" setting — obs-browser interprets shutdown:true
	// as "CEF source paused" → black box. Default (not set / false) = the source starts
	// and renders.

	return settings;
}

// Creates the card browser source in the active scene or updates it live. make_visible:
// only the explicit "To scene" click shows an existing item; otherwise the user's
// visibility stays untouched (newly created items are visible).
bool send_to_current_scene(const TextboxCard &card, const TextboxSettings &settings, bool make_visible)
{
#ifdef ENABLE_FRONTEND_API
	OBSSourceAutoRelease scene_src = obs_frontend_get_current_scene();
	if (!scene_src) {
		blog(LOG_WARNING, "[textbox] No current scene available");
		return false;
	}

	obs_scene_t *scene = obs_scene_from_source(scene_src);
	if (!scene)
		return false;

	const std::string name = source_name(card.id);
	const std::string dir = textbox_html::cards_dir();
	const char *scene_name = obs_source_get_name(scene_src);
	// Recursive: an item in a group of the scene counts as present, otherwise a second
	// copy would be added next to it.
	if (obs_sceneitem_t *item = obs_scene_find_source_recursive(scene, name.c_str())) {
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!is_plugin_card_source(src, dir)) {
			blog(LOG_WARNING, "[textbox] '%s' in scene '%s' is not a Textbox source; left unchanged",
			     name.c_str(), scene_name ? scene_name : "");
			return false;
		}
		// Only show on an explicit "To scene" — items hidden by the user stay hidden on
		// automatic paths.
		if (make_visible)
			obs_sceneitem_set_visible(item, true);
		ensure_events_listen(src, name);
		std::string html_path;
		if (textbox_html::write_card(card, html_path, settings))
			tb_log("HTML written: " + html_path);
		textbox_html::push_update(src, card, false, settings, dir);
		blog(LOG_INFO, "[textbox] Sending card '%s' to scene '%s'", name.c_str(), scene_name ? scene_name : "");
		return true;
	}

	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML written: " + html_path);

	// If the source already lies in another scene, add the same source: a second
	// obs_source_create would get the name "Textbox X 2", which the plugin never finds
	// again.
	OBSSourceAutoRelease src = obs_get_source_by_name(name.c_str());
	const bool reused = src != nullptr;
	if (src && !is_plugin_card_source(src, dir)) {
		blog(LOG_WARNING, "[textbox] Source name '%s' belongs to another source; nothing created",
		     name.c_str());
		return false;
	}
	if (!src) {
		OBSDataAutoRelease bs_settings = make_settings(html_path);
		src = obs_source_create(kBrowserSourceId, name.c_str(), bs_settings, nullptr);
		if (!src)
			return false;
		blog(LOG_INFO, "[textbox] Browser source created: %s (%s)", name.c_str(), html_path.c_str());
	}

	obs_sceneitem_t *item = obs_scene_add(scene, src);
	if (!item)
		return false;
	// Crash/disk restores deliver items with enabled=false; a newly sent item should be
	// visible.
	obs_sceneitem_set_visible(item, true);
	// A freshly created browser source reports 0x0 until CEF renders the first frame —
	// then use the configured size for centering.
	std::uint32_t w = obs_source_get_width(src);
	std::uint32_t h = obs_source_get_height(src);
	if (w == 0 || h == 0) {
		OBSDataAutoRelease sd = obs_source_get_settings(src);
		w = static_cast<std::uint32_t>(std::max<long long>(0, obs_data_get_int(sd, "width")));
		h = static_cast<std::uint32_t>(std::max<long long>(0, obs_data_get_int(sd, "height")));
	}
	struct obs_video_info ovi;
	if (obs_get_video_info(&ovi)) {
		const auto [x, y] = textbox_html::centered_pos(ovi.base_width, ovi.base_height, w, h);
		const struct vec2 pos = {x, y};
		obs_sceneitem_set_pos(item, &pos);
	}
	if (reused) {
		ensure_events_listen(src, name);
		textbox_html::push_update(src, card, false, settings, dir);
	}

	blog(LOG_INFO, "[textbox] Sending card '%s' to scene '%s'", name.c_str(), scene_name ? scene_name : "");
	return true;
#else
	(void)card;
	(void)settings;
	(void)make_visible;
	return false;
#endif
}

// Updates or clears the card in all scenes where its source exists.
void update_everywhere(const TextboxCard &card, bool clear, const TextboxSettings &settings)
{
	TextboxCard disk_card = card;
	if (clear) {
		disk_card.zeile1.clear();
		disk_card.zeile2.clear();
		disk_card.zeile3.clear();
		// Clear rows too — effective_rows() prefers rows, otherwise the disk HTML keeps
		// the text and shows it again after every reload.
		disk_card.rows.clear();
	}

	std::string html_path;
	if (textbox_html::write_card(disk_card, html_path, settings)) {
		tb_log("HTML written: " + html_path);
	}

	const std::string dir = textbox_html::cards_dir();
	with_placed_card_source(source_name(card.id),
				[&](obs_source_t *src) { textbox_html::push_update(src, card, clear, settings, dir); });
}

// Pushes card data (CSS vars + event) into all scenes with the source.
void push_all_scenes(const TextboxCard &card, const TextboxSettings &settings)
{
	// Push text/color changes live into all scenes without a reload.
	const std::string name = source_name(card.id);
	const std::string dir = textbox_html::cards_dir();
	with_placed_card_source(name, [&](obs_source_t *src) {
		ensure_events_listen(src, name);
		textbox_html::push_update(src, card, false, settings, dir);
		tb_log("Live push for '" + name + "'");
	});
}

// Like push_all_scenes, but without the events_listen heal: runs on every keystroke, and
// the heal would reload the browser source via obs_source_update.
void push_live(const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string dir = textbox_html::cards_dir();
	with_placed_card_source(source_name(card.id),
				[&](obs_source_t *src) { textbox_html::push_update(src, card, false, settings, dir); });
}

// Triggers a reload of the browser sources in all scenes (newly injected HTML).
void reload_everywhere(const TextboxCard &card, const TextboxSettings &settings)
{
	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings)) {
		tb_log("HTML written (template reload): " + html_path);
	}

	const std::string name = source_name(card.id);
	int reloaded = 0;
	with_placed_card_source(name, [&](obs_source_t *src) {
		ensure_events_listen(src, name);
		if (textbox_html::reload_browser_source(src))
			++reloaded;
	});
	// Cards without a scene source (never "To scene") only get the HTML file — no "0
	// browser source(s)" entry in the OBS log (it looks like a startup error: reload
	// before the scene collection is loaded).
	blog(reloaded > 0 ? LOG_INFO : LOG_DEBUG, "[textbox] Template reload for '%s': %d browser source(s)",
	     name.c_str(), reloaded);
}

namespace {

// Save the placement of an item (scene, transform, crop, visibility, layer).
SourcePlacement capture_placement(obs_scene_t *scene, obs_sceneitem_t *item)
{
	SourcePlacement p;
	const char *sn = obs_source_get_name(obs_scene_get_source(scene));
	p.scene_name = sn ? sn : "";
	obs_sceneitem_get_info2(item, &p.info);
	obs_sceneitem_get_crop(item, &p.crop);
	p.visible = obs_sceneitem_visible(item);
	struct OrderCtx {
		obs_sceneitem_t *target;
		int index;
		int found;
	} ctx{item, 0, -1};
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *it, void *param) {
			auto *c = static_cast<OrderCtx *>(param);
			if (it == c->target) {
				c->found = c->index;
				return false;
			}
			++c->index;
			return true;
		},
		&ctx);
	p.order = ctx.found;
	return p;
}

} // namespace

// Removes the card source from all scenes; returns the previous placements (for undo —
// the source can then be recreated in place).
std::vector<SourcePlacement> remove_everywhere(const std::string &card_id)
{
	const std::string name = source_name(card_id);
	blog(LOG_INFO, "[textbox] Removing source '%s' from all scenes", name.c_str());

	// Save all placements first, then remove: every removal shifts the layer indices of
	// further copies in the same scene. Our own item refs (find_card_items) keep the
	// items valid until after the removal.
	std::vector<CardItem> items = find_card_items(name, textbox_html::cards_dir());
	std::vector<SourcePlacement> placements;
	placements.reserve(items.size());
	for (const CardItem &ci : items)
		placements.push_back(capture_placement(ci.scene, ci.item));
	for (const CardItem &ci : items)
		obs_sceneitem_remove(ci.item);
	return placements;
}

// Recreates the card source in the saved scenes with the saved placement.
int restore_source(const TextboxCard &card, const TextboxSettings &settings,
		   const std::vector<SourcePlacement> &placements, bool replace_existing)
{
	if (placements.empty())
		return 0;
	const std::string name = source_name(card.id);
	const std::string dir = textbox_html::cards_dir();
	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML written: " + html_path);

	// Reuse an existing (orphaned) own source with the same name instead of a duplicate;
	// a foreign source with this name stays untouched.
	OBSSourceAutoRelease src = obs_get_source_by_name(name.c_str());
	if (src && !is_plugin_card_source(src, dir))
		return 0;
	if (!src) {
		src = obs_source_create(kBrowserSourceId, name.c_str(), make_settings(html_path), nullptr);
	} else if (!html_path.empty()) {
		// Reused in the rename fallback: point it at this card's HTML.
		OBSDataAutoRelease sd = obs_source_get_settings(src);
		const char *cur = sd ? obs_data_get_string(sd, "local_file") : "";
		if (html_path != (cur ? cur : "")) {
			OBSDataAutoRelease upd = obs_data_create();
			obs_data_set_string(upd, "local_file", html_path.c_str());
			obs_source_update(src, upd);
		}
	}
	if (!src)
		return 0;

	// Only skip scenes where the source already was BEFORE the restore — several saved
	// copies in the same scene all come back. In the rename fallback the existing source
	// is a leftover: its item in a target scene has to go, otherwise the card's copy
	// would be lost.
	std::set<std::string> target_scenes;
	for (const SourcePlacement &p : placements)
		target_scenes.insert(p.scene_name);
	std::set<std::string> already;
	for (const CardItem &ci : find_card_items(name, dir)) {
		const char *sn = obs_source_get_name(obs_scene_get_source(ci.scene));
		const std::string scene_name = sn ? sn : "";
		if (replace_existing && target_scenes.count(scene_name)) {
			obs_sceneitem_remove(ci.item);
			blog(LOG_INFO, "[textbox] Replaced leftover '%s' in scene '%s'", name.c_str(),
			     scene_name.c_str());
			continue;
		}
		already.insert(scene_name);
	}
	// Insert per scene in ascending layer order, then the saved indices are right even
	// with several copies.
	std::vector<SourcePlacement> sorted = placements;
	std::stable_sort(sorted.begin(), sorted.end(), [](const SourcePlacement &a, const SourcePlacement &b) {
		return a.scene_name != b.scene_name ? a.scene_name < b.scene_name : a.order < b.order;
	});

	int restored = 0;
	for (const SourcePlacement &p : sorted) {
		if (already.count(p.scene_name))
			continue;
		// Scene or group: obs_get_scene_by_name does not find groups.
		OBSSourceAutoRelease scene_src = obs_get_source_by_name(p.scene_name.c_str());
		obs_scene_t *scene = scene_src ? obs_group_or_scene_from_source(scene_src) : nullptr;
		if (!scene)
			continue;
		if (obs_sceneitem_t *item = obs_scene_add(scene, src)) {
			obs_sceneitem_set_info2(item, &p.info);
			obs_sceneitem_set_crop(item, &p.crop);
			obs_sceneitem_set_visible(item, p.visible);
			if (p.order >= 0)
				obs_sceneitem_set_order_position(item, p.order);
			++restored;
			blog(LOG_INFO, "[textbox] Restored source '%s' in scene '%s'", name.c_str(),
			     p.scene_name.c_str());
		}
	}
	if (restored > 0)
		textbox_html::push_update(src, card, false, settings, dir);
	return restored;
}

// Renames the existing card source (scene items keep their transform/filters).
bool rename_source(const std::string &old_id, const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string old_name = source_name(old_id);
	const std::string new_name = source_name(card.id);
	OBSSourceAutoRelease src = obs_get_source_by_name(old_name.c_str());
	if (!src || !is_plugin_card_source(src, textbox_html::cards_dir()))
		return false;
	if (OBSSourceAutoRelease clash = obs_get_source_by_name(new_name.c_str())) {
		blog(LOG_WARNING, "[textbox] Cannot rename '%s' -> '%s': name taken", old_name.c_str(),
		     new_name.c_str());
		return false;
	}
	obs_source_set_name(src, new_name.c_str());

	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML written: " + html_path);
	if (!html_path.empty()) {
		OBSDataAutoRelease upd = obs_data_create();
		obs_data_set_string(upd, "local_file", html_path.c_str());
		obs_source_update(src, upd); // loads the new file (browser reload)
	}
	blog(LOG_INFO, "[textbox] Renamed source '%s' to '%s' (scene items kept)", old_name.c_str(), new_name.c_str());
	return true;
}

// true if our own card source lies in any scene or group.
bool source_exists(const std::string &card_id)
{
	return !find_card_items(source_name(card_id), textbox_html::cards_dir()).empty();
}

bool name_taken_by_foreign(const std::string &card_id)
{
	OBSSourceAutoRelease src = obs_get_source_by_name(source_name(card_id).c_str());
	return src && !is_plugin_card_source(src, textbox_html::cards_dir());
}

std::vector<SourcePlacement> current_placements(const std::string &card_id)
{
	std::vector<SourcePlacement> out;
	for (const CardItem &ci : find_card_items(source_name(card_id), textbox_html::cards_dir()))
		out.push_back(capture_placement(ci.scene, ci.item));
	return out;
}

TextboxScenePlacement to_record(const SourcePlacement &p)
{
	TextboxScenePlacement r;
	r.scene = p.scene_name;
	r.pos_x = p.info.pos.x;
	r.pos_y = p.info.pos.y;
	r.rot = p.info.rot;
	r.scale_x = p.info.scale.x;
	r.scale_y = p.info.scale.y;
	r.alignment = p.info.alignment;
	r.bounds_type = static_cast<int>(p.info.bounds_type);
	r.bounds_alignment = p.info.bounds_alignment;
	r.bounds_x = p.info.bounds.x;
	r.bounds_y = p.info.bounds.y;
	r.crop_to_bounds = p.info.crop_to_bounds;
	r.crop_left = p.crop.left;
	r.crop_top = p.crop.top;
	r.crop_right = p.crop.right;
	r.crop_bottom = p.crop.bottom;
	r.visible = p.visible;
	r.order = p.order;
	return r;
}

SourcePlacement from_record(const TextboxScenePlacement &r)
{
	SourcePlacement p;
	p.scene_name = r.scene;
	p.info.pos.x = static_cast<float>(r.pos_x);
	p.info.pos.y = static_cast<float>(r.pos_y);
	p.info.rot = static_cast<float>(r.rot);
	p.info.scale.x = static_cast<float>(r.scale_x);
	p.info.scale.y = static_cast<float>(r.scale_y);
	p.info.alignment = r.alignment;
	p.info.bounds_type = static_cast<obs_bounds_type>(r.bounds_type);
	p.info.bounds_alignment = r.bounds_alignment;
	p.info.bounds.x = static_cast<float>(r.bounds_x);
	p.info.bounds.y = static_cast<float>(r.bounds_y);
	p.info.crop_to_bounds = r.crop_to_bounds;
	p.crop.left = r.crop_left;
	p.crop.top = r.crop_top;
	p.crop.right = r.crop_right;
	p.crop.bottom = r.crop_bottom;
	p.visible = r.visible;
	p.order = r.order;
	return p;
}

bool scene_exists(const std::string &scene_name)
{
	OBSSourceAutoRelease src = obs_get_source_by_name(scene_name.c_str());
	return src && obs_group_or_scene_from_source(src) != nullptr;
}

std::vector<std::string> scenes_with_card(const std::string &card_id)
{
	std::vector<std::string> out;
	for (const CardItem &ci : find_card_items(source_name(card_id), textbox_html::cards_dir())) {
		const char *sn = obs_source_get_name(obs_scene_get_source(ci.scene));
		out.emplace_back(sn ? sn : "");
	}
	return out;
}

std::string card_id_from_source_name(const char *name)
{
	const std::string prefix = source_name("");
	if (!name || std::strncmp(name, prefix.c_str(), prefix.size()) != 0 || !name[prefix.size()])
		return {};
	return std::string(name + prefix.size());
}

std::string current_collection()
{
#ifdef ENABLE_FRONTEND_API
	char *name = obs_frontend_get_current_scene_collection();
	std::string out = name ? name : "";
	bfree(name);
	return out;
#else
	return {};
#endif
}

} // namespace textbox_scene
