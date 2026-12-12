/*
 * plugin-main.cpp — main entry point of the Textbox OBS Studio plugin (v3).
 *
 * Purpose:
 *   - Registers the OBS module (OBS_DECLARE_MODULE, obs_module_load, obs_module_unload).
 *   - Creates the custom QDockWidget (TextboxDock) and adds it via the
 *     OBS frontend API. The dock inherits the OBS theme natively (like the PTZ dock).
 */

#include <obs-module.h>
#include <plugin-support.h>
#include <util/bmem.h>
#include "textbox-log.hpp"
#include "textbox-state.hpp"
#include "textbox-scene.hpp"
#include "textbox-jobs.hpp"
#include "textbox-i18n.hpp"

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#endif

/*
OBS_DECLARE_MODULE: provides the C exports libobs requires
(obs_module_set_pointer, obs_module_ver, obs_module_load with extern "C").
Without this macro OBS finds the DLL but skips it
silently (missing exports).
*/
OBS_DECLARE_MODULE()
/* UI texts from data/locale/<OBS language>.ini, en-US as fallback. */
OBS_MODULE_USE_DEFAULT_LOCALE("textbox-studio", "en-US")

#ifdef ENABLE_FRONTEND_API
#ifdef ENABLE_QT
#include "textbox-dock.hpp"
#include <QPointer>
#include <string>

/* QPointer: becomes null automatically when OBS destroys the main window (the dock's
 * parent). OBSApp::~OBSApp destroys the window BEFORE obs_shutdown ->
 * obs_module_unload; a raw delete would then be a double free (AV in
 * qt6widgets, crash when closing the window). */
static QPointer<TextboxDock> g_textbox_dock;
#endif /* ENABLE_QT */

/* true while textbox_frontend_event is registered. It is unregistered on
 * OBS_FRONTEND_EVENT_EXIT (afterwards OBS sets the frontend API to null; a
 * later remove in obs_module_unload logged "Tried to call
 * obs_frontend_remove_event_callback with no callbacks!"). */
static bool g_frontend_cb_added = false;
#ifdef ENABLE_QT

/* Shutdown callback: cleans up ONLY the plugin's own timers/callbacks.
 * Browser sources (type browser_source) are built in and keep working without
 * the plugin — deleting them on shutdown would be data loss
 * (the user's scene sources would be lost on every OBS exit). */
static void textbox_frontend_event(obs_frontend_event event, void *)
{
	switch (event) {
	case OBS_FRONTEND_EVENT_SCRIPTING_SHUTDOWN:
		blog(LOG_INFO, "[textbox] Shutdown event received; stopping timers and callbacks");
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		/* OBS iterates the callbacks backwards — unregistering itself here is safe. */
		if (g_frontend_cb_added) {
			g_frontend_cb_added = false;
			obs_frontend_remove_event_callback(textbox_frontend_event, nullptr);
		}
		break;
	case OBS_FRONTEND_EVENT_THEME_CHANGED:
		/* In addition to the qApp palette filter; both are bundled in the dock. */
		if (g_textbox_dock)
			g_textbox_dock->schedule_palette_refresh();
		break;
	default:
		break;
	}
}

#endif /* ENABLE_QT */
#endif /* ENABLE_FRONTEND_API */

/**
 * Initializes the plugin when OBS Studio loads it.
 * Registers sources and dock widgets.
 *
 * @returns true on successful initialization.
 */
bool obs_module_load(void)
{
	blog(LOG_INFO, "[textbox] Plugin loaded (version %s)", PLUGIN_VERSION);
	tb_set_text_lookup(obs_module_text);

	// Resolve the optional lookup table in the plugin data directory via obs_module_file
	// (only if the user puts a referenz.md there; otherwise the path stays empty).
	char *mod_referenz = obs_module_file("referenz.md");
	if (mod_referenz) {
		textbox_set_module_referenz_path(mod_referenz);
		bfree(mod_referenz);
	}
#ifdef ENABLE_FRONTEND_API
#ifdef ENABLE_QT
	if (obs_frontend_get_main_window() && !g_textbox_dock) {
		char *cfg_path = obs_module_config_path("textbox-state.json");
		std::string state_path = cfg_path ? cfg_path : "";
		bfree(cfg_path);

		/* Parent = main window: the widget belongs to the OBS window hierarchy.
		 * Like obs-ptz (ptz-controls.cpp): obs_frontend_add_dock_by_id, so that
		 * OBS wraps the widget in its styled DockWidget (background and
		 * corners come from the theme chosen in OBS). */
		QWidget *mw = static_cast<QWidget *>(obs_frontend_get_main_window());
		auto *dock_widget = new TextboxDock(state_path, mw);

		if (!obs_frontend_add_dock_by_id("textbox-studio-dock", "Textbox Studio", dock_widget))
			blog(LOG_ERROR, "[textbox] failed to add dock via obs_frontend_add_dock_by_id");
		else {
			g_textbox_dock = dock_widget;
			/* First palette pass at startup (afterwards live via
			 * ApplicationPaletteChange / OBS_FRONTEND_EVENT_THEME_CHANGED). */
			dock_widget->schedule_palette_refresh();
		}

		blog(LOG_INFO, "[textbox] Dock registered");
	}
	// theme change + shutdown event callback
	obs_frontend_add_event_callback(textbox_frontend_event, nullptr);
	g_frontend_cb_added = true;
#endif
#endif
	return true;
}

/**
 * Releases resources when OBS Studio unloads the plugin.
 */
void obs_module_unload(void)
{
#if defined(ENABLE_FRONTEND_API) && defined(ENABLE_QT)
	/* Normal case: already unregistered on OBS_FRONTEND_EVENT_EXIT. */
	if (g_frontend_cb_added) {
		g_frontend_cb_added = false;
		obs_frontend_remove_event_callback(textbox_frontend_event, nullptr);
	}
#endif
#ifdef ENABLE_FRONTEND_API
	/* Card sources are deliberately NOT removed on unload: browser sources
	 * are built in and stay in the scene (no data loss on
	 * unload). */
#ifdef ENABLE_QT
	g_textbox_dock = nullptr; /* QPointer — OBS-owned, no manual delete */
#endif
#endif
	// Wait for active background jobs before the DLL is unloaded.
	tb_jobs::wait_for_active_jobs();
#ifdef ENABLE_QT
	/*
	libobs (32.2.2, verified in .deps/include/obs-source.h and obs.h)
	declares no obs_unregister_source; registered source types are freed by
	obs_shutdown(), as with image-source.c and obs-text.cpp.
	*/
#endif
	blog(LOG_INFO, "[textbox] Plugin unloaded");
}
