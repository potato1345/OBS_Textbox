/*
 * textbox-dock.hpp — main control panel (Qt QFrame) for Textbox in OBS Studio (v3).
 *
 * Purpose:
 *   - Defines the TextboxDock class as a QFrame (derives from QFrame like
 *     PTZControls in obs-ptz; no OBSDock intermediate class).
 *   - Object name "OBSDock" set for theme matching.
 *   - Allows editing, sending, clearing and deleting Textbox cards.
 *   - Integrates the import dialogs (Google Forms, file, AI), profile management and settings.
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
 * CardListWidget — card list of the dock.
 *
 * Only overrides the mouse wheel (passes it on, capped and animated, to the
 * scrolling dock ScrollArea) and clamps the viewportSizeHint width
 * to the viewport width. No drag reorder: sorting only happens via the
 * card search (SearchReorderView).
 */
class CardListWidget : public QListWidget {
	Q_OBJECT
public:
	explicit CardListWidget(QWidget *parent = nullptr) : QListWidget(parent) {}
	void set_viewport_margins(int l, int t, int r, int b) { setViewportMargins(l, t, r, b); }

	// Expanded card contents must not permanently inflate the ScrollArea viewport width
	// via viewportSizeHint (collapse does not reset it). The width is clamped to the
	// viewport width; the height stays unchanged.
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
 * Main UI panel of the plugin, embedded as a QFrame in OBS Studio.
 * Derives directly from QFrame (like PTZControls in obs-ptz).
 * setObjectName("OBSDock") so the OBS theme recognizes and paints it.
 */
class TextboxDock : public QFrame {
	Q_OBJECT

public:
	explicit TextboxDock(const std::string &state_path, QWidget *parent = nullptr);
	~TextboxDock() override;

	// Startup heal (once on FINISHED_LOADING / after a collection change): rewrite the
	// card HTML and reload existing browser sources. A source is only created if the
	// scene record says it was in this collection and it is now missing.
	void ensure_card_sources();

	// Scene record of the card from the actual state of the loaded collection (only while
	// the collection is loaded; see textbox-state.hpp).
	void record_card_scenes(const std::string &card_id);
	// Persist the collapse states in ui-state.json (after every toggle) so they survive
	// an OBS restart.
	void save_collapse_state();
	// A renamed card keeps its collapse states.
	void rename_collapse_state(const std::string &old_id, const std::string &new_id);

