/*
 * textbox-state.hpp — Datenmodelle und Zustandshaltung des Textbox-Plugins (v3).
 *
 * Zweck:
 *   - Definiert TextboxCard (Zustand einer Textbox/Karte inkl. Texten, Farben, Animation).
 *   - Definiert TextboxSettings (Google Forms ID, Token-Pfad, OpenRouter-Key, Dateipfade).
 *   - Definiert TextboxQuickProfile (gespeichertes Set von Karten).
 *   - Implementiert die TextboxState-Klasse zur Serialisierung/Deserialisierung in JSON.
 *
 * Hinweis: Qt- und libobs-frei; wird auch in Standalone-Tests (test-textbox-state) verwendet.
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

/** Standardbreite einer nativ gerenderten Textbox-Karte in Pixeln. */
inline constexpr int kTextboxCardWidth = 800;

/** Standardhöhe einer nativ gerenderten Textbox-Karte in Pixeln. */
inline constexpr int kTextboxCardHeight = 400;

/**
 * Zustand einer einzelnen Textbox-Karte bzw. Textbox.
 */
struct TextboxCard {
	std::string id;                       // z. B. "box1"
	std::string zeile1;                   // Zeile 1
	std::string zeile2;                   // Zeile 2
	std::string zeile3;                   // Zeile 3
	std::string profile = "Karte Dunkel"; // Alt-Feld: Farben stehen in den Feldern/CSS-Regeln der Karte
	std::string text_color = "#000000";
	int text_opacity = 255;
	std::string box_color = "#ffffff";
	int box_opacity = 255;
	std::string corner_color_a = "#fce647";
	std::string corner_color_b = "#fce647";
	int corner_opacity_a = 255; // 0..255
	int corner_opacity_b = 255; // 0..255
	bool rainbow_corners = false;
	std::string anim_file = ""; // Dateiname, absoluter Pfad oder URL (roher Wert, wie eingegeben)
	bool show_anim = false;
	double anim_scale = 3.0;             // 1,2,3,4,6,8,10,12 (v2-Optionen); auch Bruchwerte per CSS-Regel
	int anim_x = 0;                      // -1200..1200 px
	int anim_y = 0;                      // -1200..1200 px
	int box_x = 0;                       // -1200..1200 px (Box-Verschiebung horizontal)
	int box_y = 0;                       // -1200..1200 px (Box-Verschiebung vertikal)
	double box_scale = 1.0;              // 1,2,3,4,6,8,10,12 (Box-Skalierung; Bruchwerte via CSS-Regel)
	std::string template_id = "";        // "" = classic (CSS-Injektion in index.html)
	std::vector<TextboxRow> rows;        // dynamische Zeilen (max kMaxCardRows); leer = Legacy zeile1..3
	std::vector<TextboxStyleRule> style; // generelle CSS-Regeln (--name: value)
	// "Leeren": Browser-Quelle bleibt leer, bis erneut "Zu Szene" gesendet oder die
	// Karte bearbeitet wird (optional im JSON, Default false — alte Dateien laden unveraendert).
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
 * Karten-Zeilen: rows wenn gesetzt, sonst Legacy-Fallback aus zeile1..3 mit
 * Standard-Labels (immer genau 3 Zeilen). Immer nicht-empty für Render/UI.
 */
std::vector<TextboxRow> effective_rows(const TextboxCard &card);

// Titel fuer die Karten-Suche: Wert der Zeile mit dem Label "--zeile-3" — nach
// dem Umsortieren steht sie nicht mehr an Position 3 (zeile3 spiegelt die
// Position). Ohne so benannte Zeile: die dritte Zeile, sonst leer.
std::string card_search_title(const TextboxCard &card);

// Zwei bewusst getrennte "Karte hat Text"-Prüfungen; sie weichen ab, sobald rows
// gesetzt sind und zeile1..3 noch anderen (Alt-)Text tragen.
// Laut effective_rows (rows, sonst zeile1..3): Szenen-Abgleich nach Undo/Restore.
bool card_rows_have_text(const TextboxCard &card);
// Irgendein Textfeld belegt (zeile1..3 ODER rows): Duplizieren und Umbenennen.
bool card_any_text_field(const TextboxCard &card);

// Bewertung eines Ladevorgangs (Dateizugriffe bleiben im Dock).
struct LoadVerdict {
	bool suspect = false;    // beschädigt: .corrupt-Kopie anlegen, .bak versuchen
	bool skip_prune = false; // Orphan-Prune auslassen (Kartenliste nicht verlässlich)
};
// read_raw liest den Dateiinhalt und wird nur aufgerufen, wenn eine nicht-leere
// Datei fehlerfrei, aber ohne Karten geladen wurde.
LoadVerdict assess_load(const std::string &err, bool file_exists, std::uintmax_t file_size, bool cards_empty,
			const std::function<std::string()> &read_raw);

// Ermittelt den Standardpfad für google_token.json über %LOCALAPPDATA%/textbox-studio/google_token.json
// mit Fallback auf den bestehenden Entwickler-Pfad.
std::string default_google_token_path();

// Ermittelt den Standardpfad der optionalen Referenztabelle (obs_module_file-Auflösung falls
// vorhanden, sonst leer).
std::string default_referenz_path();
void textbox_set_module_referenz_path(const std::string &path);

// Einstellungen eines AI-Anbieters. Der Key selbst wird nie gespeichert, nur der
// Pfad zur Key-Datei.
struct AiProviderSettings {
	std::string base_url; // leer = Standard-URL des Anbieters
	std::string key_path;
	std::string model; // leer = Standard-Modell des Anbieters

