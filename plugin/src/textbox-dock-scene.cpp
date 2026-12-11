/*
 * textbox-dock-scene.cpp — Szenen-Sync des Docks: Live-Push beim Tippen,
 * Start-/Sammlungs-Heal über das Frontend-Event, Abgleich aller Karten-Quellen
 * nach Undo, Schnellprofil und Restore.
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

// Schiebt die aktuellen Kartendaten per push_update (CSS-Vars + Event) live in den
// Browser. Bewusst nicht textbox_scene::push_all_scenes: das heilt zusaetzlich
// events_listen per obs_source_update (Browser-Quelle laedt neu) — hier laeuft
// jeder Tastendruck.
void push_card_live(const TextboxCard &card, const TextboxSettings &settings)
{
	textbox_scene::push_live(card, settings);
}

} // namespace tb::ui

#ifdef ENABLE_FRONTEND_API
// Frontend-Event: einmaliger Heal + Template-Reload, sobald die Szenensammlung
// geladen ist (FINISHED_LOADING) bzw. nach einem Wechsel der Szenensammlung.
// KEIN Heal bei Szenenwechsel: der hätte jede neu geöffnete Szene mit allen
// Karten-Quellen gefüllt, gelöschte Quellen zurückgeholt und ausgeblendete
// Items wieder eingeblendet.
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
		// Gesicherte Platzierungen gehören zur alten Sammlung.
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
		// Die Records der Sammlung gehen mit dem neuen Namen mit.
		if (dock && !dock->record_collection_.empty()) {
			const std::string renamed = textbox_scene::current_collection();
			if (scene_record_rename_collection(dock->state_, dock->record_collection_, renamed))
				dock->save_state();
			if (!renamed.empty())
				dock->record_collection_ = renamed;
		}
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		// Letztes Event mit lebender Frontend-API: offene Änderungen sichern und
		// den Callback jetzt abmelden (im Destruktor wäre die API schon weg ->
		// "Tried to call obs_frontend_remove_event_callback with no callbacks!").
		// Die Records stehen schon: OBS speichert die Sammlung vor diesem Event.
		if (dock) {
			dock->stop_scene_tracking();
			dock->flush_pending_save();
			dock->remove_frontend_callback();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		// Beim Start kommt das Event ggf. vor FINISHED_LOADING — dort heilt
		// FINISHED_LOADING einmal; danach nur echte Sammlungswechsel.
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
	// Karten-HTML aus Zustand + Vorlagen neu erzeugen und die
	// vorhandenen Browser-Quellen neu laden (inkl. events_listen-Heal). Sichtbarkeit
	// bleibt unangetastet. Neu angelegt wird nur, was laut Szenen-Record in dieser
	// Sammlung lag und jetzt fehlt; ohne Record (nie platziert, Erststart mit dieser
	// Version) ist die Szenensammlung die Wahrheit.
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
	// Gleichnamige fremde Quelle: nie anfassen, auch nicht daneben anlegen.
	if (textbox_scene::name_taken_by_foreign(card.id)) {
		blog(LOG_WARNING, "[textbox] Quelle '%s' fehlt, Name gehört einer fremden Quelle: nicht angelegt",
		     textbox_scene::source_name(card.id).c_str());
		return;
	}
	std::vector<textbox_scene::SourcePlacement> placements;
	for (const auto &r : todo)
		placements.push_back(textbox_scene::from_record(r));
	const int restored = textbox_scene::restore_source(card, state_.settings, placements);
	blog(LOG_INFO, "[textbox] Quelle '%s' fehlte beim Laden von '%s': %d Szenen-Item(s) wieder angelegt",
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
	// Stand direkt nach dem Laden (inkl. eben wieder angelegter Quellen) festhalten.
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

// Item aus einer Szene/Gruppe entfernt — der Nutzer (oder das Plugin selbst) hat es
// entfernt, waehrend die Sammlung geladen war: der Record folgt im naechsten
// Event-Loop dem tatsaechlichen Stand. Kann aus jedem Thread kommen.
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

// Neue Szene oder Gruppe (vom Nutzer angelegt, dupliziert): ebenfalls beobachten.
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

// OBS speichert die Sammlung (laufend und vor dem Beenden/Wechseln): Transform,
// Sichtbarkeit und Ebene der Karten-Items in den Record uebernehmen.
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
		// Undo einer ID-Umbenennung: an derselben Listenposition steht jetzt eine
		// ID ohne Quelle -> vorhandene Quelle umbenennen statt löschen + neu
		// anlegen (Szenen-Items behalten Transform/Filter/Crop).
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
		scene_record_forget(state_, old_id); // ueber das Plugin entfernt
	}
	for (const auto &card : state_.cards) {
		if (cancel_ && *cancel_)
			return;
		// Nach Undo eines Löschens existiert die Browser-Quelle nicht
		// mehr — update_everywhere würde sie nie reanlegen. Neu angelegt wird
		// sie nur, wenn die Karte vorher eine hatte (gesicherte Platzierung) und
		// Text hat — dann dort, wo sie war. Leere Karten bekommen keine Quelle.
		// Eine geleerte Karte (cleared) hatte ihr Szenen-Item noch: es kommt an
		// derselben Stelle zurueck, write_card/push_update schreiben es leer.
		if (!textbox_scene::source_exists(card.id)) {
			auto it = removed_placements_.find(card.id);
			if (it != removed_placements_.end() && card_rows_have_text(card) &&
			    textbox_scene::restore_source(card, state_.settings, it->second) > 0) {
				removed_placements_.erase(it);
				continue;
			}
		}
		// Quelle vorhanden: live aktualisieren; sonst nur die Karten-HTML schreiben.
		textbox_scene::update_everywhere(card, false, state_.settings);
	}
	record_all_card_scenes();
}

void TextboxDock::register_frontend_callbacks()
{
	// Self-healing via Frontend-Event (Szenen nach Dock-Aufbau laden).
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
