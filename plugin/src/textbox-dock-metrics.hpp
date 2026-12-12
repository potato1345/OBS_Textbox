/*
 * textbox-dock-metrics.hpp — spacing grid and height formulas of the dock.
 *
 * tb_metrics is the only spacing system of the dock (one spacing per level);
 * the heights come from tb_icon_sz/tb_bar_h (OBS density and theme font).
 */

#pragma once

#include <QMargins>

class QObject;
class QWidget;

namespace tb::ui {

// Figma "Group 1" (dock 404x557 @1x, figma/group1_regions.json): layout grid. Heights
// still come exclusively from tb_icon_sz() (theme/density) — the 27 px fields of the
// template are the visible area of the 30 px widget (rule row pitch 38 = 29 +
// kRuleRowGap). Only spacing/margins here.
namespace tb_metrics {
// Figma Group 1 — SVG ground truth (figma/group1.svg, 1x = dock pixels 404x557). Heights:
// ONE height per row, tb_bar_h() = 29 for fields, combos, chips, section pills and text
// buttons; icon chips square 29x29 on all levels. Spacing as in the native OBS docks
// (live measurement OBS 33 Yami: controls dock edge -> buttons 6, button gap 4; PTZ dock
// edge -> buttons 4; sources toolbar without inner margin).
constexpr int kGap = 4; // header combos profile|search, toolbar chips (as native)
// The header/toolbar bands span the FULL dock width (SVG x1..404, contentsRect of the
// dock), the cards stay indented (inner area x6.5, scrollbar gutter on the right). The
// card alignment (card item pane x 12..402 for a 428 px pane) now only applies to the
// card area of the CardFramePanel; on the right it is measured live
// (apply_top_row_margins), the constants are the fallback.
// Spacing system — ONE spacing per level, the same everywhere in the level (margins AND
// gaps between the elements):
//  Level 0 dock:    dock inner edge -> card (left/right), card -> card,
//                   header band -> first card, last card -> toolbar band.
//  Level 1 card:    card edge -> content (4 sides), blocks among each other
//                   (ID row, sections, TEMPLATE, action buttons), chips of the
//                   ID row, "To scene" | "Clear".
//  Level 2 section: frame edge -> content (4 sides), rows among each other
//                   (header row + rule rows), elements within a row.
// What is measured is the VISIBLE gap (pixels between painted edges). Values like the
// native docks: dock 6 (= controls inner margin), card 6, section 4 (= native button gap).
constexpr int kSpaceDock = 6; // level 0 (must be even: item spacing = half)
static_assert(kSpaceDock % 2 == 0, "kSpaceDock must be even (item spacing = half)");
constexpr int kSpaceCard = 6;    // level 1
constexpr int kSpaceSection = 4; // level 2
// Level 0: card item rect = list viewport padding + item spacing (QListView puts
// spacing() around every item). Card->card = 2*spacing.
constexpr int kListItemSpacing = kSpaceDock / 2;
constexpr int kListPadX =
	kSpaceDock - kListItemSpacing; // panel without inner margin: the list starts at the dock inner edge
constexpr int kListPadTop = kSpaceDock - kListItemSpacing;    // header band -> first card
constexpr int kListPadBottom = kSpaceDock - kListItemSpacing; // last card -> toolbar band (minimum height of the list)
constexpr int kCardWidthInset =
	2 * (kListPadX + kListItemSpacing) + 2; // item sizeHint width <= item rect (2 px reserve)
// Fallback of the card alignment (TextboxDock x, 1 px dock frame + level 0; right + 12 px
// scrollbar).
constexpr int kCardAnchorL = 1 + kSpaceDock;
constexpr int kCardAnchorR = 1 + kSpaceDock + 12;
constexpr int kStripPadX = 4; // header band: inner margin like the native PTZ dock
constexpr int kStripPadY = 4; // Header-/Toolbar-Band h37 = 4 + 29 + 4
// SVG ratio of the two header bars (x6.5..155.5 = 149 | gap 7 | x162.5..397.5 = 235) —
// proportional to the variable band width.
constexpr int kHeaderProfStretch = 149;   // Profil-Bar 149 (SVG)
constexpr int kHeaderSearchStretch = 235; // Such-Bar 235 (SVG)
constexpr int kBottomPadL = 4;            // toolbar band: like the header band
constexpr int kBottomPadR = 4;
constexpr int kBottomRightGap = 4; // toolbar: Import -> gear = kGap
constexpr int kUndoW = 90;         // toolbar: "↶ Undo" x43.5..133.5
// Level 1 (card). The card widget fills the item rect exactly (QSS ::item padding 0).
constexpr int kCardPad = kSpaceCard;      // card edge -> content
constexpr int kFrameGap = kSpaceCard;     // blocks among each other
constexpr int kIdToFrameGap = kSpaceCard; // ID row -> SPECIFIC
constexpr int kIdRowGap = kSpaceCard;     // ID field | chips of the ID row
constexpr int kActionGap = kSpaceCard;    // "To scene" | "Clear"
// Level 2 (section frames SPECIFIC / GENERAL / TEMPLATE), inside the 1 px frame.
constexpr int kFramePadL = kSpaceSection;
constexpr int kFramePadT = kSpaceSection;
constexpr int kFramePadR = kSpaceSection;
constexpr int kFramePadB = kSpaceSection;
constexpr int kGroupPadL = kSpaceSection; // TEMPLATE
constexpr int kGroupPadR = kSpaceSection;
constexpr int kGroupRowGap = kSpaceSection; // TEMPLATE: field | download chip
constexpr int kChipGap = kSpaceSection;     // header row: "+" | trash can
constexpr int kRuleRowGap = kSpaceSection;  // rows among each other
constexpr int kRuleColGap = kSpaceSection;  // elements of a rule row
// Width handle (SplitHandle, 5 wide): the visible divider sits in the middle (2 px
// transparent on each side) — the layout spacing next to it is 2 px smaller, so the
// VISIBLE gap field|line|field stays kSpaceSection.
constexpr int kSplitW = 5;
constexpr int kSplitLineInset = kSplitW / 2;
constexpr int kIdChipW = 28;     // "ID" chip x12.5..40.5, directly at the ID field (gap 0)
constexpr int kDragHandleW = 23; // drag bars 23x2 fill the widget (no invisible edge column)
constexpr int kRuleLabelW = 72;  // rule label chip x16.5..88.9 (default without split)
// Minimum size of the dock: smaller, the card layout becomes unusable.
constexpr int kDockMinW = 360;
constexpr int kDockMinH = 240;
} // namespace tb_metrics

// Grid of the plugin dialogs (settings, data archive): one value per role, so all groups
// and rows of the dialogs look the same.
namespace tb_dialog_metrics {
constexpr QMargins kGroupMargins{12, 16, 12, 12}; // QGroupBox inner margin (room for the title at the top)
constexpr int kGroupSpacing = 8;                  // rows within a group
constexpr int kRowSpacing = 8;                    // field | button side by side
constexpr int kCompactSpacing = 6;                // dense sub-rows (header data, prompt, file choice)
constexpr int kPageSpacing = 12;                  // groups among each other on a page
constexpr int kRailW = 220;                       // category rail on the left (like the OBS settings)
constexpr QMargins kImportPageMargins{24, 24, 24, 16};
constexpr QMargins kSettingsPageMargins{8, 16, 8, 8};
constexpr QMargins kSettingsRootMargins{16, 8, 16, 16};
} // namespace tb_dialog_metrics

/* Height of a borderless field INSIDE a framed tbInsetBar. The bar
 * (QFrame, 1 px QSS frame = frameWidth) has the full bar height (SVG 29,
 * y27..56) — the field inside is 2 px smaller, otherwise the bar grows to 31
 * and the toolbar band to 43 instead of 41. */
int tb_inbar_h(int bar_h);

} // namespace tb::ui

// Uniform icon button size: copied from obs-ptz refreshTheme() — the exact PTZ formula
// with OBS density support (Classic/Compact/Normal/Comfortable). Standalone (outside the
// class) so all widget types in the dock can use it.
int tb_icon_sz(const QWidget *w);
// Widgets whose size tb_icon_sz reads (source control buttons, PTZ). Their show/resize
// indicates that OBS knows the final size -> update the dock layout.
bool tb_is_icon_size_reference(const QObject *o);

// Figma Group 1 (SVG ground truth, 1x): bar/combo/chip/field height of the dock = theme
// height minus 1 (density Normal: 30 -> 29; section pill = full 30). Yami only sets
// 'height: var(--input_height)' for QComboBox/QLineEdit (sizeHint, no minimum) —
// setFixedHeight wins.
int tb_bar_h(const QWidget *w);
