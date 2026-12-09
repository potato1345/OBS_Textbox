/*
 * textbox-scene.cpp — OBS-Szenen-Integration für Textbox-Karten (v3).
 *
 * Zweck:
 *   - Verwaltet OBS-Browserquellen für Textbox-Karten in aktuellen oder allen Szenen.
 *   - Erzeugt die Quellen mit CEF-freundlichen Standardparametern (Breite, Höhe, FPS).
 *   - Behandelt automatische Migration alter Quellentypen und Präfixe (Textbox -> Textbox).
 *   - Aktualisiert Karten-Inhalte (HTML/CSS) oder blendet diese bei Leeren/Löschen aus.
 */

#include "textbox-scene.hpp"
#include "textbox-html.hpp"
#include "textbox-render.hpp"
#include "textbox-log.hpp"

#include <plugin-support.h>

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#endif

#include <cstring>
#include <vector>

namespace textbox_scene {

namespace {

constexpr const char *kBrowserSourceId = "browser_source";
constexpr int kBrowserCardHeight = 600;
constexpr int kBrowserFps = 30;

// erkennt OBS-Browser-Sources (Typ "browser_source").
bool is_browser_source(const obs_source_t *src)
{
	if (!src)
		return false;
	const char *id = obs_source_get_unversioned_id(src);
	if (!id)
		id = obs_source_get_id(src);
	return id && std::strcmp(id, kBrowserSourceId) == 0;
}

// Callback für obs_enum_sources / obs_enum_scenes: sammelt alle Szenen-Sources.
bool collect_scene_cb(void *param, obs_source_t *source)
{
	if (source && obs_source_is_scene(source)) {
		auto *scenes = static_cast<std::vector<obs_scene_t *> *>(param);
		if (obs_scene_t *scene = obs_scene_from_source(source))
			scenes->push_back(scene);
	}
	return true;
}

// Sammelt alle Szenen über obs_enum_sources (und zusätzlich obs_enum_scenes, falls Szenen separat verwaltet werden).
std::vector<obs_scene_t *> collect_all_scenes()
{
	std::vector<obs_scene_t *> scenes;
	obs_enum_sources(collect_scene_cb, &scenes);
	if (scenes.empty())
		obs_enum_scenes(collect_scene_cb, &scenes);
	return scenes;
}

// historischer Quellen-Name einer Karte (Fallback für Namens-Matching aus v1).
std::string legacy_source_name(const std::string &card_id)
{
	return "Textbox " + card_id;
}

obs_sceneitem_t *find_card_sceneitem(obs_scene_t *scene, const std::string &card_id,
				     bool migrate_name = true)
{
	const std::string name = source_name(card_id);
	obs_sceneitem_t *item = obs_scene_find_source(scene, name.c_str());
	if (item)
		return item;
	const std::string legacy = legacy_source_name(card_id);
	item = obs_scene_find_source(scene, legacy.c_str());
	if (item && migrate_name) {
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (src && is_browser_source(src)) {
			obs_source_set_name(src, name.c_str());
			blog(LOG_INFO, "[textbox] Quelle '%s' umbenannt in '%s'",
			     legacy.c_str(), name.c_str());
		}
	}
	return item;
}

} // namespace

std::string source_name(const std::string &card_id)
{
	return "Textbox " + card_id;
}

obs_data_t *make_settings(const TextboxCard &card, const std::string &local_file)
{
	(void)card;
	obs_data_t *settings = obs_data_create();

	obs_data_set_bool(settings, "is_local_file", true);
	obs_data_set_string(settings, "local_file", local_file.c_str());
	obs_data_set_int(settings, "width", kTextboxCardWidth);
	obs_data_set_int(settings, "height", kBrowserCardHeight);
	obs_data_set_int(settings, "fps", kBrowserFps);
	// IMP-S: "Listen for events" — ohne dieses Setting ist der
	// javascript_event-Proc ein No-Op und Live-Pushes erreichen den Render nie.
	obs_data_set_bool(settings, "events_listen", true);
	// WICHTIG: kein "shutdown"-Setting setzen — obs-browser interpretiert
	// shutdown:true als "CEF-Source angehalten" → schwarze Box.
	// Default (nicht gesetzt / false) = Source startet und rendert.

	return settings;
}

// legt die Karten-Browser-Source in der aktiven Szene an oder updated sie live.
// make_visible: nur der explizite "Zu Szene"-Klick blendet ein vorhandenes Item ein;
// sonst bleibt die Sichtbarkeit des Users unangetastet (neu angelegte Items sind sichtbar).
void send_to_current_scene(const TextboxCard &card, const TextboxSettings &settings, bool make_visible)
{
#ifdef ENABLE_FRONTEND_API
	obs_source_t *scene_src = obs_frontend_get_current_scene();
	if (!scene_src) {
		blog(LOG_WARNING, "[textbox] Keine aktuelle Szene verfügbar");
		return;
	}

	obs_scene_t *scene = obs_scene_from_source(scene_src);
	if (!scene) {
		obs_source_release(scene_src);
		return;
	}

	const std::string name = source_name(card.id);
	obs_sceneitem_t *item = find_card_sceneitem(scene, card.id, true);
	if (item) {
		// Nur bei explizitem "Zu Szene" einblenden — vom User ausgeblendete Items
		// bleiben bei automatischen Pfaden ausgeblendet.
		if (make_visible)
			obs_sceneitem_set_visible(item, true);
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (is_browser_source(src)) {
			// IMP-S: ältere Quellen ohne "Listen for events" selbst-heilen,
			// sonst bleibt der Live-Push (javascript_event) ein No-Op.
			obs_data_t *sd = obs_source_get_settings(src);
			if (sd && !obs_data_get_bool(sd, "events_listen")) {
				obs_data_set_bool(sd, "events_listen", true);
				obs_source_update(src, sd);
				blog(LOG_INFO, "[textbox] events_listen für '%s' aktiviert", name.c_str());
			}
			if (sd)
				obs_data_release(sd);
			std::string html_path;
			if (textbox_html::write_card(card, html_path, settings)) {
				tb_log("HTML geschrieben: " + html_path);
			}
			textbox_html::push_update(src, card, false, settings,
						 textbox_html::cards_dir());
		} else {
			const char *old_id = src ? obs_source_get_id(src) : "";
			blog(LOG_INFO, "[textbox] Migriere %s (alter Typ '%s' -> %s)",
				name.c_str(), old_id ? old_id : "", kBrowserSourceId);
			obs_sceneitem_remove(item);
			item = nullptr;
		}
	}

	if (!item) {
		std::string html_path;
		if (textbox_html::write_card(card, html_path, settings)) {
			tb_log("HTML geschrieben: " + html_path);
		}

		obs_data_t *bs_settings = make_settings(card, html_path);
		obs_source_t *src =
			obs_source_create(kBrowserSourceId, name.c_str(), bs_settings, nullptr);
		obs_data_release(bs_settings);

		if (src) {
			item = obs_scene_add(scene, src);
			if (item) {
				// Live-Push: Karten-Item wird beim Senden sichtbar gemacht — aus Crash-/Disk-Restores
				// kommen Items gem mit enabled=false und würden sonst unsichtbar gepusht.
				obs_sceneitem_set_visible(item, true);
				struct vec2 pos = {0.0f, 0.0f};
				struct obs_video_info ovi;
				if (obs_get_video_info(&ovi)) {
					pos.x = (ovi.base_width - obs_source_get_width(src)) / 2.0f;
					pos.y = (ovi.base_height - obs_source_get_height(src)) / 2.0f;
					if (pos.x < 0.0f) pos.x = 0.0f;
					if (pos.y < 0.0f) pos.y = 0.0f;
				}
				obs_sceneitem_set_pos(item, &pos);
			}
			obs_source_release(src);
			blog(LOG_INFO, "[textbox] Browser-Quelle angelegt: %s (%s)",
				name.c_str(), html_path.c_str());
		}
	}

	const char *scene_name = obs_source_get_name(obs_scene_get_source(scene));
	blog(LOG_INFO, "[textbox] Sende Karte '%s' an Szene '%s'", name.c_str(), scene_name ? scene_name : "");

	obs_source_release(scene_src);
#else
	(void)card;
	(void)settings;
#endif
}

// updated bzw. cleared die Karte in allen Szenen, in denen ihre Source existiert.
void update_everywhere(const TextboxCard &card, bool clear, const TextboxSettings &settings)
{
	TextboxCard disk_card = card;
	if (clear) {
		disk_card.zeile1.clear();
		disk_card.zeile2.clear();
		disk_card.zeile3.clear();
		// IMP-T: rows mit-leeren — effective_rows() bevorzugt rows, sonst behält
		// die Disk-HTML den Text und zeigt ihn nach jedem Reload wieder.
		disk_card.rows.clear();
	}

	std::string html_path;
	if (textbox_html::write_card(disk_card, html_path, settings)) {
		tb_log("HTML geschrieben: " + html_path);
	}

	const std::string name = source_name(card.id);
	const std::vector<obs_scene_t *> scenes = collect_all_scenes();

	for (obs_scene_t *scene : scenes) {
		obs_sceneitem_t *item = find_card_sceneitem(scene, card.id, true);
		if (!item)
			continue;

		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!is_browser_source(src))
			continue;

		textbox_html::push_update(src, card, clear, settings,
					   textbox_html::cards_dir());
	}
}

