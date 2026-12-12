/*
 * textbox-dock-scene.cpp — scene sync of the dock: live push while typing,
 * start/collection heal via the frontend event, reconciling all card sources
 * after undo, quick profile and restore.
 */

#include "textbox-dock.hpp"
#include "textbox-dock-helpers.hpp"
#include "textbox-html.hpp"
#include "textbox-scene.hpp"

#include <obs.h>

#include <QMetaObject>

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#endif

#include <algorithm>
#include <cstring>

namespace tb::ui {

// Pushes the current card data live into the browser via push_update (CSS vars + event).
// Deliberately not textbox_scene::push_all_scenes: that additionally heals events_listen
// via obs_source_update (the browser source reloads) — this runs on every keystroke.
void push_card_live(const TextboxCard &card, const TextboxSettings &settings)
{
	textbox_scene::push_live(card, settings);
}

} // namespace tb::ui

#ifdef ENABLE_FRONTEND_API
// Frontend event: one-time heal + template reload once the scene collection is loaded
// (FINISHED_LOADING) or after the scene collection changed. NO heal on scene change: that
// would have filled every newly opened scene with all card sources, brought back deleted
// sources and shown hidden items again.
void textbox_self_heal_event(obs_frontend_event event, void *data)
{
	auto *dock = static_cast<TextboxDock *>(data);
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		if (dock) {
			dock->frontend_loaded_ = true;
			dock->ensure_card_sources();
			dock->start_scene_tracking();
			dock->show_startup_warning();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
		// Saved placements belong to the old collection.
		if (dock) {
			dock->removed_placements_.clear();
			dock->stop_scene_tracking();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
		if (dock)
			dock->stop_scene_tracking();
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_RENAMED:
		// The collection's records move along with the new name.
		if (dock && !dock->record_collection_.empty()) {
			const std::string renamed = textbox_scene::current_collection();
			if (scene_record_rename_collection(dock->state_, dock->record_collection_, renamed))
				dock->save_state();
			if (!renamed.empty())
				dock->record_collection_ = renamed;
		}
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		// Last event with a living frontend API: save pending changes and unregister the
		// callback now (in the destructor the API would already be gone -> "Tried to call
		// obs_frontend_remove_event_callback with no callbacks!"). The records are
		// already in place: OBS saves the collection before this event.
		if (dock) {
			dock->stop_scene_tracking();
			dock->flush_pending_save();
			dock->remove_frontend_callback();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		// At startup the event may come before FINISHED_LOADING — there FINISHED_LOADING
		// heals once; afterwards only real collection changes.
		if (dock && dock->frontend_loaded_) {
			dock->ensure_card_sources();
			dock->start_scene_tracking();
		}
		break;
	default:
		break;
	}
}
#endif

void TextboxDock::ensure_card_sources()
{
	// Regenerate the card HTML from state + templates and reload the existing browser
	// sources (incl. events_listen heal). Visibility stays untouched. Only what the scene
	// record says was in this collection and is now missing is created again; without a
	// record (never placed, first start with this version) the scene collection is the
	// truth.
	const std::string collection = textbox_scene::current_collection();
	for (const auto &card : state_.cards) {
		if (cancel_ && *cancel_)
			break;
		recreate_missing_source(card, collection);
		textbox_scene::reload_everywhere(card, state_.settings);
	}
}

void TextboxDock::recreate_missing_source(const TextboxCard &card, const std::string &collection)
{
	const auto per_card = state_.scene_records.find(card.id);
	if (collection.empty() || per_card == state_.scene_records.end())
		return;
	const auto recorded = per_card->second.find(collection);
	if (recorded == per_card->second.end())
		return;
	const std::vector<std::string> placed = textbox_scene::scenes_with_card(card.id);
	const auto todo = scene_placements_to_recreate(
		recorded->second, [](const std::string &scene) { return textbox_scene::scene_exists(scene); },
		[&placed](const std::string &scene) {
			return std::find(placed.begin(), placed.end(), scene) != placed.end();
		});
	if (todo.empty())
		return;
	// Foreign source with the same name: never touch it, and do not create one next to it
	// either.
	if (textbox_scene::name_taken_by_foreign(card.id)) {
		blog(LOG_WARNING, "[textbox] Source '%s' missing; name belongs to another source, not created",
		     textbox_scene::source_name(card.id).c_str());
		return;
	}
	std::vector<textbox_scene::SourcePlacement> placements;
	for (const auto &r : todo)
		placements.push_back(textbox_scene::from_record(r));
	const int restored = textbox_scene::restore_source(card, state_.settings, placements);
	blog(LOG_INFO, "[textbox] Source '%s' was missing when loading '%s': %d scene item(s) recreated",
	     textbox_scene::source_name(card.id).c_str(), collection.c_str(), restored);
}

void TextboxDock::record_card_scenes(const std::string &card_id)
{
	if (!scene_tracking_ || record_collection_.empty())
		return;
	bool changed = false;
	if (!state_.find(card_id)) {
		changed = scene_record_forget(state_, card_id);
	} else {
		std::vector<TextboxScenePlacement> now;
		for (const auto &p : textbox_scene::current_placements(card_id))
			now.push_back(textbox_scene::to_record(p));
		changed = scene_record_set(state_, card_id, record_collection_, now);
	}
	if (changed)
		save_state();
}

void TextboxDock::record_all_card_scenes()
{
	if (!scene_tracking_ || record_collection_.empty())
		return;
	bool changed = scene_records_prune(state_);
	for (const auto &card : state_.cards) {
		std::vector<TextboxScenePlacement> now;
		for (const auto &p : textbox_scene::current_placements(card.id))
			now.push_back(textbox_scene::to_record(p));
		changed = scene_record_set(state_, card.id, record_collection_, now) || changed;
	}
	if (changed)
		save_state();
}

void TextboxDock::start_scene_tracking()
{
	stop_scene_tracking();
	record_collection_ = textbox_scene::current_collection();
	if (record_collection_.empty())
		return;
	obs_enum_scenes(
		[](void *param, obs_source_t *src) {
			static_cast<TextboxDock *>(param)->watch_scene(src);
			return true;
		},
		this);
	scene_tracking_ = true;
	// Record the state directly after loading (incl. sources that were just recreated).
	record_all_card_scenes();
}

void TextboxDock::stop_scene_tracking()
{
	scene_tracking_ = false;
	for (const OBSWeakSourceAutoRelease &weak : watched_scenes_) {
		OBSSourceAutoRelease src = obs_weak_source_get_source(weak);
		if (src)
			signal_handler_disconnect(obs_source_get_signal_handler(src), "item_remove",
						  &TextboxDock::on_scene_item_removed, this);
	}
	watched_scenes_.clear();
}

void TextboxDock::watch_scene(obs_source_t *scene_src)
{
	if (!scene_src || !obs_group_or_scene_from_source(scene_src))
		return;
	for (const OBSWeakSourceAutoRelease &weak : watched_scenes_) {
		if (obs_weak_source_references_source(weak, scene_src))
			return;
	}
	signal_handler_connect(obs_source_get_signal_handler(scene_src), "item_remove",
			       &TextboxDock::on_scene_item_removed, this);
	watched_scenes_.emplace_back(obs_source_get_weak_source(scene_src));
}

// Item removed from a scene/group — the user (or the plugin itself) removed it while the
// collection was loaded: the record follows the actual state in the next event loop. Can
// come from any thread.
void TextboxDock::on_scene_item_removed(void *data, calldata_t *cd)
{
	auto *dock = static_cast<TextboxDock *>(data);
	if (!dock || !dock->scene_tracking_)
		return;
	auto *item = static_cast<obs_sceneitem_t *>(calldata_ptr(cd, "item"));
	obs_source_t *src = item ? obs_sceneitem_get_source(item) : nullptr;
	const std::string card_id = textbox_scene::card_id_from_source_name(src ? obs_source_get_name(src) : nullptr);
	if (card_id.empty())
		return;
	QMetaObject::invokeMethod(dock, [dock, card_id]() { dock->record_card_scenes(card_id); }, Qt::QueuedConnection);
}

// New scene or group (created or duplicated by the user): watch it too.
void TextboxDock::on_source_created(void *data, calldata_t *cd)
{
	auto *dock = static_cast<TextboxDock *>(data);
	auto *src = static_cast<obs_source_t *>(calldata_ptr(cd, "source"));
	if (!dock || !dock->scene_tracking_ || !src || !obs_group_or_scene_from_source(src))
		return;
	OBSWeakSourceAutoRelease weak_ref = obs_source_get_weak_source(src);
	auto weak = std::make_shared<OBSWeakSourceAutoRelease>(std::move(weak_ref));
	QMetaObject::invokeMethod(
		dock,
		[dock, weak]() {
			OBSSourceAutoRelease strong = obs_weak_source_get_source(*weak);
			if (strong && dock->scene_tracking_)
				dock->watch_scene(strong);
		},
		Qt::QueuedConnection);
}

// OBS saves the collection (periodically and before exit/switch): take the transform,
// visibility and layer of the card items into the record.
void TextboxDock::on_frontend_save(obs_data_t *, bool saving, void *data)
{
	auto *dock = static_cast<TextboxDock *>(data);
	if (saving && dock)
		dock->record_all_card_scenes();
}

void TextboxDock::sync_all_cards_live(const std::vector<std::string> &previous_ids)
{
	auto was_present = [&previous_ids](const std::string &id) {
		return std::find(previous_ids.begin(), previous_ids.end(), id) != previous_ids.end();
	};
	for (std::size_t i = 0; i < previous_ids.size(); ++i) {
		if (cancel_ && *cancel_)
			return;
		const std::string &old_id = previous_ids[i];
		if (state_.find(old_id))
			continue;
		// Undo of an ID rename: the same list position now holds an ID without a source
		// -> rename the existing source instead of deleting + recreating (scene items
		// keep transform/filters/crop).
		if (i < state_.cards.size()) {
			const TextboxCard &nc = state_.cards[i];
			if (!was_present(nc.id) && !textbox_scene::source_exists(nc.id) &&
			    textbox_scene::source_exists(old_id) &&
			    textbox_scene::rename_source(old_id, nc, state_.settings))
				continue;
		}
		auto placements = textbox_scene::remove_everywhere(old_id);
		if (!placements.empty())
			removed_placements_[old_id] = std::move(placements);
		scene_record_forget(state_, old_id); // removed via the plugin
	}
	for (const auto &card : state_.cards) {
		if (cancel_ && *cancel_)
			return;
		// After undoing a delete the browser source no longer exists — update_everywhere
		// would never recreate it. It is only recreated if the card had one before (saved
		// placement) and has text — then where it was. Empty cards get no source. A
		// cleared card still had its scene item: it comes back at the same place,
		// write_card/push_update write it empty.
		if (!textbox_scene::source_exists(card.id)) {
			auto it = removed_placements_.find(card.id);
			if (it != removed_placements_.end() && card_rows_have_text(card) &&
			    textbox_scene::restore_source(card, state_.settings, it->second) > 0) {
				removed_placements_.erase(it);
				continue;
			}
		}
		// Source exists: update live; otherwise only write the card HTML.
		textbox_scene::update_everywhere(card, false, state_.settings);
	}
	record_all_card_scenes();
}

void TextboxDock::register_frontend_callbacks()
{
	// Self-healing via the frontend event (load scenes after the dock is built).
#ifdef ENABLE_FRONTEND_API
	obs_frontend_add_event_callback(&textbox_self_heal_event, this);
	frontend_cb_added_ = true;
	obs_frontend_add_save_callback(&TextboxDock::on_frontend_save, this);
	signal_handler_connect(obs_get_signal_handler(), "source_create", &TextboxDock::on_source_created, this);
	scene_signals_added_ = true;
#endif
}

void TextboxDock::remove_frontend_callback()
{
#ifdef ENABLE_FRONTEND_API
	stop_scene_tracking();
	if (scene_signals_added_) {
		scene_signals_added_ = false;
		signal_handler_disconnect(obs_get_signal_handler(), "source_create", &TextboxDock::on_source_created,
					  this);
		obs_frontend_remove_save_callback(&TextboxDock::on_frontend_save, this);
	}
	if (frontend_cb_added_) {
		frontend_cb_added_ = false;
		obs_frontend_remove_event_callback(&textbox_self_heal_event, this);
	}
#endif
}
