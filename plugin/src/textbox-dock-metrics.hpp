/*
 * textbox-dock-metrics.hpp — Abstands-Raster und Hoehen-Formeln des Docks.
 *
 * tb_metrics ist das einzige Abstands-System des Docks (ein Abstand pro Ebene);
 * die Hoehen kommen aus tb_icon_sz/tb_bar_h (OBS-Density und Theme-Font).
 */

#pragma once

#include <QMargins>

class QObject;
class QWidget;

namespace tb::ui {

// Figma „Group 1" (Dock 404x557 @1x, figma/group1_regions.json): Layout-Raster.
// Hoehen kommen weiterhin ausschliesslich aus tb_icon_sz() (Theme/Density) —
// die 27er-Felder der Vorlage sind die sichtbare Flaeche des 30er-Widgets
// (Regelzeilen-Pitch 38 = 29 + kRuleRowGap). Hier nur Abstaende/Raender.
namespace tb_metrics {
// Figma Group 1 — SVG-Grundtruth (figma/group1.svg, 1x = Dock-Pixel 404x557).
// Hoehen: EINE Hoehe pro Zeile, tb_bar_h() = 29 fuer Felder, Combos, Chips,
// Section-Pills und Text-Buttons; Icon-Chips quadratisch 29x29 auf allen Ebenen.
// Abstaende wie bei den nativen OBS-Docks
// (Live-Messung OBS 33 Yami: Steuerung Dock-Rand -> Buttons 6, Button-Luecke 4;
// PTZ Dock-Rand -> Buttons 4; Quellen-Toolbar ohne Innenrand).
constexpr int kGap = 4; // Header-Combos Profil|Suche, Toolbar-Chips (wie nativ)
// Header-/Toolbar-Band laufen ueber die VOLLE Dock-Breite (SVG x1..404,
// contentsRect des Docks), die Karten bleiben eingerueckt (innere Flaeche x6.5,
// rechts Scrollbar-Gutter). Card-Flucht (Karten-Item Pane-x 12..402 bei 428er
// Pane) gilt nur noch fuer die Kartenflaeche des CardFramePanel; rechts wird sie
// live gemessen (apply_top_row_margins), die Konstanten sind der Fallback.
// Abstands-System — EIN Abstand pro Ebene, ueberall
// in der Ebene gleich (Raender UND Luecken zwischen den Elementen):
//  Ebene 0 Dock:    Dock-Innenkante -> Karte (links/rechts), Karte -> Karte,
//                   Header-Band -> erste Karte, letzte Karte -> Toolbar-Band.
//  Ebene 1 Karte:   Kartenrand -> Inhalt (4 Seiten), Bloecke untereinander
//                   (ID-Zeile, Sections, VORLAGE, Aktions-Buttons), Chips der
//                   ID-Zeile, „Zu Szene" | „Leeren".
//  Ebene 2 Section: Frame-Rand -> Inhalt (4 Seiten), Zeilen untereinander
//                   (Kopfzeile + Regelzeilen), Elemente in einer Zeile.
// Gemessen wird die SICHTBARE Luecke (Pixel zwischen gemalten Kanten).
// Werte wie die nativen Docks: Dock 6 (= Steuerung-Innenrand),
// Karte 6, Section 4 (= native Button-Luecke).
constexpr int kSpaceDock = 6; // Ebene 0 (muss gerade sein: Item-Spacing = Haelfte)
static_assert(kSpaceDock % 2 == 0, "kSpaceDock muss gerade sein (Item-Spacing = Haelfte)");
constexpr int kSpaceCard = 6;    // Ebene 1
constexpr int kSpaceSection = 4; // Ebene 2
// Ebene 0: Karten-Item-Rect = Listen-Viewport-Padding + Item-Spacing (QListView
// legt spacing() rund um jedes Item). Karte->Karte = 2*spacing.
constexpr int kListItemSpacing = kSpaceDock / 2;
constexpr int kListPadX = kSpaceDock - kListItemSpacing;   // Panel ohne Innenrand: Liste beginnt an der Dock-Innenkante
constexpr int kListPadTop = kSpaceDock - kListItemSpacing; // Header-Band -> erste Karte
constexpr int kListPadBottom = kSpaceDock - kListItemSpacing; // letzte Karte -> Toolbar-Band (Mindesthoehe der Liste)
constexpr int kCardWidthInset =
	2 * (kListPadX + kListItemSpacing) + 2; // Item-sizeHint-Breite <= Item-Rect (2 px Reserve)
// Fallback der Card-Flucht (TextboxDock-x, 1-px-Dock-Rahmen + Ebene 0; rechts + 12er Scrollbar).
constexpr int kCardAnchorL = 1 + kSpaceDock;
constexpr int kCardAnchorR = 1 + kSpaceDock + 12;
constexpr int kStripPadX = 4; // Header-Band: Innenrand wie natives PTZ-Dock
constexpr int kStripPadY = 4; // Header-/Toolbar-Band h37 = 4 + 29 + 4
// SVG-Verhaeltnis der beiden Header-Bars (x6.5..155.5 = 149 |
// Gap 7 | x162.5..397.5 = 235) — proportional zur variablen Bandbreite.
constexpr int kHeaderProfStretch = 149;   // Profil-Bar 149 (SVG)
constexpr int kHeaderSearchStretch = 235; // Such-Bar 235 (SVG)
constexpr int kBottomPadL = 4;            // Toolbar-Band: wie Header-Band
constexpr int kBottomPadR = 4;
constexpr int kBottomRightGap = 4; // Toolbar: Import -> Zahnrad = kGap
constexpr int kUndoW = 90;         // Toolbar: „↶ Rückgängig" x43.5..133.5
// Ebene 1 (Karte). Das Karten-Widget fuellt das Item-Rect exakt (QSS ::item padding 0).
constexpr int kCardPad = kSpaceCard;      // Kartenrand -> Inhalt
constexpr int kFrameGap = kSpaceCard;     // Bloecke untereinander
constexpr int kIdToFrameGap = kSpaceCard; // ID-Zeile -> SPEZIFISCHE
constexpr int kIdRowGap = kSpaceCard;     // ID-Feld | Chips der ID-Zeile
constexpr int kActionGap = kSpaceCard;    // „Zu Szene" | „Leeren"
// Ebene 2 (Section-Frames SPEZIFISCHE / GENERELLE / VORLAGE), innerhalb des 1-px-Rahmens.
constexpr int kFramePadL = kSpaceSection;
constexpr int kFramePadT = kSpaceSection;
constexpr int kFramePadR = kSpaceSection;
constexpr int kFramePadB = kSpaceSection;
constexpr int kGroupPadL = kSpaceSection; // VORLAGE
constexpr int kGroupPadR = kSpaceSection;
constexpr int kGroupRowGap = kSpaceSection; // VORLAGE: Feld | Download-Chip
constexpr int kChipGap = kSpaceSection;     // Kopfzeile: „+" | Papierkorb
constexpr int kRuleRowGap = kSpaceSection;  // Zeilen untereinander
constexpr int kRuleColGap = kSpaceSection;  // Elemente einer Regelzeile
// Breite-Anfasser (SplitHandle, 5 breit): die sichtbare Trennlinie liegt mittig
// (2 px transparent je Seite) — der Layout-Abstand daneben ist um diese 2 px
// kleiner, damit die SICHTBARE Luecke Feld|Linie|Feld kSpaceSection bleibt.
constexpr int kSplitW = 5;
constexpr int kSplitLineInset = kSplitW / 2;
constexpr int kIdChipW = 28;     // „ID"-Chip x12.5..40.5, direkt am ID-Feld (Gap 0)
constexpr int kDragHandleW = 23; // Drag-Striche 23x2 fuellen das Widget (keine unsichtbare Randspalte)
constexpr int kRuleLabelW = 72;  // Regel-Label-Chip x16.5..88.9 (Default ohne Split)
// Mindestgroesse des Docks: kleiner wird das Karten-Layout unbedienbar.
constexpr int kDockMinW = 360;
constexpr int kDockMinH = 240;
} // namespace tb_metrics

// Raster der Plugin-Dialoge (Einstellungen, Datenarchiv): ein Wert je Rolle,
// damit alle Gruppen und Zeilen der Dialoge gleich aussehen.
namespace tb_dialog_metrics {
constexpr QMargins kGroupMargins{12, 16, 12, 12}; // QGroupBox-Innenrand (oben Platz fuer den Titel)
constexpr int kGroupSpacing = 8;                  // Zeilen innerhalb einer Gruppe
constexpr int kRowSpacing = 8;                    // Feld | Button nebeneinander
constexpr int kCompactSpacing = 6;                // dichte Unterzeilen (Kopfdaten, Prompt, Dateiwahl)
constexpr int kPageSpacing = 12;                  // Gruppen untereinander auf einer Seite
constexpr int kRailW = 220;                       // Kategorie-Schiene links (wie OBS-Einstellungen)
constexpr QMargins kImportPageMargins{24, 24, 24, 16};
constexpr QMargins kSettingsPageMargins{8, 16, 8, 8};
constexpr QMargins kSettingsRootMargins{16, 8, 16, 16};
} // namespace tb_dialog_metrics

/* Hoehe eines randlosen Felds IN einer gerahmten tbInsetBar. Die Bar
 * (QFrame, 1 px QSS-Rahmen = frameWidth) hat die volle Bar-Hoehe (SVG 29,
 * y27..56) — das Feld darin ist 2 px kleiner, sonst waechst die Bar auf 31
 * und das Toolbar-Band auf 43 statt 41. */
int tb_inbar_h(int bar_h);

} // namespace tb::ui

// Einheitliche Icon-Button-Größe: Kopiert aus obs-ptz refreshTheme() — exakte
// PTZ-Formel mit OBS-Density-Support (Classic/Compact/Normal/Comfortable).
// Standalone (außerhalb der Klasse) damit alle Widget-Typen im Dock sie nutzen können.
int tb_icon_sz(const QWidget *w);
// Widgets, deren Groesse tb_icon_sz abliest (Quellen-Kontrollknoepfe, PTZ). Ihr
// Show/Resize zeigt, dass OBS die finale Groesse kennt -> Dock-Layout nachziehen.
bool tb_is_icon_size_reference(const QObject *o);

// Figma Group 1 (SVG-Grundtruth, 1x): Bar-/Combo-/Chip-/Feld-Hoehe des Docks =
// Theme-Hoehe minus 1 (Density Normal: 30 -> 29; Section-Pill = volle 30).
// Yami setzt fuer QComboBox/QLineEdit nur 'height: var(--input_height)'
// (sizeHint, kein Minimum) — setFixedHeight gewinnt.
int tb_bar_h(const QWidget *w);
