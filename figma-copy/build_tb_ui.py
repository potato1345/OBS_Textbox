"""Erzeugt 8 editierbare SVG-Nachbauten der Textbox-Studio-UIs 1:1 aus plugin/src/textbox-dock.cpp.

Nur Vektor-Elemente (rect/text/line/circle/path/g). Farben/Geometrie aus den setStyleSheet-QSS-Strings
(Dark-Zweig refreshTheme, id_bar, rows_frame/css_frame) und den paintEvent-Overrides (IconSquareButton,
DragBar, SplitHandle, tb_paint_continuous_handle_column). Icons = Pfade aus textbox-theme-icons.hpp.
Groessen: tb_icon_sz = 30 (Density Normal), averageCharWidth = 7, fontMetrics().height() = 17.
Aufruf: python figma/build_tb_ui.py
"""
import re
from pathlib import Path
from xml.sax.saxutils import escape

ROOT = Path(__file__).resolve().parent
SRC = ROOT.parent / "plugin" / "src"
DOCK = (SRC / "textbox-dock.cpp").read_text(encoding="utf-8")
ICONS = (SRC / "textbox-theme-icons.hpp").read_text(encoding="utf-8")

# Yami-Dark-Tokens exakt aus den QSS-Strings in textbox-dock.cpp
BG = "#272A33"        # OBS-Dock/Dialog-Hintergrund (QFrame#OBSDock, Kommentar refreshTheme) = QPushButton bg
FIELD = "#1D1F26"     # QLineEdit / QAbstractItemView / #tbSearchPopup background-color
LE_BD = "#5B6273"     # QLineEdit border / Popup border / Scrollbar-Handle
FOCUS_BD = "#8A93A8"  # QLineEdit:focus
BTN = "#272A33"       # QPushButton / QComboBox background-color
BTN_BD = "#3C404D"    # QPushButton / QComboBox border, tb_group_border_color()
HOVER = "#3C404D"     # QPushButton:hover background
HOVER_BD = "#5B6273"
DIS_BG = "#323540"    # QPushButton:disabled
DIS_FG = "#969696"
ITEM = "#464B59"      # QListWidget#tbCardList::item / QComboBox QAbstractItemView::item
ITEM_SEL = "#5A6172"  # ::item:hover / :selected
WHITE = "#FFFFFF"
HANDLE_IDLE = "#5B6273"   # tb_handle_idle_color() dark
SPLIT_IDLE = "#8A93A8"    # SplitHandle idle (dark)
DRAG_LINE = "#969696"     # DragBar line_color idle (dark)
CB_STROKE = "#B0AFB3"     # checkbox_*.svg stroke
FONT = "Open Sans, Segoe UI, sans-serif"
# Phase A (PROMPT_CLAUDE.md): Dialoge = native OBS-Qt-Widgets (gemessen in advss-settings-*-obs.png /
# localvocal-filterdialog-filled-obs.png); Dock-Teile = Stil von textbox-dock-obs.png.
NATIVE = False         # pro Surface gesetzt (True = nativer QDialog-Look)
SEL = "#284CB8"       # Auswahl/aktiv (OBS-Theme)
SEL_BD = "#476BD7"
N_BASE = "#1D1F26"    # nativer Fenster-/Pane-Hintergrund
N_INPUT = "#3C404D"   # native QPushButton/QLineEdit/QComboBox-Flaeche
N_CB = "#C8CCD4"      # native Checkbox-Rahmen
GBT = 30              # Abstand Gruppen-Oberkante -> erster Inhalt (Titel innen, Capture: Titel-Baseline y+18)
SZ = 30   # tb_icon_sz(this)
ACW = 7   # fontMetrics().averageCharWidth()
FMH = 17  # fontMetrics().height()


def qss(start_marker, end_marker=None, occurrence=0):
    """Schneidet einen QSS-String verbatim aus textbox-dock.cpp (Quelltext-Form, mehrzeilig)."""
    idx = -1
    for _ in range(occurrence + 1):
        idx = DOCK.index(start_marker, idx + 1)
    if end_marker is None:
        end = DOCK.index("\n", idx)
    else:
        end = DOCK.index(end_marker, idx) + len(end_marker)
    s = DOCK[idx:end]
    lines = [ln.strip() for ln in s.splitlines()]
    s = "\n       ".join(lines)
    assert "--" not in s, "QSS enthaelt '--' (in XML-Kommentar unzulaessig)"
    return s


def tw(s, size=13):
    return len(s) * size * 0.47