	bool empty() const { return base_url.empty() && key_path.empty() && model.empty(); }
	bool operator==(const AiProviderSettings &other) const
	{
		return base_url == other.base_url && key_path == other.key_path && model == other.model;
	}
};

struct TextboxSettings {
	std::string google_form_id = "";
	std::string token_path = default_google_token_path();
	// Keine benutzerspezifischen Absolutpfade als Defaults — auf anderen
	// Rechnern wären sie defekt und leakten die Benutzerstruktur. Persistierte
	// Werte aus textbox-state.json bleiben unverändert übernommen.
	std::string openrouter_key_path = "";
	std::string markitdown_python = "";
	std::string referenz_path = default_referenz_path();
	std::string textbox_path = ""; // leer = obs_module_file("index.html") -> Dev-Fallback kRepoTextboxPath
	// Altlast: früher im Import-Dialog editierter Prompt; wird beim Laden in eine
	// Prompt-Datei überführt (migrate_legacy_ai_prompt) und danach nicht mehr genutzt.
	std::string ai_system_prompt = "";
	std::string ai_prompt_file = "";   // Master-Prompt-Datei; leer = neutrale Standardanweisung
	std::string openrouter_model = ""; // leer = Standard-Modell (DeepSeek), "auto-free" = kostenlose
	// AI-Anbieter: leer = "openrouter". Für OpenRouter gelten weiter
	// openrouter_key_path/openrouter_model (alte Zustände laden unverändert);
	// ai_providers hält die übrigen Anbieter und die OpenRouter-Basis-URL.
	std::string ai_provider = "";
	std::map<std::string, AiProviderSettings> ai_providers;
	std::string data_url = "";            // Quelle "Daten von URL" (http/https/file)
	std::string url_source = "";          // "url" oder "google"; leer = aus Altdaten ableiten
	std::string data_url_key_file = "";   // optionale Schlüsseldatei für Daten-URLs (nur der Pfad)
	std::vector<std::string> kopf_fields; // leer = alle verfügbaren Felder anzeigen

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

// Effektive URL-Quelle: gespeicherte Wahl, sonst "google", wenn nur eine Formular-ID
// existiert (Bestandsnutzer), sonst die allgemeine URL-Quelle.
std::string effective_url_source(const TextboxSettings &s);
// Google-Forms-Felder in den Einstellungen nur, wenn die Quelle genutzt wird oder schon
// eine Form-ID eingetragen ist (sonst verwirren sie bei rein generischen Importen).
bool google_forms_in_use(const TextboxSettings &s);

// Gewählter AI-Anbieter, leer -> "openrouter".
std::string effective_ai_provider(const TextboxSettings &s);
// Einstellungen eines Anbieters; "openrouter" liest Key-Pfad/Modell aus den alten Feldern.
AiProviderSettings ai_provider_settings(const TextboxSettings &s, const std::string &provider_id);
// Gegenstück: "openrouter" schreibt in die alten Felder, leere Einträge entfallen.
void set_ai_provider_settings(TextboxSettings &s, const std::string &provider_id, const AiProviderSettings &v);

// Überführt einen alten ai_system_prompt in <config_dir>/master-prompt.txt, sofern noch keine
// Prompt-Datei gesetzt ist. true = Einstellungen geändert (danach speichern). Schlägt das
// Schreiben fehl, bleibt der alte Text unangetastet, damit nichts verloren geht.
bool migrate_legacy_ai_prompt(TextboxSettings &s, const std::string &config_dir, std::string &written_path);

struct TextboxQuickProfile {
	std::string name;
	std::vector<TextboxCard> cards;

