<div align="center">

# Textbox Studio

**Text overlays for OBS Studio, managed from one dock.**
Write lower thirds, titles and captions, import them from a file, a link or a document, and send them to your scene.

[![Release](https://img.shields.io/github/v/release/potato1345/OBS_Textbox?label=release)](https://github.com/potato1345/OBS_Textbox/releases/latest)
[![Build](https://img.shields.io/github/actions/workflow/status/potato1345/OBS_Textbox/build.yml?label=build)](https://github.com/potato1345/OBS_Textbox/actions/workflows/build.yml)
[![Downloads](https://img.shields.io/github/downloads/potato1345/OBS_Textbox/total)](https://github.com/potato1345/OBS_Textbox/releases)
[![OBS](https://img.shields.io/badge/OBS-28%2B-302E31?logo=obsstudio&logoColor=white)](https://obsproject.com/)
[![License](https://img.shields.io/github/license/potato1345/OBS_Textbox)](LICENSE)

[![Windows](https://img.shields.io/badge/Windows-0078D6?style=for-the-badge&logo=windows&logoColor=white)](https://github.com/potato1345/OBS_Textbox/releases/latest)
[![macOS](https://img.shields.io/badge/macOS-000000?style=for-the-badge&logo=apple&logoColor=white)](https://github.com/potato1345/OBS_Textbox/releases/latest)
[![Linux](https://img.shields.io/badge/Linux-FCC624?style=for-the-badge&logo=linux&logoColor=black)](https://github.com/potato1345/OBS_Textbox/releases/latest)

<img src="assets/screenshots/dock.png" width="420" alt="Textbox Studio dock in OBS">

</div>

## Features

- **Cards**: each card is a text overlay (browser source). Rows, template and CSS rules are set per card; nothing is fixed.
- **Live updates**: edits reach the scene without reloading the source.
- **Templates**: five built-in HTML templates, or your own `.html` file.
- **Import**: CSV, Excel, JSON, text, PDF/DOCX, share links (Google Sheets, Dropbox, OneDrive, GitHub, Nextcloud) and Google Forms responses.
- **AI import**: turn a PDF or Word document into cards with OpenRouter, Anthropic, Gemini or a local model (Ollama, LM Studio).
- **Your language**: the UI follows the OBS language (English and German included).
- **Safe**: undo, quick profiles and JSON backups. API keys are read from files and never stored.

## Templates

| | |
|:-:|:-:|
| ![standard](assets/screenshots/standard.png) **standard** | ![minimal](assets/screenshots/minimal.png) **minimal** |
| ![display](assets/screenshots/display.png) **display** | ![board](assets/screenshots/board.png) **board** |
| ![badge](assets/screenshots/badge.png) **badge** | Your own: copy a template in *Settings › Templates* |

## Install

1. Download the ZIP for your system and OBS version from [Releases](https://github.com/potato1345/OBS_Textbox/releases/latest).
2. Close OBS and unzip into the OBS folder, so `obs-plugins/` and `data/` sit next to `bin/`
   (Windows: e.g. `C:\Program Files\obs-studio\`).
3. Start OBS. The dock opens under **Docks › Textbox Studio**.

Windows needs the [Visual C++ runtime](https://aka.ms/vc14/vc_redist.x64.exe). If the plugin does not load,
run [`plugin/scripts/check-prereq.ps1`](plugin/scripts/check-prereq.ps1).

## Quick start

1. Click **+** to add a card and type into its rows.
2. Click **To scene** to add the card to the current scene. **Clear** hides the text.
3. Change the look with **CSS rules** and the **template** field.
4. Click the **import** icon to fill many cards at once.

## Documentation

| Topic | |
|---|---|
| [Import](docs/import.md) | Files, links, Google Forms, how columns map to card rows |
| [AI import](docs/ai-import.md) | Providers, API keys, local models, master prompt |
| [Templates](docs/templates.md) | Template tokens and CSS variables |
| [Building](docs/building.md) | Build from source, tests, translations |
| [Troubleshooting](docs/troubleshooting.md) | Plugin not loading, sources not updating |

## License

[GPL-2.0](LICENSE)
