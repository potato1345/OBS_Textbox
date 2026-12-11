/*
 * textbox-dock.hpp — Haupt-Bedienpanel (Qt QFrame) für Textbox in OBS Studio (v3).
 *
 * Zweck:
 *   - Definiert die TextboxDock-Klasse als QFrame (derives from QFrame like
 *     PTZControls in obs-ptz; no OBSDock intermediate class).
 *   - Object name "OBSDock" set for theme matching.
 *   - Ermöglicht das Bearbeiten, Senden, Leeren und Löschen von Textbox-Karten.
 *   - Integriert Import-Dialoge (Google Forms, Datei, AI), Profilverwaltung und Einstellungen.
 */

#pragma once

#include "textbox-ai.hpp"
#include "textbox-import.hpp"
#include "textbox-jobs.hpp"
#include "textbox-scene.hpp"
#include "textbox-state.hpp"

#include <obs.h>
#include <obs-frontend-api.h>
#include <util/config-file.h>

#include <QFrame>
#include <QDockWidget>
#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QToolButton>
#include <QPushButton>
#include <QAbstractButton>
#include <QIcon>
#include <QWidget>
#include <QTimer>
#include <QLineEdit>
#include <QListView>
#include <QComboBox>
#include <QHash>
#include <QSet>
#include <QStyledItemDelegate>
#include <QScrollBar>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QWheelEvent>

#include <filesystem>
#include <functional>
#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <array>
#include <vector>

#include <QListWidget>
#include <QPointer>
#include <QTimeLine>

class QLabel;
class QListWidgetItem;
class QMenu;
class QToolButton;
class QScrollArea;
class QVBoxLayout;
class QDialog;
class SearchReorderView;
class SearchPopup;
class SearchCombo;
namespace tb::ui {
class CardRowBuilder;
}

/**
 * CardListWidget — Kartenliste des Docks.
 *
 * Überschreibt nur das Mausrad (gibt es gedeckelt und animiert an die
 * scrollende Dock-ScrollArea weiter) und klemmt die viewportSizeHint-Breite
 * auf die Viewport-Breite. Kein Drag-Reorder: sortiert wird nur über die
 * Kartensuche (SearchReorderView).
 */
class CardListWidget : public QListWidget {
	Q_OBJECT
public:
	explicit CardListWidget(QWidget *parent = nullptr) : QListWidget(parent) {}
	void set_viewport_margins(int l, int t, int r, int b) { setViewportMargins(l, t, r, b); }

	// Ausgeklappte Karten-Inhalte duerfen via viewportSizeHint die
	// ScrollArea-Viewport-Breite nicht permanent aufblaehen (Collapse setzt sie
	// nicht zurueck). Breite wird auf die Viewport-Breite geklemmt;
	// Hoehe bleibt unveraendert.
	QSize viewportSizeHint() const override
	{
		QSize s = QListWidget::viewportSizeHint();
		QWidget *vw = viewport();
		if (vw && vw->width() > 0 && s.width() > vw->width())
			s.setWidth(vw->width());
		return s;
	}

protected:
	void wheelEvent(QWheelEvent *event) override;

private:
	QTimeLine *scroll_anim_ = nullptr;
	int scroll_target_ = 0;
};

/**
 * Haupt-UI-Panel des Plugins, eingebettet als QFrame in OBS Studio.
 * Leitet direkt von QFrame ab (wie PTZControls in obs-ptz).
 * setObjectName("OBSDock"), damit das OBS-Theme es erkennt und malt.
 */
class TextboxDock : public QFrame {
	Q_OBJECT

public:
	explicit TextboxDock(const std::string &state_path, QWidget *parent = nullptr);
	~TextboxDock() override;

	// Start-Heal (einmal bei FINISHED_LOADING / nach Sammlungswechsel): Karten-HTML
	// neu schreiben und vorhandene Browser-Quellen neu laden. Angelegt wird nur eine
	// Quelle, die laut Szenen-Record in dieser Sammlung lag und jetzt fehlt.
	void ensure_card_sources();

	// Szenen-Record der Karte aus dem tatsaechlichen Stand der geladenen Sammlung
	// (nur waehrend die Sammlung geladen ist; siehe textbox-state.hpp).
	void record_card_scenes(const std::string &card_id);
	// Klappzustaende in ui-state.json festhalten (nach jeder Umschaltung), damit sie
	// einen OBS-Neustart ueberleben.
	void save_collapse_state();
	// Umbenannte Karte behaelt ihre Klappzustaende.
	void rename_collapse_state(const std::string &old_id, const std::string &new_id);