	bool operator==(const TextboxQuickProfile &other) const { return name == other.name && cards == other.cards; }
};

// Undo-relevanter Teil des Zustands (alles Persistierte außer next_id:
// Karten-IDs werden nie wiederverwendet, next_id läuft daher nie zurück).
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

// Szenen-Item einer Karten-Quelle, wie es zuletzt in der Szenensammlung lag
// (Transform, Crop, Sichtbarkeit, Ebene). Grundlage fuer das Wiederanlegen einer
// Quelle, die beim Laden fehlt.
struct TextboxScenePlacement {
	std::string scene; // Szene oder Gruppe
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

// Karten-ID -> Szenensammlung -> Platzierungen. Pro Sammlung, weil eine Quelle in
// einer anderen Sammlung nie gefehlt hat, sondern dort nie platziert war.
using TextboxSceneRecords = std::map<std::string, std::map<std::string, std::vector<TextboxScenePlacement>>>;

class TextboxState {
public:
	std::vector<TextboxCard> cards;
	int next_id = 1;            // Id-Zähler; Ids "box1","box2",... werden NIEMALS wiederverwendet
	std::string active_profile; // Name des zuletzt angewandten Schnell-Profils
	TextboxSettings settings;
	std::vector<TextboxQuickProfile> quick_profiles;
	// Wo die Karten-Quellen zuletzt lagen (nur geschrieben, wenn nicht leer).
	// Bewusst nicht Teil von Undo: es beschreibt die Szenensammlung, nicht die Karten.
	TextboxSceneRecords scene_records;
	// Karten-ID -> noch unbenannte CSS-Regelzeilen (frisch per "+"). Nicht in card.style
	// (kein ungueltiges CSS) und nie im JSON, aber Teil von Undo: sonst holte ein Undo
	// den Kartenstand zurueck, waehrend die Zeile im Dock einfach stehen blieb.
	std::map<std::string, std::vector<TextboxStyleRule>> pending_style;
	// Einstufiges Undo für destruktive Aktionen im Dock (Karten löschen/leeren/
	// umbenennen/duplizieren, Regelzeilen +/-, Import, Schnell-Profil, Restore). undo_pre_ ist der
	// Stand VOR der Aktion, undo_post_ der Stand direkt danach (beim ersten
	// Speichern nach undo_capture() festgehalten). Weicht der aktuelle Stand
	// später von undo_post_ ab (unabhängige Bearbeitung), verfällt das Undo —
	// sonst würde es diese Bearbeitung stillschweigend mit zurückdrehen.
	TextboxUndoData undo_data() const; // aktueller undo-relevanter Stand
	void undo_capture();               // Vorher-Stand sichern, Undo aktivieren
	// Wie undo_capture, aber mit einem schon vorher gesicherten Vorher-Stand
	// (Restore ersetzt den Zustand, bevor das Undo aktiviert werden kann).
	void undo_capture_from(TextboxUndoData pre);
	bool undo_available() const { return undo_available_; }
	bool undo_post_recorded() const { return undo_post_recorded_; }
	const TextboxUndoData &undo_pre() const { return undo_pre_; }
	void undo_record_post();         // Nachher-Stand festhalten (einmal je Aktion)
	bool undo_valid() const;         // Undo verfügbar und seit der Aktion unverändert
	bool undo_invalidate_if_stale(); // true = Undo war verfügbar und ist jetzt verfallen
	void undo_clear();
	bool undo_apply(); // stellt undo_pre_ her; next_id wird nie zurückgesetzt
	// Bei jedem Speichern: das erste nach undo_capture() hält den Nachher-Stand
	// fest, jedes spätere prüft auf Verfall. true = Undo ist eben verfallen.
	bool undo_note_save();

	void reset();
	std::string load(const std::string &path); // "" = ok; sonst Fehlerbeschreibung
	// Atomar (tmp + rename). Nach erfolgreichem Ersetzen wird der vorherige,
	// gültige Dateiinhalt als <path>.bak abgelegt (rotiert: immer genau eine
	// Vorversion). "" = ok; sonst Fehlerbeschreibung (Datei bleibt unverändert).
	std::string save(const std::string &path) const;
	std::string restore_backup(const std::string &path); // "" = ok; bei Fehler bleibt State unverändert

	std::string serialize_json() const;
	std::string deserialize_json(const std::string &json_str);

	const TextboxCard *find(const std::string &id) const;

