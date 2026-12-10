/*
 * textbox-dock-helpers.hpp — kleine, zustandslose Helfer, die mehrere Teile des
 * Docks gemeinsam nutzen (Dock, Kartenzeile, Dialoge, Szenen-Sync).
 */

#pragma once

#include "textbox-ai.hpp"
#include "textbox-dock-logic.hpp"
#include "textbox-state.hpp"

#include <QFileDialog>
#include <QString>

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

class QLabel;
class QToolButton;
class QWidget;

namespace tb::ui {

// Anzahl der Standardkarten bei fehlender oder beschädigter State-Datei.
constexpr int kDefaultCardCount = 12;

// UI-Zustand der Dialoge (zuletzt geöffneter Tab / Schienen-Eintrag) in ui-state.json.
int tb_load_ui_int(const std::string &state_path, const char *key, int def_val);
void tb_save_ui_int(const std::string &state_path, const char *key, int val);
std::string tb_load_ui_string(const std::string &state_path, const char *key);
void tb_save_ui_string(const std::string &state_path, const char *key, const std::string &val);

// Hinweis-Label (objectName tbHint) gedämpft. Dialoge erhalten kein Plugin-QSS und das
// OBS-QSS setzt QWidget { color }, daher die Farbe am Label selbst (Palette-Rolle hint_text).
void tb_mark_hint(QLabel *label);

// Rahmenfarbe fuer Karten-Gruppen (aus der OBS-Palette).
QString tb_group_border_color();

// template_id im Vorlagen-Ordner auf den einfachen Namen kürzen.
QString normalize_template_id(const QString &raw);

// Label der Karten-Suche ("id · titel"), reine Logik in textbox-dock-logic.
using tb::logic::card_search_label;

// Optionen aller Datei-Picker (nativer Windows-Dialog).
QFileDialog::Options dialog_options();

// Einklappbare Abschnittsüberschrift.
QToolButton *make_section_toolbtn(const QString &text, QWidget *parent);

// Referenz-Index (Markdown-Tabelle) für die Titel-Anreicherung beim Import.
std::map<std::string, std::pair<std::string, std::string>> load_reference_table(const std::string &referenz_path);

// Standardkarte boxN mit den Standard-Kartenfarben.
TextboxCard make_default_card(std::size_t i);

// zeile1 der Karte i entspricht einem Standard-Eintrag.
bool is_standard_card(const TextboxCard &c, std::size_t i);

// AI-/Import-Punkte als zeile1..3 fuer apply_points_to_cards.
std::vector<std::array<std::string, 3>> ai_points_to_lines(const std::vector<textbox_ai::AiPoint> &points);

// Kartendaten live in vorhandene Browser-Quellen pushen (textbox-dock-scene.cpp).
void push_card_live(const TextboxCard &card, const TextboxSettings &settings);

} // namespace tb::ui
