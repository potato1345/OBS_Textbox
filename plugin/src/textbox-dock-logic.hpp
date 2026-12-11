/*
 * textbox-dock-logic.hpp — reine Rechen-Logik des Docks (nur QtCore, keine
 * Widgets, kein libobs), damit sie ohne OBS in textbox-dock-logic-tests läuft.
 */

#pragma once

#include "textbox-state.hpp"

#include <QHash>
#include <QString>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tb::logic {

// Verschiebt das Element from an die Stelle to (die übrigen rücken nach).
// false = nichts verschoben (gleicher Index oder Index außerhalb).
template<typename T> bool move_item(std::vector<T> &v, int from, int to)
{
	const int n = static_cast<int>(v.size());
	if (from < 0 || from >= n || to < 0 || to >= n || from == to)
		return false;
	T x = std::move(v[static_cast<std::size_t>(from)]);
	v.erase(v.begin() + from);
	v.insert(v.begin() + to, std::move(x));
	return true;
}

// ── Sortier-Animation der Regelzeilen (RowSortAnimator) ───────────────────
// Ruhe-Geometrie einer Zeile im Section-Layout.
struct SortRow {
	int top = 0;
	int h = 0;
};

// Versatz der gezogenen Zeile, begrenzt auf den Bereich von erster bis letzter Zeile.
double sort_clamp_offset(const std::vector<SortRow> &rows, int drag, double dy);

// Zielslot = Anzahl Zeilen, die oberhalb der gezogenen landen.
int sort_target_slot(const std::vector<SortRow> &rows, int drag, double top_now, double bottom_now);

// Reihenfolge der Zeilen-Indizes, wenn die gezogene Zeile in Slot target landet.
std::vector<int> sort_order_for(int count, int drag, int target);

// Versatz je Zeile (Index wie rows) zur Ruhe-Position, wenn die Zeilen in order
// mit spacing untereinander liegen.
std::vector<double> sort_slot_offsets(const std::vector<SortRow> &rows, const std::vector<int> &order, int spacing);

// ── Kartenliste ───────────────────────────────────────────────────────────
// Mindesthöhe der Kartenliste: QListView legt spacing ober- UND unterhalb jedes
// Items ab; measured_insets (Liste minus Viewport) erst, wenn gelayoutet.
int card_list_min_height(const std::vector<int> &item_heights, int spacing, int pad_top, int pad_bottom,
			 std::optional<int> measured_insets);

// Neue Kartenreihenfolge (Such-Popup-Drag) mit moeglichst wenig Neuaufbau:
// Indizes in wanted, deren Listen-Eintrag neu eingefuegt werden muss
// (aufsteigend). Alle anderen bilden die laengste schon richtig geordnete
// Teilfolge und behalten ihr Widget. nullopt = shown und wanted enthalten nicht
// dieselben eindeutigen IDs -> kompletter Neuaufbau.
std::optional<std::vector<int>> cards_to_reinsert(const std::vector<std::string> &shown,
						  const std::vector<std::string> &wanted);

// Mausrad der Kartenliste: Rohschritt aus angleDelta/pixelDelta (pixelDelta
// gewinnt; angleDelta anteilig 60 px je Raste, Teil-Rasten mind. 1 px in ihre Richtung).
int wheel_step(int angle_delta_y, double pixel_delta_y);
// Zeilen-Pitch (Höhe der ersten Karte; 0 = keine Karte -> 40).
int wheel_pitch(int first_item_h);
// Ein Tick scrollt höchstens einen Pitch (riesige pixelDelta sprangen sonst ans Ende); 0 bleibt 0.
int capped_step(int step, int pitch);
// Ziel des Scrollbalkens: von base (laufendes Ziel oder aktueller Wert) aus.
int wheel_target(int base, int capped, int min_v, int max_v);
// Such-Popup (eine Zeile je Rad-Tick): +1 = naechste Zeile, -1 = vorige, 0 = noch
// nicht genug. Touchpads melden nur pixelDelta in kleinen Stuecken; die werden in
// accum gesammelt, bis eine Zeilenhoehe (pitch) erreicht ist.
int wheel_row_step(int angle_delta_y, int pixel_delta_y, int &accum, int pitch);

// ── Karten-Suche ──────────────────────────────────────────────────────────
// "id · titel" (Titel getrimmt, auf 20 Zeichen = Graphem-Cluster gekürzt; leer = nur id).
QString card_search_label(const QString &id, const QString &title);
// Filter der Such-Liste; query ist bereits getrimmt.
bool search_matches(const QString &query, const QString &text, const QString &id);

// Objektname des Einstellungs-Tabs zu einem früher gespeicherten Tab-Index. Bis 1.2.73
// galt die Reihenfolge mit „Farbprofile“ (Index 3); "" = Tab gibt es nicht mehr.
std::string legacy_settings_tab(int index);

// ── Vorlagen ──────────────────────────────────────────────────────────────
// Absoluter Pfad im Vorlagen-Ordner tpl_dir -> Basisname ohne Endung; sonst unverändert.
QString normalize_template_id(const QString &raw, const QString &tpl_dir);

// ── Generelle CSS-Regeln ──────────────────────────────────────────────────
struct RuleSplit {
	std::vector<TextboxStyleRule> valid;
	std::vector<TextboxStyleRule> pending;
};
// raw: name = Rohtext des Namensfelds. Regeln, deren bereinigter Name leer ist,
// bleiben mit Rohnamen als "pending" im Dock, bis sie benannt sind.
RuleSplit split_valid_rules(const std::vector<TextboxStyleRule> &raw,
			    const std::function<std::string(const std::string &)> &sanitize_name);

// "1 Eintrag" / "3 Einträge": Zahl plus Singular- oder Pluralform (nur 1 ist Singular).
QString count_noun(qulonglong n, const QString &one, const QString &many);

// Kartenliste vor/nach einem Import: welche Karten-Widgets neu gebaut werden muessen.
// structural = Karten entfernt oder Reihenfolge/IDs vorne geaendert -> alles neu.
struct CardListDiff {
	bool structural = false;
	std::vector<std::size_t> changed; // Index in after, Karte existierte schon
	std::vector<std::size_t> added;   // Index in after, hinten angehaengt
};
CardListDiff diff_card_list(const std::vector<TextboxCard> &before, const std::vector<TextboxCard> &after);

// Vorschau-Tabellen: Breiten aller Spalten ausser der letzten (die streckt sich).
// Jede bekommt ihren Inhalt, mindestens min_w (Kopf lesbar), hoechstens 35 % des
// Viewports — lange Zellen werden gekuerzt statt die letzte Spalte wegzuschieben.
std::vector<int> preview_column_widths(const std::vector<int> &content_w, const std::vector<int> &min_w,
				       int viewport_w);

// ── Klappzustaende der Karten (ui-state.json, Key "cardCollapse") ───────
// Pro Karte nur die Abschnitte, die der Nutzer umgeschaltet hat; fehlende behalten
// beim Laden den Standard (SPEZIFISCHE offen, GENERELLE zu, Stil-Bereich offen).
// Nur Karten aus card_ids werden geschrieben (geloeschte fallen heraus).
QString collapse_states_to_json(const QHash<QString, bool> &rows, const QHash<QString, bool> &css,
				const QHash<QString, bool> &style, const std::vector<std::string> &card_ids);
// Ungueltiges JSON oder falsche Typen werden ignoriert (alte ui-state.json ohne Key).
void collapse_states_from_json(const QString &json, QHash<QString, bool> &rows, QHash<QString, bool> &css,
			       QHash<QString, bool> &style);

} // namespace tb::logic
