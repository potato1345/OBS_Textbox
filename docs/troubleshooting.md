# Troubleshooting

## The plugin does not load

- Run [`plugin/scripts/check-prereq.ps1`](../plugin/scripts/check-prereq.ps1) (Windows).
- Check the OBS log (`%APPDATA%\obs-studio\logs\`) for `[textbox] Plugin loaded`.
- Missing line: install the [Visual C++ runtime](https://aka.ms/vc14/vc_redist.x64.exe) and make sure `obs-plugins/` and `data/` from the ZIP are next to `bin/`.
- After a crash, OBS may start in safe mode without third-party plugins. Choose *Run in normal mode*.
- Remove older plugin versions; only one `textbox-studio.dll` may exist.

## A card does not update in the scene

- The plugin turns on `events_listen` for its browser sources; do not turn it off.
- Live updates need the browser source's `javascript_event` handler (OBS 28+).

## Import problems

- *“The address returns a web page”*: the file is not shared publicly. Share it with “Anyone with the link” or use the download link.
- *“MarkItDown Python not found”*: install Python and `python -m pip install markitdown`, or set the path in *Settings › Import*.

## Where is my data?

Cards, profiles and settings are in `textbox-state.json` (`%APPDATA%\obs-studio\plugin_config\textbox-studio\`), with a `.bak` copy of the previous version. Use *Settings › Backup* for a full JSON backup.
