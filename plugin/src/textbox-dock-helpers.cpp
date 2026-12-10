/*
 * textbox-dock-helpers.cpp — gemeinsame Helfer des Docks (siehe Header).
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock-helpers.hpp"
#include "textbox-ai.hpp"
#include "textbox-dock-metrics.hpp"
#include "textbox-html.hpp"
#include "textbox-import.hpp"
#include "textbox-palette.hpp"
#include "textbox-profiles.hpp"

#include <obs.h>

#include <QDir>
#include <QFileInfo>
#include <QToolButton>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
/* UI-Zustand der Haupt-Dialoge (zuletzt geöffneter Tab / Schienen-
 * Eintrag) als obs_data neben der State-Datei — analog zu Advanced Scene
 * Switchers SaveLastOpenedTab/SetCurrentTab (tab-helpers.cpp). */
static std::string tb_ui_state_path(const std::string &state_path)
{
	if (state_path.empty())
		return {};
	return (std::filesystem::u8path(state_path).parent_path() / "ui-state.json").u8string();
}
} // namespace

namespace tb::ui {

int tb_load_ui_int(const std::string &state_path, const char *key, int def_val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return def_val;
	obs_data_t *data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		return def_val;
	obs_data_set_default_int(data, key, def_val);
	const int val = static_cast<int>(obs_data_get_int(data, key));
	obs_data_release(data);
	return val;
}

void tb_save_ui_int(const std::string &state_path, const char *key, int val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return;
	obs_data_t *data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		data = obs_data_create();
	obs_data_set_int(data, key, val);
	obs_data_save_json_safe(data, path.c_str(), "tmp", "bak");
	obs_data_release(data);
}

/* Rahmenfarbe fuer Karten-Gruppen: aus der OBS-Palette (Window -> WindowText). */
QString tb_group_border_color()
{
	return tb_palette::css(tb_palette::group_border());
}

// Normalisiert eine template_id: liegt ein absoluter Pfad innerhalb des
// Vorlagen-Ordners (plugin_config/textbox-studio/templates), wird auf den
// einfachen Dateinamen ohne .html-Extension verkürzt.
// Pfade außerhalb bleiben unverändert.
QString normalize_template_id(const QString &raw)
{
	if (raw.isEmpty())
		return raw;
	const std::string tpl_dir = textbox_html::templates_dir();
	if (tpl_dir.empty())
		return raw;
	const QDir tpl_qdir(QString::fromStdString(tpl_dir));
	const QFileInfo fi(raw);
	// Nur absolute Pfade normalisieren; relative (einfache Namen) belassen.
	if (!fi.isAbsolute())
		return raw;
	// Prüfen, ob der Pfad innerhalb des Vorlagen-Ordners liegt.
	if (!fi.absoluteFilePath().startsWith(tpl_qdir.absolutePath() + '/', Qt::CaseInsensitive))
		return raw;
	// Im Vorlagen-Ordner: nur Basisname ohne Extension zurückgeben.
	// Der vollständige Pfad bleibt für den ToolTip erhalten.
	return fi.completeBaseName();
}

// M7-1: Label-Format der Karten-Suche ("id · titel", Titel getrimmt + auf 20
// Zeichen gekürzt; leer = nur id). Ein Helper für beide Aufrufstellen
// (textChanged-Lambda + refresh_top_row).
QString card_search_label(const QString &id, const QString &title)
{
	QString t = title.trimmed();
	if (t.size() > 20)
		t = t.left(20);
	return t.isEmpty() ? id : QStringLiteral("%1 · %2").arg(id, t);
}

// Regel: alle Datei-Picker nutzen den NATIVEN Windows-Dialog,
// kein Qt-eigener Dialog.
QFileDialog::Options dialog_options()
{
	return QFileDialog::Options();
}

// Abschnittsüberschrift als QToolButton (einklappbare Bereiche).
QToolButton *make_section_toolbtn(const QString &text, QWidget *parent)
{
	auto *btn = new QToolButton(parent);
	btn->setObjectName(QStringLiteral("tbFieldLabel"));
	btn->setAutoRaise(true);
	btn->setText(text);
	btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
	btn->setContentsMargins(0, 0, 0, 0);
	btn->setFixedHeight(tb_bar_h(parent)); // so hoch wie die Chips derselben Kopfzeile
	return btn;
}

std::map<std::string, std::pair<std::string, std::string>> load_reference_table(const std::string &referenz_path)
{
	if (referenz_path.empty())
		return {};
	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(referenz_path);
	if (!std::filesystem::exists(fsp, ec) || ec)
		return {};
	std::ifstream in(fsp, std::ios::binary);
	if (!in.is_open())
		return {};
	std::ostringstream ss;
	ss << in.rdbuf();
	return textbox_ai::parse_reference_table(ss.str());
}

// Erzeugt eine Standardkarte für Index i (box1..boxN) mit Standardprofil "Karte Dunkel".
TextboxCard make_default_card(std::size_t i)
{
	TextboxCard c;
	c.id = "box" + std::to_string(i + 1);
	c.profile = "Karte Dunkel";
	if (const TextboxProfile *prof = profile_by_name(c.profile)) {
		profile_apply(*prof, c);
	}
	return c;
}

// Prüft, ob zeile1 der Karte i einem Standard-Eintrag entspricht.
bool is_standard_card(const TextboxCard &c, std::size_t i)
{
	return i < textbox_import::PROGRAM_POINTS.size() && c.zeile1 == textbox_import::PROGRAM_POINTS[i];
}

// Nach dem Löschen eines Farbprofils referenzieren Karten evtl. einen
// nicht mehr existierenden Namen und das Combo wäre dauerhaft leer (seeded
// verhindert Nachsaat). Defaults nachsaaten, damit die Profilfunktion nicht
// tot ist; Karten mit dangling-Profilreferenz auf "" setzen (baked Farben
// bleiben sichtbar). Liefert true, wenn Defaults nachgesät wurden.
bool reconcile_profiles_after_delete(TextboxState &state)
{
	const bool reseeded = textbox_ensure_profiles_available(state.color_profiles);
	for (auto &c : state.cards) {
		if (!c.profile.empty() && !textbox_profile_lookup(c.profile, state.color_profiles))
			c.profile = "";
	}
	if (!state.active_profile.empty() && !textbox_profile_lookup(state.active_profile, state.color_profiles))
		state.active_profile.clear();
	return reseeded;
}

} // namespace tb::ui
