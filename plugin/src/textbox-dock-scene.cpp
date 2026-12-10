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

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#endif

#include <algorithm>
#include <cstring>

namespace {
// Karte hat mindestens eine nicht-leere Zeile (gleiche Prüfung wie der Start-Heal).
bool card_has_any_text(const TextboxCard &card)
{
	for (const auto &r : effective_rows(card))
		if (!r.value.empty())
			return true;
	return false;
}
} // namespace

namespace tb::ui {

// Durchsucht alle Szenen nach einer Browser-Source zur Karten-ID und schiebt
// die aktuellen Kartendaten per push_update (CSS-Vars + Event) live in den Browser.
// Bewusst nicht textbox_scene::push_all_scenes: das heilt zusaetzlich events_listen
// per obs_source_update (Browser-Quelle laedt neu) — hier laeuft jeder Tastendruck.
void push_card_live(const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string name = textbox_scene::source_name(card.id);
	const std::string legacy_name = "Textbox " + card.id;
	std::vector<obs_scene_t *> scenes;
	auto cb = [](void *param, obs_source_t *source) -> bool {
		if (source && obs_source_is_scene(source)) {
			auto *list = static_cast<std::vector<obs_scene_t *> *>(param);
			if (obs_scene_t *sc = obs_scene_from_source(source))
				list->push_back(sc);
		}
		return true;
	};
	obs_enum_sources(cb, &scenes);
	if (scenes.empty())
		obs_enum_scenes(cb, &scenes);

	const std::string dir = textbox_html::cards_dir();
	for (obs_scene_t *scene : scenes) {
		obs_sceneitem_t *item = obs_scene_find_source(scene, name.c_str());
		if (!item)
			item = obs_scene_find_source(scene, legacy_name.c_str());
		if (!item)
			continue;
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!src)
			continue;
		const char *id = obs_source_get_unversioned_id(src);
		if (!id)
			id = obs_source_get_id(src);
		if (!id || std::strcmp(id, "browser_source") != 0)
			continue;
		textbox_html::push_update(src, card, false, settings, dir);
	}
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
			dock->show_startup_warning();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
		// Gesicherte Platzierungen gehören zur alten Sammlung.
		if (dock)
			dock->removed_placements_.clear();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		// Letztes Event mit lebender Frontend-API: offene Änderungen sichern und
		// den Callback jetzt abmelden (im Destruktor wäre die API schon weg ->
		// "Tried to call obs_frontend_remove_event_callback with no callbacks!").
		if (dock) {
			dock->flush_pending_save();
			dock->remove_frontend_callback();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		// Beim Start kommt das Event ggf. vor FINISHED_LOADING — dort heilt
		// FINISHED_LOADING einmal; danach nur echte Sammlungswechsel.
		if (dock && dock->frontend_loaded_)
			dock->ensure_card_sources();
		break;
	default:
		break;
	}
}
#endif

void TextboxDock::ensure_card_sources()
{
	// Karten-HTML aus Zustand + Vorlagen neu erzeugen und die
	// vorhandenen Browser-Quellen neu laden (inkl. events_listen-Heal). Legt
	// KEINE Quellen an und ändert keine Sichtbarkeit: die Szenensammlung ist die
	// Wahrheit darüber, wo (und ob) eine Karten-Quelle platziert ist.
	for (const auto &card : state_.cards) {
		if (cancel_ && *cancel_)
			break;
		textbox_scene::reload_everywhere(card, state_.settings);
	}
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
			if (it != removed_placements_.end() && card_has_any_text(card) &&
			    textbox_scene::restore_source(card, state_.settings, it->second) > 0) {
				removed_placements_.erase(it);
				continue;
			}
		}
		// Quelle vorhanden: live aktualisieren; sonst nur die Karten-HTML schreiben.
		textbox_scene::update_everywhere(card, false, state_.settings);
	}
}

void TextboxDock::register_frontend_callbacks()
{
	// Self-healing via Frontend-Event (Szenen nach Dock-Aufbau laden).
#ifdef ENABLE_FRONTEND_API
	obs_frontend_add_event_callback(&textbox_self_heal_event, this);
	frontend_cb_added_ = true;
#endif
}

void TextboxDock::remove_frontend_callback()
{
#ifdef ENABLE_FRONTEND_API
	if (frontend_cb_added_) {
		frontend_cb_added_ = false;
		obs_frontend_remove_event_callback(&textbox_self_heal_event, this);
	}
#endif
}