	// Shutdown (OBS_FRONTEND_EVENT_EXIT / destructor): save pending debounce changes
	// immediately — otherwise the last 150 ms of editing would be lost.
	void flush_pending_save();
	// Register the frontend event callback (heal, collection change, exit).
	void register_frontend_callbacks();
	// Unregister the frontend event callback exactly once while the frontend API is still
	// alive (on EXIT); later calls are no-ops.
	void remove_frontend_callback();
	// Show the startup warning (damaged state) again after FINISHED_LOADING.
	void show_startup_warning();

public slots:
	/* Re-tint the dock + open dialogs after an OBS palette change. */
	void refreshTheme();
	/* Bundles palette/theme events into one refresh in the next event loop. */
	void schedule_palette_refresh();

protected:
	/* qApp-EventFilter: QEvent::ApplicationPaletteChange -> schedule_palette_refresh. */
	bool eventFilter(QObject *watched, QEvent *event) override;

private:
	// Builds the card rows (textbox-card-row.cpp) and needs the dock state for that.
	friend class tb::ui::CardRowBuilder;
#ifdef ENABLE_FRONTEND_API
	// Frontend event callback (C signature for obs_frontend_add_event_callback) maintains
	// frontend_loaded_ and removed_placements_.
	friend void textbox_self_heal_event(enum obs_frontend_event event, void *data);
#endif
	// Building in the constructor, in this order (widget and focus order depend on it).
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
	// Load the state; back up a damaged file and fall back to .bak / default cards.
	void load_state_with_recovery();
	// Bring the undo button in line with the undo state.
	void sync_undo_button();
	// Save the before state for single-step undo and enable the undo button.
	void capture_undo_snapshot();
	// Mark a card for HTML rewriting and start the delayed save.
	void mark_card_dirty_and_schedule(const std::string &card_id);
	// Searches state_.cards for the ID; nullptr if not found (mutable access).
	TextboxCard *find_card_mut(const std::string &id);
	// Builds the complete Qt widget row for a card (ID bar, rows, CSS rules, profile, actions) and
	// inserts it as a QListWidgetItem into tbCardList_ (row < 0: at the end). Returns the item.
	QListWidgetItem *create_row_item(const TextboxCard &card, int row = -1);
	// Match the item height of a card widget to its current sizeHint (triggered by the
	// card widget's QEvent::LayoutRequest, batched).
	void schedule_item_resync(QWidget *card_widget);
	void sync_item_height(QWidget *card_widget);
	// Removes all row widgets and rebuilds them from state_.cards.
	void rebuild_rows();
	// Full rebuild (undo, delete) without a scroll jump: take the focus out of the cards
	// and keep the dock_scroll_ position across the rebuild.
	void rebuild_rows_keep_scroll();
	// PTZ recomputes its button size only after the theme polish (QDockWidget font-size)
	// in showEvent — in the constructor the app font is not polished yet (30px). This
	// method computes tb_icon_sz from the polished font, resizes all
	// IconSquareButtons/combos/edits and rebuilds the cards. Runs via
	// schedule_layout_pass(); refreshTheme calls it directly.
	void refresh_icon_sizes();
	// ONE batched layout pass in the next event loop (icon sizes, card alignment, capped
	// name widths). Triggered by show/resize, font/style/polish/screen changes and
	// show/resize of the OBS reference buttons — instead of fixed re-measure timers,
	// which came too early on slow starts.
	void schedule_layout_pass();
	bool layout_pass_pending_ = false;
	void apply_top_row_margins();   // top row margins/combo width after the final size
	void position_profil_del_btn(); // Figma Group 1: trash can as an overlay on the right of the profile combo
	void rebuild_deferred(const std::string &card_id); // collapse/add/delete: rebuild the card (next event loop)
	void rebuild_card(const std::string &card_id);     // rebuild only this card, keep the scroll
	// Match the card list to the order in state_.cards; only rebuilds the moved cards
	// (search popup drag: rebuilding all cards froze the dock for seconds, and the cursor
	// stayed the hand that long).
	void apply_card_order();
	// Card list: minimum height = sum of the item heights (Qt 6.8 scroll workaround,
	// dock_scroll_ only scrolls via that). Call after EVERY item height change.
	void update_card_list_height();
	// Card search: show/hide the rows of the search popup according to the current search
	// text.
	void apply_search_filter();
	// Card search: entry text of a card (one rule for all paths: id + zeile3).
	void update_search_entry(const std::string &card_id);
	// Close the search popup (dock hidden/undocked/moved, OBS inactive).
	void hide_search_popup(const char *why);
	bool dock_signals_connected_ = false;
	int m_icon_sz_applied = -1;

protected:
	void showEvent(QShowEvent *event) override;
	void hideEvent(QHideEvent *event) override; // close the search popup together with the dock
	// PTZ recomputes its size in resizeEvent — the dock resize only happens after the
	// theme/font is applied, so it catches the enlarged font.
	void resizeEvent(QResizeEvent *event) override;
	void changeEvent(QEvent *event) override;
	bool event(QEvent *event) override;
	// Updates the two top combos (quick profiles + card search).
	void refresh_top_row();
	// Enables/disables the delete button of the quick profile combo.
	void sync_profil_del_state();
	// Applies a quick profile (sets cards + state + live sync).
	void apply_quick_profile(const std::string &name);
	// Briefly highlights a card row (scrolls to it).
	void flash_row(const std::string &card_id);
	// Add a card, open the import/settings/profile dialogs.
	void on_add_card();

