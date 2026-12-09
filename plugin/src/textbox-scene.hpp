/*
 * textbox-scene.hpp — Verwaltung von OBS-Szenenquellen für Textbox-Karten (v3).
 *
 * Zweck:
 *   - Erzeugt und aktualisiert Videoquellen (textbox_card bzw. browser_source) in OBS-Szenen.
 *   - Synchronisiert Kartendaten (Texte, Farben, Deckkraft) in aktive und inaktive Szenen.
 *   - Entfernt gelöschte Karten sauber aus allen Szenen.
 */

#pragma once

#include "textbox-state.hpp"

#include <obs.h>
#include <string>
#include <vector>

namespace textbox_scene {

/** Quellenname in OBS: "Textbox " + card_id (z. B. "Textbox box1"). */
std::string source_name(const std::string &card_id);

/** Erzeugt obs_data_t mit den Einstellungen für eine Browser-Quelle. */
obs_data_t *make_settings(const TextboxCard &card, const std::string &local_file);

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
 * ausgeblendetes Item ein; neu angelegte Items sind immer sichtbar. */
void send_to_current_scene(const TextboxCard &card,
			   const TextboxSettings &settings = TextboxSettings(),
			   bool make_visible = false);

/** Aktualisiert alle bereits platzierten Kopien dieser Karte in allen Szenen. */
void update_everywhere(const TextboxCard &card, bool clear,
                       const TextboxSettings &settings = TextboxSettings());

/** Pushed Karten-Updates per javascript_event in alle Browser-Quellen aller
 * Szenen (Live-Text/Farbe ohne Reload). */
void push_all_scenes(const TextboxCard &card,
                     const TextboxSettings &settings);

/** Schreibt die Karten-HTML neu und reloadt alle Browser-Quellen dieser Karte
 * in allen Szenen (Template-Wechsel, Spec F2b — Document-Neuerstellung). */
void reload_everywhere(const TextboxCard &card,
		       const TextboxSettings &settings = TextboxSettings());

/** Entfernt alle Szenen-Items dieser Karte aus allen Szenen und gibt die Source frei.
 * Liefert die bisherigen Platzierungen (Szene/Transform/Crop/Sichtbarkeit/Ebene). */
std::vector<SourcePlacement> remove_everywhere(const std::string &card_id);

/** Legt die Karten-Source in den gesicherten Szenen mit der gesicherten Platzierung
 * neu an (Undo eines Löschens). Liefert die Anzahl wiederhergestellter Items. */
int restore_source(const TextboxCard &card, const TextboxSettings &settings,
		   const std::vector<SourcePlacement> &placements);

/** Benennt die Source "Textbox <old_id>" in "Textbox <card.id>" um und stellt sie
 * auf die neue HTML-Datei um; alle Szenen-Items (Transform, Filter, Crop) bleiben.
 * false, wenn keine Source existiert oder der neue Name belegt ist. */
bool rename_source(const std::string &old_id, const TextboxCard &card,
		   const TextboxSettings &settings);

/** True, wenn mindestens eine Browser-Quelle "Textbox <card_id>" in irgendeiner Szene existiert. */
bool source_exists(const std::string &card_id);

/** Entfernt ALLE Karten-Sources aus allen Szenen (für Shutdown). */
void remove_all_sources();

} // namespace textbox_scene