	// Hebt next_id über jede numerische "boxN"-ID der Karten (z. B. nach Umbenennen).
	void sync_next_id();
	TextboxCard &add_card(); // vergibt immer eine ID, die keine bestehende Karte trägt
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

// Wohin ein Import geschrieben wird: ab Karte start (0-basiert, Karten davor bleiben
// unberuehrt). clear_rest leert die Karten hinter dem importierten Bereich; aus ist der
// Standard, damit ein Teil-Import nicht den Rest des Ablaufs loescht.
struct ImportPlacement {
	std::size_t start = 0;
	bool clear_rest = false;
};

// Werte eines Import-Eintrags auf die Zeilen einer Karte verteilen. Der Aufbau der Karte
// (Zeilen-Namen, Anzahl, Vorlage, CSS-Regeln) bleibt unverändert:
//   1. Werte mit Namen gehen in die Zeile gleichen Namens ("Titel" -> "--titel"),
//   2. die übrigen der Reihe nach in die freien Zeilen (ein leerer Wert hält seinen Platz),
//   3. was nicht mehr passt, wird mit " · " an die letzte Zeile angehängt.
// Nicht belegte Zeilen werden geleert. Karten ohne eigene Zeilen behalten zeile1..3.
void fill_card_from_entry(TextboxCard &card, const ImportEntry &entry);

// Leere Karte mit dem Aufbau von tpl (Zeilen-Namen, Vorlage, CSS-Regeln, Farben, Animation),
// ohne Text; die ID setzt der Aufrufer.
TextboxCard card_structure_copy(const TextboxCard &tpl);

// Import-/AI-Ergebnis auf die Karten anwenden — eine Regel fuer alle Wege:
// Karte start+i bekommt entries[i] (fill_card_from_entry; "Leeren" aufgehoben). Fehlende
// Karten werden angelegt (IDs aus next_id) und übernehmen den Aufbau der letzten vorhandenen
// Karte. Mit clear_rest werden die Karten dahinter geleert (Zeilen-Namen bleiben), ihre
// zeile1 bleibt nur, wenn keep_zeile1(karte, index) zutrifft. start > Kartenzahl haengt an.
void apply_lines_to_cards(TextboxState &state, const std::vector<ImportEntry> &entries,
			  const ImportPlacement &placement,
			  const std::function<bool(const TextboxCard &, std::size_t)> &keep_zeile1);

// Frueheres Verhalten: ab Karte 1, ueberzaehlige Karten geleert.
void apply_points_to_cards(TextboxState &state, const std::vector<ImportEntry> &entries,
			   const std::function<bool(const TextboxCard &, std::size_t)> &keep_zeile1);

// Zeilen-Namen der Karten (ohne "--", Reihenfolge des ersten Auftretens), z. B. als
// Feldliste für die AI. Ohne Karten: die drei Standard-Zeilen.
std::vector<std::string> card_field_names(const std::vector<TextboxCard> &cards);

// Szenen-Records. Regel: eine Karten-Quelle wird beim Laden einer Sammlung nur dort
// wieder angelegt, wo sie laut Record lag und jetzt fehlt. Der Record folgt dem
// tatsaechlichen Stand, solange die Sammlung geladen ist (Speichern der Sammlung,
// Entfernen eines Items): entfernt der Nutzer ein Item selbst, verschwindet es aus
// dem Record und kommt nicht wieder. Fehlt es dagegen erst beim Laden (Sammlung
// ausserhalb von OBS geaendert, Absturz, Fremd-Werkzeug), steht es noch im Record.
// Loeschen der Karte oder Entfernen ueber das Plugin verwirft den Record; "Leeren"
// entfernt nichts und laesst ihn stehen.

// Setzt den Record der Karte fuer eine Sammlung; leere Liste = Eintrag entfernen.
// true = geaendert.
bool scene_record_set(TextboxState &state, const std::string &card_id, const std::string &collection,
		      const std::vector<TextboxScenePlacement> &placements);
// Alle Records der Karte verwerfen (Karte geloescht, Quelle ueber das Plugin entfernt).
bool scene_record_forget(TextboxState &state, const std::string &card_id);
// Records gehen mit der Karte mit (ID-Umbenennung); ein vorhandener Ziel-Record wird ersetzt.
bool scene_record_rename_card(TextboxState &state, const std::string &old_id, const std::string &new_id);
// Sammlung in OBS umbenannt.
bool scene_record_rename_collection(TextboxState &state, const std::string &old_name, const std::string &new_name);
// Records von Karten verwerfen, die es nicht mehr gibt.
bool scene_records_prune(TextboxState &state);
// Record-Platzierungen, die wieder anzulegen sind: Szene existiert noch und die
// Karten-Quelle liegt dort nicht. Ohne Record nichts.
std::vector<TextboxScenePlacement>
scene_placements_to_recreate(const std::vector<TextboxScenePlacement> &recorded,
			     const std::function<bool(const std::string &)> &scene_exists,
			     const std::function<bool(const std::string &)> &card_in_scene);