	void on_open_import_dialog();
	// Data archive (textbox-import-dialog.cpp): one method per page and per job.
	struct ImportDialogUi;
	void build_import_url_page(QDialog &dlg, QVBoxLayout *page_url, ImportDialogUi &ui);
	void build_import_file_page(QDialog &dlg, QVBoxLayout *page_file, ImportDialogUi &ui);
	void build_import_ai_page(QDialog &dlg, QVBoxLayout *page_ai, ImportDialogUi &ui);
	// Submission/header data view (shared lambdas of the URL page).
	void make_import_service_views(ImportDialogUi &ui);
	void wire_import_services(QDialog &dlg, const ImportDialogUi &ui);
	// Show the success/error of a URL or file import in the UI thread.
	void make_import_handlers(ImportDialogUi &ui);
	void wire_import_ai(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_ai_job(const ImportDialogUi &ui, const std::string &file_utf8, const std::string &api_key,
				 const std::string &user_prompt, const std::string &python_exe,
				 const std::string &referenz_path);
	void wire_import_api(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_api_job(const ImportDialogUi &ui, const std::filesystem::path &cache_path,
				  const std::filesystem::path &token_path, const std::string &form_id);
	void wire_import_url(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_url_job(const ImportDialogUi &ui, const std::string &url, const std::string &secret);
	// Apply the rows of an import to the cards (undo snapshot, save, scenes, rebuild).
	bool apply_import_lines(const std::vector<ImportEntry> &lines, const ImportPlacement &placement);
	// Close the dialog and apply the import afterwards (success message in the dock).
	void apply_after_close(QDialog &dlg, const std::vector<ImportEntry> &lines, const ImportPlacement &placement,
			       const QString &done_msg);
	void wire_import_file(QDialog &dlg, const ImportDialogUi &ui);
	void start_import_file_job(const ImportDialogUi &ui, const std::filesystem::path &path,
				   const QString &source_basename);
	// Quick profile controls (save/apply/delete) as a panel for the "Profiles" tab in the
	// settings window; messages go to status_lbl.
	QWidget *build_quick_profiles_panel(QLabel *status_lbl);
	void on_backup_state();
	// Restores a JSON backup from file_name (background thread).
	void restore_state_from_file(const QString &file_name);
	void on_open_settings_dialog();
	// Settings window (textbox-settings-dialog.cpp): one builder per tab.
	struct SettingsDialogUi;
	void build_settings_general_tab(QDialog &dlg, QVBoxLayout *page_general, SettingsDialogUi &ui);
	void build_settings_templates_tab(QDialog &dlg, QVBoxLayout *page_templates);
	void build_settings_ai_tab(QDialog &dlg, QVBoxLayout *page_ai, const TextboxSettings &def_settings,
				   SettingsDialogUi &ui);
	void build_settings_backup_tab(QDialog &dlg, QVBoxLayout *page_backup, QLabel *status_lbl);
	// Footer (defaults/save) and file pickers of the path fields; returns "Save".
	QPushButton *build_settings_footer(QDialog &dlg, QVBoxLayout *root, const SettingsDialogUi &ui,
					   const TextboxSettings &def_settings);
	void on_open_templates_folder();
	void on_copy_template_from_classic();
	// Mirrors the template_id of all cards into the edit fields (after an external
	// change).
	void refresh_templates_ui();
	// Sets template_id on a card, triggers write_card + browser reload.
	void apply_template_id(const std::string &card_id, const std::string &template_id);
	// Syncs live: remove old IDs, push new/updated ones (after quick profile/restore).
	void sync_all_cards_live(const std::vector<std::string> &previous_ids);
	// Sets the short status text row below the scroll area (auto-dismiss via timer).
	void set_dock_status(const QString &msg, bool is_error = false);
	// Serializes state_ as JSON to state_path_ + writes dirty card HTMLs.
	void save_state();

	/* Ui4: load an icon, tinted live in the palette color (empty QIcon without an icon dir). */
	QIcon palette_icon(const char *name) const;
	bool palette_refresh_pending_ = false;

	std::string state_path_;
	QString icon_dir_;
	TextboxState state_;
	QComboBox *profil_select_ = nullptr;
	QWidget *tb_top_row_ = nullptr; // top bar for symmetric edge margins
	QFrame *panel_ = nullptr;       // card area (CardFramePanel) in the card alignment
	QFrame *header_bar_ = nullptr;  // Figma Group 1: shared header container (profile + search)
	QPushButton *profil_del_btn_ = nullptr;
	SearchCombo *card_search_ = nullptr;
	SearchPopup *search_popup_ = nullptr;
	CardListWidget *tbCardList_ = nullptr;
	QScrollArea *dock_scroll_ = nullptr;
	QLabel *dock_status_lbl_ = nullptr;
	QPushButton *dock_status_close_ = nullptr; // close the error message by hand
	QTimer *dock_status_timer_ = nullptr;      // auto-dismiss of the status message
	// Cooperative cancel flag for running background threads when the dock closes.
	std::shared_ptr<std::atomic<bool>> cancel_ = std::make_shared<std::atomic<bool>>(false);
	// Last save error (empty = last save succeeded); log only on change.
	std::string last_save_error_;
	bool frontend_cb_added_ = false;
	QString startup_warning_;
	// Cancel flag of the jobs of the most recently opened import dialog.
	std::shared_ptr<std::atomic<bool>> import_job_cancel_;
	// Result target of the worker threads (instead of reading a QPointer in the worker).
	std::shared_ptr<tb_jobs::GuiTarget> gui_target_ = std::make_shared<tb_jobs::GuiTarget>(this);
	// Collapse states per card, survive rebuild_rows and (via ui-state.json, key
	// "cardCollapse") restarts too (specific rules pill expanded by default, general
	// collapsed by default).
	QHash<QString, bool> m_rows_collapsed;
	QHash<QString, bool> m_css_collapsed;
	// Style area (chevron in the ID row) per card — survives rebuild_rows (otherwise
	// every section toggle expanded it again).
	QHash<QString, bool> m_style_collapsed;

	// Width of the left field shared per section (drag bar).
	int m_split_rows_px = -1;
	int m_split_css_px = -1;
	// Cards whose GENERAL name width was capped while the list was still invisible (start
	// with a section saved as expanded): the list width was not final yet, rebuild once
	// after the first layout.
	QSet<QString> m_css_width_stale;
	void refresh_stale_css_widths();

	// Debounce timer (150 ms) for save_state(); child of the scroll content, hence a
	// QPointer.
	QPointer<QTimer> save_timer_;
	QPointer<QPushButton> undo_btn_; // enabled state follows state_.undo_available()
	// Card IDs whose HTML is rewritten on the next save_state().
	std::vector<std::string> dirty_cards_;
	// Placements of deleted/removed card sources (card ID -> scene/transform/...).
	// Undo/restore only recreates a source if the card had one before — and exactly where it
	// was (not centered in the current scene).
	std::map<std::string, std::vector<textbox_scene::SourcePlacement>> removed_placements_;
	// true once OBS_FRONTEND_EVENT_FINISHED_LOADING arrived (scene collection loaded).
	bool frontend_loaded_ = false;

	// Scene records: only active between "collection finished loading" and "collection is
	// being unloaded". On unload OBS removes all items; that is not the user's decision
	// and must not delete any record.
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
