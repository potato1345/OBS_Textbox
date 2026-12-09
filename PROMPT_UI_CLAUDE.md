# Task: Redesign the two main dialogs of the OBS_Textbox plugin to look native OBS

You are working in this repo (OBS_Textbox plugin, Qt/C++). Implement the UI restructure
described below **in the plugin source** (`plugin/src/textbox-dock.cpp`, plus QSS where needed).
Do NOT commit or push — the orchestrator does that after verification.

## Goal (user-approved Figma designs in figma-design/)
1. **Settings gear button (bottom toolbar) opens ONE main settings window directly** — no QMenu anymore.
2. **Import button opens ONE landscape "Datenarchiv" window** with a left category rail.
Both windows must look like native OBS Qt dialogs — reuse OBS's own widget patterns, do not invent custom-painted controls.

## Authoritative reference sources (downloaded locally — READ these first)
- **Top tab bar pattern (from "Advanced Scene Switcher" plugin):**
  - `C:/Users/Johann/AppData/Local/hermes/cache/scratch/s194/src/SceneSwitcher/forms/advanced-scene-switcher.ui` — the `QTabWidget name="tabWidget"` at the top of the settings dialog.
  - `C:/Users/Johann/AppData/Local/hermes/cache/scratch/s194/src/SceneSwitcher/lib/utils/tab-helpers.cpp` and `.hpp` — how the plugin manages QTabWidget tabs (visibility, order, last-opened tab persistence via obs_data).
  Mirror this pattern: a plain `QTabWidget` with tabs across the top, standard Qt `QTabBar` styling via QSS (no custom paintEngine).
- **Left tab rail pattern (from OBS Studio's own Settings window):**
  - `C:/Users/Johann/AppData/Local/hermes/cache/scratch/s194/src/obs-studio/frontend/forms/OBSBasicSettings.ui` — `QListWidget name="listWidget"` on the left + `QStackedWidget name="settingsPages"` filling the rest.
  - `C:/Users/Johann/AppData/Local/hermes/cache/scratch/s194/src/obs-studio/frontend/settings/OBSBasicSettings.cpp` — wiring: `listWidget` row change → `settingsPages.setCurrentIndex(...)`, icon-less plain items, scroll areas per page.
  Mirror this pattern exactly for the import window: `QListWidget` left rail (items: `Datei-Import`, `Daten von URL`, `AI-Import`) + `QStackedWidget` pages.

## Design ground truth
- `figma-design/export_settings.png` (approved main settings window, 1000x680) and `figma-design/export_import.png` (approved Datenarchiv window, 1280x760) and `figma-design/DESIGN_BRIEF.md` + `.claude/skills/obs-native-dialog-design/SKILL.md` (palette law).
- Palette (already used by the plugin's dark_ui QSS): bg `#272A33`, deep bg/fields `#1D1F26`, border `#3C404D`, hover/field border `#5B6273`, muted `#5B6273`, text `#FFFFFF`, accent cyan `#00B7C3`, accent orange `#BE7933`. Add QSS rules for `QTabWidget`/`QTabBar` (top tabs), `QListWidget` rail (active row gets cyan left bar), `QStackedWidget` pages — consistent with this palette, matching how OBS itself styles its dialogs.
- Settings window: title "Einstellungen", top tabs exactly: **Allgemein / Vorlagen / AI & Animationen / Farbprofile / Profile / Backup**. Import window: title "Datenarchiv", left rail exactly: **Datei-Import / Daten von URL / AI-Import**.

## Code changes required
A. In `TextboxDock` toolbar setup (~line 1650): remove the `QMenu` on `tool_settings`; connect `tool_settings->clicked` directly to opening the new settings window (like `tool_import` already does).
B. Rewrite `on_open_settings_dialog()` (~line 5186): keep ALL existing controls and behavior — do not lose any setting. Create a `QTabWidget` (objectName `tbSettingsTabs`) and distribute the existing groups into the six tabs by topic:
   - **Allgemein**: Google-Forms-API & OAuth group + general/misc settings
   - **Vorlagen**: Karten-Vorlagen / template-related controls (incl. "Vorlagen-Ordner öffnen", "Vorlage aus index.html (classic) kopieren")
   - **AI & Animationen**: AI-Import + animation settings
   - **Farbprofile**: color profiles / Farbprofile controls
   - **Profile**: Schnell-Profile controls (the action from the old menu becomes a button/section here)
   - **Backup**: "Standardwerte" reset, "Backup erstellen", "Backup wiederherstellen"
   Each tab page inside a scroll area (like OBS settings pages). Keep dialog-wide footer: "Standardwerte" left, "Speichern" right (existing save/reset behavior). Persist last-opened tab to obs_data like ASW's tab-helpers does. Dialog default size ~1000x680 (`resize(1000, 680)`).
C. Rewrite `on_open_import_dialog()` (~line 4007): landscape dialog, `resize(1280, 760)`, left `QListWidget` rail + `QStackedWidget`. Distribute the existing import content:
   - **Datei-Import**: file import button (CSV/XLSX/ZIP) + hint + scenes table + Starten flow
   - **Daten von URL**: Google-Forms URL import + head-data selection (existing "Daten von URL" group)
   - **AI-Import**: AI import controls (orange accent buttons)
   Keep all existing behavior, objectNames and accessibleNames (a11y matters — tests exist in plugin/src/tests).
D. Version bump: `plugin/buildspec.json` `"version": "1.2.69"` → `"1.2.70"`.

## Build & test loop (mandatory)
- Build: `cmake --build plugin/build_x64 --config RelWithDebInfo` (plugin-support.c is generated by cmake configure; re-run `cmake -S plugin -B plugin/build_x64` if needed).
- Tests: `ctest -C RelWithDebInfo --test-dir plugin/build_x64` — ALL must pass.
- Iterate until build and tests are green. Report a final summary of what changed.