// pushed Kartendaten (CSS-Vars + Event) in alle Szenen mit der Source.
void push_all_scenes(const TextboxCard &card, const TextboxSettings &settings)
{
	// IMP-S: Text-/Farbänderungen live ohne Reload in allen Szenen pushen.
	const std::string name = source_name(card.id);
	const std::vector<obs_scene_t *> scenes = collect_all_scenes();
	const std::string dir = textbox_html::cards_dir();
	for (obs_scene_t *scene : scenes) {
		obs_sceneitem_t *item = find_card_sceneitem(scene, card.id, true);
		if (!item)
			continue;
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!is_browser_source(src))
			continue;
		obs_data_t *sd = obs_source_get_settings(src);
		if (sd && !obs_data_get_bool(sd, "events_listen")) {
			obs_data_set_bool(sd, "events_listen", true);
			obs_source_update(src, sd);
			blog(LOG_INFO, "[textbox] events_listen für '%s' aktiviert", name.c_str());
		}
		if (sd)
			obs_data_release(sd);
		textbox_html::push_update(src, card, false, settings, dir);
		blog(LOG_INFO, "[textbox] Live-Push für '%s'", name.c_str());
	}
}

// triggert Reload der Browser-Sources in allen Szenen (neu injiziertes HTML).
void reload_everywhere(const TextboxCard &card, const TextboxSettings &settings)
{
	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings)) {
		tb_log("HTML geschrieben (Template-Reload): " + html_path);
	}

	const std::string name = source_name(card.id);
	const std::vector<obs_scene_t *> scenes = collect_all_scenes();

	int reloaded = 0;
	for (obs_scene_t *scene : scenes) {
		obs_sceneitem_t *item = find_card_sceneitem(scene, card.id, true);
		if (!item)
			continue;
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!is_browser_source(src))
			continue;
		// IMP-S: ältere Quellen ohne "Listen for events" selbst-heilen (vorher Teil
		// des Szenenwechsel-Heals in send_to_current_scene).
		obs_data_t *sd = obs_source_get_settings(src);
		if (sd && !obs_data_get_bool(sd, "events_listen")) {
			obs_data_set_bool(sd, "events_listen", true);
			obs_source_update(src, sd);
			blog(LOG_INFO, "[textbox] events_listen für '%s' aktiviert", name.c_str());
		}
		if (sd)
			obs_data_release(sd);
		if (textbox_html::reload_browser_source(src))
			++reloaded;
	}
	// Karten ohne Szenen-Quelle (nie "Zu Szene") bekommen nur die HTML-Datei —
	// kein "0 Browser-Quelle(n)"-Eintrag im OBS-Log (sah wie der fruehere
	// Startup-Fehler aus, Reload vor dem Laden der Szenensammlung).
	blog(reloaded > 0 ? LOG_INFO : LOG_DEBUG, "[textbox] Template-Reload für '%s': %d Browser-Quelle(n)",
	     name.c_str(), reloaded);
}

