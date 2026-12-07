---
name: obs-native-dialog-design
description: Design OBS-plugin dialogs that look like real native OBS (Yami dark) Qt dialogs. Pixel-accurate, SVG for Figma.
---

# OBS Native Dialog Design (Yami Dark)

Rules for designing plugin-dialog mockups that pass pixel comparison against real OBS captures:

1. PALETTE IS LAW. Real OBS Yami dark theme colors only:
   - panel/button bg #272A33, deep bg/fields #1D1F26, disabled #323540
   - borders #3C404D (rest), #5B6273 (hover/field border), #8A93A8 (focus border)
   - text #FFFFFF, muted labels #8A93A8 (UPPERCASE 11px), hints #5B6273
   - plugin accents: cyan #00B7C3 (header accent line/active-tab underline), orange #BE7933 (primary action)
2. COMPONENT SHAPES (Qt/OBS native, not web mockups):
   - QPushButton: fill #272A33, 1px border #3C404D, radius 4px, text #FFFFFF, height ~32px, padding 8px.
   - QLineEdit: fill #1D1F26, 1px border #5B6273, radius 4px, height ~28px, value text #FFFFFF.
   - QComboBox: like button fill #272A33 with ▼ glyph on right in #8A93A8.
   - QGroupBox: 1px border #3C404D, radius 4px, bold white title at top-left overlapping the border.
   - QTabWidget horizontal tabs: bar #1D1F26; inactive tab #272A33 text #8A93A8; active tab text #FFFFFF with 2px underline #00B7C3. Vertical rail: active tab #272A33 with 2px LEFT border #00B7C3.
   - Window chrome: title bar dark #1D1F26-ish with title left (white 13px), ✕ close at right, thin 2px cyan #00B7C3 accent line under header.
3. TYPOGRAPHY: Segoe UI. Labels UPPERCASE 11px #8A93A8; body 13px #FFFFFF; hints 12px #5B6273. No letter-spacing tricks beyond natural.
4. NO INVENTION: only controls listed in the brief. Do not add search boxes, tooltips, dividers, extra buttons, gradients, drop shadows, rounded-2xl cards.
5. SVG discipline: every surface = <rect> with exact hex fill; text = <text> with font-family="Segoe UI"; ids like id="tab-allgemein"; no <image>, no filters, no CSS classes (Figma pastes raw attrs).
6. VERIFY like a pixel audit: compare band colors against real captures (figma-design/captures/*.png); dialog bg band = 39,42,51; field band = 29,31,38; accent = 0,183,195.
