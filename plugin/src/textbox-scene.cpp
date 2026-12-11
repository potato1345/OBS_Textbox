/*
 * textbox-scene.cpp — OBS-Szenen-Integration für Textbox-Karten (v3).
 *
 * Zweck:
 *   - Verwaltet OBS-Browserquellen für Textbox-Karten in aktuellen oder allen Szenen.
 *   - Erzeugt die Quellen mit CEF-freundlichen Standardparametern (Breite, Höhe, FPS).
 *   - Fasst nur eigene Quellen an (Browser-Quelle mit Karten-HTML), auch in Gruppen.
 *   - Aktualisiert Karten-Inhalte (HTML/CSS) oder blendet diese bei Leeren/Löschen aus.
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

// Nur Browser-Quellen mit einer Karten-HTML des Plugins gehören dem Plugin;
// gleichnamige Quellen des Users werden nie verändert oder entfernt.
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

// Callback für obs_enum_scenes: sammelt Szenen UND Gruppen mit eigener Referenz —
// Items in Gruppen stehen nicht in der Item-Liste der Elternszene. Die
// Enumeration hält ihre Referenz nur während des Callbacks.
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

// Alle Items der eigenen Karten-Quelle in allen Szenen und Gruppen, auch
// mehrere Kopien pro Szene; Items und Szenen mit eigener Referenz.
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

// Ruft fn einmal für die eigene Karten-Quelle auf, wenn sie in einer Szene/Gruppe
// liegt — Quellnamen sind eindeutig, alle Kopien teilen dieselbe Quelle.
template<typename Fn> void with_placed_card_source(const std::string &name, Fn &&fn)
{
	const std::vector<CardItem> items = find_card_items(name, textbox_html::cards_dir());
	if (!items.empty())
		fn(obs_sceneitem_get_source(items.front().item));
}

// Ältere Quellen ohne "Listen for events" selbst-heilen, sonst bleibt der
// Live-Push (javascript_event) ein No-Op. obs_source_update lädt die Quelle neu.
void ensure_events_listen(obs_source_t *src, const std::string &name)
{
	OBSDataAutoRelease sd = obs_source_get_settings(src);
	if (sd && !obs_data_get_bool(sd, "events_listen")) {
		obs_data_set_bool(sd, "events_listen", true);
		obs_source_update(src, sd);
		blog(LOG_INFO, "[textbox] events_listen für '%s' aktiviert", name.c_str());
	}
}

} // namespace

// Frühere Versionen kannten ein eigenes v1-Namenspräfix; es ist identisch mit
// dem heutigen Namen, ein zweiter Lookup findet daher nichts Neues.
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
	// "Listen for events" — ohne dieses Setting ist der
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
bool send_to_current_scene(const TextboxCard &card, const TextboxSettings &settings, bool make_visible)
{
#ifdef ENABLE_FRONTEND_API
	OBSSourceAutoRelease scene_src = obs_frontend_get_current_scene();
	if (!scene_src) {
		blog(LOG_WARNING, "[textbox] Keine aktuelle Szene verfügbar");
		return false;
	}

	obs_scene_t *scene = obs_scene_from_source(scene_src);
	if (!scene)
		return false;

	const std::string name = source_name(card.id);
	const std::string dir = textbox_html::cards_dir();
	const char *scene_name = obs_source_get_name(scene_src);
	// Rekursiv: ein Item in einer Gruppe der Szene zählt als vorhanden, sonst
	// käme eine zweite Kopie daneben.
	if (obs_sceneitem_t *item = obs_scene_find_source_recursive(scene, name.c_str())) {
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!is_plugin_card_source(src, dir)) {
			blog(LOG_WARNING, "[textbox] '%s' in Szene '%s' ist keine Textbox-Quelle, bleibt unverändert",
			     name.c_str(), scene_name ? scene_name : "");
			return false;
		}
		// Nur bei explizitem "Zu Szene" einblenden — vom User ausgeblendete Items
		// bleiben bei automatischen Pfaden ausgeblendet.
		if (make_visible)
			obs_sceneitem_set_visible(item, true);
		ensure_events_listen(src, name);
		std::string html_path;
		if (textbox_html::write_card(card, html_path, settings))
			tb_log("HTML geschrieben: " + html_path);
		textbox_html::push_update(src, card, false, settings, dir);
		blog(LOG_INFO, "[textbox] Sende Karte '%s' an Szene '%s'", name.c_str(), scene_name ? scene_name : "");
		return true;
	}

	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML geschrieben: " + html_path);

	// Liegt die Quelle schon in einer anderen Szene, dieselbe Quelle hinzufügen:
	// ein zweites obs_source_create bekäme den Namen "Textbox X 2", den das
	// Plugin nie wiederfindet.
	OBSSourceAutoRelease src = obs_get_source_by_name(name.c_str());
	const bool reused = src != nullptr;
	if (src && !is_plugin_card_source(src, dir)) {
		blog(LOG_WARNING, "[textbox] Quellname '%s' gehört einer fremden Quelle, nichts angelegt",
		     name.c_str());
		return false;
	}
	if (!src) {
		OBSDataAutoRelease bs_settings = make_settings(html_path);
		src = obs_source_create(kBrowserSourceId, name.c_str(), bs_settings, nullptr);
		if (!src)
			return false;
		blog(LOG_INFO, "[textbox] Browser-Quelle angelegt: %s (%s)", name.c_str(), html_path.c_str());
	}

	obs_sceneitem_t *item = obs_scene_add(scene, src);
	if (!item)
		return false;
	// Crash-/Disk-Restores liefern Items mit enabled=false; ein neu gesendetes Item
	// soll sichtbar sein.
	obs_sceneitem_set_visible(item, true);
	// Eine frisch erzeugte Browser-Quelle meldet 0x0, bis CEF das erste Frame
	// rendert — dann die konfigurierte Größe zum Zentrieren nehmen.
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

	blog(LOG_INFO, "[textbox] Sende Karte '%s' an Szene '%s'", name.c_str(), scene_name ? scene_name : "");
	return true;
#else
	(void)card;
	(void)settings;
	(void)make_visible;
	return false;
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
		// rows mit-leeren — effective_rows() bevorzugt rows, sonst behält
		// die Disk-HTML den Text und zeigt ihn nach jedem Reload wieder.
		disk_card.rows.clear();
	}

	std::string html_path;
	if (textbox_html::write_card(disk_card, html_path, settings)) {
		tb_log("HTML geschrieben: " + html_path);
	}

	const std::string dir = textbox_html::cards_dir();
	with_placed_card_source(source_name(card.id),
				[&](obs_source_t *src) { textbox_html::push_update(src, card, clear, settings, dir); });
}

// pushed Kartendaten (CSS-Vars + Event) in alle Szenen mit der Source.
void push_all_scenes(const TextboxCard &card, const TextboxSettings &settings)
{
	// Text-/Farbänderungen live ohne Reload in allen Szenen pushen.
	const std::string name = source_name(card.id);
	const std::string dir = textbox_html::cards_dir();
	with_placed_card_source(name, [&](obs_source_t *src) {
		ensure_events_listen(src, name);
		textbox_html::push_update(src, card, false, settings, dir);
		tb_log("Live-Push für '" + name + "'");
	});
}

// Wie push_all_scenes, aber ohne events_listen-Heal: läuft bei jedem Tastendruck,
// und der Heal würde die Browser-Quelle per obs_source_update neu laden.
void push_live(const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string dir = textbox_html::cards_dir();
	with_placed_card_source(source_name(card.id),
				[&](obs_source_t *src) { textbox_html::push_update(src, card, false, settings, dir); });
}

// triggert Reload der Browser-Sources in allen Szenen (neu injiziertes HTML).
void reload_everywhere(const TextboxCard &card, const TextboxSettings &settings)
{
	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings)) {
		tb_log("HTML geschrieben (Template-Reload): " + html_path);
	}

	const std::string name = source_name(card.id);
	int reloaded = 0;
	with_placed_card_source(name, [&](obs_source_t *src) {
		ensure_events_listen(src, name);
		if (textbox_html::reload_browser_source(src))
			++reloaded;
	});
	// Karten ohne Szenen-Quelle (nie "Zu Szene") bekommen nur die HTML-Datei —
	// kein "0 Browser-Quelle(n)"-Eintrag im OBS-Log (sieht wie ein
	// Startup-Fehler aus: Reload vor dem Laden der Szenensammlung).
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
	const std::string name = source_name(card_id);
	blog(LOG_INFO, "[textbox] Entferne Quelle '%s' aus allen Szenen", name.c_str());

	// Erst alle Platzierungen sichern, dann entfernen: jedes Entfernen verschiebt
	// die Ebenen-Indizes weiterer Kopien in derselben Szene. Die eigenen Item-Refs
	// (find_card_items) halten die Items bis nach dem Entfernen gültig.
	std::vector<CardItem> items = find_card_items(name, textbox_html::cards_dir());
	std::vector<SourcePlacement> placements;
	placements.reserve(items.size());
	for (const CardItem &ci : items)
		placements.push_back(capture_placement(ci.scene, ci.item));
	for (const CardItem &ci : items)
		obs_sceneitem_remove(ci.item);
	return placements;
}

// legt die Karten-Source in den gesicherten Szenen mit gesicherter Platzierung neu an.
int restore_source(const TextboxCard &card, const TextboxSettings &settings,
		   const std::vector<SourcePlacement> &placements, bool replace_existing)
{
	if (placements.empty())
		return 0;
	const std::string name = source_name(card.id);
	const std::string dir = textbox_html::cards_dir();
	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML geschrieben: " + html_path);

	// Vorhandene (verwaiste) eigene Quelle gleichen Namens wiederverwenden statt
	// Duplikat; eine fremde Quelle dieses Namens bleibt unangetastet.
	OBSSourceAutoRelease src = obs_get_source_by_name(name.c_str());
	if (src && !is_plugin_card_source(src, dir))
		return 0;
	if (!src) {
		src = obs_source_create(kBrowserSourceId, name.c_str(), make_settings(html_path), nullptr);
	} else if (!html_path.empty()) {
		// Wiederverwendet beim Umbenennen-Fallback: auf die HTML dieser Karte zeigen.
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

	// Nur Szenen überspringen, in denen die Quelle schon VOR dem Wiederherstellen
	// lag — mehrere gesicherte Kopien derselben Szene kommen alle zurück.
	// Beim Umbenennen-Fallback ist die vorhandene Quelle ein Überbleibsel: dessen
	// Item in einer Zielszene muss weichen, sonst ginge die Kopie der Karte verloren.
	std::set<std::string> target_scenes;
	for (const SourcePlacement &p : placements)
		target_scenes.insert(p.scene_name);
	std::set<std::string> already;
	for (const CardItem &ci : find_card_items(name, dir)) {
		const char *sn = obs_source_get_name(obs_scene_get_source(ci.scene));
		const std::string scene_name = sn ? sn : "";
		if (replace_existing && target_scenes.count(scene_name)) {
			obs_sceneitem_remove(ci.item);
			blog(LOG_INFO, "[textbox] Überbleibsel '%s' in Szene '%s' ersetzt", name.c_str(),
			     scene_name.c_str());
			continue;
		}
		already.insert(scene_name);
	}
	// Pro Szene aufsteigend nach Ebene einfügen, dann stimmen die gesicherten
	// Indizes auch bei mehreren Kopien.
	std::vector<SourcePlacement> sorted = placements;
	std::stable_sort(sorted.begin(), sorted.end(), [](const SourcePlacement &a, const SourcePlacement &b) {
		return a.scene_name != b.scene_name ? a.scene_name < b.scene_name : a.order < b.order;
	});

	int restored = 0;
	for (const SourcePlacement &p : sorted) {
		if (already.count(p.scene_name))
			continue;
		// Szene oder Gruppe: obs_get_scene_by_name findet keine Gruppen.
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
			blog(LOG_INFO, "[textbox] Quelle '%s' in Szene '%s' wiederhergestellt", name.c_str(),
			     p.scene_name.c_str());
		}
	}
	if (restored > 0)
		textbox_html::push_update(src, card, false, settings, dir);
	return restored;
}

// benennt die vorhandene Karten-Source um (Szenen-Items samt Transform/Filtern bleiben).
bool rename_source(const std::string &old_id, const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string old_name = source_name(old_id);
	const std::string new_name = source_name(card.id);
	OBSSourceAutoRelease src = obs_get_source_by_name(old_name.c_str());
	if (!src || !is_plugin_card_source(src, textbox_html::cards_dir()))
		return false;
	if (OBSSourceAutoRelease clash = obs_get_source_by_name(new_name.c_str())) {
		blog(LOG_WARNING, "[textbox] Umbenennen '%s' -> '%s' nicht möglich: Name belegt", old_name.c_str(),
		     new_name.c_str());
		return false;
	}
	obs_source_set_name(src, new_name.c_str());

	std::string html_path;
	if (textbox_html::write_card(card, html_path, settings))
		tb_log("HTML geschrieben: " + html_path);
	if (!html_path.empty()) {
		OBSDataAutoRelease upd = obs_data_create();
		obs_data_set_string(upd, "local_file", html_path.c_str());
		obs_source_update(src, upd); // lädt die neue Datei (Browser-Reload)
	}
	blog(LOG_INFO, "[textbox] Quelle '%s' umbenannt in '%s' (Szenen-Items bleiben)", old_name.c_str(),
	     new_name.c_str());
	return true;
}

// true, wenn die eigene Karten-Source in irgendeiner Szene oder Gruppe liegt.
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