namespace {

// Platzierung eines Items (Szene, Transform, Crop, Sichtbarkeit, Ebene) sichern.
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

// entfernt die Karten-Source aus allen Szenen; liefert die bisherigen Platzierungen
// zurück (für Undo — die Quelle kann damit an Ort und Stelle neu angelegt werden).
std::vector<SourcePlacement> remove_everywhere(const std::string &card_id)
{
	std::vector<SourcePlacement> placements;
	const std::string name = source_name(card_id);
	const std::string legacy = legacy_source_name(card_id);
	blog(LOG_INFO, "[textbox] Entferne Quelle '%s' aus allen Szenen", name.c_str());
	const std::vector<obs_scene_t *> scenes = collect_all_scenes();

	for (obs_scene_t *scene : scenes) {
		// WICHTIG (32.2.2, in .deps verifiziert): obs_scene_find_source und
		// obs_sceneitem_get_source geben BORROWTE Pointer zurueck (kein addref).
		// obs_sceneitem_remove entlaedt das Item (ref 1->0) und das Item gibt
		// beim Destroys seine Source-Ref frei. Eine weitere obs_source_release
		// hier waere ein Double-Release (Crash). Daher: kein Release.
		if (obs_sceneitem_t *item = obs_scene_find_source(scene, name.c_str())) {
			if (is_browser_source(obs_sceneitem_get_source(item)))
				placements.push_back(capture_placement(scene, item));
			obs_sceneitem_remove(item);
		}
		if (obs_sceneitem_t *legacy_item = obs_scene_find_source(scene, legacy.c_str())) {
			if (is_browser_source(obs_sceneitem_get_source(legacy_item)))
				placements.push_back(capture_placement(scene, legacy_item));
			obs_sceneitem_remove(legacy_item);
		}
	}
	return placements;
}

// legt die Karten-Source in den gesicherten Szenen mit gesicherter Platzierung neu an.
int restore_source(const TextboxCard &card, const TextboxSettings &settings,
		   const std::vector<SourcePlacement> &placements)
{
	if (placements.empty())
		return 0;
	const std::string name = source_name(card.id);
	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML geschrieben: " + html_path);

	// Vorhandene (verwaiste) Quelle gleichen Namens wiederverwenden statt Duplikat.
	obs_source_t *src = obs_get_source_by_name(name.c_str());
	if (src && !is_browser_source(src)) {
		obs_source_release(src);
		return 0;
	}
	if (!src) {
		obs_data_t *bs_settings = make_settings(card, html_path);
		src = obs_source_create(kBrowserSourceId, name.c_str(), bs_settings, nullptr);
		obs_data_release(bs_settings);
	}
	if (!src)
		return 0;

	int restored = 0;
	for (const SourcePlacement &p : placements) {
		obs_scene_t *scene = obs_get_scene_by_name(p.scene_name.c_str());
		if (!scene)
			continue;
		if (!obs_scene_find_source(scene, name.c_str())) {
			if (obs_sceneitem_t *item = obs_scene_add(scene, src)) {
				obs_sceneitem_set_info2(item, &p.info);
				obs_sceneitem_set_crop(item, &p.crop);
				obs_sceneitem_set_visible(item, p.visible);
				if (p.order >= 0)
					obs_sceneitem_set_order_position(item, p.order);
				++restored;
				blog(LOG_INFO, "[textbox] Quelle '%s' in Szene '%s' wiederhergestellt",
				     name.c_str(), p.scene_name.c_str());
			}
		}
		obs_scene_release(scene);
	}
	if (restored > 0)
		textbox_html::push_update(src, card, false, settings, textbox_html::cards_dir());
	obs_source_release(src);
	return restored;
}

// benennt die vorhandene Karten-Source um (Szenen-Items samt Transform/Filtern bleiben).
bool rename_source(const std::string &old_id, const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string old_name = source_name(old_id);
	const std::string new_name = source_name(card.id);
	obs_source_t *src = obs_get_source_by_name(old_name.c_str());
	if (!src)
		return false;
	if (!is_browser_source(src)) {
		obs_source_release(src);
		return false;
	}
	if (obs_source_t *clash = obs_get_source_by_name(new_name.c_str())) {
		obs_source_release(clash);
		obs_source_release(src);
		blog(LOG_WARNING, "[textbox] Umbenennen '%s' -> '%s' nicht möglich: Name belegt",
		     old_name.c_str(), new_name.c_str());
		return false;
	}
	obs_source_set_name(src, new_name.c_str());

	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML geschrieben: " + html_path);
	if (!html_path.empty()) {
		obs_data_t *upd = obs_data_create();
		obs_data_set_string(upd, "local_file", html_path.c_str());
		obs_source_update(src, upd); // lädt die neue Datei (Browser-Reload)
		obs_data_release(upd);
	}
	obs_source_release(src);
	blog(LOG_INFO, "[textbox] Quelle '%s' umbenannt in '%s' (Szenen-Items bleiben)",
	     old_name.c_str(), new_name.c_str());
	return true;
}

// true, wenn die Karten-Source in irgendeiner Szene existiert.
bool source_exists(const std::string &card_id)
{
	const std::string name = source_name(card_id);
	const std::string legacy = legacy_source_name(card_id);
	const std::vector<obs_scene_t *> scenes = collect_all_scenes();
	for (obs_scene_t *scene : scenes) {
		obs_sceneitem_t *item = obs_scene_find_source(scene, name.c_str());
		if (item && is_browser_source(obs_sceneitem_get_source(item)))
			return true;
		obs_sceneitem_t *legacy_item = obs_scene_find_source(scene, legacy.c_str());
		if (legacy_item && is_browser_source(obs_sceneitem_get_source(legacy_item)))
			return true;
	}
	return false;
}

// Entfernt ALLE Karten-Sources aus allen Szenen (für Shutdown — OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN).
void remove_all_sources()
{
	const std::vector<obs_scene_t *> scenes = collect_all_scenes();
	for (obs_scene_t *scene : scenes) {
		// Alle Scene-Items durchgehen; jeder "Textbox <name>" = Karten-Source.
		// Es gibt keinen wildcard-Enum, also per obs_scene_enum_items.
		// (KEIN obs_scene_find_source-Fallback hier: ungenutzter Zeiger ->
		//  -Wall-Warnung -> -Werror-Buildfehler auf Linux/macOS-CI.)
		auto enum_cb = [](obs_scene_t *, obs_sceneitem_t *item, void *param) {
			auto *removed = static_cast<std::vector<std::string> *>(param);
			obs_source_t *src = obs_sceneitem_get_source(item);
			if (!src) return true;
			const char *name = obs_source_get_name(src);
			if (name && strncmp(name, "Textbox ", 8) == 0) {
				obs_sceneitem_remove(item);
				removed->push_back(name);
			}
			return true;
		};
		std::vector<std::string> removed;
		obs_scene_enum_items(scene, enum_cb, &removed);
		for (const auto &n : removed)
			blog(LOG_INFO, "[textbox] Shutdown: Source '%s' entfernt", n.c_str());
	}
}

} // namespace textbox_scene
