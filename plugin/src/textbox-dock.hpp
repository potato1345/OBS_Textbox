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
#include <QStyledItemDelegate>
#include <QScrollBar>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QWheelEvent>

#include <functional>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include <QListWidget>
#include <QPointer>
#include <QTimeLine>

// Globaler Zähler aktiver Hintergrund-Jobs zur Synchronisation beim Entladen des Plugins.
extern std::atomic<int> g_active_jobs;

namespace textbox_ai {
// Überladung mit kooperativem Abbruch-Flag für den markitdown-Subprozess.
std::string extract_document_text(const std::string &file_path, const std::string &python_exe, std::string &err,
				  std::shared_ptr<std::atomic<bool>> cancel);

// Überladung mit kooperativem Abbruch-Flag für OpenRouter-Anfragen und Retries.
AiResult process_with_llm(const std::string &api_key, const std::string &document_text,
			  const std::string &system_prompt, const std::string &referenz_path,
			  std::function<void(const std::string &)> on_progress,
			  std::shared_ptr<std::atomic<bool>> cancel);
} // namespace textbox_ai

class QLabel;
class QListWidgetItem;
class QMenu;
class QToolButton;
class QScrollArea;
class SearchReorderView;
class SearchCombo;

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
 * SearchPopup — plugin-eigener Qt::Popup-Ersatz für das Karten-Suche-Popup.
 * Ersetzt das QComboBox-interne QComboBoxPrivateContainer, das in Qt 6.11
 * Mouse-Hover- und Wheel-Events verschluckt.
 */
class SearchPopup : public QWidget {
	Q_OBJECT
public:
	explicit SearchPopup(QWidget *parent = nullptr);
	// Raeumt die globalen Outside-Klick-Filter ab, falls das Popup sichtbar
	// zerstoert wird (dann laeuft kein hideEvent mehr -> sonst dangling).
	~SearchPopup() override;
	void setView(SearchReorderView *view);
	SearchReorderView *view() const { return view_; }
	// Combo, die das Popup oeffnet: ein Klick darauf schaltet das Popup nur um
	// (schliessen + Klick verwerfen), jeder andere Outside-Klick erreicht sein Ziel.
	void setAnchor(QWidget *anchor) { anchor_ = anchor; }
	bool anchorContains(const QPoint &global_pos) const;

protected:
	void keyPressEvent(QKeyEvent *event) override;
	void hideEvent(QHideEvent *event) override; // Outside-Klick-Filter abmelden
	void showEvent(QShowEvent *event) override; // Outside-Klick-Filter + Topmost
	void mousePressEvent(QMouseEvent *event) override;
	void mouseReleaseEvent(QMouseEvent *event) override;
	void mouseMoveEvent(QMouseEvent *event) override;

private:
	SearchReorderView *view_ = nullptr;
	QPointer<QWidget> anchor_;
};

/**
 * SearchCombo — QComboBox-Subklasse, die showPopup/hidePopup überschreibt,
 * um einen plugin-eigenen SearchPopup statt des QComboBox-Popup-Containers zu öffnen.
 */
class SearchCombo : public QComboBox {
	Q_OBJECT
public:
	explicit SearchCombo(QWidget *parent = nullptr);
	void setSearchPopup(SearchPopup *popup);

	// Qt-Basis: showPopup/hidePopup sind öffentliche Slots — Override öffentlich,
	// damit textEdited-Lambda + hide_popup_cb sie aufrufen können (sonst MSVC C2248).
	void showPopup() override;
	void hidePopup() override;

protected:
	// Esc im Suchfeld: Der Tastaturfokus bleibt beim Tippen im Feld (das Popup
	// wird nie aktiviert), SearchPopup::keyPressEvent sieht die Taste also nicht.
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	SearchPopup *search_popup_ = nullptr;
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
	// neu schreiben und vorhandene Browser-Quellen neu laden; legt nichts an.
	void ensure_card_sources();