class Svg:
    def __init__(self, w, h, title, notes):
        self.w, self.h, self.title, self.notes = w, h, title, notes
        self.o = []

    def add(self, s):
        self.o.append(s)

    def comment(self, s):
        assert "--" not in s, s
        self.o.append(f"<!-- {s} -->")

    def g(self, gid, tx=0, ty=0):
        t = f' transform="translate({tx} {ty})"' if (tx or ty) else ""
        self.o.append(f'<g id="{gid}"{t}>')

    def end(self):
        self.o.append("</g>")

    def rect(self, x, y, w, h, fill, stroke=None, r=4, rid=None, opacity=None):
        i = f' id="{rid}"' if rid else ""
        op = f' fill-opacity="{opacity}"' if opacity is not None else ""
        if stroke:
            self.add(f'<rect{i} x="{x + .5}" y="{y + .5}" width="{w - 1}" height="{h - 1}" rx="{r}" fill="{fill}"{op} stroke="{stroke}"/>')
        else:
            self.add(f'<rect{i} x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}"{op}/>')

    def line(self, x1, y1, x2, y2, stroke, sw=1):
        self.add(f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{stroke}" stroke-width="{sw}"/>')

    def text(self, x, y, s, fill=WHITE, size=13, bold=False, anchor="start", opacity=None, fmt=None):
        op = f' fill-opacity="{opacity}"' if opacity is not None else ""
        f = f' data-fmt="{escape(fmt, {chr(34): "&quot;"})}"' if fmt else ""
        self.add(f'<text x="{x}" y="{y}" fill="{fill}"{op} font-family="{FONT}" font-size="{size}" '
                 f'font-weight="{700 if bold else 400}" text-anchor="{anchor}"{f}>{escape(s)}</text>')

    def icon(self, name, cx, cy, size=18, fill=WHITE):
        svg = re.search(r'\{"' + re.escape(name) + r'\.svg", R"SVGICON\((.*?)\)SVGICON"', ICONS, re.S).group(1)
        vx, vy, vw, _ = map(float, re.search(r'viewBox="([^"]+)"', svg).group(1).split())
        k = size / vw
        self.add(f'<g id="icon-{name}" transform="translate({cx - size / 2} {cy - size / 2}) scale({k:.4f}) translate({-vx} {-vy})">')
        for tag in re.findall(r"<path\b[^>]*?/>", svg, re.S):
            d = " ".join(re.search(r'\sd="([^"]+)"', tag).group(1).split())
            rule = ' fill-rule="evenodd"' if ("evenodd" in tag or name in ("copy", "trash")) else ""
            self.add(f'<path d="{d}" fill="{fill}"{rule}/>')
        self.end()

    # ---- Widgets -------------------------------------------------------------------------------
    def pushbutton(self, gid, x, y, w, label, h=SZ, enabled=True, hover=False, ic=None, isize=18, fmt=None):
        """QPushButton laut Dock-QSS: bg #272A33, 1px #3C404D, radius 4, Text #FFFFFF."""
        self.g(gid)
        bg, bd, fg = (BTN, BTN_BD, WHITE)
        if hover:
            bg, bd = HOVER, HOVER_BD
        if not enabled:
            bg, bd, fg = DIS_BG, DIS_BG, DIS_FG
        if NATIVE:  # OBS-Theme QPushButton: Flaeche #3C404D, kein Rahmen
            bg, bd = ("#464B57" if hover else N_INPUT), None
            if not enabled:
                bg = "#2B2E38"
        self.rect(x, y, w, h, bg, bd)
        if ic:
            total = isize + 6 + tw(label)
            sx = x + (w - total) / 2
            self.icon(ic, sx + isize / 2, y + h / 2, isize, fg)
            self.text(sx + isize + 6, y + h / 2 + 4.5, label, fg)
        else:
            self.text(x + w / 2, y + h / 2 + 4.5, label, fg, anchor="middle", fmt=fmt)
        self.end()

    def iconbtn(self, gid, x, y, ic=None, isize=18, enabled=True, sz=SZ):
        """IconSquareButton::paintEvent: drawRoundedRect(0.5,0.5,w-1,h-1,4,4), Icon zentriert."""
        self.g(gid)
        bg, bd = (BTN, BTN_BD) if enabled else (DIS_BG, DIS_BG)
        if NATIVE:
            bg, bd = (N_INPUT if enabled else "#2B2E38"), None
        self.rect(x, y, sz, sz, bg, bd)
        if ic:
            self.icon(ic, x + sz / 2, y + sz / 2, isize)
        self.end()

    def lineedit(self, gid, x, y, w, text=None, placeholder=None, h=SZ, focus=False, fmt=None, password=False):
        """QLineEdit: bg #1D1F26, 1px #5B6273 (focus #8A93A8), radius 4."""
        self.g(gid)
        if NATIVE:  # OBS-Theme QLineEdit: Flaeche #3C404D, Fokus = blauer Rahmen
            self.rect(x, y, w, h, N_INPUT, SEL_BD if focus else None)
        else:
            self.rect(x, y, w, h, FIELD, FOCUS_BD if focus else LE_BD)
        if text:
            shown = text
            while tw(shown) > w - 10 and len(shown) > 1:
                shown = shown[:-1]  # Qt clippt unfokussierten Text am rechten Feldrand
            self.text(x + 6, y + h / 2 + 4.5, shown, WHITE, fmt=fmt)
        elif password:
            for i in range(password):
                self.add(f'<circle cx="{x + 10 + i * 9}" cy="{y + h / 2}" r="3" fill="{WHITE}"/>')
        elif placeholder:
            self.text(x + 6, y + h / 2 + 4.5, placeholder, WHITE, opacity=0.5, fmt=fmt)
        self.end()

    def combo(self, gid, x, y, w, text, h=SZ, placeholder=False, enabled=True, padl=8, fmt=None, opened=False):
        """QComboBox: bg #272A33, 1px #3C404D (hover #5B6273), radius 4, ::drop-down width 22px."""
        self.g(gid)
        if NATIVE:  # OBS-Theme QComboBox: Flaeche #3C404D, ::drop-down mit Trenner, gefuelltes Dreieck
            self.rect(x, y, w, h, N_INPUT if enabled else "#2B2E38", SEL_BD if opened else None)
            self.rect(x + w - 24, y + 1, 1, h - 2, BG, r=0)
            ax = x + w - 11.5
        else:       # Dock-QSS (textbox-dock-obs.png): Flaeche #272A33, Rahmen, Dreieck ohne Trenner
            self.rect(x, y, w, h, BTN if enabled else DIS_BG, LE_BD if opened else (BTN_BD if enabled else DIS_BG))
            ax = x + w - 13
        if text:
            self.text(x + padl, y + h / 2 + 4.5, text, WHITE if enabled else DIS_FG,
                      opacity=0.5 if placeholder else None, fmt=fmt)
        self.add(f'<path id="down-arrow" d="M{ax - 4.5} {y + h / 2 - 2.25}h9l-4.5 4.5z" fill="{WHITE if enabled else DIS_FG}"/>')
        self.end()

    def label(self, x, y, s, size=13, bold=False, fill=WHITE, fmt=None):
        self.text(x, y, s, fill, size, bold, fmt=fmt)

    def groupbox(self, gid, x, y, w, h, title=None, checkable=False, checked=True):
        """QGroupBox im OBS-Theme (Captures): gefuellte Flaeche #272A33, radius 4, fetter Titel innen oben links."""
        if NATIVE:
            # Flaeche hinter den Inhalt legen: direkt nach dem oeffnenden <g id="gid">
            idx = max([i for i, o in enumerate(self.o) if o.startswith(f'<g id="{gid}"')], default=-1) + 1
            nested = gid in ("prompt_group", "ai_preview_group")  # Gruppe in Gruppe: nur 1px-Rahmen
            fill = f'fill="none" stroke="{BTN_BD}"' if nested else f'fill="{BG}"'
            off = .5 if nested else 0
            self.o.insert(idx, f'<rect id="{gid}-frame" x="{x + off}" y="{y + off}" width="{w - 2 * off}" '
                               f'height="{h - 2 * off}" rx="4" {fill}/>')
            if title:
                tx = x + 8
                if checkable:
                    self.checkbox(tx, y + 6, checked)
                    tx += 22
                self.text(tx, y + 19, title, WHITE, 13, True)
            return
        self.rect(x, y, w, h, "none", BTN_BD, rid=gid + "-frame")
        if title:
            tx = x + 10
            if checkable:
                self.checkbox(tx, y - 8, checked)
                tx += 22
            self.rect(tx - 4, y - 9, tw(title, 13) + 8, 18, BG, r=0)
            self.text(tx, y + 4.5, title, WHITE, 13, True)

    def checkbox(self, x, y, checked, label=None):
        """checkbox_checked/unchecked.svg: Rahmen stroke #B0AFB3 (nativ: #C8CCD4), 16x16."""
        self.add(f'<rect x="{x + 1.5}" y="{y + 1.5}" width="13" height="13" rx="2.5" fill="none" stroke="{N_CB if NATIVE else CB_STROKE}" stroke-width="1"/>')
        if checked:
            self.add(f'<path d="M{x + 4} {y + 8.2} L{x + 7} {y + 11} L{x + 12.2} {y + 5}" fill="none" stroke="{WHITE}" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"/>')
        if label:
            self.text(x + 22, y + 12.5, label)

    def titlebar(self, w, title):
        """Nativer Windows-Fensterrahmen (nicht Qt-gerendert) mit dlg.setWindowTitle."""
        self.g("window-titlebar")
        self.rect(0, 0, w, 32, "#202020", r=0)
        self.text(12, 21, title, WHITE, 12)
        cx = w - 23
        self.line(cx - 5, 11, cx + 5, 21, WHITE)
        self.line(cx - 5, 21, cx + 5, 11, WHITE)
        self.end()

    def tooltip(self, x, y, s):
        """QToolTip (OBS-Theme) als Hinweisblase."""
        self.g("tooltip")
        w = tw(s, 12) + 14
        self.rect(x, y, w, 22, FIELD, LE_BD, r=2)
        self.text(x + 7, y + 15, s, WHITE, 12)
        self.end()

    def render(self):
        head = ['<?xml version="1.0" encoding="UTF-8"?>']
        for n in self.notes:
            assert "--" not in n, n
            head.append(f"<!-- {n} -->")
        head.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{self.w}" height="{self.h}" viewBox="0 0 {self.w} {self.h}">')
        head.append(f"<title>{escape(self.title)}</title>")
        return "\n".join(head + ["  " + l for l in self.o] + ["</svg>", ""])


def frame_bg(s, gid, x, y, w, h, caption=None):
    s.g(gid, x, y)
    s.rect(0, 0, w, h, BG, r=0, rid=gid + "-bg")


DOCK_QSS = qss('"QPushButton { margin: 0px; padding: 0px; min-height: %1px;', '.arg(tb_icon_sz(this)));')
IDBAR_QSS = qss('? QStringLiteral("QPushButton { margin: 0px; padding: 0px; min-height: %1px;')
ROWS_QSS = qss('"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; }").arg(tb_group_border_color()));')
PROFIL_QSS = qss('"QComboBox { padding: 2px 8px; }"\n', ".arg(fontMetrics().height() + 10));")
SEARCH_QSS = qss('card_search_->setStyleSheet(QStringLiteral("QComboBox { padding: 2px 8px; }"));')
ORDER_QSS = qss('QStringLiteral("QListView::item { min-height: %1px; }").arg(fontMetrics().height() + 10));')
GROUPBORDER = "tb_group_border_color(): dark = #3C404D"


def save(name, svg):
    (ROOT / name).write_text(svg.render(), encoding="utf-8")
    print("geschrieben:", name)


# =================================================================================================
# 1) Zahnrad-Menue tool_settings
# =================================================================================================
def build_menu():
    # Zusammengefuehrt (PROMPT §4): act_tpl_folder / act_tpl_copy waren Duplikate der Buttons in
    # Einstellungen > Karten-Vorlagen -> nur noch dort (mit Erklaertext als Kontext).
    items = ["Schnell-Profile…", None, "Einstellungen…", None, "Backup erstellen", "Backup wiederherstellen"]
    s = Svg(420, 330, "Textbox Studio – Zahnrad-Menü (tool_settings)", [
        "1:1 aus plugin/src/textbox-dock.cpp TextboxDock-Konstruktor (settings_menu = new QMenu(tool_settings)).",
        "Reihenfolge exakt wie addAction/addSeparator im Code: Schnell-Profile, SEP, Einstellungen, Vorlagen-Ordner,",
        "Vorlage kopieren, SEP, Backup erstellen, Backup wiederherstellen.",
        "QMenu hat KEINE eigene setStyleSheet-Regel im Code: Farben = OBS Yami Dark (Menue bg #272A33, Rand #3C404D,",
        "Hover #464B59). tool_settings = make_tool_btn tbToolSettings, Icon cogs.svg, class iconbtn.",
        "Dock-QSS (refreshTheme, dark) verbatim: " + DOCK_QSS,
    ])
    s.rect(0, 0, 420, 330, "#1D1F26", r=0, rid="canvas")
    mx, my, mw = 70, 20, 330
    ih, sh = 26, 9
    h = sum(ih if it else sh for it in items) + 8
    s.g("qmenu-settings_menu")
    s.rect(mx, my, mw, h, BG, BTN_BD, r=4, rid="menu-bg")
    y = my + 4
    for i, it in enumerate(items):
        if it is None:
            s.line(mx + 8, y + 4.5, mx + mw - 8, y + 4.5, BTN_BD)
            y += sh
            continue
        gid = ["act_quick", None, "act_settings", None, "act_backup", "act_restore"][i]
        s.g(gid)
        if i == 0:
            s.rect(mx + 4, y, mw - 8, ih, SEL, r=3, rid="hover")  # QMenu::item:selected (OBS-Theme)
        s.text(mx + 16, y + ih / 2 + 4.5, it)
        s.end()
        y += ih
    s.end()
    # Zahnrad-Button unter dem Menue (bottom_toolbar, rechtsbuendig)
    s.g("bottom_bar")
    s.rect(0, my + h + 14, 420, SZ + 12, BG, r=0)
    s.iconbtn("tool_import", 420 - 6 - SZ - 8 - SZ, my + h + 20, "download")
    s.iconbtn("tool_settings", 420 - 6 - SZ, my + h + 20, "cogs", 18)
    s.end()
    s.h = my + h + 14 + SZ + 12
    save("tb-settings-menu.svg", s)


# =================================================================================================
# 2) Einstellungen-Dialog
# =================================================================================================
def build_settings():
    global NATIVE
    NATIVE = True
    W = 520
    s = Svg(W, 10, "Textbox Studio – Einstellungen (on_open_settings_dialog)", [
        "1:1 aus plugin/src/textbox-dock.cpp TextboxDock::on_open_settings_dialog (tbSettingsDialog).",
        "root QVBoxLayout margins 16, spacing 12; Gruppen margins (12,16,12,12) spacing 8; Zeilen spacing 8.",
        "Browse-Buttons = IconSquareButton(tb_icon_sz) OHNE setIcon im Code -> leeres Quadrat.",
        "Pfad-Felder: Inhalt zur Laufzeit (state_.settings bzw. TextboxSettings-Default) -> hier leer gelassen.",
        "del_prof_btn startet setEnabled(false) (currentRow -1) -> QPushButton:disabled Farben.",
        "Profil-Liste: 6 Standardprofile aus textbox-profiles.hpp, Format: %1  —  TEXT %2 · BOX %3 (Hex toUpper).",
        "Hinweis: Key zeigen / Key verbergen + Checkbox (Master-Prompt) liegen im Import-Dialog, siehe tb-import-dialog.svg.",
        "Dialog erbt Dock-QSS (Kind des Docks) verbatim: " + DOCK_QSS,
    ])
    s.titlebar(W, "Einstellungen")
    s.rect(0, 32, W, 2000, N_BASE, r=0, rid="dialog-bg")
    x0, gw = 16, W - 32
    ix, iw = x0 + 12, gw - 24
    y = 32 + 16 + 8

    def field_label(txt):
        nonlocal y
        s.label(ix, y + 13, txt, 12)
        y += 17 + 8

    # --- Google-Forms-API & OAuth: ZUSAMMENGEFUEHRT in Import-Dialog > Daten von URL (PROMPT §4).
    # Beide Dialoge editierten dieselben Werte state_.settings.google_form_id / token_path.
    s.comment("oauth_group entfernt: FORM-ID/TOKEN-PFAD nur noch im Import-Dialog (gleiche Settings-Werte)")

    # --- Karten-Vorlagen
    gy = y
    s.g("tpl_group")
    y += GBT  # Titelzeile der gefuellten QGroupBox
    info1 = "Vorlagen sind .html-Dateien im Vorlagen-Ordner des Plugins; "
    info2 = "jede Karte wählt seine Vorlage im Feld „VORLAGE“ (leer = index.html = Standard)."
    s.g("tpl_info")
    s.label(ix, y + 13, info1.strip(), 12)
    s.label(ix, y + 30, info2, 12)
    s.end()
    y += 34 + 8
    b1 = "Vorlagen-Ordner öffnen"
    b2 = "Neue Vorlage aus index.html kopieren"
    w1, w2 = tw(b1) + 24, tw(b2) + 24
    s.pushbutton("tpl_folder_btn", ix, y, w1, b1)
    s.pushbutton("tpl_copy_btn", ix + w1 + 8, y, w2, b2)
    y += SZ + 12
    s.groupbox("tpl_group", x0, gy, gw, y - gy, "Karten-Vorlagen")
    s.end()
    y += 12 + 8

    # --- AI-Import & Animationen
    gy = y
    s.g("m5_group")
    y += GBT  # Titelzeile der gefuellten QGroupBox
    for lbl, gid in [("OPENROUTER-API-KEY-PFAD (api.env)", "edit_key_path"),
                     ("MARKITDOWN-PYTHON-PFAD", "edit_py_path"),
                     ("ANIMATIONS-ORDNER", "edit_anim_dir"),
                     ("REFERENZ-INDEX", "edit_referenz_path")]:
        field_label(lbl)
        bw = tw("Durchsuchen") + 24  # vorher leeres IconSquareButton ohne Icon/Text -> Kontext (wie OBS-Pfad-Property)
        s.lineedit(gid, ix, y, iw - bw - 8)
        s.pushbutton("browse_" + gid.split("_", 1)[1], ix + iw - bw, y, bw, "Durchsuchen")
        y += SZ + 8
    y += 4
    s.groupbox("m5_group", x0, gy, gw, y - gy, "AI-Import & Animationen")
    s.end()
    y += 12 + 8

    # --- Farbprofile
    gy = y
    s.g("profiles_group")
    y += GBT  # Titelzeile der gefuellten QGroupBox
    field_label("Dock-Theme: OBS Yami Dark")
    field_label("EIGENE FARBPROFILE")
    profs = [("Karte Dunkel", "#eff0f1", "#3C404D"), ("Karte Hell", "#1a1a1a", "#d5d5d5"),
             ("Karte Mitternacht", "#c9d1d9", "#252d3a"), ("Karte Wald", "#d4e0d0", "#344530"),
             ("Karte Sonne", "#f0ddd0", "#3d2a20"), ("Karte Kontrast", "#ffffff", "#222222")]
    lh = FMH * 10  # setMaximumHeight(fontMetrics().height() * 10)
    s.g("profile_list")
    s.rect(ix, y, iw, lh, N_BASE, r=4)
    ry = y + 3
    for name, tc, bc in profs:
        s.g("item-" + name.replace(" ", "_"))
        # %1  —  TEXT %2 · BOX %3 (Einzelteile je Platzhalter, damit jedes Stueck im Code auffindbar bleibt)
        fx = ix + 6
        s.text(fx, ry + 17, name, fmt="%1  —  TEXT %2 · BOX %3")
        fx += tw(name) + 8
        s.text(fx, ry + 17, "—"); fx += 22
        s.text(fx, ry + 17, "TEXT"); fx += 38
        s.text(fx, ry + 17, tc.upper()); fx += 64
        s.text(fx, ry + 17, "·"); fx += 12
        s.text(fx, ry + 17, "BOX"); fx += 32
        s.text(fx, ry + 17, bc.upper())
        s.end()
        ry += 24
    s.end()
    y += lh + 8
    dw = tw("Farbprofil löschen") + 18 + 30  # vorher freistehendes Muelleimer-Quadrat -> beschriftet
    s.pushbutton("del_prof_btn", ix + iw - dw, y, dw, "Farbprofil löschen", enabled=False, ic="trash"); y += SZ + 8
    field_label("YAML-EXPORT / -IMPORT")
    s.combo("yaml_combo", ix, y, iw, "Karte Dunkel"); y += SZ + 8
    hw = (iw - 8) / 2
    s.pushbutton("export_yaml_btn", ix, y, hw, "YAML exportieren …")
    s.pushbutton("import_yaml_btn", ix + hw + 8, y, hw, "YAML importieren …")
    y += SZ + 12
    s.groupbox("profiles_group", x0, gy, gw, y - gy, "Farbprofile")
    s.end()
    y += 12
    # status_lbl (leer) + btn_row
    s.add('<g id="status_lbl"/>')
    y += 0 + 12
    s.pushbutton("reset_btn", x0, y, tw("Standardwerte") + 28, "Standardwerte")
    sw = tw("Speichern") + 36
    s.pushbutton("save_btn", x0 + gw - sw, y, sw, "Speichern")
    y += SZ + 16
    s.h = y
    s.o = [o.replace('height="2000"', f'height="{y - 32}"') for o in s.o]
    save("tb-settings-dialog.svg", s)


# =================================================================================================
# 3) Import-Dialog (Datenarchiv)
# =================================================================================================
def prompt_lines(width_px):
    """kDefaultSystemPrompt (textbox-ai.hpp): fortlaufend umbrochen wie QPlainTextEdit (WidgetWidth).
    Rueckgabe je Zeile: Liste von (x_offset, segment); Segmente enden an den Grenzen der C++-String-Literale,
    damit jedes Textelement woertlich im Quelltext steht."""
    hpp = (SRC / "textbox-ai.hpp").read_text(encoding="utf-8")
    block = re.search(r"kDefaultSystemPrompt =\s*(.*?);\n", hpp, re.S).group(1)
    chunks = re.findall(r'"((?:[^"\\]|\\.)*)"', block)
    chunks = [c for c in chunks if "\\" not in c]  # Literal mit escaped Quotes ist ohnehin nicht sichtbar
    words = []  # (wort, chunk_index)
    for ci, ch in enumerate(chunks):
        for wd in ch.split(" "):
            if wd:
                words.append((wd, ci))
    lines, cur = [], []
    for wd in words:
        cand = " ".join(w for w, _ in cur + [wd])
        if cur and tw(cand, 12) > width_px:
            lines.append(cur)
            cur = [wd]
        else:
            cur.append(wd)
    if cur:
        lines.append(cur)
    out = []
    for ln in lines:
        segs, x, i = [], 0.0, 0
        while i < len(ln):
            ci = ln[i][1]
            j = i
            while j < len(ln) and ln[j][1] == ci:
                j += 1
            seg = " ".join(w for w, _ in ln[i:j])
            segs.append((x, seg))
            x += tw(seg, 12) + 6  # Wortabstand + Messreserve an Literal-Grenzen
            i = j
        out.append(segs)
    return out


def build_import():
    global NATIVE
    NATIVE = True
    W = 560  # dlg.resize(560, …)
    notes = [
        "1:1 aus plugin/src/textbox-dock.cpp TextboxDock::on_open_import_dialog (tbImportDialog, Fenstertitel Datenarchiv).",
        "Hinweis: textbox-import.cpp enthaelt keine Qt-Widgets (nur Parser/HTTP); der Import-Dialog ist in textbox-dock.cpp.",
        "root margins 16 spacing 12; Gruppen margins (12,16,12,12) spacing 8; Master-Prompt checkable+checked, margins 8 spacing 6.",
        "Frame A = Startzustand (kopf_group und ai_preview_group setVisible(false), error_lbl unsichtbar, API-Key leer).",
        "Frame B = Zustand nach Laden: kopf_group sichtbar, Vorschau sichtbar, Key-Toggle gedrueckt (Key verbergen).",
        "Frame C = Unterdialog Kopfdaten-Felder auswaehlen (QDialogButtonBox Ok|Cancel, Texte OK / Abbrechen).",
        "Keine eigene setStyleSheet im Dialog; erbt Dock-QSS verbatim: " + DOCK_QSS,
    ]
    s = Svg(W * 2 + 40 + 340, 10, "Textbox Studio – Datenarchiv / Import-Dialog (on_open_import_dialog)", notes)
    heights = []

    def dialog(fx, state_b):
        s.g("frame-B-nach-laden" if state_b else "frame-A-start", fx, 0)
        s.titlebar(W, "Datenarchiv")
        bg_idx = len(s.o)
        s.rect(0, 32, W, 100, N_BASE, r=0, rid="dialog-bg")
        x0, gw = 16, W - 32
        ix, iw = x0 + 12, gw - 24
        y = 32 + 16 + 8

        def fl(txt):
            nonlocal y
            s.label(ix, y + 13, txt, 12)
            y += 17 + 8

        # Daten von URL
        gy = y
        s.g("google_group")
        y += GBT  # Titelzeile der gefuellten QGroupBox
        s.label(ix, y + 13, "JSON-Antworten von einer URL laden", 13); y += 17 + 8
        fl("FORM-ID")
        s.lineedit("edit_form_id", ix, y, iw, placeholder="Google-Form-ID"); y += SZ + 8
        fl("TOKEN-PFAD")
        bw = tw("Durchsuchen") + 24  # browse_btn aus Einstellungen hierher zusammengefuehrt
        s.lineedit("edit_token_path", ix, y, iw - bw - 8)
        s.pushbutton("browse_btn", ix + iw - bw, y, bw, "Durchsuchen"); y += SZ + 8
        s.pushbutton("api_btn", ix, y, iw, "Daten von URL holen"); y += SZ + 8
        s.label(ix, y + 13, "Bereit.", 13); y += 17
        if state_b:
            y += 8
            s.g("kopf_group")
            y += 6
            s.label(ix, y + 13, "EINREICHUNG AUSWÄHLEN", 12); y += 17 + 6
            s.combo("service_combo", ix, y, iw, "—"); y += SZ + 6
            s.add('<g id="lbl_service_preview"/>')
            s.g("kopf_fields_row")
            s.add('<g id="kopf_fields_box"/>')
            kw2 = tw("Kopfdaten-Felder auswählen …") + 18 + 30  # vorher freistehendes Icon-Quadrat
            s.pushbutton("kopf_edit_btn", ix + iw - kw2, y, kw2, "Kopfdaten-Felder auswählen …", ic="rename")
            s.end()
            y += SZ + 6
            s.pushbutton("service_apply_btn", ix, y, iw, "In Karten übernehmen"); y += SZ
            s.end()
        y += 12
        s.groupbox("google_group", x0, gy, gw, y - gy, "Daten von URL")
        s.end()
        y += 12 + 8

        # Datei-Import
        gy = y
        s.g("csv_group")
        y += GBT  # Titelzeile der gefuellten QGroupBox
        s.pushbutton("csv_btn", ix, y, iw, "Datei importieren (CSV / XLSX / ZIP) …"); y += SZ + 12
        s.groupbox("csv_group", x0, gy, gw, y - gy, "Datei-Import (CSV / XLSX / ZIP)")
        s.end()
        y += 12 + 8

        # AI-Import
        gy = y
        s.g("ai_group")
        y += GBT  # Titelzeile der gefuellten QGroupBox
        fl("DOKUMENT (PDF / DOCX)")
        bw = tw("Datei wählen …") + 24
        s.lineedit("ai_file_edit", ix, y, iw - bw - 6, placeholder="PDF- oder DOCX-Datei auswählen …")
        s.pushbutton("ai_file_btn", ix + iw - bw, y, bw, "Datei wählen …"); y += SZ + 8
        fl("API-KEY")
        kl = "Key verbergen" if state_b else "Key zeigen"
        kw = tw("Key verbergen") + 24
        s.lineedit("ai_key_edit", ix, y, iw - kw - 6, placeholder="OpenRouter API-Key (leer = lokale Offline-Analyse)")
        s.pushbutton("ai_key_toggle", ix + iw - kw, y, kw, kl, hover=state_b); y += SZ + 8
        # Master-Prompt (checkable QGroupBox)
        py0 = y + 8
        s.g("prompt_group")
        y = py0 + GBT
        ph = FMH * 8
        s.g("ai_prompt_edit")
        s.rect(ix + 8, y, iw - 16, ph, N_BASE, r=4)
        ly = y + 16
        for segs in prompt_lines(iw - 16 - 16)[:7]:
            for off, seg in segs:
                s.text(round(ix + 14 + off, 1), ly, seg, WHITE, 12)
            ly += 18
        s.end()
        y += ph + 6
        rw = tw("Zurücksetzen") + 24
        s.pushbutton("ai_prompt_reset_btn", ix + 8, y, iw - 16, "Zurücksetzen"); y += SZ + 8
        s.groupbox("prompt_group", ix, py0, iw, y - py0, "Master-Prompt", checkable=True, checked=True)
        s.end()
        y += 8
        s.pushbutton("ai_start_btn", ix, y, iw, "Starten"); y += SZ + 8
        s.label(ix, y + 13, "Bereit für AI-Import." if state_b else "Kein API-Key – lokale Offline-Analyse", 13); y += 17
        if state_b:
            y += 8 + 8
            vy0 = y
            s.g("ai_preview_group")
            y += GBT
            s.add('<g id="ai_source_lbl"/>')
            th = FMH * 10
            s.g("ai_table")
            s.rect(ix + 10, y, iw - 20, th, N_BASE, r=0)
            s.rect(ix + 10, y, iw - 20, 25, N_INPUT, r=0)  # QHeaderView
            cw = (iw - 22) / 3
            for ci, hdr in enumerate(["Zeile 1", "Zeile 2", "Zeile 3"]):
                cx = ix + 11 + ci * cw
                if ci:
                    s.line(cx, y + 1, cx, y + 25, BTN_BD)
                s.text(cx + cw / 2, y + 17, hdr, WHITE, 12, anchor="middle")
            s.line(ix + 11, y + 25.5, ix + iw - 11, y + 25.5, BTN_BD)
            s.end()
            y += th + 8
            s.pushbutton("ai_apply_btn", ix + 10, y, iw - 20, "Übernehmen"); y += SZ + 10
            s.groupbox("ai_preview_group", ix, vy0, iw, y - vy0, "Vorschau")
            s.end()
        y += 12
        s.groupbox("ai_group", x0, gy, gw, y - gy, "AI-Import (PDF/Dokument)")
        s.end()
        y += 16
        s.add('<g id="error_lbl" visibility="hidden"/>')
        s.o[bg_idx] = s.o[bg_idx].replace('height="100"', f'height="{y - 32}"')
        s.end()
        heights.append(y)

    dialog(0, False)
    dialog(W + 20, True)
    # Frame C: Kopfdaten-Felder-Unterdialog
    cx0 = 2 * W + 40
    CW = 320
    s.g("frame-C-kopfdaten-dialog", cx0, 0)
    s.titlebar(CW, "Kopfdaten-Felder auswählen")
    s.rect(0, 32, CW, 130, N_BASE, r=0, rid="dialog-bg")
    s.comment("Checkbox-Labels = Feldnamen der geladenen Einreichung (Laufzeit); Beispielwerte statt leerer Checkboxen")
    yy = 32 + 14
    for i, lbl in enumerate(["Zeitstempel", "E-Mail-Adresse"]):
        s.checkbox(14, yy, i == 0, lbl)
        yy += 26
    bx = CW - 14
    for lbl in ["Abbrechen", "OK"]:
        bw = max(80, tw(lbl) + 24)
        bx -= bw
        s.pushbutton("btn-" + lbl, bx, 32 + 130 - 14 - SZ, bw, lbl)
        bx -= 8
    s.end()
    s.h = max(heights)
    s.o.insert(0, f'<rect id="canvas" x="0" y="0" width="{s.w}" height="{s.h}" fill="#16181D"/>')  # kein weisser Grund unter Frame A/C
    save("tb-import-dialog.svg", s)


# =================================================================================================
# 4) Schnell-Profile-Dialog
# =================================================================================================
def build_quick():
    global NATIVE
    NATIVE = True
    W = 420
    s = Svg(W, 10, "Textbox Studio – Schnell-Profile (on_open_quick_profiles_dialog)", [
        "1:1 aus plugin/src/textbox-dock.cpp TextboxDock::on_open_quick_profiles_dialog (tbQuickProfilesDialog).",
        "root margins 16 spacing 12; Gruppen margins (12,16,12,12) spacing 8; save_row/action_row spacing 8.",
        "name_edit = make_default_name(): Profil %1 (%2) mit Datum dd.MM. (Laufzeit, hier Beispiel).",
        "combo-Eintraege = %1 (%2 Karten). del_btn: Text Loeschen + trash.svg 18px, Property tbDanger.",
        "HINWEIS: del_prof_btn (Ausgewaehltes Profil loeschen) und Rename existieren in diesem Dialog NICHT;",
        "del_prof_btn steht in on_open_settings_dialog (tb-settings-dialog.svg), prof_rename_btn in der Karten-PROFIL-Box.",
        "Dialog erbt Dock-QSS verbatim: " + DOCK_QSS,
    ])
    s.titlebar(W, "Schnell-Profile")
    s.rect(0, 32, W, 1000, N_BASE, r=0, rid="dialog-bg")
    x0, gw = 16, W - 32
    ix, iw = x0 + 12, gw - 24
    y = 32 + 16 + 8
    gy = y
    s.g("save_group")
    y += GBT  # Titelzeile der gefuellten QGroupBox
    s.label(ix, y + 13, "NAME", 12); y += 17 + 8
    sw = tw("Speichern") + 28
    s.lineedit("name_edit", ix, y, iw - sw - 8, text="Profil 2 (05.12.)", fmt="Profil %1 (%2)")
    s.pushbutton("save_btn", ix + iw - sw, y, sw, "Speichern"); y += SZ + 12
    s.groupbox("save_group", x0, gy, gw, y - gy, "Aktuellen Stand speichern")
    s.end()
    y += 12 + 8
    gy = y
    s.g("list_group")
    y += GBT  # Titelzeile der gefuellten QGroupBox
    s.combo("combo", ix, y, iw, "Profil 1 (05.12.) (12 Karten)", fmt="%1 (%2 Karten)"); y += SZ + 8
    hw = (iw - 8) / 2
    s.pushbutton("apply_btn", ix, y, hw, "Übernehmen")
    s.pushbutton("del_btn", ix + hw + 8, y, hw, "Löschen", ic="trash", isize=18)
    y += SZ + 12
    s.groupbox("list_group", x0, gy, gw, y - gy, "Gespeicherte Schnell-Profile")
    s.end()
    y += 12
    s.add('<g id="status_lbl"/>')
    y += 16
    s.h = y
    s.o = [o.replace('height="1000"', f'height="{y - 32}"') for o in s.o]
    save("tb-quick-profiles-dialog.svg", s)


# =================================================================================================
# Top-Row-Helfer
# =================================================================================================
TOP_W = 346  # Dock-Viewport-Breite (Kommentar create_row_item: 346px-Viewport)


def popup_items(s, x, y, w, items, ih, sel=0, scrollbar=False, popup_id="popup", fmt=None):
    """QComboBox QAbstractItemView / #tbSearchPopup: bg #1D1F26, 1px #5B6273; Items #464B59, Auswahl #5A6172."""
    h = len(items) * ih + 4
    s.g(popup_id)
    s.rect(x, y, w, h, FIELD, LE_BD, r=0)
    iy = y + 2
    sbw = 12 if scrollbar else 0
    for i, it in enumerate(items):
        s.g(f"item-{i}")
        if i == sel:  # Auswahl im OBS-Theme-Blau; Items ohne eigene Flaeche
            s.rect(x + 2, iy, w - 4 - sbw, ih, SEL, r=0)
        s.text(x + 10, iy + ih / 2 + 4.5, it, fmt=fmt(it) if fmt else None)
        s.end()
        iy += ih
    if scrollbar:
        s.g("QScrollBar-vertical")
        s.rect(x + w - 2 - 12, y + 2, 12, h - 4, FIELD, r=0)
        s.rect(x + w - 2 - 12, y + 2, 12, max(30, (h - 4) * 0.66), LE_BD, r=4)
        s.end()
    s.end()
    return h


# =================================================================================================
# 5) Profil-Umschalter profil_select_
# =================================================================================================
def build_profile_switcher():
    global NATIVE
    NATIVE = False
    W = TOP_W
    names = ["(keines)", "Profil 1 (05.12.)", "Profil 2 (05.12.)"]
    ih = FMH + 10
    s = Svg(W, 10, "Textbox Studio – Schnellprofil-Wahl profil_select_ (Top-Row)", [
        "1:1 aus plugin/src/textbox-dock.cpp: profil_select_ (editable QComboBox, setFixedHeight(tb_icon_sz)),",
        "profil_del_btn_ (IconSquareButton trash.svg 18px, tbProfilDelBtn, startet disabled), card_search_ rechts daneben.",
        "top_row margins (6,0,6,0) spacing 8; profil_select_ und card_search_ Stretch 1.",
        "Eintraege aus refresh_top_row(): (keines) + state_.quick_profiles[i].name; Standard-Name = make_default_name Profil %1 (%2).",
        "Bei (keines) ist profil_del_btn_ deaktiviert (sync_profil_del_state).",
        "profil_select_ QSS verbatim: " + PROFIL_QSS,
        "Popup-Farben aus Dock-QSS verbatim: " + DOCK_QSS,
    ])
    s.rect(0, 0, W, 10, BG, r=0, rid="canvas")
    cw = (W - 12 - 16 - SZ) / 2
    fmt = lambda t: None if t == "(keines)" else "Profil %1 (%2)"

    def toprow(y, opened, cur):
        s.g("top_row-offen" if opened else "top_row-geschlossen", 0, y)
        s.combo("profil_select_", 6, 0, cw, cur, opened=opened, fmt=fmt(cur))
        s.iconbtn("profil_del_btn_", 6 + cw + 8, 0, "trash", 18, enabled=(cur != "(keines)"))
        s.combo("card_search_", 6 + cw + 8 + SZ + 8, 0, cw, "Karte suchen…", placeholder=True)
        if opened:
            popup_items(s, 6, SZ, cw, names, ih, sel=1, popup_id="QAbstractItemView-popup", fmt=fmt)
        s.end()

    s.comment("Zustand 1: geschlossen, aktives Profil (keines)")
    toprow(12, False, "(keines)")
    s.comment("Zustand 2: geschlossen, Schnell-Profil aktiv (Loeschen-Button aktiv)")
    toprow(12 + SZ + 16, False, "Profil 1 (05.12.)")
    s.comment("Zustand 3: geoeffnet (Popup-Items min-height = fontMetrics().height() + 10)")
    toprow(12 + 2 * (SZ + 16), True, "Profil 1 (05.12.)")
    s.h = 12 + 2 * (SZ + 16) + SZ + len(names) * ih + 4 + 16
    s.o[0] = s.o[0].replace('height="10"', f'height="{s.h}"')
    save("tb-profile-switcher.svg", s)


# =================================================================================================
# 6) Karten-Suche card_search_
# =================================================================================================
def build_card_search():
    W = TOP_W
    ih = FMH + 10
    ids = [f"box{i}" for i in range(1, 13)]
    vis = ids[:9]
    s = Svg(W, 10, "Textbox Studio – Karten-Suche card_search_ (SearchCombo + SearchPopup)", [
        "1:1 aus plugin/src/textbox-dock.cpp: card_search_ = SearchCombo (editable), Platzhalter Karte suchen…,",
        "View = SearchReorderView in SearchPopup #tbSearchPopup. Eintraege = card_search_label(id, zeile3):",
        "Standardkarten (12x state_.add_card, id = box + next_id, zeile3 leer) -> nur die IDs box1..box12.",
        "card_search_ QSS verbatim: " + SEARCH_QSS,
        "order_view QSS verbatim: " + ORDER_QSS,
        "SearchPopup/Scrollbar-Farben aus Dock-QSS verbatim: " + DOCK_QSS,
    ])
    s.rect(0, 0, W, 10, BG, r=0, rid="canvas")
    cw = (W - 12 - 16 - SZ) / 2
    sx = 6 + cw + 8 + SZ + 8
    fmt = lambda t: "card_search_label: id = box + next_id"

    def toprow(y, opened):
        s.g("top_row-offen" if opened else "top_row-geschlossen", 0, y)
        s.combo("profil_select_", 6, 0, cw, "(keines)")
        s.iconbtn("profil_del_btn_", 6 + cw + 8, 0, "trash", 18, enabled=False)
        s.combo("card_search_", sx, 0, cw, "Karte suchen…", placeholder=True, opened=opened)
        if opened:
            pw = cw + 60  # SearchPopup darf breiter als die Combo sein (eigenes Fenster)
            popup_items(s, W - 6 - pw, SZ, pw, vis, ih, sel=-1, scrollbar=True, popup_id="tbSearchPopup", fmt=fmt)
        s.end()

    s.comment("Zustand 1: geschlossen (Platzhaltertext)")
    toprow(12, False)
    s.comment("Zustand 2: geoeffnet, #tbSearchPopup mit 12 Karten (9 sichtbar, Scrollbar)")
    toprow(12 + SZ + 16, True)
    s.h = 12 + SZ + 16 + SZ + len(vis) * ih + 4 + 16
    s.o[0] = s.o[0].replace('height="10"', f'height="{s.h}"')
    save("tb-card-search.svg", s)


# =================================================================================================
# 7) CSS-Sektionen
# =================================================================================================
CARD_W = 326  # refresh_item: Breite = tbCardList-Breite - 20


def dragbar(s, x, y, sz=SZ):
    """DragBar::paintEvent: zwei Striche 22x2, Mittenabstand 6, Farbe #969696 (dark idle), kein Hintergrund."""
    s.g("drag_bar")
    bx = x + (sz - 22) // 2
    s.rect(bx, y + sz // 2 - 3 - 1, 22, 2, DRAG_LINE, r=0)
    s.rect(bx, y + sz // 2 + 3 - 1, 22, 2, DRAG_LINE, r=0)
    s.end()


def section_frame(s, gid, x, y, w, title, add_tt, add_isz, rows, collapsed, kind):
    """HandleLineGroupBox: QGroupBox-QSS (border 1px #3C404D, radius 4), Layout margins (6,4,6,4) spacing 8."""
    s.g(gid)
    bg_idx = len(s.o)  # Platz fuer gefuellte Box + Handle-Linie (hinter dem Header)
    inner_x, inner_w = x + 6, w - 12
    yy = y + 4
    s.g("header-bar")
    # make_section_toolbtn wie im Capture: Pille #3C404D, Pfeil + Titel regulaer (nicht fett)
    pill_w = tw(title) + 22
    s.rect(inner_x, yy, pill_w, SZ, BTN_BD, rid="section_toolbtn")
    s.text(inner_x + 9, yy + SZ / 2 + 4.5, title, WHITE, 13)
    s.iconbtn("add_btn", inner_x + inner_w - SZ - 8 - SZ, yy, "plus", 18)  # einheitlich 18px (vorher 18/22 gemischt)
    s.iconbtn("del_btn", inner_x + inner_w - SZ, yy, "trash", 18)
    s.end()
    yy += SZ
    split_xs = []
    if not collapsed:
        name_w = ACW * 10
        for r in rows:
            yy += 8
            s.g("row")
            sp = 8 if kind == "rows" else 6
            s.lineedit("name_edit", inner_x, yy, name_w, text=r.get("name"), placeholder=r.get("ph_name"))
            hx = inner_x + name_w + sp
            split_xs.append(hx + 2)
            s.add(f'<g id="SplitHandle"><rect x="{hx}" y="{yy}" width="5" height="{SZ}" fill="none"/></g>')
            vx = hx + 5 + sp
            drag_x = inner_x + inner_w - SZ
            if kind == "rows":
                s.lineedit("value_edit", vx, yy, drag_x - sp - vx, text=r.get("value"), placeholder="Text dieser Zeile")
            else:
                tcw = int(tw("0-255") + ACW + 18)
                tx = drag_x - sp - tcw
                vw = tx - sp - vx
                t = r["type"]
                if t == "px":
                    s.combo("value-px", vx, yy, vw, r["value"], padl=6)
                elif t == "hex":
                    s.pushbutton("value-hex tbTextColor", vx, yy, vw, r["value"], fmt="hex.toUpper() von #ffffff")
                elif t == "bool":
                    s.g("value-bool")
                    s.checkbox(vx + 2, yy + 7, True, "1 = an")
                    s.end()
                else:
                    s.lineedit("value-text", vx, yy, vw, placeholder="wert")
                s.combo("type_combo", tx, yy, tcw, r["tlabel"], padl=6)
            dragbar(s, drag_x, yy)
            s.end()
            yy += SZ
    yy += 4
    h = yy - y
    back = [f'<rect id="{gid}-frame" x="{x + .5}" y="{y + .5}" width="{w - 1}" height="{h - 1}" rx="4" fill="{BG}" stroke="{BTN_BD}"/>']
    if split_xs:  # Linie liegt hinter der Header-Pille (Capture: Pille verdeckt sie) -> kein Strich durch den Titel
        back.append("<!-- tb_paint_continuous_handle_column: 1px-Linie #5B6273 auf Handle-Mitte, hinter dem Header -->")
        back.append(f'<line x1="{split_xs[0] + .5}" y1="{y + 1}" x2="{split_xs[0] + .5}" y2="{y + h - 1}" stroke="{HANDLE_IDLE}" stroke-width="1"/>')
    s.o[bg_idx:bg_idx] = back
    s.end()
    return h


def build_css_sections():
    W = CARD_W + 2 * 20
    rows = [{"name": "--zeile-1", "value": None}, {"name": "--zeile-2"}, {"name": "--zeile-3"}]
    css = [{"name": "--tb-radius", "type": "px", "tlabel": "px", "value": "8px"},
           {"name": "--tb-color-text", "type": "hex", "tlabel": "HEX", "value": "#FFFFFF"},
           {"name": "--tb-rainbow", "type": "bool", "tlabel": "Bool"},
           {"name": None, "ph_name": "--variable", "type": "text", "tlabel": "Text"}]
    s = Svg(W, 10, "Textbox Studio – aufklappbare CSS-Sektionen (rows_frame / css_frame tbCssRules)", [
        "1:1 aus plugin/src/textbox-dock.cpp create_row_item: rows_frame (HandleLineGroupBox) + css_frame (tbCssRules).",
        "Header = make_section_toolbtn (QToolButton tbFieldLabel, autoRaise, Hoehe tb_icon_sz) + Stretch + Add/Del IconSquareButtons.",
        "rows: ledit (Platzhalter zeile-N mit Doppelstrich-Praefix, Breite averageCharWidth*10) | SplitHandle 5px | vedit (Text dieser Zeile) | DragBar; spacing 8.",
        "css: nedit (Platzhalter variable mit Doppelstrich-Praefix) | SplitHandle | Wert-Widget (Typ) | type_combo (Text/0-255/HEX/px/Bool/Enum/Datei) | DragBar; spacing 6.",
        "Beispiel-CSS-Regeln nutzen Namen aus css_var_model (Autovervollstaendigung) und Default-Werte aus build_value_widget.",
        "Hintergrund = Karten-Item #464B59 (QListWidget#tbCardList::item). Gruppenrahmen " + GROUPBORDER + ".",
        "rows_frame/css_frame QSS verbatim: " + ROWS_QSS,
        "Dock-QSS verbatim: " + DOCK_QSS,
    ])
    s.rect(0, 0, W, 10, BG, r=0, rid="canvas")
    x = 20
    y = 16

    def card_bg(y0, h, gid):
        s.add(f'<rect id="{gid}-card-bg" x="{x - 4}" y="{y0 - 6}" width="{CARD_W}" height="{h + 12}" rx="0" fill="{ITEM}"/>')

    fw = CARD_W - 8
    for title, gid, add_isz, rr, collapsed, kind in [
        ("▼ SPEZIFISCHE CSS-REGELN", "rows_frame-ausgeklappt", 18, rows, False, "rows"),
        ("▶ SPEZIFISCHE CSS-REGELN", "rows_frame-eingeklappt", 18, rows, True, "rows"),
        ("▼ GENERELLE CSS-REGELN", "css_frame-tbCssRules-ausgeklappt", 22, css, False, "css"),
        ("▶ GENERELLE CSS-REGELN", "css_frame-tbCssRules-eingeklappt", 22, css, True, "css"),
    ]:
        nrows = 0 if collapsed else len(rr)
        h = 4 + SZ + nrows * (8 + SZ) + 4
        card_bg(y, h, gid)
        section_frame(s, gid, x, y, fw, title, None, add_isz, rr, collapsed, kind)
        y += h + 28
        if gid.startswith("css_frame-tbCssRules-ausgeklappt"):
            pass
    # Tooltips der Header-Buttons der GENERELLE-Sektion (verbatim)
    s.comment("Tooltips css_add_btn / css_del_btn (verbatim)")
    s.tooltip(20, y - 8, "CSS-Regel hinzufügen (--variable = wert)")
    s.tooltip(20, y + 20, "Letzte CSS-Regel entfernen")
    y += 56
    s.h = y
    s.o[0] = s.o[0].replace('height="10"', f'height="{s.h}"')
    save("tb-css-sections.svg", s)


# =================================================================================================
# 8) Karten-ID-Leiste id_bar
# =================================================================================================
def build_id_bar():
    W = CARD_W + 2 * 20
    s = Svg(W, 10, "Textbox Studio – Karten-ID-Leiste id_bar (tbIdBar)", [
        "1:1 aus plugin/src/textbox-dock.cpp create_row_item: id_bar QFrame tbIdBar, setFixedHeight(btn_sz),",
        "id_layout margins (6,0,6,0) spacing 8: QLabel ID (tbIdPrefix) | QLineEdit tbIdValue (Stretch 1) |",
        "tbStyleToggle chevron_down 18 | tbDupBtn copy 18 | tbDelBtn trash 18 (Property tbDanger).",
        "Karten-ID: Standard = box + next_id (TextboxState::add_card) -> box1.",
        "Zustand 2: id_edit fokussiert (QLineEdit:focus #8A93A8) mit Tooltip; Zustand 3: Hover auf tbDelBtn mit Tooltip.",
        "id_bar QSS (dark_ui) verbatim: " + IDBAR_QSS,
        "QLineEdit-Farben aus Dock-QSS verbatim: " + DOCK_QSS,
    ])
    s.rect(0, 0, W, 10, BG, r=0, rid="canvas")

    def bar(y, gid, focus=False, del_hover=False):
        x = 20
        s.add(f'<rect id="{gid}-card-bg" x="{x - 4}" y="{y - 4}" width="{CARD_W}" height="{SZ + 8}" rx="0" fill="{ITEM}"/>')
        s.g(gid)
        iw = CARD_W - 8
        ix = x + 6
        s.text(ix, y + SZ / 2 + 4.5, "ID", WHITE, 13)  # Capture: regulaer, nicht fett
        lx = ix + tw("ID") + 8
        bx3 = x + iw - 6 - SZ
        bx2 = bx3 - 8 - SZ
        bx1 = bx2 - 8 - SZ
        s.lineedit("id_edit tbIdValue", lx, y, bx1 - 8 - lx, text="box1", focus=focus,
                   fmt="id = box + next_id")
        s.iconbtn("style_toggle_btn tbStyleToggle", bx1, y, "chevron_down", 18)
        s.iconbtn("dup_btn tbDupBtn", bx2, y, "copy", 18)
        s.g("del_btn tbDelBtn")
        s.rect(bx3, y, SZ, SZ, HOVER if del_hover else BTN, HOVER_BD if del_hover else BTN_BD)
        s.icon("trash", bx3 + SZ / 2, y + SZ / 2, 18)
        s.end()
        s.end()
        return lx, bx3

    y = 16
    bar(y, "id_bar-ruhe")
    y += SZ + 28
    lx, _ = bar(y, "id_bar-fokus", focus=True)
    s.tooltip(lx + 10, y + SZ + 6, "ID umbenennen (Enter); nur Buchstaben/Zahlen/-/_")
    y += SZ + 28 + 28
    _, bx3 = bar(y, "id_bar-loeschen-hover", del_hover=True)
    s.tooltip(bx3 - 70, y + SZ + 6, "Karte löschen")
    y += SZ + 6 + 22 + 16
    s.h = y
    s.o[0] = s.o[0].replace('height="10"', f'height="{s.h}"')
    save("tb-card-id-bar.svg", s)


if __name__ == "__main__":
    build_menu()
    build_settings()
    build_import()
    build_quick()
    build_profile_switcher()
    build_card_search()
    build_css_sections()
    build_id_bar()