	// Shutdown (OBS_FRONTEND_EVENT_EXIT / Destruktor): offene Debounce-Änderungen
	// sofort speichern — sonst gingen die letzten 150 ms Bearbeitung verloren.
	void flush_pending_save();
	// Frontend-Event-Callback (Heal, Sammlungswechsel, Exit) anmelden.
	void register_frontend_callbacks();
	// Frontend-Event-Callback genau einmal abmelden, solange die Frontend-API
	// noch lebt (bei EXIT); spätere Aufrufe sind No-Ops.
	void remove_frontend_callback();
	// Start-Warnung (beschädigter Zustand) nach FINISHED_LOADING erneut anzeigen.
	void show_startup_warning();

public slots:
	/* Dock + offene Dialoge nach OBS-Palette-Wechsel neu einfaerben. */
	void refreshTheme();
	/* Buendelt Palette-/Theme-Events zu einem Refresh im naechsten Event-Loop. */
	void schedule_palette_refresh();

protected:
	/* qApp-EventFilter: QEvent::ApplicationPaletteChange -> schedule_palette_refresh. */
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	// Baut die Kartenzeilen (textbox-card-row.cpp) und braucht dafuer den Dock-Zustand.
	friend class tb::ui::CardRowBuilder;
#ifdef ENABLE_FRONTEND_API
	// Frontend-Event-Callback (C-Signatur fuer obs_frontend_add_event_callback)
	// pflegt frontend_loaded_ und removed_placements_.
	friend void textbox_self_heal_event(enum obs_frontend_event event, void *data);
#endif
	// Aufbau im Konstruktor, in dieser Reihenfolge (Widget- und Fokus-Reihenfolge
	// haengen daran).
	struct ToolbarButtons {
		QPushButton *add = nullptr;
		QPushButton *undo = nullptr;
		QPushButton *import = nullptr;
		QPushButton *settings = nullptr;
	};
	QVBoxLayout *build_scroll_viewport();
	void build_header_band(QVBoxLayout *root_layout);
	void build_profile_combo(QWidget *tbTopRow, int tb_btn_sz);
	void build_card_search(QWidget *tbTopRow, int tb_btn_sz);
	void build_dock_status(QWidget *tbTopRow, QVBoxLayout *tb_layout);
	void build_card_list(QFrame *content);
	ToolbarButtons build_toolbar_band(QVBoxLayout *root_layout, QFrame *content);
	void wire_undo(QPushButton *tool_undo);
	void wire_header_signals();
	// Zustand laden; beschaedigte Datei sichern und auf .bak / Standardkarten ausweichen.
	void load_state_with_recovery();
	// Undo-Button an den Undo-Zustand angleichen.
	void sync_undo_button();
	// Vorher-Stand fuer einstufiges Undo sichern und den Undo-Button aktivieren.
	void capture_undo_snapshot();
	// Karte fuer das HTML-Neuschreiben vormerken und das verzoegerte Speichern starten.
	void mark_card_dirty_and_schedule(const std::string &card_id);
	// Durchsucht state_.cards nach der ID; nullptr bei Nichtfund (mutable access).
	TextboxCard *find_card_mut(const std::string &id);
	// Baut die komplette Qt-Widget-Zeile für eine Karte (ID-Bar, Zeilen, CSS-Regeln, Profil, Aktionen)
	// und fügt sie als QListWidgetItem in tbCardList_ ein (row < 0: ans Ende). Gibt das Item zurück.
	QListWidgetItem *create_row_item(const TextboxCard &card, int row = -1);
	// Item-Hoehe eines Karten-Widgets an dessen aktuellen sizeHint angleichen
	// (ausgeloest von QEvent::LayoutRequest des Karten-Widgets, gebuendelt).
	void schedule_item_resync(QWidget *card_widget);
	void sync_item_height(QWidget *card_widget);
	// Entfernt alle Zeilen-Widgets und baut sie aus state_.cards neu auf.
	void rebuild_rows();
	// Kompletter Neuaufbau (Undo, Loeschen) ohne Scroll-Sprung: Fokus aus den
	// Karten nehmen und die dock_scroll_-Position ueber den Rebuild halten.
	void rebuild_rows_keep_scroll();
	// PTZ rechnet seine Button-Groesse erst nach dem Theme-Polish
	// (QDockWidget font-size) im showEvent neu — im Konstruktor ist der
	// App-Font noch ungepolisht (30px). Diese Methode rechnet tb_icon_sz am
	// gepolishten Font, resize alle IconSquareButtons/Combos/Edits und baut
	// die Karten neu. Laeuft ueber schedule_layout_pass(); refreshTheme ruft sie direkt.
	void refresh_icon_sizes();
	// EIN gebuendelter Layout-Durchlauf im naechsten Event-Loop (Icon-Groessen,
	// Card-Flucht, gedeckelte Namensbreiten). Ausgeloest von Show/Resize, Font-/
	// Style-/Polish-/Bildschirmwechsel und Show/Resize der OBS-Referenzknoepfe —
	// statt fester Nachmess-Timer, die auf langsamen Starts zu frueh kamen.
	void schedule_layout_pass();
	bool layout_pass_pending_ = false;
	void apply_top_row_margins();   // Top-Row-Margins/Combo-Breite nach finaler Groesse
	void position_profil_del_btn(); // Figma Group 1: Papierkorb als Overlay rechts in der Profil-Combo
	void rebuild_deferred(const std::string &card_id); // Collapse/Add/Delete: Karte neu (naechster Event-Loop)
	void rebuild_card(const std::string &card_id);     // nur diese Karte neu bauen, Scroll halten
	// Kartenliste an die Reihenfolge in state_.cards angleichen; baut nur die
	// verschobenen Karten neu (Such-Popup-Drag: ein Neuaufbau aller Karten fror
	// das Dock sekundenlang ein, der Cursor blieb so lange die Hand).
	void apply_card_order();
	// Kartenliste: Mindesthoehe = Summe der Item-Hoehen (Qt-6.8-Scroll-Workaround,
	// dock_scroll_ scrollt nur darueber). Nach JEDER Item-Hoehen-Aenderung rufen.
	void update_card_list_height();
	// Karten-Suche: Zeilen des Such-Popups nach dem aktuellen Suchtext ein-/ausblenden.
	void apply_search_filter();
	// Karten-Suche: Eintragstext einer Karte (eine Regel fuer alle Pfade: id + zeile3).
	void update_search_entry(const std::string &card_id);
	// Such-Popup schliessen (Dock versteckt/abgedockt/verschoben, OBS inaktiv).
	void hide_search_popup(const char *why);
	bool dock_signals_connected_ = false;
	int m_icon_sz_applied = -1;

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override; // Such-Popup mit dem Dock schliessen
	// PTZ recalct seine Groesse in resizeEvent — der Dock-Resize occurs erst
	// nach Theme/Font-Anwendung, also fangt er die vergroesserte Schrift.
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;
	bool event(QEvent *event) override;
	// Aktualisiert die beiden Top-Combos (Schnellprofile + Kartensuche).
	void refresh_top_row();
	// Aktiviert/deaktiviert den Löschen-Button des Schnellprofil-Combos.
	void sync_profil_del_state();
	// Wendet ein Schnellprofil an (setzt Karten + Zustand + live-Sync).
	void apply_quick_profile(const std::string &name);
	// Hebt eine Kartenzeile kurz farblich hervor (scrollt zu ihr).
	void flash_row(const std::string &card_id);
	// Karte hinzufügen, Import-/Einstellungs-/Profil-Dialoge öffnen.
	void on_add_card();