	// Shutdown (OBS_FRONTEND_EVENT_EXIT / Destruktor): offene Debounce-Änderungen
	// sofort speichern — sonst gingen die letzten 150 ms Bearbeitung verloren.
	void flush_pending_save();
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
	// die Karten neu. showEvent ruft sie; refreshTheme ebenso.
	void refresh_icon_sizes();
	void apply_top_row_margins();   // Top-Row-Margins/Combo-Breite nach finaler Groesse
	void position_profil_del_btn(); // Figma Group 1: Papierkorb als Overlay rechts in der Profil-Combo
	void rebuild_deferred(const std::string &card_id); // Collapse/Add/Delete: Karte neu (naechster Event-Loop)
	void rebuild_card(const std::string &card_id);     // nur diese Karte neu bauen, Scroll halten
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
	// Schnell-Profile-Bedienung (Speichern/Übernehmen/Löschen) als Panel
	// für den Tab „Profile“ im Einstellungen-Fenster; Meldungen gehen an status_lbl.
	QWidget *build_quick_profiles_panel(QLabel *status_lbl);
	void on_backup_state();
	void on_restore_state();
	// Stellt einen JSON-Backup aus file_name wieder her (Hintergrund-Thread).
	void restore_state_from_file(const QString &file_name);
	void on_open_settings_dialog();
	void on_open_templates_folder();
	void on_copy_template_from_classic();
	// Spiegelt die template_id aller Karten in die Edit-Felder (nach externer Änderung).
	void refresh_templates_ui();
	// Setzt template_id auf einer Karte, löst write_card + Browser-Reload aus.
	void apply_template_id(const std::string &card_id, const std::string &template_id);
	// Überschreibt Karten-Inhalte mit einer importierten Einreichung (Google/CSV/AI).
	void apply_import_result(const textbox_import::TextboxImportResult &res);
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
	// Collapse-Zustände pro Karte, überleben rebuild_rows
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
};

// Einheitliche Icon-Button-Größe: Kopiert aus obs-ptz refreshTheme() — exakte
// PTZ-Formel mit OBS-Density-Support (Classic/Compact/Normal/Comfortable).
// Standalone (außerhalb der Klasse) damit alle Widget-Typen im Dock sie nutzen können.
static int tb_icon_sz(const QWidget *w)
{
	int floor_sz = 30;
	int font_off = 8;
	if (config_t *cfg = obs_frontend_get_user_config()) {
		switch ((int)config_get_int(cfg, "Appearance", "Density")) {
		case -2:
			floor_sz = 18;
			font_off = 2;
			break; /* Classic */
		case -3:
			floor_sz = 22;
			font_off = 4;
			break; /* Compact */
		case -5:
			floor_sz = 36;
			font_off = 10;
			break; /* Comfortable */
		default:
			floor_sz = 30;
			font_off = 8;
			break; /* Normal */
		}
	}
	QLabel probe;
	// Kleine Buttons wie in OBS: live-Geometrie der
	// OBS-native Quelle-Kontrollknopfe ("Eigenschaften"/"Filter") uebernehmen
	// (gemessen 46x46), NICHT die grossen PTZ-Knopfe. Quellen-Reihenfolge:
	// OBS-native Kontrollknopf -> PTZControls-QToolButton -> Probe-Font.
	for (QWidget *t : QApplication::allWidgets()) {
		auto *b = qobject_cast<QAbstractButton *>(t);
		if (!b || !b->isVisible() || b->width() <= 0)
			continue;
		const QString an = b->accessibleName().isEmpty() ? b->text() : b->accessibleName();
		if (b->objectName() == QLatin1String("propertiesButton") ||
		    b->objectName() == QLatin1String("filterButton") || an.startsWith(QLatin1String("Eigenschaften")) ||
		    an == QLatin1String("Filter")) {
			// Text-Knoepfe sind breit; unsere Quadrat-Buttons brauchen
			// deren VISUELLE Hoehe. OBS malt propertiesButton/filterButton mit ~3px
			// Margin oben/unten (gemessen: Widget 36px, sichtbar 30px in Density
			// Normal). Also Widget-Hoehe minus Margin, nie unter dem Density-Floor.
			return qMax(floor_sz, b->height() - 6);
		}
	}
	for (QWidget *t : QApplication::allWidgets()) {
		if (QString(t->metaObject()->className()) != QLatin1String("PTZControls"))
			continue;
		for (const QToolButton *b : t->findChildren<QToolButton *>()) {
			if (b->isVisible() && b->width() > 0 && b->width() == b->height()) {
				// Live-PTZ-Groesse uebernehmen (keine eigene erfundene Groesse)
				return qMax(floor_sz, b->width());
			}
		}
		break;
	}
	probe.setFont(w->font());
	probe.setText(QStringLiteral("Ag"));
	return qMax(floor_sz, probe.sizeHint().height() + font_off);
}

// Figma Group 1 (SVG-Grundtruth, 1x): Bar-/Combo-/Chip-/Feld-Hoehe des Docks =
// Theme-Hoehe minus 1 (Density Normal: 30 -> 29; Section-Pill = volle 30).
// Yami setzt fuer QComboBox/QLineEdit nur 'height: var(--input_height)'
// (sizeHint, kein Minimum) — setFixedHeight gewinnt.
static int tb_bar_h(const QWidget *w)
{
	return qMax(16, tb_icon_sz(w) - 1);
}
