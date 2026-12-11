/*
 * textbox-scene.hpp — Verwaltung von OBS-Szenenquellen für Textbox-Karten (v3).
 *
 * Zweck:
 *   - Erzeugt und aktualisiert Browser-Quellen (browser_source) in OBS-Szenen und Gruppen.
 *   - Synchronisiert Kartendaten (Texte, Farben, Deckkraft) in aktive und inaktive Szenen.
 *   - Entfernt gelöschte Karten sauber aus allen Szenen.
 */

#pragma once

#include "textbox-state.hpp"

#include <obs.hpp>
#include <string>
#include <vector>

namespace textbox_scene {

/** Quellenname in OBS: "Textbox " + card_id (z. B. "Textbox box1"). */
std::string source_name(const std::string &card_id);

/** Erzeugt obs_data_t mit den Einstellungen für eine Browser-Quelle. */
OBSDataAutoRelease make_settings(const std::string &local_file);

/** Gesicherte Platzierung eines Karten-Items (für Undo eines Löschens). */
struct SourcePlacement {
	std::string scene_name;
	obs_transform_info info{};
	obs_sceneitem_crop crop{};
	bool visible = true;
	int order = -1;
};

/** Legt die Text-Quelle in der aktuellen Szene an oder aktualisiert sie dort.
 * make_visible=true (nur expliziter "Zu Szene"-Klick) blendet ein vorhandenes,
 * ausgeblendetes Item ein; neu angelegte Items sind immer sichtbar und zentriert.
 * false, wenn keine Szene da ist oder der Name einer fremden Quelle gehört. */
bool send_to_current_scene(const TextboxCard &card, const TextboxSettings &settings = TextboxSettings(),
			   bool make_visible = false);

/** Aktualisiert alle bereits platzierten Kopien dieser Karte in allen Szenen. */
void update_everywhere(const TextboxCard &card, bool clear, const TextboxSettings &settings = TextboxSettings());

/** Pushed Karten-Updates per javascript_event in alle Browser-Quellen aller
 * Szenen (Live-Text/Farbe ohne Reload). */
void push_all_scenes(const TextboxCard &card, const TextboxSettings &settings);

/** Wie push_all_scenes, aber ohne events_listen-Heal (Live-Push beim Tippen). */
void push_live(const TextboxCard &card, const TextboxSettings &settings);

/** Schreibt die Karten-HTML neu und reloadt alle Browser-Quellen dieser Karte
 * in allen Szenen (Template-Wechsel = Document-Neuerstellung). */
void reload_everywhere(const TextboxCard &card, const TextboxSettings &settings = TextboxSettings());

/** Entfernt alle Szenen-Items dieser Karte aus allen Szenen und Gruppen; nur eigene
 * Quellen (Browser-Quelle mit Karten-HTML), gleichnamige fremde bleiben.
 * Liefert die bisherigen Platzierungen (Szene/Transform/Crop/Sichtbarkeit/Ebene). */
std::vector<SourcePlacement> remove_everywhere(const std::string &card_id);

/** Legt die Karten-Source in den gesicherten Szenen mit der gesicherten Platzierung
 * neu an (Undo eines Löschens). Liefert die Anzahl wiederhergestellter Items.
 * replace_existing: Items einer schon vorhandenen gleichnamigen eigenen Quelle in
 * diesen Szenen werden vorher entfernt (Umbenennen-Fallback: die umbenannte Karte
 * gewinnt), sonst werden solche Szenen übersprungen. */
int restore_source(const TextboxCard &card, const TextboxSettings &settings,
		   const std::vector<SourcePlacement> &placements, bool replace_existing = false);

/** Benennt die Source "Textbox <old_id>" in "Textbox <card.id>" um und stellt sie
 * auf die neue HTML-Datei um; alle Szenen-Items (Transform, Filter, Crop) bleiben.
 * false, wenn keine Source existiert oder der neue Name belegt ist. */
bool rename_source(const std::string &old_id, const TextboxCard &card, const TextboxSettings &settings);

/** True, wenn die eigene Quelle "Textbox <card_id>" in irgendeiner Szene oder Gruppe liegt. */
bool source_exists(const std::string &card_id);

/** True, wenn eine fremde (nicht vom Plugin angelegte) Quelle "Textbox <card_id>" heißt. */
bool name_taken_by_foreign(const std::string &card_id);

/** Aktuelle Platzierungen der eigenen Karten-Quelle in allen Szenen und Gruppen
 * (nichts wird verändert). */
std::vector<SourcePlacement> current_placements(const std::string &card_id);

/** Umwandlung für die Szenen-Records im Zustand (libobs-frei gespeichert). */
TextboxScenePlacement to_record(const SourcePlacement &p);
SourcePlacement from_record(const TextboxScenePlacement &r);

/** True, wenn eine Szene oder Gruppe dieses Namens existiert. */
bool scene_exists(const std::string &scene_name);

/** Namen der Szenen/Gruppen, in denen die eigene Karten-Quelle liegt. */
std::vector<std::string> scenes_with_card(const std::string &card_id);

/** Karten-ID aus einem Quellnamen "Textbox <id>"; sonst leer. Prüft nicht, ob die
 * Quelle dem Plugin gehört. */
std::string card_id_from_source_name(const char *name);

/** Name der geladenen Szenensammlung (leer ohne Frontend). */
std::string current_collection();

} // namespace textbox_scene