	void on_open_import_dialog();
	// Datenarchiv (textbox-import-dialog.cpp): eine Methode je Seite und je Job.
	struct ImportDialogUi;
	void build_import_url_page(QDialog &dlg, QVBoxLayout *page_url, ImportDialogUi &ui);
	void build_import_file_page(QDialog &dlg, QVBoxLayout *page_file, ImportDialogUi &ui);
	void build_import_ai_page(QDialog &dlg, QVBoxLayout *page_ai, ImportDialogUi &ui);
	// Einreichungs-/Kopfdaten-Ansicht (geteilte Lambdas der URL-Seite).
	void make_import_service_views(ImportDialogUi &ui);
	void wire_import_services(QDialog &dlg, const ImportDialogUi &ui);
	// Erfolg/Fehler eines URL- oder Datei-Imports im UI-Thread anzeigen.
	void make_import_handlers(ImportDialogUi &ui);
	void wire_import_ai(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_ai_job(const ImportDialogUi &ui, const std::string &file_utf8, const std::string &api_key,
				 const std::string &user_prompt, const std::string &python_exe,
				 const std::string &referenz_path);
	void wire_import_api(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_api_job(const ImportDialogUi &ui, const std::filesystem::path &cache_path,
				  const std::filesystem::path &token_path, const std::string &form_id);
	void wire_import_url(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_url_job(const ImportDialogUi &ui, const std::string &url);
	// Zeilen eines Imports auf die Karten anwenden (Undo-Snapshot, Speichern, Szenen, Rebuild).
	bool apply_import_lines(const std::vector<std::array<std::string, 3>> &lines, const ImportPlacement &placement);
	// Dialog schließen und den Import danach anwenden (Erfolgsmeldung im Dock).
	void apply_after_close(QDialog &dlg, const std::vector<std::array<std::string, 3>> &lines,
			       const ImportPlacement &placement, const QString &done_msg);
	void wire_import_file(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_file_job(const ImportDialogUi &ui, const std::filesystem::path &path,
				   const QString &source_basename);
	// Schnell-Profile-Bedienung (Speichern/Übernehmen/Löschen) als Panel
	// für den Tab „Profile“ im Einstellungen-Fenster; Meldungen gehen an status_lbl.
	QWidget *build_quick_profiles_panel(QLabel *status_lbl);
	void on_backup_state();
	// Stellt einen JSON-Backup aus file_name wieder her (Hintergrund-Thread).
	void restore_state_from_file(const QString &file_name);
	void on_open_settings_dialog();
	// Einstellungen-Fenster (textbox-settings-dialog.cpp): ein Builder je Tab.
	struct SettingsDialogUi;
	void build_settings_general_tab(QDialog &dlg, QVBoxLayout *page_general, SettingsDialogUi &ui);
	void build_settings_templates_tab(QDialog &dlg, QVBoxLayout *page_templates);
	void build_settings_ai_tab(QDialog &dlg, QVBoxLayout *page_ai, const TextboxSettings &def_settings,
				   SettingsDialogUi &ui);
	void build_settings_backup_tab(QDialog &dlg, QVBoxLayout *page_backup, QLabel *status_lbl);
	// Footer (Standardwerte/Speichern) und Datei-Picker der Pfadfelder; liefert „Speichern“.
	QPushButton *build_settings_footer(QDialog &dlg, QVBoxLayout *root, const SettingsDialogUi &ui,
					   const TextboxSettings &def_settings);
	void on_open_templates_folder();
	void on_copy_template_from_classic();
	// Spiegelt die template_id aller Karten in die Edit-Felder (nach externer Änderung).
	void refresh_templates_ui();
	// Setzt template_id auf einer Karte, löst write_card + Browser-Reload aus.
	void apply_template_id(const std::string &card_id, const std::string &template_id);
	// Synchronisiert live: alte IDs entfernen, neue/aktualisierte pushen (nach Schnellprofil/Restore).
	void sync_all_cards_live(const std::vector<std::string> &previous_ids);
	// Setzt die kurze Statustext-Zeile unterhalb des Scrollbereichs (Auto-Dismiss per Timer).
	void set_dock_status(const QString &msg, bool is_error = false);
	// Serialisiert state_ als JSON nach state_path_ + schreibt dirty Card-HTMLs.
	void save_state();

	/* Ui4: Icon laden, live in Palette-Farbe eingefaerbt (leeres QIcon ohne Icon-Dir). */
	QIcon palette_icon(const char *name) const;
	bool palette_refresh_pending_ = false;

	std::string state_path_;
	QString icon_dir_;
	TextboxState state_;
	QComboBox *profil_select_ = nullptr;
	QWidget *tb_top_row_ = nullptr; // Top-Leiste fuer symmetrische Rand-Margins
	QFrame *panel_ = nullptr;       // Kartenflaeche (CardFramePanel) in der Card-Flucht
	QFrame *header_bar_ = nullptr;  // Figma Group 1: gemeinsamer Header-Container (Profil + Suche)
	QPushButton *profil_del_btn_ = nullptr;
	SearchCombo *card_search_ = nullptr;
	SearchPopup *search_popup_ = nullptr;
	CardListWidget *tbCardList_ = nullptr;
	QScrollArea *dock_scroll_ = nullptr;
	QLabel *dock_status_lbl_ = nullptr;
	QPushButton *dock_status_close_ = nullptr; // Fehlermeldung per Hand schließen
	QTimer *dock_status_timer_ = nullptr;      // Auto-dismiss der Statusmeldung
	// Kooperatives Abbruch-Flag für laufende Hintergrund-Threads beim Schließen des Docks.
	std::shared_ptr<std::atomic<bool>> cancel_ = std::make_shared<std::atomic<bool>>(false);
	// Letzter Speicherfehler (leer = zuletzt erfolgreich); Log nur bei Wechsel.
	std::string last_save_error_;
	bool frontend_cb_added_ = false;
	QString startup_warning_;
	// Abbruch-Flag der Jobs des zuletzt geöffneten Import-Dialogs.
	std::shared_ptr<std::atomic<bool>> import_job_cancel_;
	// Ergebnis-Ziel der Worker-Threads (statt QPointer-Lesen im Worker).
	std::shared_ptr<tb_jobs::GuiTarget> gui_target_ = std::make_shared<tb_jobs::GuiTarget>(this);
	// Collapse-Zustände pro Karte, überleben rebuild_rows und (über ui-state.json,
	// Key "cardCollapse") auch Neustarts
	// (Spezifische-Regeln-Pill default ausgeklappt, Generelle default eingeklappt).
	QHash<QString, bool> m_rows_collapsed;
	QHash<QString, bool> m_css_collapsed;
	// Noch unbenannte generelle CSS-Regelzeilen (frisch per "+" angelegt) pro
	// Karte. Sie stehen NICHT in card.style (kein ungueltiges CSS, kein JSON-
	// Eintrag), ueberleben aber rebuild_rows; sobald sie einen gueltigen Namen
	// haben, uebernimmt collect_css sie als echte Regel.
	QHash<QString, std::vector<TextboxStyleRule>> m_css_pending;
	// Stil-Bereich (Chevron in der ID-Zeile) pro Karte — ueberlebt
	// rebuild_rows (sonst klappte jede Section-Umschaltung ihn wieder auf).
	QHash<QString, bool> m_style_collapsed;

	// Per Abschnitt geteilte Breite des linken Feldes (Drag-Strich).
	int m_split_rows_px = -1;
	int m_split_css_px = -1;
	// Karten, deren GENERELLE-Namensbreite bei noch unsichtbarer Liste (Start mit
	// gespeichert ausgeklapptem Abschnitt) gedeckelt wurde: die Listenbreite war
	// noch nicht final, nach dem ersten Layout einmal neu bauen.
	QSet<QString> m_css_width_stale;
	void refresh_stale_css_widths();

	// Debounce-Timer (150 ms) fuer save_state(); Kind des Scroll-Inhalts, daher QPointer.
	QPointer<QTimer> save_timer_;
	QPointer<QPushButton> undo_btn_; // Enabled-Zustand folgt state_.undo_available()
	// Karten-IDs, deren HTML beim naechsten save_state() neu geschrieben wird.
	std::vector<std::string> dirty_cards_;
	// Platzierungen geloeschter/entfernter Karten-Quellen (Karten-ID -> Szene/Transform/...).
	// Undo/Restore legt eine Quelle nur dann neu an, wenn die Karte vorher eine hatte —
	// und zwar dort, wo sie war (nicht zentriert in der aktuellen Szene).
	std::map<std::string, std::vector<textbox_scene::SourcePlacement>> removed_placements_;
	// true, sobald OBS_FRONTEND_EVENT_FINISHED_LOADING kam (Szenensammlung geladen).
	bool frontend_loaded_ = false;

	// Szenen-Records: nur zwischen "Sammlung fertig geladen" und "Sammlung wird
	// entladen" aktiv. Beim Entladen entfernt OBS alle Items; das ist keine
	// Entscheidung des Nutzers und darf keinen Record loeschen.
	void record_all_card_scenes();
	void recreate_missing_source(const TextboxCard &card, const std::string &collection);
	void start_scene_tracking();
	void stop_scene_tracking();
	void watch_scene(obs_source_t *scene_src);
	static void on_scene_item_removed(void *data, calldata_t *cd);
	static void on_source_created(void *data, calldata_t *cd);
	static void on_frontend_save(obs_data_t *save_data, bool saving, void *data);
	std::atomic<bool> scene_tracking_{false};
	std::string record_collection_;
	std::vector<OBSWeakSourceAutoRelease> watched_scenes_;
	bool scene_signals_added_ = false;
};
