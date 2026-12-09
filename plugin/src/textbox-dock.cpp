/*
 * textbox-dock.cpp — Qt-basiertes Hauptbedienpanel für Textbox in OBS Studio (v3).
 *
 * Zweck:
 *   - Implementiert die Benutzeroberfläche TextboxDock für das OBS Studio QDockWidget.
 *   - Verwaltet die Karten-Eingabezeilen, Schnell-Profile, Farben und Deckkraft.
 *   - Steuert Import-Workflows (Google Forms API, CSV/XLSX/ZIP-Upload, AI/LLM-Analyse).
 *   - Synchronisiert Karteninhalte und Aktionen mit OBS-Szenen via textbox_scene.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "textbox-dock.hpp"
#include "textbox-events.hpp"
#include "textbox-html.hpp"
#include "textbox-profiles.hpp"
#include "textbox-scene.hpp"
#include "textbox-icons.hpp"
#include "textbox-palette.hpp"
#include "textbox-state.hpp"
#include "textbox-log.hpp"
#include "textbox-cancel.hpp"

#include <obs.h>

#ifdef ENABLE_FRONTEND_API
#include <obs-frontend-api.h>
#include <util/config-file.h>
#endif

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QComboBox>
#include <QCompleter>
#include <QDate>
#include <QDateTime>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QScreen>
#include <QFileDialog>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListView>
#include <QAbstractNativeEventFilter>
#include <QMessageBox>
#include <QMouseEvent>
#include <QMetaObject>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTabBar>
#include <QTabWidget>
#include <QEasingCurve>
#include <filesystem>
#include <QWheelEvent>
#include <QElapsedTimer>
#include <QTimer>
#include <QVBoxLayout>
#include <unordered_map>

namespace {
// QScrollArea::minimumSizeHint() = qMax(widget-minimumSizeHint, own minimum):
// widgetResizable=true propagiert so den Content-min nach oben in den Dialog,
// der wächst dann über die Bildschirmhöhe. Subclass kappt das Minimum.
class CappedScrollArea : public QScrollArea {
public:
	explicit CappedScrollArea(QWidget *parent = nullptr) : QScrollArea(parent) { setMinimumSize(0, 0); }
	QSize minimumSizeHint() const override { return QSize(0, 0); }
};

/* 1.2.70: Seiten der Haupt-Dialoge (Einstellungen-Tabs, Datenarchiv-Schiene)
 * liegen wie die OBS-Settings-Seiten jeweils in einer eigenen Scroll-Area.
 * Liefert die Scroll-Area; out_layout ist das Layout des Seiteninhalts. */
static QScrollArea *tb_make_dialog_page(const QString &obj_name, const QMargins &margins, QVBoxLayout *&out_layout)
{
	auto *scroll = new CappedScrollArea();
	scroll->setObjectName(obj_name);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	auto *content = new QWidget();
	content->setObjectName(obj_name + QStringLiteral("Content"));
	out_layout = new QVBoxLayout(content);
	out_layout->setContentsMargins(margins);
	out_layout->setSpacing(12);
	scroll->setWidget(content);
	return scroll;
}

/* 1.2.70: UI-Zustand der Haupt-Dialoge (zuletzt geöffneter Tab / Schienen-
 * Eintrag) als obs_data neben der State-Datei — analog zu Advanced Scene
 * Switchers SaveLastOpenedTab/SetCurrentTab (tab-helpers.cpp). */
static std::string tb_ui_state_path(const std::string &state_path)
{
	if (state_path.empty())
		return {};
	return (std::filesystem::u8path(state_path).parent_path() / "ui-state.json").u8string();
}

static int tb_load_ui_int(const std::string &state_path, const char *key, int def_val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return def_val;
	obs_data_t *data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		return def_val;
	obs_data_set_default_int(data, key, def_val);
	const int val = static_cast<int>(obs_data_get_int(data, key));
	obs_data_release(data);
	return val;
}

static void tb_save_ui_int(const std::string &state_path, const char *key, int val)
{
	const std::string path = tb_ui_state_path(state_path);
	if (path.empty())
		return;
	obs_data_t *data = obs_data_create_from_json_file_safe(path.c_str(), "bak");
	if (!data)
		data = obs_data_create();
	obs_data_set_int(data, key, val);
	obs_data_save_json_safe(data, path.c_str(), "tmp", "bak");
	obs_data_release(data);
}

/* Rahmenfarbe fuer Karten-Gruppen: aus der OBS-Palette (Window -> WindowText). */
static QString tb_group_border_color()
{
	return tb_palette::css(tb_palette::group_border());
}

/* Johann 04.12: Farbe der durchgehenden Breite-Anfasser-Linie eines
 * Section-Frames — Figma Group 1 (SVG): senkrechte Trennlinie = accent. */
static QColor tb_handle_idle_color()
{
	return tb_palette::accent();
}

struct IconSquareButton : public QPushButton { explicit IconSquareButton(int sz, QWidget *parent = nullptr) : QPushButton(parent), sz_(sz) {} void set_square_size(int s) { if (sz_ != s) { sz_ = s; setFixedSize(bw(), s); } } /* Figma Runde 6: optionale feste Breite (Drag-Handle ~20 breit). */ void set_fixed_w(int w) { w_ = w; setFixedSize(bw(), sz_); } int bw() const { return w_ > 0 ? w_ : sz_; } protected: void showEvent(QShowEvent *e) override { QPushButton::showEvent(e); setFixedSize(bw(), sz_); } void resizeEvent(QResizeEvent *) override { if (width() != bw() || height() != sz_) setFixedSize(bw(), sz_); } void paintEvent(QPaintEvent *) override { QPainter p(this); p.setRenderHint(QPainter::Antialiasing); const QPalette pal = tb_palette::current(); /* Alle Farben aus der OBS-Palette (folgen dem in OBS gewaehlten Design). */ /* Johanns Regel: keine Hover-/Press-/Fokus-Farbe — immer Normalzustand. */ const QColor bg = !isEnabled() ? tb_palette::button_disabled_bg(pal) : tb_palette::button_bg(pal); const QColor bd = !isEnabled() ? tb_palette::button_disabled_bg(pal) : tb_palette::button_border(pal); /* tbFlat = randlose Glyphe (kein Rahmen, keine Fuellung) — hat Vorrang. */ if (property("tbFlat").toBool()) { } else if (property("tbChip").toBool()) { /* Figma Group 1 (SVG): Chip = chip_bg + chip_border, Radius 4. */ p.setPen(QPen(tb_palette::chip_border(pal), 1)); p.setBrush(tb_palette::chip_bg(pal)); p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 4.0, 4.0); } else { p.setPen(QPen(bd, 1)); p.setBrush(bg); p.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 4.0, 4.0); } if (!icon().isNull()) { const QPixmap pm = icon().pixmap(iconSize()); if (!pm.isNull()) { /* HiDPI: pm ist in Geraete-Pixeln (devicePixelRatio) — mit logischer Groesse zentrieren, sonst sitzt das Icon bei 125/150 % Skalierung links oben. */ const QSizeF ls = pm.deviceIndependentSize(); p.drawPixmap(QPointF((width() - ls.width()) / 2.0, (height() - ls.height()) / 2.0), pm); } } } int sz_; int w_ = -1; };

// DragBar — Drag-fähige Leiste zum Verschieben von CSS-Variablen-Zeilen.
// Ersetzt die Pfeil-Buttons up/down in add_row_edit.
// Johann 03.12: verticaler Splitter-Strich zwischen Name-Feld und Wert-Box.
// Dragen nach links/rechts stellt die Breite des linken Feldes ein; das rechte
// Feld nimmt den Rest. Die Breite wird pro Abschnitt (Zeilen / CSS-Regeln)
// global geteilt, damit alle Zeilen exakt gleich groß bleiben (Johann: Felder
// sollen sich nicht von alleine umstellen).
class SplitHandle : public QWidget {
public:
	SplitHandle(int h, QWidget *parent, std::function<int()> getter, std::function<void(int)> setter)
		: QWidget(parent), getter_(std::move(getter)), setter_(std::move(setter))
	{
		setFixedWidth(5);
		setFixedHeight(h);
		/* Johann 04.12: kein opaques Background-Fill — sonst ueberdeckt der
		 * Handle die durchgehende Idle-Linie des Section-Frames. */
		setAutoFillBackground(false);
		setCursor(Qt::SizeHorCursor);
		setToolTip(QStringLiteral("Ziehen: Breite des linken Feldes anpassen"));
		setAccessibleName(QStringLiteral("Breite-Anfasser links"));
		/* Johann 04.12: Marker — der Section-Frame findet seine Handles per
		 * Property (findChildren<T> setzt Q_OBJECT voraus, das SplitHandle hat
		 * keines). Reines Paint-Mittel, keine Layout-/Interaktions-Aenderung. */
		setProperty("tbSplitHandle", true);
	}

protected:
	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton) {
			grab_x_ = event->globalPosition().x();
			pressed_ = true;
			update();
		}
	}
	void mouseMoveEvent(QMouseEvent *event) override
	{
		if (!pressed_)
			return;
		const int dx = int(event->globalPosition().x() - grab_x_);
		if (dx != 0) {
			setter_(getter_() + dx);
			grab_x_ = event->globalPosition().x();
		}
	}
	void mouseReleaseEvent(QMouseEvent *) override
	{
		pressed_ = false;
		update();
	}
	void paintEvent(QPaintEvent *) override
	{
		/* Johann 04.12: im Idle malt der Handle NICHTS mehr — die durchgehende
		 * Idle-Linie der Handle-Spalte zeichnet der Section-Frame
		 * (tb_paint_continuous_handle_column), damit keine Zeilenluecke entsteht.
		 * Der DragBar-Glyph (eigenes Widget) bleibt unberuehrt. */
		/* Johanns Regel: keine Hover-/Press-Farbe — der Handle malt nie ein
		 * eigenes Segment, die Idle-Linie des Frames bleibt unveraendert. */
	}

private:
	std::function<int()> getter_;
	std::function<void(int)> setter_;
	bool pressed_ = false;
	qreal grab_x_ = 0;
};

/* Johann 04.12: durchgehende Idle-Linie der Breite-Anfasser-Spalte eines
 * Section-Frames (card_widget / css_frame). Die Zeilen-Handles malen im Idle
 * nichts mehr, darum zeichnet der Frame EINE vertikale Linie ueber seine ganze
 * Hoehe, mittig in der Handle-Spalte. Der Spalten-Mittelpunkt wird bei jedem
 * Paint aus dem ersten sichtbaren Handle neu berechnet — nach einem
 * Breiten-Drag folgt die Linie dem neuen Spaltenzentrum.
 * Nur DIRECTE SplitHandle-Kinder des Frames zaehlen: CardList-Striche und die
 * Handle-Spalte der jeweils anderen Section bleiben unberuehrt. */
static void tb_paint_continuous_handle_column(QWidget *frame, const QColor &idle)
{
	if (!frame)
		return;
	int cx = -1;
	int y0 = -1;
	int y1 = -1;
	for (QWidget *h : frame->findChildren<QWidget *>()) {
		if (h->parentWidget() != frame || !h->property("tbSplitHandle").toBool() ||
		    !h->isVisible())
			continue;
		const QRect g = h->geometry();
		if (cx < 0)
			cx = g.center().x();
		y0 = y0 < 0 ? g.top() : qMin(y0, g.top());
		y1 = qMax(y1, g.bottom());
	}
	if (cx < 0)
		return; // eingeklappt / keine Zeilen: keine Linie
	QPainter p(frame);
	/* Antialiasing aus: kraeftige, lueckenlose Pixel-Run (Harness-Pruefung).
	 * Figma Group 1 (SVG): Trennlinie nur von der ersten bis zur letzten
	 * Regelzeile (y158..263), nicht ueber die ganze Frame-Hoehe. */
	p.setRenderHint(QPainter::Antialiasing, false);
	p.setPen(QPen(idle, 1));
	p.drawLine(cx, y0, cx, y1);
}

/* Figma Runde 4: NUR die Kopfzeile (Layout-Index 0) eines Section-Frames als
 * gerahmte inset-Bar (Radius 6, Border group_border, Fuellung seit Runde 7 widget_bg) —
 * Section-Header (▼ Label + „+" + Papierkorb) bzw. VORLAGE-Zeile
 * (Feld + flache Glyphen). Frames mit tbNoHeaderBar (Regel-Sections, VORLAGE)
 * malen keine Bar. Regelzeilen bekommen KEINEN Hintergrundstreifen
 * mehr (dort: Label-Chip + eigene inset-Value-Bar). Rein im paintEvent —
 * Layout/Drag-Umordnung (takeAt/insertItem ab Index 1) bleiben unberuehrt. */
static void tb_paint_inset_header_bar(QWidget *frame)
{
	if (frame && frame->property("tbNoHeaderBar").toBool())
		return; // Figma Runde 5: Regel-Sections (nur Pill) / VORLAGE (Box = Bar)
	QLayout *lay = frame ? frame->layout() : nullptr;
	if (!lay || lay->count() < 1)
		return;
	QLayoutItem *it = lay->itemAt(0);
	if (!it || it->isEmpty())
		return;
	const QRect r = it->geometry().adjusted(-2, -1, 2, 1);
	if (!r.isValid())
		return;
	QPainter p(frame);
	p.setRenderHint(QPainter::Antialiasing, true);
	p.setPen(QPen(tb_palette::group_border(), 1));
	p.setBrush(tb_palette::widget_bg()); // Figma Runde 7: Section-Header-Bar = Kartenfuellung
	p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);
}

/* Section-Frame mit durchgehender Idle-Handle-Linie. Malt erst den normalen
 * Frame-Hintergrund, dann die Handle-Linie; die Kinder (Edit-Felder, Handles,
 * DragBars) malen danach darueber. Nur paintEvent overridden — Layout, Spacing,
 * Margins und Groessen-Hints bleiben unveraendert. */
class HandleLineWidget : public QWidget {
public:
	explicit HandleLineWidget(QWidget *parent = nullptr) : QWidget(parent) {}

protected:
	void paintEvent(QPaintEvent *event) override
	{
		QWidget::paintEvent(event);
		tb_paint_continuous_handle_column(this, tb_handle_idle_color());
	}
};

/* Gleiches Paint-Verhalten fuer die gestylte CSS-Regel-Box (QGroupBox mit
 * Stylesheet-Rahmen): QGroupBox::paintEvent zeichnet Rahmen/Hintergrund, dann
 * die Handle-Linie. */
class HandleLineGroupBox : public QGroupBox {
public:
	/* Figma Runde 4: Layout-Index 0 (Kopfzeile) wird als gerahmte inset-Bar
	 * gemalt (tb_paint_inset_header_bar); Regelzeilen bleiben ohne Streifen. */
	explicit HandleLineGroupBox(const QString &title, QWidget *parent = nullptr) : QGroupBox(title, parent)
	{
		setProperty("tbInset", true); // Felder in den Bars: dezenter Rahmen (dock_qss)
	}

protected:
	void paintEvent(QPaintEvent *event) override
	{
		QGroupBox::paintEvent(event);
		tb_paint_inset_header_bar(this);
		tb_paint_continuous_handle_column(this, tb_handle_idle_color());
	}
};

/* Sortier-Animation der Regelzeilen (SPEZIFISCHE / GENERELLE CSS-REGELN) —
 * gleiches Verhalten wie SearchReorderView: die gezogene Zeile folgt dem
 * Cursor, die ueberholten Zeilen gleiten per ease-out cubic (140 ms) in ihren
 * neuen Platz; beim Loslassen rastet die gezogene Zeile in ihren Slot ein.
 * Waehrend des Drags bleibt die Layout-Reihenfolge unveraendert — nur die
 * Widgets der Zeilen werden vertikal versetzt (QWidget::move relativ zur
 * Layout-Geometrie der Zeile). Erst beim Loslassen ruft commit(target) die
 * bestehende Umordnungs-Logik (Vektoren + takeAt/insertItem) genau EINMAL auf,
 * danach ist die gespeicherte Reihenfolge = die angezeigte.
 * Zeilen = Sub-Layouts des Section-Layouts ab first_row (Index 0 = Kopfbar).
 * Keine Farbaenderung — nur Positionen (Johanns Regel). */
class RowSortAnimator : public QObject {
public:
	RowSortAnimator(QWidget *frame, QVBoxLayout *layout, int first_row)
		: QObject(frame), frame_(frame), layout_(layout), first_(first_row)
	{
		timer_.setInterval(16);
		QObject::connect(&timer_, &QTimer::timeout, this, [this]() { tick(); });
	}

	bool active() const { return active_; }

	// Drag-Start: Zeile mit `handle` finden, Basis-Geometrien erfassen.
	bool begin(QWidget *handle, double global_y)
	{
		snap_all(); // laufendes Einrasten sofort beenden
		layout_->activate();
		rows_.clear();
		rel_y_.clear();
		drag_ = -1;
		for (int li = first_; li < layout_->count(); ++li) {
			QLayout *rl = layout_->itemAt(li) ? layout_->itemAt(li)->layout() : nullptr;
			if (!rl)
				continue;
			Row r;
			r.lay = rl;
			const QRect g = rl->geometry();
			r.base_top = g.top();
			r.h = g.height();
			for (int k = 0; k < rl->count(); ++k)
				if (QWidget *w = rl->itemAt(k)->widget()) {
					r.ws.push_back(w);
					rel_y_[w] = w->y() - g.top();
				}
			if (rl->indexOf(handle) >= 0)
				drag_ = int(rows_.size());
			rows_.push_back(r);
		}
		if (drag_ < 0 || rows_.size() < 2) {
			rows_.clear();
			return false;
		}
		spacing_ = layout_->spacing();
		press_y_ = global_y;
		target_ = drag_;
		active_ = true;
		for (QWidget *w : rows_[drag_].ws)
			w->raise(); // gezogene Zeile liegt ueber den anderen
		clock_.start();
		timer_.start();
		return true;
	}

	// Cursor-Folge + Zielslot; ueberholte Zeilen gleiten in ihre neue Reihe.
	void move(double global_y)
	{
		if (!active_)
			return;
		Row &d = rows_[drag_];
		const int lo = rows_.front().base_top;
		const int hi = rows_.back().base_top + rows_.back().h - d.h;
		double dy = global_y - press_y_;
		dy = std::clamp(dy, double(lo - d.base_top), double(hi - d.base_top));
		d.cur = d.from = d.to = dy;
		// Zielslot = Anzahl Zeilen, die oberhalb der gezogenen landen: eine
		// Zeile darueber wird ueberholt, sobald die Oberkante der gezogenen
		// Zeile ihre Mitte unterschreitet; eine Zeile darunter, sobald die
		// Unterkante ihre Mitte ueberschreitet (auch die letzte ist erreichbar).
		const double top_now = d.base_top + dy;
		const double bottom_now = top_now + d.h;
		int target = 0;
		for (int j = 0; j < int(rows_.size()); ++j) {
			if (j == drag_)
				continue;
			const double mid = rows_[j].base_top + rows_[j].h / 2.0;
			if (j < drag_ ? top_now >= mid : bottom_now > mid)
				++target;
		}
		if (target != target_) {
			target_ = target;
			const std::vector<int> ord = order_for(target_);
			int top = rows_.front().base_top;
			const qint64 now = clock_.elapsed();
			for (int idx : ord) {
				Row &r = rows_[idx];
				if (idx != drag_) {
					const double to = double(top - r.base_top);
					if (to != r.to) {
						r.from = r.cur;
						r.to = to;
						r.t0 = now;
					}
				}
				top += r.h + spacing_;
			}
		}
		apply();
	}

	// Loslassen: Umordnung genau einmal committen, dann die gezogene Zeile
	// (und noch laufende Zeilen) aus ihrer sichtbaren Position einrasten.
	void finish(const std::function<void(int)> &commit)
	{
		if (!active_)
			return;
		active_ = false;
		std::unordered_map<QLayout *, double> shown;
		for (const Row &r : rows_)
			shown[r.lay] = r.base_top + r.cur;
		const int from = drag_;
		const int to = target_;
		if (to != from && commit)
			commit(to);
		layout_->activate(); // neue Slots sofort setzen
		const qint64 now = clock_.elapsed();
		std::vector<Row> next;
		for (int li = first_; li < layout_->count(); ++li) {
			QLayout *rl = layout_->itemAt(li) ? layout_->itemAt(li)->layout() : nullptr;
			if (!rl)
				continue;
			Row r;
			r.lay = rl;
			r.base_top = rl->geometry().top();
			r.h = rl->geometry().height();
			for (int k = 0; k < rl->count(); ++k)
				if (QWidget *w = rl->itemAt(k)->widget())
					r.ws.push_back(w);
			auto it = shown.find(rl);
			r.from = r.cur = it != shown.end() ? it->second - r.base_top : 0.0;
			r.to = 0.0;
			r.t0 = now;
			next.push_back(r);
		}
		rows_ = std::move(next);
		drag_ = -1;
		apply();
		if (!timer_.isActive())
			timer_.start();
	}

private:
	struct Row {
		QLayout *lay = nullptr;
		int base_top = 0;
		int h = 0;
		std::vector<QWidget *> ws;
		double from = 0, to = 0, cur = 0;
		qint64 t0 = 0;
	};

	std::vector<int> order_for(int target) const
	{
		std::vector<int> ord;
		for (int j = 0; j < int(rows_.size()); ++j)
			if (j != drag_)
				ord.push_back(j);
		ord.insert(ord.begin() + std::clamp(target, 0, int(ord.size())), drag_);
		return ord;
	}

	void tick()
	{
		const qint64 now = clock_.elapsed();
		bool running = active_;
		for (int i = 0; i < int(rows_.size()); ++i) {
			Row &r = rows_[i];
			if (i == drag_)
				continue;
			const double t = double(now - r.t0) / 140.0;
			const double e = t >= 1.0 ? 1.0 : 1.0 - std::pow(1.0 - t, 3.0); // ease-out cubic
			r.cur = r.from + (r.to - r.from) * e;
			if (t < 1.0)
				running = true;
		}
		apply();
		if (!running) {
			timer_.stop();
			rows_.clear(); // Ruhezustand: Layout-Geometrie gilt wieder unveraendert
		}
	}

	void snap_all()
	{
		if (rows_.empty())
			return;
		for (Row &r : rows_)
			r.cur = r.from = r.to = 0.0;
		drag_ = -1;
		apply();
		rows_.clear();
		timer_.stop();
	}

	void apply()
	{
		for (const Row &r : rows_) {
			const int top = r.lay->geometry().top() + int(std::lround(r.cur));
			for (QWidget *w : r.ws) {
				auto it = rel_y_.find(w);
				const int rel = it != rel_y_.end() ? it->second : 0;
				if (w->y() != top + rel)
					w->move(w->x(), top + rel);
			}
		}
		frame_->update(); // durchgehende Handle-Linie folgt
	}

	QWidget *frame_;
	QVBoxLayout *layout_;
	int first_;
	std::vector<Row> rows_;
	std::unordered_map<QWidget *, int> rel_y_;
	int drag_ = -1;
	int target_ = -1;
	int spacing_ = 0;
	double press_y_ = 0;
	bool active_ = false;
	QElapsedTimer clock_;
	QTimer timer_;
};

class DragBar : public IconSquareButton {
public:
	RowSortAnimator *sorter = nullptr; // gesetzt: animierte Sortierung (commit erst beim Loslassen)
	std::function<int()> row_index_cb;   // aktueller Index der Zeile des Handles
	std::function<void(int)> drag_to_cb; // absolut: verschiebe Zeile nach target_row
	std::function<void()> drag_end_cb;   // Release -> Save + Highlight lösen
	std::function<int()> row_height_cb;  // Zeilenpitch für Drag-Delta
	std::function<int(double global_y)> row_hit_cb; // Cursor-Hit-Test für Zielindex (ersetzt delta/rh)
	explicit DragBar(int btn_sz, QWidget *parent = nullptr)
		: IconSquareButton(btn_sz, parent)
	{
		setCursor(Qt::OpenHandCursor);
		setAccessibleName(QStringLiteral("Zeile per Drag verschieben"));
		setToolTip(QStringLiteral("Ziehen: nach oben oder unten verschieben"));
	}

protected:
	void paintEvent(QPaintEvent *) override
	{
		QPainter p(this);
		/* Keine Hover-Farbe auf den Drag-Strichen (Johann, 27.11): sie bleiben
		 * im Idle immer in der Basisfarbe; der OpenHand-Cursor ist die Rückmeldung.
		 * Registry-Guidance (open-design ui-animation / emil-design-eng): Pressed-
		 * State braucht Feedback — die Striche hellen nur NUR während des Ziehens
		 * auf (Press != Hover). */
		/* Figma Group 1 (SVG): zwei placeholder-graue 23x2-Striche, KEIN Chip-Rahmen.
		 * Zeile y158 (h29) -> Striche y169 / y176 (Mittelpunkt-Abstand 7). */
		/* Feste Farbgruppe: die Disabled-/Inactive-Gruppe der App-Palette wechselt
		 * mit der Fensteraktivierung (aktiv weiss, inaktiv grau). Johanns Regel:
		 * immer Normalzustand — darum unabhaengig von der Aktivierung. */
		const QColor line_color = tb_palette::drag_line(); // keine Press-Farbe (Johanns Regel)
		p.setPen(Qt::NoPen);
		p.setBrush(line_color);
		const int w = width();
		const int h = height();
		const int bar_w = qMin(23, w);
		const int bar_h = 2;
		const int pitch = 7;
		const int x = (w - bar_w) / 2;
		const int y = h / 2 - 3;
		p.drawRect(x, y, bar_w, bar_h);
		p.drawRect(x, y + pitch, bar_w, bar_h);
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton) {
			setCursor(Qt::ClosedHandCursor);
			pressed_ = true;
			update();
			press_global_y_ = event->globalPosition().y();
			start_row_ = row_index_cb ? row_index_cb() : -1;
			if (sorter) {
				// Animierte Sortierung: Layout bleibt bis zum Loslassen stehen.
				if (start_row_ >= 0 && !sorter->begin(this, press_global_y_))
					start_row_ = -1;
			} else if (drag_to_cb && start_row_ >= 0) {
				// Drag-Start ab Press (ohne Farb-Hervorhebung)
				drag_to_cb(start_row_);
			}
			// qApp-Filter: der Drag läuft auch weiter, wenn der Cursor den
			// kleinen Handle verlässt -> Verschieben über mehrere Zeilen
			// (Johann 28.11: bisher nur eine Zeile weit verschiebbar).
			qApp->installEventFilter(this);
			event->accept();
			return;
		}
		IconSquareButton::mousePressEvent(event);
	}

	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		if (pressed_) {
			if (ev->type() == QEvent::MouseMove) {
				auto *me = static_cast<QMouseEvent *>(ev);
				if (me->buttons() & Qt::LeftButton) {
					if (sorter) {
						if (start_row_ >= 0)
							sorter->move(me->globalPosition().y());
					} else if (row_hit_cb && start_row_ >= 0) {
						if (drag_to_cb && start_row_ >= 0)
							drag_to_cb(row_hit_cb(me->globalPosition().y()));
					} else {
						// parentWidget() ist css_frame (ganze Section) — darum row_height_cb mit echtem Zeilenpitch
						int rh = row_height_cb ? row_height_cb() : (parentWidget() ? parentWidget()->height() : 24);
						if (rh < 18)
							rh = 18;
						const int delta =
							int(std::round((me->globalPosition().y() - press_global_y_) / double(rh)));
						if (drag_to_cb && start_row_ >= 0)
							drag_to_cb(start_row_ + delta);
					}
					return true; // schluckt Hover-Logik während des Drags
				}
			} else if (ev->type() == QEvent::MouseButtonRelease) {
				finish_drag();
				return true;
			}
		}
		return IconSquareButton::eventFilter(obj, ev);
	}

	void mouseReleaseEvent(QMouseEvent *event) override
	{
		finish_drag();
		IconSquareButton::mouseReleaseEvent(event);
	}

private:
	void finish_drag()
	{
		if (!pressed_)
			return;
		qApp->removeEventFilter(this);
		setCursor(Qt::OpenHandCursor);
		pressed_ = false;
		start_row_ = -1;
		update();
		if (sorter && sorter->active())
			sorter->finish([this](int target) {
				if (drag_to_cb)
					drag_to_cb(target); // bestehende Umordnung (Vektoren + Layout), genau einmal
			});
		// Save erst beim Loslassen — während des Drags nur live verschieben.
		if (drag_end_cb)
			drag_end_cb();
	}

	qreal press_global_y_ = 0;
	int start_row_ = -1;
	bool pressed_ = false;
};

// Normalisiert eine template_id: liegt ein absoluter Pfad innerhalb des
// Vorlagen-Ordners (plugin_config/textbox-studio/templates), wird auf den
// einfachen Dateinamen ohne .html-Extension verkürzt.
// Pfade außerhalb bleiben unverändert.
QString normalize_template_id(const QString &raw)
{
	if (raw.isEmpty())
		return raw;
	const std::string tpl_dir = textbox_html::templates_dir();
	if (tpl_dir.empty())
		return raw;
	const QDir tpl_qdir(QString::fromStdString(tpl_dir));
	const QFileInfo fi(raw);
	// Nur absolute Pfade normalisieren; relative (einfache Namen) belassen.
	if (!fi.isAbsolute())
		return raw;
	// Prüfen, ob der Pfad innerhalb des Vorlagen-Ordners liegt.
	if (!fi.absoluteFilePath().startsWith(tpl_qdir.absolutePath() + '/', Qt::CaseInsensitive))
		return raw;
	// Im Vorlagen-Ordner: nur Basisname ohne Extension zurückgeben.
	// Der vollständige Pfad bleibt für den ToolTip erhalten.
	return fi.completeBaseName();
}


} // namespace
#include <QShortcut>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSlider>
#include <QStyle>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QVariant>
#include <QtGlobal>

#include <QDesktopServices>
#include <QEvent>

#include <algorithm>
#include <cmath>
#include <QElapsedTimer>
#include <functional>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <thread>

namespace {

constexpr int kDefaultCardCount = 12;

// Figma „Group 1" (Dock 404x557 @1x, figma/group1_regions.json): Layout-Raster.
// Hoehen kommen weiterhin ausschliesslich aus tb_icon_sz() (Theme/Density) —
// die 27er-Felder der Vorlage sind die sichtbare Flaeche des 30er-Widgets
// (Regelzeilen-Pitch 38 = 29 + kRuleRowGap). Hier nur Abstaende/Raender.
namespace tb_metrics {
// Figma Group 1 — SVG-Grundtruth (figma/group1.svg, 1x = Dock-Pixel 404x557).
// Hoehen: tb_bar_h() = 29 (Felder/Chips/Combos), Pill = tb_icon_sz() = 30.
// Johann 09.12 (Runde 14): Abstaende an die nativen OBS-Docks angeglichen
// (Live-Messung OBS 33 Yami: Steuerung Dock-Rand -> Buttons 6, Button-Luecke 4;
// PTZ Dock-Rand -> Buttons 4; Quellen-Toolbar ohne Innenrand).
constexpr int kGap = 4;             // Header-Combos Profil|Suche, Toolbar-Chips (nativ 4; vorher 7)
// Runde 12: Header-/Toolbar-Band laufen ueber die VOLLE Dock-Breite (SVG x1..404,
// contentsRect des Docks), die Karten bleiben eingerueckt (innere Flaeche x6.5,
// rechts Scrollbar-Gutter). Card-Flucht (Karten-Item Pane-x 12..402 bei 428er
// Pane) gilt nur noch fuer die Kartenflaeche des CardFramePanel; rechts wird sie
// live gemessen (apply_top_row_margins), die Konstanten sind der Fallback.
// Runde 13 (Johann 09.12): Abstands-System — EIN Abstand pro Ebene, ueberall
// in der Ebene gleich (Raender UND Luecken zwischen den Elementen):
//  Ebene 0 Dock:    Dock-Innenkante -> Karte (links/rechts), Karte -> Karte,
//                   Header-Band -> erste Karte, letzte Karte -> Toolbar-Band.
//  Ebene 1 Karte:   Kartenrand -> Inhalt (4 Seiten), Bloecke untereinander
//                   (ID-Zeile, Sections, VORLAGE, Aktions-Buttons), Chips der
//                   ID-Zeile, „Zu Szene" | „Leeren".
//  Ebene 2 Section: Frame-Rand -> Inhalt (4 Seiten), Zeilen untereinander
//                   (Kopfzeile + Regelzeilen), Elemente in einer Zeile.
// Gemessen wird die SICHTBARE Luecke (Pixel zwischen gemalten Kanten).
// Runde 14: enger, wie die nativen Docks — Dock 6 (= Steuerung-Innenrand),
// Karte 6, Section 4 (= native Button-Luecke). Vorher 8 / 10 / 9.
constexpr int kSpaceDock = 6;     // Ebene 0 (muss gerade sein: Item-Spacing = Haelfte)
constexpr int kSpaceCard = 6;     // Ebene 1
constexpr int kSpaceSection = 4;  // Ebene 2
// Ebene 0: Karten-Item-Rect = Listen-Viewport-Padding + Item-Spacing (QListView
// legt spacing() rund um jedes Item). Karte->Karte = 2*spacing.
constexpr int kListItemSpacing = kSpaceDock / 2;
constexpr int kListPadX = kSpaceDock - kListItemSpacing;      // Panel ohne Innenrand: Liste beginnt an der Dock-Innenkante
constexpr int kListPadTop = kSpaceDock - kListItemSpacing;    // Header-Band -> erste Karte
constexpr int kListPadBottom = kSpaceDock - kListItemSpacing; // letzte Karte -> Toolbar-Band (Mindesthoehe der Liste)
constexpr int kCardWidthInset = 2 * (kListPadX + kListItemSpacing) + 2; // Item-sizeHint-Breite <= Item-Rect (2 px Reserve)
// Fallback der Card-Flucht (TextboxDock-x, 1-px-Dock-Rahmen + Ebene 0; rechts + 12er Scrollbar).
constexpr int kCardAnchorL = 1 + kSpaceDock;
constexpr int kCardAnchorR = 1 + kSpaceDock + 12;
constexpr int kStripPadX = 4;       // Header-Band: Innenrand wie natives PTZ-Dock (4; vorher 6)
constexpr int kStripPadY = 4;       // Header-/Toolbar-Band h37 = 4 + 29 + 4 (vorher 41)
// Runde 11: SVG-Verhaeltnis der beiden Header-Bars (x6.5..155.5 = 149 |
// Gap 7 | x162.5..397.5 = 235) — proportional zur variablen Bandbreite.
constexpr int kHeaderProfStretch = 149;   // Profil-Bar 149 (SVG)
constexpr int kHeaderSearchStretch = 235; // Such-Bar 235 (SVG)
constexpr int kBottomPadL = 4;      // Toolbar-Band: wie Header-Band (vorher 6)
constexpr int kBottomPadR = 4;
constexpr int kBottomRightGap = 4;  // Toolbar: Import -> Zahnrad = kGap (vorher 9)
constexpr int kUndoW = 90;          // Toolbar: „↶ Rückgängig" x43.5..133.5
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
constexpr int kGroupPadL = kSpaceSection;   // VORLAGE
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
constexpr int kChipExtraW = 1;      // Aktions-Chips 30 breit bei Hoehe 29 (ID-Zeile, Section, VORLAGE)
constexpr int kRuleFieldExtra = 0;  // Wertfeld 29 hoch wie der Label-Chip
constexpr int kIdChipW = 28;        // „ID"-Chip x12.5..40.5, direkt am ID-Feld (Gap 0)
constexpr int kActionExtra = 2;     // Aktions-Buttons 31 = Bar 29 + 2
constexpr int kDragHandleW = 23;    // Drag-Striche 23x2 fuellen das Widget (keine unsichtbare Randspalte)
constexpr int kRuleLabelW = 72;     // Regel-Label-Chip x16.5..88.9 (Default ohne Split)
} // namespace tb_metrics

/* Runde 11: Hoehe eines randlosen Felds IN einer gerahmten tbInsetBar. Die Bar
 * (QFrame, 1 px QSS-Rahmen = frameWidth) hat die volle Bar-Hoehe (SVG 29,
 * y27..56) — das Feld darin ist 2 px kleiner, sonst waechst die Bar auf 31
 * und das Toolbar-Band auf 43 statt 41. */
static int tb_inbar_h(int bar_h)
{
	return qMax(12, bar_h - 2);
}

/* Runde 10/12: Kartenflaeche zwischen Header- und Toolbar-Band. Fuellung
 * (card_bg) in der Card-Flucht (Properties tbFluchtL/tbFluchtR = linke/rechte
 * Pixelspalte, panel-lokal, gesetzt von apply_top_row_margins). Runde 12: die
 * Baender laufen ueber die volle Dock-Breite, den Seitenrahmen liefert der
 * OBS-Dock-Rahmen (SVG: innere Flaeche ohne eigene Kontur) — keine Seiten-
 * linien in der Card-Flucht mehr. Nur paintEvent, Layout unveraendert. */
/* Runde 13: haelt die Aussenhoehe eines Widgets fest, auch nachdem ein
 * (Re-)Polish des Stylesheets min-/max-height neu gesetzt hat (Polish /
 * StyleChange kommen NACH QStyle::polish an). Ohne das bekamen „Zu Szene"/
 * „Leeren" max < min und QLayout setzte sie im Slot 4 px tiefer. */
class FixedHeightGuard : public QObject {
public:
	FixedHeightGuard(QWidget *w, int h) : QObject(w), h_(h)
	{
		setObjectName(QStringLiteral("tbFixedHeightGuard"));
		w->installEventFilter(this);
		w->setFixedHeight(h_);
	}
	void set_height(QWidget *w, int h)
	{
		h_ = h;
		w->setFixedHeight(h_);
	}

protected:
	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		if (ev->type() == QEvent::Polish || ev->type() == QEvent::StyleChange) {
			if (auto *w = qobject_cast<QWidget *>(obj)) {
				if (w->minimumHeight() != h_ || w->maximumHeight() != h_)
					w->setFixedHeight(h_);
			}
		}
		return QObject::eventFilter(obj, ev);
	}

private:
	int h_;
};

class CardFramePanel : public QFrame {
public:
	explicit CardFramePanel(QWidget *parent = nullptr) : QFrame(parent) {}

protected:
	void paintEvent(QPaintEvent *event) override
	{
		QFrame::paintEvent(event);
		bool ok_l = false;
		bool ok_r = false;
		int l = property("tbFluchtL").toInt(&ok_l);
		int r = property("tbFluchtR").toInt(&ok_r);
		if (!ok_l || !ok_r || l < 0 || r >= width() || r <= l) {
			l = tb_metrics::kCardAnchorL;
			r = width() - tb_metrics::kCardAnchorR - 1;
		}
		if (r <= l)
			return;
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing, false);
		p.fillRect(QRect(l, 0, r - l + 1, height()), tb_palette::card_bg());
	}
};

/* Runde 10: die Header-Combos sitzen randlos (tbInBar) in einer gerahmten
 * tbInsetBar, die per QSS-Rahmen 1 px eingerueckt ist. Popups richten sich an
 * der SICHTBAREN Bar aus (x/Breite), sonst stuende der Popup-Rand 1 px versetzt. */
static QRect tb_inset_bar_global_rect(const QWidget *combo)
{
	const QWidget *bar = combo ? combo->parentWidget() : nullptr;
	if (!bar || !bar->property("tbInsetBar").toBool())
		bar = combo;
	if (!bar)
		return QRect();
	return QRect(bar->mapToGlobal(QPoint(0, 0)), bar->size());
}

/* QCompleter-Popups sind parentlose Top-Level-Listen (Qt setzt sie in
 * setPopup auf parent = nullptr) und erben das Dock-QSS daher nicht — sie
 * bekommen dieselben Popup-Rollen als eigenes Stylesheet. */
static void tb_style_completer_popup(QCompleter *c)
{
	if (c && c->popup())
		c->popup()->setStyleSheet(tb_palette::popup_qss());
}

/* Schmale Combos mit fester Breite (Typ der CSS-Regel, ~55 px): Qt bemisst die
 * Popup-Breite nach der Textbreite, ohne Item-Padding/-Margin aus Theme- und
 * Popup-QSS — die Eintraege wurden zu "T…t"/"…" elidiert. Beim Einblenden wird
 * der Popup-Container auf die tatsaechliche Item-Breite (Delegate-sizeHint inkl.
 * QSS-Box) plus Rahmen/Padding verbreitert, links buendig an der Combo und
 * innerhalb des Bildschirms. Nur Geometrie, keine Farben. */
class TbComboPopupFit : public QObject {
public:
	explicit TbComboPopupFit(QComboBox *combo) : QObject(combo), combo_(combo)
	{
		if (QWidget *container = combo->view() ? combo->view()->parentWidget() : nullptr)
			container->installEventFilter(this);
	}

protected:
	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		if (ev->type() != QEvent::Show || !combo_)
			return false;
		auto *container = qobject_cast<QWidget *>(obj);
		QAbstractItemView *view = combo_->view();
		if (!container || !view || !view->viewport())
			return false;
		const int chrome = container->width() - view->viewport()->width();
		const int need = view->sizeHintForColumn(0) + chrome;
		if (need <= container->width())
			return false;
		QRect g = container->geometry();
		g.setWidth(need);
		if (const QScreen *scr = container->screen()) {
			const QRect avail = scr->availableGeometry();
			if (g.right() > avail.right())
				g.moveRight(avail.right());
		}
		container->setGeometry(g);
		return false;
	}

private:
	QPointer<QComboBox> combo_;
};

/* Schnellprofil-Combo: natives QComboBox-Popup, danach buendig an die Bar. */
class BarAlignedCombo : public QComboBox {
public:
	explicit BarAlignedCombo(QWidget *parent = nullptr) : QComboBox(parent) {}

	void showPopup() override
	{
		QComboBox::showPopup();
		QWidget *popup = view() ? view()->window() : nullptr;
		const QRect bar = tb_inset_bar_global_rect(this);
		if (!popup || popup == window() || !bar.isValid())
			return;
		QRect g = popup->geometry();
		g.moveLeft(bar.left());
		// Nur auf Bar-Breite ziehen, wenn der Inhalt nicht breiter ist (kein Abschneiden).
		if (g.width() <= bar.width() + 2)
			g.setWidth(bar.width());
		popup->setGeometry(g);
	}
};

// M7-1: Label-Format der Karten-Suche ("id · titel", Titel getrimmt + auf 20
// Zeichen gekürzt; leer = nur id). Ein Helper für beide Aufrufstellen
// (textChanged-Lambda + refresh_top_row).
QString card_search_label(const QString &id, const QString &title)
{
	QString t = title.trimmed();
	if (t.size() > 20)
		t = t.left(20);
	return t.isEmpty() ? id : QStringLiteral("%1 · %2").arg(id, t);
}

// 15.11 (User-Vorgabe): alle Datei-Picker nutzen den NATIVEN Windows-Dialog.
// Der Qt-eigene Dialog (TEXTBOX_NO_NATIVE_DIALOG) ist entfernt — nichts Eigenes.
QFileDialog::Options dialog_options()
{
	return QFileDialog::Options();
}

// RAII-Wächter zum Zählen laufender Hintergrund-Threads für den sauberen Modul-Shutdown.

// Abschnittsüberschrift als QToolButton (einklappbare Bereiche).
static QToolButton *make_section_toolbtn(const QString &text, QWidget *parent)
{
	auto *btn = new QToolButton(parent);
	btn->setObjectName(QStringLiteral("tbFieldLabel"));
	btn->setAutoRaise(true);
	btn->setText(text);
	btn->setToolButtonStyle(Qt::ToolButtonTextOnly);
	btn->setContentsMargins(0, 0, 0, 0);
	btn->setFixedHeight(tb_icon_sz(parent)); // Johann 01.12: tb_icon_sz
	return btn;
}

struct ActiveJobGuard {
	ActiveJobGuard() { ++g_active_jobs; }
	~ActiveJobGuard() { --g_active_jobs; }
	ActiveJobGuard(const ActiveJobGuard &) = delete;
	ActiveJobGuard &operator=(const ActiveJobGuard &) = delete;
};

// QTextEdit frisst Tab/Backtab (focusNextPrevChild ist protected). Subklasse
// reicht die Tasten an die Dialog-Fokus-Kette weiter.
struct PromptTabEdit : QPlainTextEdit {
	explicit PromptTabEdit(const QString &text, QWidget *parent = nullptr) : QPlainTextEdit(text, parent) {}
	void keyPressEvent(QKeyEvent *ke) override
	{
		if (ke->key() == Qt::Key_Tab || ke->key() == Qt::Key_Backtab) {
			if (focusNextPrevChild(ke->key() == Qt::Key_Tab))
				return;
		}
		QPlainTextEdit::keyPressEvent(ke);
	}
};

// Hält die Timer- und Zustandsdaten für das verzögerte Speichern pro Dock-Instanz.
struct DockSaveScheduler {
	QPointer<QTimer> timer;               // Debounce-Timer (150 ms) für save_state()
	QPointer<QPushButton> undo_btn;       // Referenz auf den Undo-Button (Enabled-State)
	std::vector<std::string> dirty_cards; // Karten-IDs, deren HTML neu geschrieben werden muss
};

// Pro Dock-Instanz ein Scheduler; überlebt das Dock kurz (via QPointer im Timer).
std::map<const TextboxDock *, DockSaveScheduler> g_dock_schedulers;

// Platzierungen gelöschter/entfernter Karten-Quellen (Karten-ID -> Szene/Transform/...).
// Undo/Restore legt eine Quelle nur dann neu an, wenn die Karte vorher eine hatte —
// und zwar dort, wo sie war (nicht zentriert in der aktuellen Szene).
std::map<std::string, std::vector<textbox_scene::SourcePlacement>> g_removed_placements;

// true, sobald OBS_FRONTEND_EVENT_FINISHED_LOADING kam (Szenensammlung geladen).
bool g_frontend_loaded = false;

// Karte hat mindestens eine nicht-leere Zeile (gleiche Prüfung wie der Start-Heal).
bool card_has_any_text(const TextboxCard &card)
{
	for (const auto &r : effective_rows(card))
		if (!r.value.empty())
			return true;
	return false;
}

// Undo-Button an den Undo-Zustand angleichen.
void sync_undo_button(const TextboxDock *dock, const TextboxState &state)
{
	auto it = g_dock_schedulers.find(dock);
	if (it != g_dock_schedulers.end() && it->second.undo_btn)
		it->second.undo_btn->setEnabled(state.undo_available_);
}

// Sichert den aktuellen Stand (Karten, Einstellungen, Profile) für einstufiges
// Undo und aktiviert den Undo-Button. Der Nachher-Stand wird beim ersten
// save_state() danach festgehalten (die Aktion speichert selbst).
void capture_undo_snapshot(const TextboxDock *dock, TextboxState &state)
{
	state.undo_capture();
	sync_undo_button(dock, state);
}

// Zählt die belegten Blöcke einer Einreichung (mindestens eines der Felder nr/zeilen/titel nicht leer).
std::size_t count_service_blocks(const textbox_import::TextboxService &svc)
{
	std::size_t count = 0;
	for (const auto &pt : svc.punkte) {
		if (!pt.nr.empty() || !pt.zeilen.empty() || !pt.titel.empty())
			++count;
	}
	return count;
}

// Durchsucht alle Szenen nach einer Browser-Source zur Karten-ID und schiebt
// die aktuellen Kartendaten per push_update (CSS-Vars + Event) live in den Browser.
void push_card_live(const TextboxCard &card, const TextboxSettings &settings)
{
	const std::string name = textbox_scene::source_name(card.id);
	const std::string legacy_name = "Textbox " + card.id;
	std::vector<obs_scene_t *> scenes;
	auto cb = [](void *param, obs_source_t *source) -> bool {
		if (source && obs_source_is_scene(source)) {
			auto *list = static_cast<std::vector<obs_scene_t *> *>(param);
			if (obs_scene_t *sc = obs_scene_from_source(source))
				list->push_back(sc);
		}
		return true;
	};
	obs_enum_sources(cb, &scenes);
	if (scenes.empty())
		obs_enum_scenes(cb, &scenes);

	const std::string dir = textbox_html::cards_dir();
	for (obs_scene_t *scene : scenes) {
		obs_sceneitem_t *item = obs_scene_find_source(scene, name.c_str());
		if (!item)
			item = obs_scene_find_source(scene, legacy_name.c_str());
		if (!item)
			continue;
		obs_source_t *src = obs_sceneitem_get_source(item);
		if (!src)
			continue;
		const char *id = obs_source_get_unversioned_id(src);
		if (!id)
			id = obs_source_get_id(src);
		if (!id || std::strcmp(id, "browser_source") != 0)
			continue;
		textbox_html::push_update(src, card, false, settings, dir);
	}
}

// Markiert eine Karte als "dirty" (HTML muss neu geschrieben werden) und startet
// einen Debounce-Timer (150 ms). Der Timer sammelt mehrere Änderungen, bevor save_state() läuft.
void mark_card_dirty_and_schedule(const TextboxDock *dock, const std::string &card_id)
{
	auto it = g_dock_schedulers.find(dock);
	if (it == g_dock_schedulers.end() || !it->second.timer)
		return;
	if (!card_id.empty()) {
		auto &vec = it->second.dirty_cards;
		if (std::find(vec.begin(), vec.end(), card_id) == vec.end())
			vec.push_back(card_id);
	}
	it->second.timer->start(150);
}

std::map<std::string, std::pair<std::string, std::string>> load_reference_table(const std::string &referenz_path)
{
	if (referenz_path.empty())
		return {};
	std::error_code ec;
	const std::filesystem::path fsp = std::filesystem::u8path(referenz_path);
	if (!std::filesystem::exists(fsp, ec) || ec)
		return {};
	std::ifstream in(fsp, std::ios::binary);
	if (!in.is_open())
		return {};
	std::ostringstream ss;
	ss << in.rdbuf();
	return textbox_ai::parse_reference_table(ss.str());
}

// Erzeugt eine Standardkarte für Index i (box1..boxN) mit Standardprofil "Karte Dunkel".
TextboxCard make_default_card(std::size_t i)
{
	TextboxCard c;
	c.id = "box" + std::to_string(i + 1);
	c.profile = "Karte Dunkel";
	if (const TextboxProfile *prof = profile_by_name(c.profile)) {
		profile_apply(*prof, c);
	}
	return c;
}

} // namespace

// SearchReorderView global (nicht im anon-namespace) — SearchPopup/SearchCombo
// in textbox-dock.hpp referenzieren den Typ; anon-namespace + forward-decl = C2872.
// SearchReorderView — Drag-Reorder im Karten-Suche-Popup.
// Jede Zeile hat rechts ein Drag-Handle (zwei horizontale Striche). Drag startet
// NUR, wenn mousePressEvent in der Handle-Spalte (x >= rect.right() - 34) liegt.
// Klick außerhalb = normale Auswahl.
class SearchReorderView : public QListView {
public:
	std::function<void(const std::string &, int)> reorder_cb; // (id, target_row)
	std::function<void()> end_cb; // Release nach aktivem Drag → save + Rebuild
	std::function<void(int)> select_cb; // Klick auf nicht-Handle-Zeile → Auswahl
	std::function<void()> hide_popup_cb; // Callback zum Schließen des Popups
	bool drag_pending = false; // Drag fand statt, Save noch offen
	qreal drag_cursor_y_ = 0; // Cursor-Y im View während des Drags (Ghost-Folge)
	QElapsedTimer anim_timer_; // Ease-Animation der mitrutschenden Zeilen
	int anim_lo_ = -1, anim_hi_ = -1, anim_dir_ = 0;

protected:
	void showEvent(QShowEvent *event) override
	{
		// Filter auf den SearchPopup: dessen Hide-Event ist garantiert,
		// wenn das Popup geschlossen wird.
		if (auto *cont = parentWidget())
			cont->installEventFilter(this);
		// viewport()-Filter fängt MouseButtonRelease vor allem anderen ab.
		viewport()->installEventFilter(this);
		QListView::showEvent(event);
	}

	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		// Viewport-MouseButtonRelease abfangen für Drag-Ende.
		if (ev->type() == QEvent::MouseButtonRelease && obj == viewport() &&
		    (drag_active_ || drag_pending)) {
			auto *me = static_cast<QMouseEvent *>(ev);
			if (me->button() == Qt::LeftButton) {
				drag_active_ = false;
				drag_pending = false;
				drag_row_ = -1;
				anim_timer_.invalidate();
				viewport()->update();
				if (end_cb)
					end_cb();
				ev->accept();
				return true;
			}
		}
		// Wheel: das Popup ist jetzt ein Qt::Popup, Wheel erreicht das View normal.
		// Der bestehende scroll_one_row_wheel wird im eventFilter auf dem viewport
		// behandelt (Qt schickt Wheel an das View, nicht an den Container).
		if (ev->type() == QEvent::Wheel && obj == viewport()) {
			if (scroll_one_row_wheel(static_cast<QWheelEvent *>(ev)))
				return true;
		}
		if (ev->type() == QEvent::Hide && obj == parentWidget() && drag_pending) {
			drag_pending = false;
			drag_active_ = false;
			drag_row_ = -1;
			if (end_cb)
				end_cb();
		}
		return QListView::eventFilter(obj, ev);
	}

	void paintEvent(QPaintEvent *) override
	{
		// Komplett eigener Render (QListView::paintEvent unterdrückt): die
		// gezogene Zeile folgt als Box dem Cursor auf der vertikalen Achse,
		// die anderen Zeilen ease-animiert in ihre neuen Reihen (Johann
		// 28.11: "Box folgt dem Cursor komplett, andere Boxen live mit").
		QPainter p(viewport());
		p.setRenderHint(QPainter::Antialiasing);
		const QPalette tb_pal = tb_palette::current();
		// Dock-Rollen: Zeile band_bg, Text item_fg, Drag-Striche placeholder (wie
		// die Drag-Striche der Regelzeilen). Flaeche/Rahmen: #tbSearchPopup im Dock-QSS.
		const QColor item_bg = tb_palette::band_bg(tb_pal);
		const QColor item_fg = tb_palette::item_fg(tb_pal);
		p.setPen(Qt::NoPen);
		p.setFont(font());
		const int handle_w = 22;
		const int handle_h = 2;
		const int gap = 6;
		const int margin_right = 10;
		const int vh = viewport()->height();
		const bool anim = anim_timer_.isValid();
		qreal ease = 1.0;
		if (anim) {
			const qreal t = qreal(anim_timer_.elapsed()) / 140.0;
			ease = t >= 1.0 ? 1.0 : 1.0 - std::pow(1.0 - t, 3.0); // ease-out cubic
		}
		for (int i = 0; i < model()->rowCount(); ++i) {
			const QRect base = visualRect(model()->index(i, 0));
			if (isRowHidden(i))
				continue; // Suchfilter: ausgeblendete Zeilen nicht rendern
			if (!base.isValid() || base.bottom() < 0 || base.top() > vh)
				continue;
			const int rh = base.height();
			int top = base.top();
			const bool is_dragged = (drag_row_ >= 0 && i == drag_row_);
			if (is_dragged && drag_active_) {
				top = int(drag_cursor_y_ - rh / 2.0);
				if (top < 0)
					top = 0;
				if (top > vh - rh)
					top = vh - rh;
			} else if (anim && anim_lo_ <= anim_hi_ && i >= anim_lo_ && i <= anim_hi_) {
				top += int(double(anim_dir_) * double(rh) * (1.0 - ease));
			}
			const QRect r(base.left(), top, base.width(), rh);
			p.setBrush(item_bg); // gezogene Zeile wie unselektiert (keine Press-Farbe)
			p.drawRoundedRect(r.adjusted(2, 1, -2, -1), 3, 3);
			const QString text = model()->index(i, 0).data(Qt::DisplayRole).toString();
			p.setPen(item_fg);
			p.drawText(r.left() + 6, top, r.width() - margin_right - handle_w - 14, rh,
				   Qt::AlignVCenter | Qt::AlignLeft, text);
			p.setPen(Qt::NoPen);
			const QColor line_color = tb_palette::drag_line(tb_pal); // wie die Regelzeilen, aktivierungsunabhaengig
			p.setBrush(line_color);
			const int x = r.right() - margin_right - handle_w;
			const int cy = r.center().y();
			p.drawRect(x, cy - gap / 2 - handle_h / 2, handle_w, handle_h);
			p.drawRect(x, cy + gap / 2 - handle_h / 2, handle_w, handle_h);
		}
		if (anim && ease < 1.0) {
			// Animation fortschreiben, bis die Zeilen am Ziel sind
			QTimer::singleShot(16, viewport(), [this]() {
				if (anim_timer_.isValid() && anim_timer_.elapsed() < 200)
					viewport()->update();
			});
		}
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		if (event->button() == Qt::LeftButton) {
			const int row = indexAt(event->pos()).row();
			if (row >= 0) {
				QRect r = visualRect(model()->index(row, 0));
				if (event->pos().x() >= r.right() - 34) {
					// Handle-Spalte: Drag starten, Basis nicht aufrufen.
					blog(LOG_INFO, "[textbox] drag press row=%d x=%d", row, event->pos().x());
					drag_row_ = row;
					drag_press_pos_ = event->pos();
					drag_cursor_y_ = event->pos().y();
					anim_timer_.invalidate();
					drag_active_ = false;
					event->accept();
					return;
				}
			}
		}
		QListView::mousePressEvent(event);
	}

	void mouseMoveEvent(QMouseEvent *event) override
	{
		if (drag_row_ >= 0 && (event->buttons() & Qt::LeftButton)) {
			drag_cursor_y_ = event->pos().y();
			if ((event->pos() - drag_press_pos_).manhattanLength() > 6) {
				drag_active_ = true;
				int target = indexAt(event->pos()).row();
				if (target < 0)
					target = (event->pos().y() < 0) ? 0 : model()->rowCount() - 1;
				if (target >= 0 && target != drag_row_) {
					const QString id_str = model()->index(drag_row_, 0)
					       .data(Qt::UserRole)
					       .toString();
					const std::string id = id_str.toStdString();
					if (reorder_cb && !id.empty()) {
						blog(LOG_INFO, "[textbox] drag reorder id=%s target=%d", id.c_str(), target);
						anim_lo_ = std::min(drag_row_, target);
						anim_hi_ = std::max(drag_row_, target) - 1;
						anim_dir_ = (target > drag_row_) ? +1 : -1;
						if (!anim_timer_.isValid())
							anim_timer_.start();
						else
							anim_timer_.restart();
						reorder_cb(id, target);
						drag_pending = true;
					}
					drag_row_ = target;
				}
			}
			viewport()->update();
			return;
		}
		// Ohne Buttons: Cursor über Handle-Spalte = OpenHand
		if (!(event->buttons() & Qt::LeftButton)) {
			const int row = indexAt(event->pos()).row();
			if (row >= 0) {
				QRect r = visualRect(model()->index(row, 0));
				if (event->pos().x() >= r.right() - 34) {
					viewport()->setCursor(Qt::OpenHandCursor);
				} else {
					viewport()->setCursor(Qt::ArrowCursor);
				}
			} else {
				viewport()->setCursor(Qt::ArrowCursor);
			}
		}
		QListView::mouseMoveEvent(event);
	}

	void mouseReleaseEvent(QMouseEvent *event) override
	{
		if (drag_active_ || drag_pending) {
			const bool was_drag = drag_active_ || drag_pending;
			drag_active_ = false;
			drag_row_ = -1;
			drag_pending = false;
			anim_timer_.invalidate();
			update();
			if (was_drag && end_cb)
				end_cb();
			event->accept();
			return;
		}
		if (drag_row_ >= 0) {
			// Grip-Presse ohne Drag (Klick auf Handle): Drag-Zustand fallen
			// lassen, keine Selektion committen.
			drag_row_ = -1;
			event->accept();
			return;
		}
		// Klick außerhalb Handle-Spalte: normale Auswahl, wenn 
		// keine Drag-Aktivität in diesem Press/Release-Zyklus.
		// Prüfe dass es ein gültiger, nicht-ausgeblendeter Zeilenklick ist
		// und nicht in der Handle-Spalte
		if (event->button() == Qt::LeftButton) {
			const int row = indexAt(event->pos()).row();
			if (row >= 0 && !isRowHidden(row)) {
				QRect r = visualRect(model()->index(row, 0));
				if (r.isValid() && event->pos().x() < r.right() - 34) {
					// Nicht in der Handle-Spalte → Selektion
					if (select_cb) {
						select_cb(row);
						// Das Popup schließen
						if (hide_popup_cb)
							hide_popup_cb();
						event->accept();
						return;
					}
				}
			}
		}
		QListView::mouseReleaseEvent(event);
	}

	void hideEvent(QHideEvent *event) override
	{
		if (drag_pending) {
			drag_pending = false;
			drag_active_ = false;
			drag_row_ = -1;
			anim_timer_.invalidate();
			if (end_cb)
				end_cb();
		}
		QListView::hideEvent(event);
	}

	// Fix 3: Smooth Scroll — Wheel bewegt genau eine sichtbare Zeile,
	// springt nicht über ausgeblendete (Suchfilter) Zeilen hinweg.
	// Gibt true zurück wenn gescrollt + accept, sonst false.
	bool scroll_one_row_wheel(QWheelEvent *e)
	{
		if (e->angleDelta().y() != 0) {
			QScrollBar *vbar = verticalScrollBar();
			if (vbar && vbar->maximum() > 0) {
				const int vh = viewport()->height();
				// Ermittle die aktuell oberste sichtbare Zeile
				int top_visible = -1;
				for (int i = 0; i < model()->rowCount(); ++i) {
					if (!isRowHidden(i)) {
						const QRect r = visualRect(model()->index(i, 0));
						if (r.isValid() && r.top() >= 0 && r.top() < vh) {
							top_visible = i;
							break;
						}
					}
				}
				if (top_visible >= 0) {
					const int dir = (e->angleDelta().y() < 0) ? 1 : -1;
					int next = top_visible + dir;
					while (next >= 0 && next < model()->rowCount() && isRowHidden(next))
						next += dir;
					if (next >= 0 && next < model()->rowCount()) {
						scrollTo(model()->index(next, 0),
							 QAbstractItemView::PositionAtTop);
						e->accept();
						return true;
					}
				}
			}
		}
		return false;
	}

	void wheelEvent(QWheelEvent *e) override
	{
		if (!scroll_one_row_wheel(e))
			QListView::wheelEvent(e);
	}

private:
	int drag_row_ = -1;
	QPoint drag_press_pos_;
	bool drag_active_ = false;
};

namespace {

// Prüft, ob zeile1 der Karte i einem Standard-Eintrag entspricht.
bool is_standard_card(const TextboxCard &c, std::size_t i)
{
	return i < textbox_import::PROGRAM_POINTS.size() && c.zeile1 == textbox_import::PROGRAM_POINTS[i];
}

// IMP-N: Nach dem Löschen eines Farbprofils referencieren Karten evtl. einen
// nicht mehr existierenden Namen und das Combo wäre dauerhaft leer (seeded
// verhindert Nachsaat). Defaults nachsaaten, damit die Profilfunktion nicht
// tot ist; Karten mit dangling-Profilreferenz auf "" setzen (baked Farben
// bleiben sichtbar). Liefert true, wenn Defaults nachgesät wurden.
bool reconcile_profiles_after_delete(TextboxState &state)
{
	const bool reseeded = textbox_ensure_profiles_available(state.color_profiles);
	for (auto &c : state.cards) {
		if (!c.profile.empty() && !textbox_profile_lookup(c.profile, state.color_profiles))
			c.profile = "";
	}
	if (!state.active_profile.empty() && !textbox_profile_lookup(state.active_profile, state.color_profiles))
		state.active_profile.clear();
	return reseeded;
}

} // namespace

// ── SearchPopup implementation ─────────────────────────────────────────────

SearchPopup::SearchPopup(QWidget *parent)
	: QWidget(parent, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint)
{
	setObjectName(QStringLiteral("tbSearchPopup"));
	setAttribute(Qt::WA_StyledBackground, true);
	// Qt::Popup würde bei FocusOut schließen (Qt 6.11 + RawInput: Mouse-Hover
	// erzeugt FocusOut → Popup schließt bei Hover — Johann-Bug). Qt::Tool hat
	// keine diese Auto-Close-Semantik; Outside-Klick schließen implementieren
	// wir selbst (PopupOutsideFilter).
	setAttribute(Qt::WA_ShowWithoutActivating, true);
	installEventFilter(this); // Debug-Spur auf eigene Events
}

// Outside-Klick schließen: Qt::Tool-Popup hat keine Popup-Grab-Semantik, also
// schließen wir das Popup selbst, wenn ein Klick außerhalb stattfindet
// (Qt-Popup-Verhalten: Klick wird konsumiert, nicht durchgereicht).
// qApp-Filter: Klicks auf Qt-Widgets. Native-Filter: Klicks auf OBS-eigene
// Child-HWNDs (Preview-GL-Window), die Qt nie als Qt-Event sieht.
#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX // windows.h min/max-Makros zerstören Qt::std::min/max
#endif
#include <windows.h> // global: inside namespace -> ambiguous HWND (C2872)
#endif

namespace {
class PopupOutsideFilter : public QObject {
public:
	SearchPopup *popup = nullptr;
	bool eventFilter(QObject *obj, QEvent *ev) override
	{
		Q_UNUSED(obj);
		if (popup && popup->isVisible() && ev->type() == QEvent::MouseButtonPress) {
			auto *me = static_cast<QMouseEvent *>(ev);
			if (!popup->geometry().contains(me->globalPosition().toPoint())) {
				popup->hide();
				return true; // Outside-Klick konsumieren (Qt-Popup-Semantik)
			}
		}
		return false;
	}
};
PopupOutsideFilter g_popup_outside_filter;

#ifdef Q_OS_WIN
class PopupNativePressFilter : public QAbstractNativeEventFilter {
public:
	SearchPopup *popup = nullptr;
	bool nativeEventFilter(const QByteArray &eventType, void *message, qint64 *result) override
	{
		Q_UNUSED(result);
		if (eventType != "windows_generic_MSG" || !popup || !popup->isVisible())
			return false;
		MSG *msg = static_cast<MSG *>(message);
		if (msg->message != WM_LBUTTONDOWN)
			return false;
		// Inhaberschaft statt Koordinaten: msg->pt ist nicht zuverlässig screen —
		// ges delivered messages (PostMessage/Harness) liefern Client-Koordinaten.
		// Klicks INSSEN des Popup-HWND (Qt child-widgets teilen das Top-Level-HWND)
		// sind innen; alles andere auf fremden HWNDs ist Outside.
		HWND popupHwnd = reinterpret_cast<HWND>(popup->winId());
		if (msg->hwnd == popupHwnd || GetAncestor(msg->hwnd, GA_ROOT) == popupHwnd)
			return false;
		blog(LOG_INFO, "[textbox] native outside press (hwnd) -> hide");
		popup->hide();
		// Nicht konsumieren — OBS-Preview etc. soll den Klick normal sehen;
		// Qt-Widget-Klicks werden vom qApp-Filter bereits konsumiert.
		return false;
	}
};
PopupNativePressFilter g_popup_native_press;
#endif
} // namespace

void SearchPopup::showEvent(QShowEvent *event)
{
	g_popup_outside_filter.popup = this;
	qApp->installEventFilter(&g_popup_outside_filter);
#ifdef Q_OS_WIN
	g_popup_native_press.popup = this;
	qApp->installNativeEventFilter(&g_popup_native_press);
	// WA_ShowWithoutActivating hält das Popup nie aktiviert — es bleibt unter
	// anderen Topmost-Fenstern (Rainmeter/Overlay) und Klicks/Hover laufen dort
	// ins Leere. Explizit über alle Topmost-Fenster heben.
	SetWindowPos(reinterpret_cast<HWND>(winId()), HWND_TOPMOST, 0, 0, 0, 0,
	            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
#endif
	QWidget::showEvent(event);
}

void SearchPopup::setView(SearchReorderView *view)
{
	view_ = view;
	if (view_) {
		view_->setParent(this);
		// Layout für den View
		auto *lay = new QVBoxLayout(this);
		lay->setContentsMargins(0, 0, 0, 0);
		lay->setSpacing(0);
		lay->addWidget(view_);
	}
}

void SearchPopup::hideEvent(QHideEvent *event)
{
	blog(LOG_INFO, "[textbox] SearchPopup hidden");
	g_popup_outside_filter.popup = nullptr;
	qApp->removeEventFilter(&g_popup_outside_filter);
#ifdef Q_OS_WIN
	g_popup_native_press.popup = nullptr;
	qApp->removeNativeEventFilter(&g_popup_native_press);
#endif
	QWidget::hideEvent(event);
}

SearchPopup::~SearchPopup()
{
	// Sichtbar zerstoert (Dock/OBS schliesst): ~QWidget versteckt erst nach dem
	// SearchPopup-Teil, hideEvent laeuft dann nicht mehr -> globale Filter hier
	// abmelden, sonst zeigen sie auf freigegebenen Speicher und bleiben an qApp.
	if (g_popup_outside_filter.popup == this) {
		g_popup_outside_filter.popup = nullptr;
		if (qApp)
			qApp->removeEventFilter(&g_popup_outside_filter);
	}
#ifdef Q_OS_WIN
	if (g_popup_native_press.popup == this) {
		g_popup_native_press.popup = nullptr;
		if (qApp)
			qApp->removeNativeEventFilter(&g_popup_native_press);
	}
#endif
}

bool SearchPopup::eventFilter(QObject *obj, QEvent *ev)
{
	// Debug-Spur: Qt-Hover/Leave/Press beim Popup (Johann: Popup schließt bei Hover)
	switch (ev->type()) {
	case QEvent::HoverEnter: blog(LOG_INFO, "[textbox] popup hover enter"); break;
	case QEvent::HoverLeave: blog(LOG_INFO, "[textbox] popup hover leave"); break;
	case QEvent::Leave:      blog(LOG_INFO, "[textbox] popup leave"); break;
	case QEvent::MouseButtonPress: blog(LOG_INFO, "[textbox] popup press"); break;
	case QEvent::FocusOut:   blog(LOG_INFO, "[textbox] popup focusout"); break;
	default: break;
	}
	return QWidget::eventFilter(obj, ev);
}

void SearchPopup::mousePressEvent(QMouseEvent *event)
{
	// Qt liefert synthetic/Popup-level-Presses ans Popup-Widget statt ans View-
	// viewport — Presse weiterleiten, damit Drag-Reorder & Auswahl funktionieren.
	blog(LOG_INFO, "[textbox] popup mousePress at (%d,%d)", event->pos().x(), event->pos().y());
	if (view_) {
		QMouseEvent fwd(QEvent::MouseButtonPress, view_->viewport()->mapFromGlobal(mapToGlobal(event->pos())),
			mapToGlobal(event->pos()), event->button(), event->buttons(), event->modifiers());
		QApplication::sendEvent(view_->viewport(), &fwd);
	}
	QWidget::mousePressEvent(event);
}

void SearchPopup::mouseReleaseEvent(QMouseEvent *event)
{
	if (view_) {
		QMouseEvent fwd(QEvent::MouseButtonRelease, view_->viewport()->mapFromGlobal(mapToGlobal(event->pos())),
			mapToGlobal(event->pos()), event->button(), event->buttons(), event->modifiers());
		QApplication::sendEvent(view_->viewport(), &fwd);
	}
	QWidget::mouseReleaseEvent(event);
}

void SearchPopup::mouseMoveEvent(QMouseEvent *event)
{
	if (view_) {
		QMouseEvent fwd(QEvent::MouseMove, view_->viewport()->mapFromGlobal(mapToGlobal(event->pos())),
			mapToGlobal(event->pos()), event->button(), event->buttons(), event->modifiers());
		QApplication::sendEvent(view_->viewport(), &fwd);
	}
	QWidget::mouseMoveEvent(event);
}

void SearchPopup::keyPressEvent(QKeyEvent *event)
{
	if (event->key() == Qt::Key_Escape) {
		hide();
		event->accept();
		return;
	}
	if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
		// Enter: erste sichtbare Zeile auswählen
		if (view_ && view_->model()) {
			for (int i = 0; i < view_->model()->rowCount(); ++i) {
				if (!view_->isRowHidden(i)) {
					if (view_->select_cb)
						view_->select_cb(i);
					break;
				}
			}
		}
		hide();
		event->accept();
		return;
	}
	QWidget::keyPressEvent(event);
}

// ── SearchCombo implementation ────────────────────────────────────────────

SearchCombo::SearchCombo(QWidget *parent)
	: QComboBox(parent)
{
}

void SearchCombo::setSearchPopup(SearchPopup *popup)
{
	search_popup_ = popup;
}

void SearchCombo::showPopup()
{
	if (!search_popup_)
		return;
	// Runde 10: Popup buendig unter der sichtbaren inset-Bar (x/Breite der Bar);
	// die obere Popup-Kante liegt auf der Bar-Unterkante (kein Doppelrand).
	const QRect bar_rect = tb_inset_bar_global_rect(this);
	const QPoint top_left(bar_rect.left(), bar_rect.bottom());
	const int popup_w = bar_rect.width();
	// Höhe: sizeHint des Views, max 300px
	SearchReorderView *view = search_popup_->view();
	int popup_h = 200;
	if (view && view->sizeHint().isValid())
		popup_h = qMin(view->sizeHint().height(), 300);
	else if (view && view->model())
		popup_h = qMin(view->model()->rowCount() * tb_icon_sz(this), 300);

	search_popup_->setGeometry(top_left.x(), top_left.y(), popup_w, popup_h);
	search_popup_->show();
	search_popup_->raise();
	search_popup_->setFocus();
}

void SearchCombo::hidePopup()
{
	blog(LOG_INFO, "[textbox] SearchCombo::hidePopup called");
	if (search_popup_)
		search_popup_->hide();
}

// ── CardListWidget method implementations ──────────────────────────────────

// CardListWidget drag-reorder ENTFERNT — Sortierung nur noch über SearchReorderView.

void CardListWidget::wheelEvent(QWheelEvent *event)
{
	// Der Dock-ScrollArea (OBS-Dock-Wrapper) scrollt den sichtbaren Inhalt —
	// die Liste selbst hat nur einen Mini-Scroll (Johann 28.11: Scroll sprang
	// über die Dock-Bar ans Ende). Wheel immer an die animierte Dock-Bar geben.
	QScrollBar *bar = nullptr;
	// Diag (Johann 01.12): echte List-Geometrie ins Log, damit der max=12-Rätsel lösbar ist.
	blog(LOG_INFO,
		"[textbox] wheelinfo: count=%d row0h=%d listH=%d viewH=%d ownbar=%d",
		count(), count() > 0 ? item(0)->sizeHint().height() : -1, height(),
		viewport()->height(), verticalScrollBar()->maximum());
	// Walk parent chain (standard widget tree)
	QWidget *w = parentWidget();
	while (w) {
		if (auto *sa = qobject_cast<QScrollArea *>(w)) {
			QScrollBar *ab = sa->verticalScrollBar();
			blog(LOG_INFO, "[textbox] wheelanc: %s max=%d widgetH=%d viewH=%d",
				w->metaObject()->className(), ab->maximum(), sa->widget() ? sa->widget()->height() : -1,
				sa->viewport()->height());
			if (ab->maximum() > 0) {
				bar = ab;
				break;
			}
		}
		w = w->parentWidget();
	}
	// Walk viewport chain as well — the QScrollArea viewport() is a child,
	// not a parentWidget ancestor (Johann 01.12: Spezifikation verlangt
	// eine zusätzliche qobject_cast<QScrollArea*> Prüfung auf die
	// viewport-Hierarchie).
	if (!bar) {
		w = viewport();
		while (w) {
			if (auto *sa = qobject_cast<QScrollArea *>(w)) {
				QScrollBar *ab = sa->verticalScrollBar();
				if (ab->maximum() > 0) {
					bar = ab;
					break;
				}
			}
			w = w->parentWidget();
		}
	}
	if (!bar)
		bar = verticalScrollBar();
	if (bar->maximum() == 0) {
		QListWidget::wheelEvent(event); // nichts scrollbar → normal durchreichen
		return;
	}
	const int delta = event->angleDelta().y();
	const QPointF pd = event->pixelDelta();
	const int step = (pd.y() != 0.0) ? static_cast<int>(pd.y()) : (delta / 120) * 60;
	if (delta == 0) {
		QListWidget::wheelEvent(event);
		return;
	}
	// Johann 01.12: ein Wheel-Tick scrollt maximal eine Zeile (Pitch-Cap) —
	// Sprünge von ersten auf letzte Karte kommen von riesigen pixelDelta-Werten.
	int pitch = 40;
	if (count() > 0) {
		QSize sh = item(0)->sizeHint();
		if (sh.height() > 0)
			pitch = sh.height();
	}
	const int capped =
		std::clamp(std::abs(step), 1, pitch) * (step < 0 ? -1 : 1);
	// Kumulierter Target: schnelle Wheel-Bursts ketten an der laufenden
	// Animation weiter (simple glide), statt aus dem Zwischenwert neu zu
	// springen — sonst wirkt jeder Burst als Sprung ans Ende (Johann 28.11).
	const int base = (scroll_anim_ && scroll_anim_->state() == QTimeLine::Running)
	               ? scroll_target_
	               : bar->value();
	const int target = std::clamp(base - capped, bar->minimum(), bar->maximum());
	scroll_target_ = target;
	blog(LOG_INFO,
		"[textbox] wheel: delta=%d pd=%.1f bar=%p min=%d max=%d "
		"start=%d target=%d anim=%d",
		delta, pd.y(), reinterpret_cast<void *>(bar), bar->minimum(),
		bar->maximum(), bar->value(), target,
		(scroll_anim_ && scroll_anim_->state() == QTimeLine::Running) ? 1
									       : 0);
	if (!scroll_anim_) {
		scroll_anim_ = new QTimeLine(240, this);
		scroll_anim_->setFrameRange(0, 100);
		scroll_anim_->setEasingCurve(QEasingCurve::OutCubic);
	}
	if (scroll_anim_->state() == QTimeLine::Running)
		scroll_anim_->stop();
	if (bar->value() == target)
		return;
	const int start_v = bar->value();
	// Vorherige Verbindungen trennen und neue mit aktuellem start_v anlegen
	scroll_anim_->disconnect();
	connect(scroll_anim_, &QTimeLine::frameChanged, this,
		[start_v, target, bar](int frame) {
			const int v = start_v + (target - start_v) * frame / 100;
			bar->setValue(v);
		});
	connect(scroll_anim_, &QTimeLine::finished, this,
		[bar, target]() {
			bar->setValue(target);
		});
	scroll_anim_->start();
	event->accept();
}

#ifdef ENABLE_FRONTEND_API
// Frontend-Event: einmaliger Heal + Template-Reload, sobald die Szenensammlung
// geladen ist (FINISHED_LOADING) bzw. nach einem Wechsel der Szenensammlung.
// KEIN Heal bei Szenenwechsel: der hätte jede neu geöffnete Szene mit allen
// Karten-Quellen gefüllt, gelöschte Quellen zurückgeholt und ausgeblendete
// Items wieder eingeblendet.
void textbox_self_heal_event(obs_frontend_event event, void *data)
{
	auto *dock = static_cast<TextboxDock *>(data);
	switch (event) {
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
		g_frontend_loaded = true;
		if (dock) {
			dock->ensure_card_sources();
			dock->show_startup_warning();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
		// Gesicherte Platzierungen gehören zur alten Sammlung.
		g_removed_placements.clear();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		// Letztes Event mit lebender Frontend-API: offene Änderungen sichern und
		// den Callback jetzt abmelden (im Destruktor wäre die API schon weg ->
		// "Tried to call obs_frontend_remove_event_callback with no callbacks!").
		if (dock) {
			dock->flush_pending_save();
			dock->remove_frontend_callback();
		}
		break;
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		// Beim Start kommt das Event ggf. vor FINISHED_LOADING — dort heilt
		// FINISHED_LOADING einmal; danach nur echte Sammlungswechsel.
		if (g_frontend_loaded && dock)
			dock->ensure_card_sources();
		break;
	default:
		break;
	}
}
#endif

void TextboxDock::ensure_card_sources()
{
	// Spec F2b: Karten-HTML aus Zustand + Vorlagen neu erzeugen und die
	// vorhandenen Browser-Quellen neu laden (inkl. events_listen-Heal). Legt
	// KEINE Quellen an und ändert keine Sichtbarkeit: die Szenensammlung ist die
	// Wahrheit darüber, wo (und ob) eine Karten-Quelle platziert ist.
	for (const auto &card : state_.cards) {
		if (cancel_ && *cancel_)
			break;
		textbox_scene::reload_everywhere(card, state_.settings);
	}
}

TextboxDock::TextboxDock(const std::string &state_path, QWidget *parent) : QFrame(parent), state_path_(state_path)
{
	setObjectName(QStringLiteral("OBSDock"));

	// Johann 01.12: eigener Dock-Scroll-Viewport — OBS liefert keine ScrollArea;
	// ohne diese scrollt das Wheel nur die Mini-Listbar (0..12px) und springt.
	// CappedScrollArea: ohne Kappe würde das in rebuild_rows gesetzte
	// Content-Minimum via QScrollArea::minimumSizeHint ins Dock propagieren
	// und das Dock auf volle Content-Höhe aufblähen (Session 128 Fix).
	dock_scroll_ = new CappedScrollArea(this);
	dock_scroll_->setFrameShape(QFrame::NoFrame);
	dock_scroll_->setWidgetResizable(true);
	dock_scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	// Johann 01.12: sichtbare Scrollbar — nur die Boxen scrollen, Leisten fest.
	dock_scroll_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
	dock_scroll_->verticalScrollBar()->setMaximumWidth(12);
	dock_scroll_->setAccessibleName(QStringLiteral("Dock-Scrollbereich"));

	auto *root_layout = new QVBoxLayout(this);
	root_layout->setContentsMargins(0, 0, 0, 0);
	// Johann 03.12: Root-spacing 0 — der Suchleisten->Karten-Abstand kommt
	// jetzt aus List-Padding+Wrapper (4+4=8); Leiste->Buttons via Bar-Margin 8.
	root_layout->setSpacing(0);
	// Kartenflaeche zwischen Header- und Toolbar-Band (Fuellung + Seitenrahmen
	// malt CardFramePanel in der Card-Flucht). Innenrand 1 bleibt, damit die
	// Karten-Position (Item-Kante Pane-x 12) unveraendert gilt.
	auto *panel = new CardFramePanel(this); // Runde 10: Fuellung+Seitenrahmen in der Card-Flucht
	panel_ = panel;
	panel->setObjectName(QStringLiteral("tbPanel"));
	panel->setAttribute(Qt::WA_StyledBackground, true);
	auto *panel_layout = new QVBoxLayout(panel);
	// Figma Group 1 (SVG): Panel = Kartenflaeche zwischen Header- und Toolbar-Band,
	// nur Seitenrahmen (oben/unten liefern die Baender ihren Rahmen).
	// Runde 13: kein Innenrand — die Liste beginnt an der Dock-Innenkante, der
	// Abstand Dock-Kante -> Karte kommt allein aus kListPadX + Item-Spacing (Ebene 0).
	panel_layout->setContentsMargins(0, 0, 0, 0);
	panel_layout->setSpacing(0);
	dock_scroll_->viewport()->setAutoFillBackground(false);
	panel_layout->addWidget(dock_scroll_);
	root_layout->addWidget(panel, 1);

	auto *content = new QFrame();
	auto *content_layout = new QVBoxLayout(content);
	content_layout->setContentsMargins(0, 0, 0, 0);
	content_layout->setSpacing(8);

	auto *save_timer = new QTimer(content);
	save_timer->setObjectName(QStringLiteral("tbSaveTimer"));
	save_timer->setSingleShot(true);
	save_timer->setInterval(150);
	g_dock_schedulers[this].timer = save_timer;
	connect(save_timer, &QTimer::timeout, this, &TextboxDock::save_state);
	connect(this, &QObject::destroyed, [this]() { g_dock_schedulers.erase(this); });

	/* Live-Folge des OBS-Designs: Palette-Wechsel der Anwendung abfangen. */
	if (qApp)
		qApp->installEventFilter(this);

	/* Icon-Glyphen aus der DLL nach <config>/textbox-studio/icons/ schreiben. */
	if (!state_path_.empty()) {
		const std::filesystem::path icons_dir = std::filesystem::u8path(state_path_).parent_path() / "icons";
		std::string icon_err;
		if (textbox_icons::write_icons(icons_dir, false, &icon_err)) {
			const auto u8 = icons_dir.u8string();
			icon_dir_ = QString::fromUtf8(u8.data(), static_cast<int>(u8.size()));
		} else {
			blog(LOG_WARNING, "[textbox] Icons konnten nicht geschrieben werden: %s", icon_err.c_str());
		}
	}

	/* No custom QSS paints — the OBS theme renders QFrame#OBSDock,
	 * QPushButton, QComboBox, QLineEdit, QListWidget, QGroupBox natively. */

	// Container f??r die Toolbar-Zeile + Statuszeile (unterbindet Theme-Einzel-Border
	// f??r direkte Kind-QWidgets des Dock-Widgets — stattdessen kriegt nur tbTopRow
	// den OBS-Dock-Border ab).
	auto *tbTopRow = new QWidget(this); // Johann 01.12: feste obere Leiste (außerhalb des Scroll-Views)
	tbTopRow->setObjectName(QStringLiteral("tbTopRow"));
	tb_top_row_ = tbTopRow;
	tbTopRow->setAttribute(Qt::WA_StyledBackground, true);

	auto *tb_layout = new QVBoxLayout(tbTopRow);
	// Figma Group 1 (SVG): Header-Band y21..62 (h41), Combos y27 (h29), Rand 6.
	tb_layout->setContentsMargins(tb_metrics::kStripPadX, tb_metrics::kStripPadY, tb_metrics::kStripPadX,
				      tb_metrics::kStripPadY);
	tb_layout->setSpacing(tb_metrics::kGap);

	auto *top_row = new QHBoxLayout();
	top_row->setContentsMargins(0, 0, 0, 0); // Rand kommt aus tb_layout
	top_row->setSpacing(tb_metrics::kGap);
	top_row_ = top_row;

	// Top-Zeile auf einheitliche Button-Höhe wie die ID-Zeile (Johann 27.11: scaling off).
	const int tb_btn_sz = tb_bar_h(this); // Figma Group 1 (SVG): 29

	profil_select_ = new BarAlignedCombo(tbTopRow); // Runde 10: Popup buendig an der Bar
	profil_select_->setFixedHeight(tb_inbar_h(tb_btn_sz)); // Runde 11: Bar 29 = Feld 27 + Rahmen
	profil_select_->setAttribute(Qt::WA_StyledBackground, true);
	profil_select_->setEditable(true);
	profil_select_->setInsertPolicy(QComboBox::NoInsert);
	profil_select_->setMinimumWidth(fontMetrics().averageCharWidth() * 11);
	profil_select_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // Johann 02.12: Combo darf Top-Row nicht ueber den Viewport druecken
	profil_select_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); // Johann 02.12: füllt Top-Row bis Karten-Rand (centered)
	profil_select_->setAccessibleName(QStringLiteral("Schnellprofil-Wahl"));
	profil_select_->setToolTip(
		QStringLiteral("Schnellprofile-Liste (gespeicherte Karten-Sets, nicht Kartenfarben)"));
	// c4: Combo-Text-Vollständigkeit + Popup-Item-Höhe
	profil_select_->setStyleSheet(
		QStringLiteral("QComboBox { padding: 2px 8px; }"
			       "QComboBox QAbstractItemView { padding: 2px; }"
			       "QComboBox QAbstractItemView::item { min-height: %1px; }")
			.arg(fontMetrics().height() + 10));
	if (QCompleter *c = profil_select_->completer()) {
		c->setCaseSensitivity(Qt::CaseInsensitive);
		c->setFilterMode(Qt::MatchContains);
		tb_style_completer_popup(c);
	}
	if (profil_select_->lineEdit()) {
		profil_select_->lineEdit()->setPlaceholderText(QStringLiteral("Schnellprofil suchen…"));
		profil_select_->lineEdit()->setAccessibleName(QStringLiteral("Schnellprofil-Wahl"));
		profil_select_->lineEdit()->setToolTip(
			QStringLiteral("Schnellprofile-Liste (gespeicherte Karten-Sets, nicht Kartenfarben)"));
	}

	// SearchCombo + SearchPopup für Karten-Suche
	card_search_ = new SearchCombo(tbTopRow);
	card_search_->setFixedHeight(tb_inbar_h(tb_btn_sz)); // Runde 11: Bar 29 = Feld 27 + Rahmen
	card_search_->setAttribute(Qt::WA_StyledBackground, true);
	card_search_->setEditable(true);
	card_search_->setInsertPolicy(QComboBox::NoInsert);
	card_search_->setMinimumWidth(fontMetrics().averageCharWidth() * 10);
	card_search_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // Johann 02.12: wie profil_select_
	card_search_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed); // Johann 02.12: füllt Top-Row bis Karten-Rand (centered)
	card_search_->setAccessibleName(QStringLiteral("Karten-Suche"));
	// c4: Combo-Text-Vollständigkeit: Padding anpassen gegen Text-Cut unten.
	card_search_->setStyleSheet(QStringLiteral("QComboBox { padding: 2px 8px; }"));
	if (QCompleter *c = card_search_->completer()) {
		c->setCaseSensitivity(Qt::CaseInsensitive);
		c->setFilterMode(Qt::MatchContains);
		tb_style_completer_popup(c);
	}
	if (card_search_->lineEdit()) {
		card_search_->lineEdit()->setCompleter(nullptr);
	}
	if (card_search_->lineEdit()) {
		card_search_->lineEdit()->setPlaceholderText(QStringLiteral("Karte suchen…"));
		card_search_->lineEdit()->setAccessibleName(QStringLiteral("Karten-Suche"));
	}
	{
		auto *order_view = new SearchReorderView();
		order_view->setUniformItemSizes(true);
		order_view->setSelectionBehavior(QAbstractItemView::SelectRows);
		order_view->setAccessibleName(QStringLiteral("Kartenreihenfolge — Listeneinträge ziehen zum Verschieben"));
		// c4: Auswahlmenü-Texten unten nicht abgeschnitten — Item-Mindesthöhe setzen
		order_view->setStyleSheet(
			QStringLiteral("QListView::item { min-height: %1px; }").arg(fontMetrics().height() + 10));
		// View MUSS dem Combo gesetzt werden, BEVOR er in SearchPopup reparentet wird,
		// damit das Combo-Model-Wiring intakt bleibt.
		card_search_->setView(order_view);
		// SearchPopup erstellen und View hineinsetzen
		search_popup_ = new SearchPopup(tbTopRow);
		search_popup_->setView(order_view);
		card_search_->setSearchPopup(search_popup_);
		// View muss Popup schließen können (für hidePopup)
		order_view->hide_popup_cb = [this]() { card_search_->hidePopup(); };
		// Topmost-Tool-Fenster: wechselt der User in ein anderes Programm, darf
		// das Popup nicht ueber dessen Fenstern stehen bleiben. Kurz verzoegert
		// und erneut geprueft, damit ein Fensterwechsel innerhalb von OBS
		// (z. B. Klick ins Popup selbst) es nicht schliesst.
		connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState st) {
			if (st == Qt::ApplicationActive)
				return;
			QTimer::singleShot(80, this, [this]() {
				if (QGuiApplication::applicationState() != Qt::ApplicationActive)
					hide_search_popup("OBS inactive");
			});
		});
	}

	// Figma Runde 4: Header-Container OHNE eigenen Rahmen; darin ZWEI getrennte
	// gerahmte inset-Bars (tbInsetBar): links Profil-Combo (~148, mit flachem
	// Papierkorb rechts innen), rechts Such-Combo (~234), Gap 8. Die Combos
	// selbst sind randlos (tbInBar) — die Bar ist der Rahmen.
	header_bar_ = new QFrame(tbTopRow);
	header_bar_->setObjectName(QStringLiteral("tbHeaderBar"));
	header_bar_->setAttribute(Qt::WA_StyledBackground, true);
	header_bar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	auto *header_layout = new QHBoxLayout(header_bar_);
	header_layout->setContentsMargins(0, 0, 0, 0);
	header_layout->setSpacing(tb_metrics::kGap);
	auto make_header_inset_bar = [this](QComboBox *combo) {
		auto *bar = new QFrame(header_bar_);
		bar->setProperty("tbInsetBar", true);
		bar->setAttribute(Qt::WA_StyledBackground, true);
		bar->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
		auto *bl = new QHBoxLayout(bar);
		bl->setContentsMargins(0, 0, 0, 0);
		bl->setSpacing(0);
		combo->setParent(bar);
		combo->setProperty("tbInBar", true);
		bl->addWidget(combo, 1);
		return bar;
	};
	// Runde 9: Band an Card-Flucht (12..402) -> Profil ~148, Gap 7, Suche ~223.
	header_layout->addWidget(make_header_inset_bar(profil_select_), tb_metrics::kHeaderProfStretch);
	header_layout->addWidget(make_header_inset_bar(card_search_), tb_metrics::kHeaderSearchStretch);
	top_row->addWidget(header_bar_, 1);
	{
		const int sz = tb_inbar_h(tb_bar_h(this)); // Runde 11: so hoch wie die Combo in der Bar
		// Overlay: Papierkorb liegt rechtsbuendig IN der Profil-Combo-Flaeche
		// (vor dem Dropdown-Pfeil); Position per Resize-Event der Combo.
		profil_del_btn_ = new IconSquareButton(sz, profil_select_);
	}
	profil_del_btn_->setAttribute(Qt::WA_StyledBackground, true);
	profil_del_btn_->setObjectName(QStringLiteral("tbProfilDelBtn"));
	profil_del_btn_->setIcon(palette_icon("trash.svg"));
	profil_del_btn_->setIconSize(QSize(18, 18));
	profil_del_btn_->setToolTip(QStringLiteral("Gewähltes Schnell-Profil löschen"));
	profil_del_btn_->setAccessibleName(QStringLiteral("Gewähltes Schnell-Profil löschen"));
	profil_del_btn_->setEnabled(false);
	profil_del_btn_->setProperty("class", "iconbtn");
	profil_del_btn_->setProperty("tbDanger", true);
	profil_del_btn_->setProperty("tbChip", true);
	profil_del_btn_->setProperty("tbFlat", true); // Figma Group 1 (SVG): Glyphe IN der Combo, ohne Chip-Rahmen
	profil_del_btn_->raise();
	profil_select_->installEventFilter(this);

	tb_layout->addLayout(top_row);

	// Statuszeile innerhalb des tbTopRow-Containers (unter der Toolbar).
	dock_status_lbl_ = new QLabel(tbTopRow);
	dock_status_lbl_->setAttribute(Qt::WA_StyledBackground, true);
	dock_status_lbl_->setObjectName(QStringLiteral("tbDockStatus"));
	dock_status_lbl_->setContentsMargins(4, 0, 4, 0);
	dock_status_lbl_->setWordWrap(true);
	dock_status_lbl_->setMinimumHeight(dock_status_lbl_->fontMetrics().lineSpacing() + 4);
	dock_status_lbl_->setVisible(false);
	{
		const int sz = tb_icon_sz(this);
		dock_status_close_ = new IconSquareButton(sz, tbTopRow);
	}
	dock_status_close_->setAttribute(Qt::WA_StyledBackground, true);
	dock_status_close_->setObjectName(QStringLiteral("tbDockStatusClose"));
	dock_status_close_->setIcon(palette_icon("close.svg"));
	dock_status_close_->setIconSize(QSize(12, 12));
	dock_status_close_->setToolTip(QStringLiteral("Meldung schlie??en"));
	dock_status_close_->setAccessibleName(QStringLiteral("Meldung schlie??en"));
	dock_status_close_->setProperty("tbFlat", true); // Figma Runde 3: randlose Glyphe
	dock_status_close_->setVisible(false);
	connect(dock_status_close_, &QPushButton::clicked, this, [this]() {
		if (dock_status_lbl_)
			dock_status_lbl_->setVisible(false);
		if (dock_status_close_)
			dock_status_close_->setVisible(false);
		if (dock_status_timer_)
			dock_status_timer_->stop();
	});

	auto *status_row = new QHBoxLayout();
	status_row->setContentsMargins(0, 0, 0, 0); // Rand kommt aus tb_layout
	status_row->setSpacing(tb_metrics::kGap);
	status_row->addWidget(dock_status_lbl_, 1);
	status_row->addWidget(dock_status_close_, 0);
	tb_layout->addLayout(status_row);

	// Johann 01.12: obere Leiste fest über dem Scroll-View (nicht mitscrollend).
	// Runde 12: Band ueber die volle Dock-Breite (SVG x1..404) — Anker-Layout ohne
	// Seitenrand, das Band fuellt das contentsRect des Docks.
	top_anchor_ = new QHBoxLayout();
	top_anchor_->setContentsMargins(0, 0, 0, 0);
	top_anchor_->setSpacing(0);
	top_anchor_->addWidget(tbTopRow);
	root_layout->insertLayout(0, top_anchor_);

	tbCardList_ = new CardListWidget(content);
	tbCardList_->setAttribute(Qt::WA_StyledBackground, true);
	tbCardList_->setFrameShape(QFrame::NoFrame);
	tbCardList_->setDragDropMode(QAbstractItemView::NoDragDrop);
	tbCardList_->setSelectionMode(QAbstractItemView::SingleSelection);
	tbCardList_->setFocusPolicy(Qt::StrongFocus);
	tbCardList_->setUniformItemSizes(false);
	tbCardList_->setSpacing(tb_metrics::kListItemSpacing); // Johann 03.12: QListView::setItemWrapper randet jedes Karten-Widget mit +spacing (Qt ItemWidgetWrapper) — sichtbare Kartenlücke = 2*spacing = 8 wie Boxen-Abstand
	tbCardList_->setContentsMargins(0, 0, 0, 0);
	// Style-Default-Viewport-Margins (4,2) weg: sonst extra Luft über der ID-Zeile (Johann 27.11).
	tbCardList_->set_viewport_margins(0, 0, 0, 0);
	// Johann 02.12: Theme-QSS gab QListView padding 6 links / 2 rechts -> Karten
	// asymmetrisch. Eigene Scoped-QSS erzwingt 6/6: Karten-Hintergrund
	// 1562..1896 im Viewport 1556..1902 = centered, Rand symmetrisch.
	// Figma Group 1: Karte x=6 / y=69 im Panel (x=1 / y=63) — oben Padding + Wrapper-Rand = kCardPad.
	// Runde 13: Ebene 0 — Dock-Innenkante/Band -> Karte = Padding + Item-Spacing = kSpaceDock.
	tbCardList_->setStyleSheet(
		QStringLiteral("#OBSDock QListView#tbCardList { padding-left: %1px; padding-right: %1px; padding-top: %2px;"
			       " padding-bottom: %3px; }")
			.arg(tb_metrics::kListPadX)
			.arg(tb_metrics::kListPadTop)
			.arg(tb_metrics::kListPadBottom)); // Runde 13: sonst Theme-padding-bottom 2 -> unten 10 statt 8
	tbCardList_->setObjectName(QStringLiteral("tbCardList"));
	// Eigene Mini-Scrollbar weg: scrollen läuft über die Dock-ScrollArea (Johann 28.11).
	tbCardList_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

	auto reorder_cards = [this](const std::string &id, int target_row) {
		// Karte mit id von ihrem aktuellen Index nach target_row verschieben
		const int sz = static_cast<int>(state_.cards.size());
		if (sz < 2)
			return;
		target_row = std::clamp(target_row, 0, sz - 1);
		int src = -1;
		for (int i = 0; i < sz; ++i) {
			if (state_.cards[i].id == id) {
				src = i;
				break;
			}
		}
		if (src < 0)
			return;
		if (src == target_row)
			return;
		TextboxCard card = std::move(state_.cards[src]);
			state_.cards.erase(state_.cards.begin() + src);
			// Zielreihe ist eine Zeile im sichtbaren Modell: das Item soll am
			// Drop-Ziel landen -> direkt an target_row einfügen (kein Dekrement).
			state_.cards.insert(state_.cards.begin() + target_row, std::move(card));
			// Live-Feedback während des Drags: Popup-Zeilen inplace umbauen
			// (setItemText statt clear()+rebuild — sonst ~Sekunden pro Hover,
			// weil jedes Reorder die ganze Liste + das Popup neu baut).
			if (card_search_) {
				// Fix 1: Suchtext sichern vor Modell-Manipulation — der
				// Drag-Index des Users darf den Query nicht überschreiben.
				const QString saved_search = card_search_->lineEdit()
					? card_search_->lineEdit()->text() : QString();
				const QSignalBlocker blocker(card_search_);
				for (int i = 0; i < static_cast<int>(state_.cards.size()); ++i) {
					if (i < card_search_->count()) {
						const QString id_q = QString::fromUtf8(state_.cards[i].id.c_str());
						card_search_->setItemText(i, card_search_label(id_q,
						                               QString::fromUtf8(state_.cards[i].zeile3.c_str())));
						// UserRole muss mitziehen, sonst greift der Drag beim
						// zweiten Move die alte ID der Zeile (Kaskaden-Reorder).
						card_search_->setItemData(i, id_q, Qt::UserRole);
					}
				}
				// Fix 1: currentIndex zurücksetzen und Suchtext wiederherstellen
				if (card_search_->lineEdit() && !saved_search.isEmpty()) {
					card_search_->setCurrentIndex(-1);
					card_search_->lineEdit()->setText(saved_search);
				}
				// setRowHidden-Flags haften an Zeilenpositionen, Texte/IDs sind
				// gerade gewandert -> Filter auf die neuen Inhalte neu anwenden.
				apply_search_filter();
			}
		};
	// SearchReorderView reorder_cb jetzt setzen
	if (auto *ov = static_cast<SearchReorderView *>(card_search_->view())) {
		ov->reorder_cb = reorder_cards;
		// Release nach Drag: jetzt erst speichern + Kartenliste neu bauen.
		ov->end_cb = [this]() {
			const QString saved_search = card_search_ && card_search_->lineEdit()
				? card_search_->lineEdit()->text() : QString();
			save_state();
			tbCardList_->clear();
			for (const auto &card : state_.cards)
				create_row_item(card);
			update_card_list_height();
			if (card_search_ && card_search_->lineEdit() && !saved_search.isEmpty()) {
				const QSignalBlocker blocker(card_search_);
				card_search_->setCurrentIndex(-1);
				card_search_->lineEdit()->setText(saved_search);
			}
			apply_search_filter();
		};
		// select_cb: Klick auf eine Zeile (nicht Handle) → Auswahl
		// Die gleiche Logik wie der activated-Lambda unten, nur direkt.
		ov->select_cb = [this](int row) {
			// Kopie der activated-Logik von ~1357
			if (row < 0)
				return;
			const QString id_q = card_search_->itemData(row).toString();
			if (!id_q.isEmpty())
				flash_row(id_q.toUtf8().toStdString());
			card_search_->setCurrentIndex(row);
		};
	}
	if (card_search_->lineEdit()) {
		QObject::connect(card_search_->lineEdit(), &QLineEdit::textEdited, card_search_, [this](const QString &) {
			apply_search_filter();
			card_search_->showPopup();
		});
	}

	content_layout->addWidget(tbCardList_, 1);

	auto *bottom_toolbar = new QHBoxLayout();
	// Figma Group 1 (SVG): Toolbar-Band h41, Chips h29; Runde 9: Band an Card-Flucht, „+" x18, Zahnrad endet x396.
	bottom_toolbar->setContentsMargins(tb_metrics::kBottomPadL, tb_metrics::kStripPadY, tb_metrics::kBottomPadR,
					   tb_metrics::kStripPadY);
	bottom_toolbar->setSpacing(tb_metrics::kGap);

	auto make_tool_btn = [this, content](const QString &obj_name, const char *icon_name,
						 const QString &tooltip) -> QPushButton * {
		auto *btn = new IconSquareButton(tb_bar_h(this), content); // Figma Group 1 (SVG): Footer-Chips 29x29
		btn->setObjectName(obj_name);
		btn->setIcon(palette_icon(icon_name));
		btn->setIconSize(QSize(18, 18));
		btn->setToolTip(tooltip);
		btn->setAccessibleName(tooltip);
		btn->setProperty("class", "iconbtn");
		return btn;
	};

	auto *tool_add = make_tool_btn(QStringLiteral("tbToolAdd"), "plus.svg", QStringLiteral("Neue Karte"));
	// Kompakter Button für einstufiges Rückgängig (Undo)
	auto *tool_undo = new QPushButton(QStringLiteral("↶ Rückgängig"), content);
	tool_undo->setObjectName(QStringLiteral("tbToolUndo"));
	// Johann 01.12: gleiche Höhe wie alle Inputs/Buttons. Guard: die QSS-min/max-height
	// (Chip-Regel) setzte live max 22 < min 29 — QLayout zentrierte den Chip dann
	// 3 px tiefer als „+"/Import/Zahnrad (beruehrte die Band-Unterkante).
	new FixedHeightGuard(tool_undo, tb_bar_h(this));
	tool_undo->setMinimumWidth(tb_metrics::kUndoW); // Figma Group 1 (SVG): 90 breit
	tool_undo->setToolTip(QStringLiteral("Letzte destruktive Aktion rückgängig machen (Strg+Z)"));
	tool_undo->setEnabled(state_.undo_available_);
	g_dock_schedulers[this].undo_btn = tool_undo;

	auto *tool_import = make_tool_btn(QStringLiteral("tbToolImport"), "download.svg",
					  QStringLiteral("AI-Import / Datei-Import (CSV, XLSX, ZIP, Google)"));
	/* 1.2.70: Zahnrad öffnet direkt das Einstellungen-Fenster (kein QMenu mehr);
	 * Schnell-Profile, Vorlagen und Backup/Restore liegen dort als Tabs. */
	auto *tool_settings = make_tool_btn(QStringLiteral("tbToolSettings"), "cogs.svg",
					    QStringLiteral("Einstellungen (Vorlagen, Farbprofile, Schnell-Profile, Backup)"));

	// Figma Runde 5 (Pixel-Messung): ALLE Footer-Elemente sind gerahmte inset-
	// Chips (Radius 6) direkt auf dem Panel-Grund — keine gemeinsame Footer-Bar.
	tool_add->setProperty("tbChip", true);
	tool_undo->setProperty("tbChip", true);
	tool_import->setProperty("tbChip", true);
	tool_settings->setProperty("tbChip", true);
	bottom_toolbar->addWidget(tool_add);
	bottom_toolbar->addWidget(tool_undo);
	bottom_toolbar->addStretch(1); // Johann 02.12: Import/Settings rechtsbuendig, Add/Undo links -> Rand symmetrisch
	bottom_toolbar->addWidget(tool_import);
	bottom_toolbar->addSpacing(tb_metrics::kBottomRightGap - tb_metrics::kGap); // Figma: Import->Zahnrad Gap 9
	bottom_toolbar->addWidget(tool_settings);
	// Johann 01.12: untere Leiste fest unter dem Scroll-View (nicht mitscrollend).
	auto *bottom_bar = new QWidget(this);
	bottom_bar->setObjectName(QStringLiteral("tbBottomBar"));
	bottom_bar->setAttribute(Qt::WA_StyledBackground, true);
	bottom_bar->setLayout(bottom_toolbar);
	// Figma Group 1 (SVG): Toolbar-Band mit eigenem Rahmen unter dem Panel.
	// Runde 12: wie das Header-Band ueber die volle Dock-Breite (SVG x1..404.5).
	bottom_anchor_ = new QHBoxLayout();
	bottom_anchor_->setContentsMargins(0, 0, 0, 0);
	bottom_anchor_->setSpacing(0);
	bottom_anchor_->addWidget(bottom_bar);
	root_layout->addLayout(bottom_anchor_);

	// Gemeinsamer Handler für den Undo-Button und das Tastenkürzel Strg+Z
	auto perform_undo = [this, tool_undo]() {
		if (!state_.undo_available_)
			return;
		// Seit der Aktion unabhängig weiterbearbeitet (Debounce evtl. noch offen):
		// Undo verfällt, statt diese Bearbeitung mit zurückzudrehen.
		if (state_.undo_invalidate_if_stale()) {
			tool_undo->setEnabled(false);
			set_dock_status(QStringLiteral("Rückgängig nicht mehr möglich: seitdem wurde weiter bearbeitet"),
					true);
			return;
		}
		std::vector<std::string> prev_ids;
		prev_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			prev_ids.push_back(c.id);

		// Stellt Karten, Einstellungen und Profile her (next_id läuft nie zurück).
		if (!state_.undo_apply())
			return;
		// IMP-S: Undo stellt Karten-Daten wieder her — die Karten-HTMLs wurden
		// beim Leeren gelöscht bzw. weggepruned. Alle wiederhergestellten Karten
		// als dirty markieren, damit save_state() die HTMLs neu schreibt.
		for (const auto &c : state_.cards)
			mark_card_dirty_and_schedule(this, c.id);
		save_state();
		rebuild_rows_keep_scroll(); // kein Sprung ans Listenende nach Undo
		sync_all_cards_live(prev_ids);
		// IMP-L5: Undo kann Karten wieder entfernen — deren Karten-HTML wäre
		// sonst ein Orphan in cards/. Nach dem Sync dieselben Orphan-Reste
		// wegwerfen wie beim Startup-Prune.
		std::vector<std::string> live_ids;
		live_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			live_ids.push_back(c.id);
		textbox_html::prune_orphan_card_html(live_ids);
		tool_undo->setEnabled(false);
		set_dock_status(QStringLiteral("Vorheriger Zustand wiederhergestellt"), false);
	};

	auto *undo_shortcut = new QShortcut(QKeySequence::Undo, this);
	/* Nur wenn der Fokus im Dock liegt: der Default (WindowShortcut) kollidierte
	 * mit OBS' eigenem Strg+Z (Bearbeiten > Rueckgaengig) im Hauptfenster —
	 * mehrdeutiger Shortcut, keiner der beiden feuerte. */
	undo_shortcut->setContext(Qt::WidgetWithChildrenShortcut);
	connect(tool_undo, &QPushButton::clicked, this, perform_undo);
	connect(undo_shortcut, &QShortcut::activated, this, perform_undo);

	connect(tool_add, &QPushButton::clicked, this, &TextboxDock::on_add_card);
	connect(tool_import, &QPushButton::clicked, this, &TextboxDock::on_open_import_dialog);
	connect(tool_settings, &QPushButton::clicked, this, &TextboxDock::on_open_settings_dialog);

	connect(profil_select_, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
		if (idx <= 0)
			return;
		const QString prof_name = profil_select_->itemData(idx).toString();
		if (!prof_name.isEmpty())
			apply_quick_profile(prof_name.toUtf8().toStdString());
	});
	if (profil_select_->lineEdit()) {
		connect(profil_select_->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
			const QString query = profil_select_->currentText().trimmed();
			if (query.isEmpty() || query == QStringLiteral("(keines)"))
				return;
			for (const auto &qp : state_.quick_profiles) {
				if (QString::fromUtf8(qp.name.c_str()).compare(query, Qt::CaseInsensitive) == 0) {
					apply_quick_profile(qp.name);
					return;
				}
			}
		});
	}

	sync_profil_del_state();
	connect(profil_select_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
		[this](int) { sync_profil_del_state(); });
	connect(profil_del_btn_, &QPushButton::clicked, this, [this]() {
		const int idx = profil_select_->currentIndex();
		if (idx <= 0 || idx >= profil_select_->count())
			return;
		const QString prof_name = profil_select_->itemData(idx).toString();
		if (prof_name.isEmpty())
			return;
		if (state_.remove_quick_profile(static_cast<std::size_t>(idx) - 1)) {
			if (state_.active_profile == prof_name.toUtf8().toStdString())
				state_.active_profile.clear();
			save_state();
			refresh_top_row();
			const QString msg = QStringLiteral("Schnell-Profil gelöscht: %1").arg(prof_name);
			set_dock_status(msg, false);
		}
	});

	connect(card_search_, QOverload<int>::of(&QComboBox::activated), this, [this](int idx) {
		if (idx < 0)
			return;
		const QString id_q = card_search_->itemData(idx).toString();
		if (!id_q.isEmpty())
			flash_row(id_q.toUtf8().toStdString());
	});
	if (card_search_->lineEdit()) {
		connect(card_search_->lineEdit(), &QLineEdit::returnPressed, this, [this]() {
			const QString query = card_search_->currentText().trimmed();
			if (query.isEmpty())
				return;
			int match_idx = -1;
			for (int i = 0; i < card_search_->count(); ++i) {
				if (card_search_->itemData(i).toString().compare(query, Qt::CaseInsensitive) == 0 ||
				    card_search_->itemText(i).compare(query, Qt::CaseInsensitive) == 0) {
					match_idx = i;
					break;
				}
			}
			if (match_idx < 0) {
				for (int i = 0; i < card_search_->count(); ++i) {
					if (card_search_->itemText(i).contains(query, Qt::CaseInsensitive)) {
						match_idx = i;
						break;
					}
				}
			}
			if (match_idx >= 0) {
				const QString id_q = card_search_->itemData(match_idx).toString();
				flash_row(id_q.toUtf8().toStdString());
			} else {
				// IMP-O: ohne Treffer war bisher kein Feedback sichtbar —
				// der alte Statusblinker blieb stehen.
				set_dock_status(QStringLiteral("Keine Karte gefunden für „%1“").arg(query), true);
			}
		});
	}

	bool file_exists = false;
	std::uintmax_t file_size = 0;
	if (!state_path_.empty()) {
		std::error_code ec;
		file_exists = std::filesystem::exists(std::filesystem::u8path(state_path_), ec);
		if (file_exists) {
			file_size = std::filesystem::file_size(std::filesystem::u8path(state_path_), ec);
			if (ec)
				file_size = 0;
		}
	}

	const std::string err = state_.load(state_path_);
	blog(LOG_INFO, "[textbox] Zustand geladen (%zu Karten, Datei: %s)", state_.cards.size(), state_path_.c_str());

	// Beschädigte Datei (Ladefehler) oder 0 Karten aus einer nicht-leeren Datei
	// ohne gültige "cards"-Liste: Datei unverändert als .corrupt-<Zeit> sichern
	// (der folgende Speichervorgang würde sie sonst überschreiben) und die
	// rotierte Vorversion (.bak) laden, falls sie Karten enthält. Bei 0 Karten
	// läuft KEIN Orphan-Prune — mit leerer ID-Liste hätte er sämtliche
	// Karten-HTMLs gelöscht.
	bool cards_array_missing = false;
	if (err.empty() && file_exists && file_size > 0 && state_.cards.empty()) {
		std::ifstream in(std::filesystem::u8path(state_path_), std::ios::binary);
		const std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		const nlohmann::json root = nlohmann::json::parse(content, nullptr, false);
		cards_array_missing = root.is_discarded() || !root.is_object() || !root.contains("cards") ||
				      !root["cards"].is_array();
	}
	const bool load_suspect = !err.empty() || cards_array_missing;
	const bool skip_prune = load_suspect || (file_exists && file_size > 0 && state_.cards.empty());
	QString corrupt_copy;
	if (load_suspect && !state_path_.empty()) {
		const std::string stamp =
			QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")).toStdString();
		const std::string dst = state_path_ + ".corrupt-" + stamp;
		std::error_code ec;
		std::filesystem::copy_file(std::filesystem::u8path(state_path_), std::filesystem::u8path(dst),
					   std::filesystem::copy_options::overwrite_existing, ec);
		if (ec) {
			blog(LOG_WARNING, "[textbox] Beschädigten Zustand sichern fehlgeschlagen (%s): %s", dst.c_str(),
			     ec.message().c_str());
		} else {
			corrupt_copy = QString::fromUtf8(std::filesystem::u8path(dst).filename().u8string().c_str());
			blog(LOG_WARNING, "[textbox] Zustand nicht lesbar (%s) — Datei gesichert als %s",
			     err.empty() ? "keine Kartenliste" : err.c_str(), dst.c_str());
		}
	}

	bool recovered_from_bak = false;
	if (load_suspect && !state_path_.empty()) {
		TextboxState bak;
		const std::string bak_err = bak.load(state_path_ + ".bak");
		if (bak_err.empty() && !bak.cards.empty()) {
			state_ = std::move(bak);
			recovered_from_bak = true;
			blog(LOG_WARNING, "[textbox] Vorversion aus %s.bak geladen (%zu Karten)", state_path_.c_str(),
			     state_.cards.size());
		}
	}

	if (!skip_prune) {
		// Reste gelöschter Karten aufräumen, damit cards/ nicht mit Orphan-HTML vollläuft.
		std::vector<std::string> live_ids;
		live_ids.reserve(state_.cards.size());
		for (const auto &c : state_.cards)
			live_ids.push_back(c.id);
		const std::size_t pruned = textbox_html::prune_orphan_card_html(live_ids);
		if (pruned > 0)
			blog(LOG_INFO, "[textbox] %zu Orphan-Karten-HTML gelöscht", pruned);
	} else {
		blog(LOG_WARNING, "[textbox] Orphan-Prune übersprungen (Zustand nicht zuverlässig geladen)");
	}

	const QString corrupt_note = corrupt_copy.isEmpty()
					     ? QStringLiteral("Sicherung fehlgeschlagen")
					     : QStringLiteral("gesichert als %1").arg(corrupt_copy);
	if (recovered_from_bak) {
		// Hauptdatei sofort wieder gültig machen (die beschädigte liegt als
		// .corrupt-<Zeit> daneben; .bak wird dabei nicht rotiert, da die
		// Vorgängerdatei kein gültiges JSON ist).
		save_state();
		startup_warning_ = QStringLiteral("Warnung: textbox-state.json war beschädigt (%1) — Vorversion aus "
					       "textbox-state.json.bak geladen")
					.arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (!err.empty()) {
		for (int i = 0; i < kDefaultCardCount; ++i) {
			state_.cards.push_back(make_default_card(static_cast<std::size_t>(i)));
		}
		state_.next_id = kDefaultCardCount + 1;
		startup_warning_ = QStringLiteral("Warnung: textbox-state.json war beschädigt (%1)").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (load_suspect) {
		startup_warning_ = QStringLiteral("Warnung: textbox-state.json enthielt keine Karten (%1)").arg(corrupt_note);
		set_dock_status(startup_warning_, true);
	} else if (!file_exists) {
		for (int i = 0; i < kDefaultCardCount; ++i) {
			state_.add_card();
		}
		save_state();
	}

	/* Standardprofile einmalig in state_.color_profiles materialisieren. */
	if (!state_.profiles_seeded) {
		for (const auto &bp : textbox_profiles()) {
			bool present = false;
			for (const auto &cp : state_.color_profiles) {
				if (cp.name == bp.name) {
					present = true;
					break;
				}
			}
			if (!present)
				state_.color_profiles.push_back(bp);
		}
		state_.profiles_seeded = true;
		save_state();
	} else if (state_.color_profiles.empty()) {
		// IMP-N: seeded, aber Liste leer (alle Profile gelöscht) -> Defaults
		// nachsaaten; sonst wäre das Profil-Combo dauerhaft leer und die
		// Profilfunktion tot. seed-Flag bleibt true (einzelne gelöschte
		// Profiles kommen bewusst nicht zurück).
		textbox_ensure_profiles_available(state_.color_profiles);
		save_state();
		set_dock_status(QStringLiteral("Standardprofile nachgesät"), false);
	}
	// IMP-N: dangling Profilreferenzen (profil/active_profile zeigen auf
	// einen gelöschten Namen) beim Start bereinigen.
	reconcile_profiles_after_delete(state_);

	rebuild_rows();

	tb_event_log(tb_event_log_dir_from_state_path(state_path_), "Dock geöffnet/registriert");

	// Spec F2b: Der Start-Reload (Karten-HTML aus Zustand + Vorlagen neu erzeugen,
	// Browser-Dokumente neu laden) läuft in ensure_card_sources() bei
	// OBS_FRONTEND_EVENT_FINISHED_LOADING — hier im Konstruktor existiert die
	// Szenensammlung noch nicht (jeder Reload fand 0 Browser-Quellen).

	// Self-healing via Frontend-Event (Szenen nach Dock-Aufbau laden).
#ifdef ENABLE_FRONTEND_API
	obs_frontend_add_event_callback(&textbox_self_heal_event, this);
	frontend_cb_added_ = true;
#endif

	setMinimumSize(360, 240);

	// Content in den Scroll-Viewport einhängen (nachdem er vollständig aufgebaut ist).
	dock_scroll_->setWidget(content);
}

void TextboxDock::refreshTheme()
{
	/* Kein plugin-eigenes Theme: das Design kommt ausschliesslich aus den
	 * OBS-Einstellungen. Controls in tbCardList erreicht das OBS-QSS nicht
	 * vollstaendig, daher ein scoped Stylesheet, dessen Farben komplett aus
	 * der aktuellen OBS-Palette abgeleitet werden (bei jedem Wechsel neu). */
	const QPalette pal = tb_palette::current();
	setStyleSheet(tb_palette::dock_qss(tb_bar_h(this), pal));
	/* Header-/Toolbar-Band: band_bg als EIGENES Widget-QSS — schlaegt die geerbte
	 * OBS-Widget-Fuellung (sonst live #464B59 statt SVG-Band #323540). */
	{
		const QString band = tb_palette::band_qss(pal);
		if (auto *row = findChild<QWidget *>(QStringLiteral("tbTopRow")))
			row->setStyleSheet(band);
		if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar")))
			bar->setStyleSheet(band);
	}
	/* Karten-Suche-Sortier-Popup (Qt::Tool-Fenster) erbt das Dock-QSS live nicht —
	 * Dock-Rollen (card_bg/chip_border/item_fg) als eigenes Widget-QSS. */
	if (search_popup_)
		search_popup_->setStyleSheet(tb_palette::search_popup_qss(pal));
	/* Rebuild row items to refresh icons on buttons */
	rebuild_rows();
	/* Parentlose Completer-Popups (Header-Combos, Karten-Felder) erben das neue
	 * Dock-QSS nicht — Popup-Rollen aus der aktuellen Palette neu setzen. */
	for (QCompleter *c : findChildren<QCompleter *>())
		tb_style_completer_popup(c);
	/* Johann 02.12: OBS setzt die App-Schrift erst nach Dock-Konstruktion —
	 * feste Größen hier mit dem Theme-Font neu anwenden, damit Buttons,
	 * Combos und Felder exakt gleich groß bleiben (tb_icon_sz ist die einzige Quelle). */
	const int sz = tb_bar_h(this); // Figma Group 1 (SVG): 29
	if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar"))) {
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolAdd")))
			b->setFixedSize(sz, sz);
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolImport")))
			b->setFixedSize(sz, sz);
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolSettings")))
			b->setFixedSize(sz, sz);
		if (auto *u = bar->findChild<QPushButton *>(QStringLiteral("tbToolUndo"))) {
			if (auto *g = u->findChild<QObject *>(QStringLiteral("tbFixedHeightGuard"), Qt::FindDirectChildrenOnly))
				static_cast<FixedHeightGuard *>(g)->set_height(u, sz);
			else
				u->setFixedHeight(sz);
		}
	}
	if (auto *row = findChild<QWidget *>(QStringLiteral("tbTopRow"))) {
		if (profil_select_)
			profil_select_->setFixedHeight(tb_inbar_h(sz)); // Runde 11: Bar 29 = Feld 27 + Rahmen
		if (card_search_)
			card_search_->setFixedHeight(tb_inbar_h(sz));
		(void)row;
	}
	if (dock_status_close_)
		dock_status_close_->setFixedSize(sz, sz);
	if (profil_del_btn_)
		profil_del_btn_->setFixedSize(tb_inbar_h(sz), tb_inbar_h(sz));
	/* Johann 02.12: alle Icon-Buttons/Karten auf die PTZ-Formel-Groesse am
	 * aktuell gebpolishten Font bringen (showEvent-Pfad, Idempotenz uber m_icon_sz_applied). */
	refresh_icon_sizes();
	/* Palette-Wechsel zur Laufzeit: statische Icons (ausserhalb der Karten-Rows)
	 * neu setzen (Icons faerben sich beim Zeichnen in der Palette-Farbe). */
	if (auto *bar = findChild<QWidget *>(QStringLiteral("tbBottomBar"))) {
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolAdd")))
			b->setIcon(palette_icon("plus.svg"));
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolImport")))
			b->setIcon(palette_icon("download.svg"));
		if (auto *b = bar->findChild<QPushButton *>(QStringLiteral("tbToolSettings")))
			b->setIcon(palette_icon("cogs.svg"));
	}
	if (dock_status_close_)
		dock_status_close_->setIcon(palette_icon("close.svg"));
	if (profil_del_btn_)
		profil_del_btn_->setIcon(palette_icon("trash.svg"));
	/* Dialoge (Parent = OBS-Main-Window) erben die Palette nativ — nur neu zeichnen. */
	for (QWidget *w : QApplication::topLevelWidgets()) {
		if (!w || !w->isVisible() || !w->property("tbPluginDialog").toBool())
			continue;
		w->update();
		for (QWidget *c : w->findChildren<QWidget *>())
			c->update();
	}
	update();
	/* Design-Name aus der OBS-User-Config (Erscheinungsbild), sonst hell/dark
	 * aus der Lichtheit der Palette-Window-Farbe. */
	QString design;
#ifdef ENABLE_FRONTEND_API
	if (config_t *cfg = obs_frontend_get_user_config()) {
		if (const char *id = config_get_string(cfg, "Appearance", "Theme"))
			design = QString::fromUtf8(id);
	}
#endif
	if (design.isEmpty())
		design = QString::fromLatin1(tb_palette::design_name(pal));
	blog(LOG_INFO, "[textbox] Theme refresh (%s)", design.toUtf8().constData());
}

void TextboxDock::schedule_palette_refresh()
{
	/* OBS-Theme-Event und ApplicationPaletteChange kommen beim Wechsel
	 * zusammen — zu EINEM Refresh im naechsten Event-Loop buendeln. */
	if (palette_refresh_pending_)
		return;
	palette_refresh_pending_ = true;
	QTimer::singleShot(0, this, [this]() {
		palette_refresh_pending_ = false;
		refreshTheme();
	});
}

bool TextboxDock::eventFilter(QObject *watched, QEvent *event)
{
	/* OBS setzt beim Design-Wechsel (Einstellungen -> Erscheinungsbild) die
	 * QApplication-Palette live; darauf ohne Neustart neu einfaerben. */
	if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange)
		schedule_palette_refresh();
	// Dock-Fenster (OBS-Hauptfenster oder schwebendes Dock) bewegt: Popup zu.
	if (event->type() == QEvent::Move && search_popup_ && search_popup_->isVisible() && watched == window())
		hide_search_popup("window moved");
	if (watched == profil_select_ && profil_select_ &&
	    (event->type() == QEvent::Resize || event->type() == QEvent::Show))
		position_profil_del_btn();
	return QFrame::eventFilter(watched, event);
}


TextboxDock::~TextboxDock()
{
	if (qApp)
		qApp->removeEventFilter(this);
	// Normalfall: bei OBS_FRONTEND_EVENT_EXIT schon abgemeldet (No-Op).
	remove_frontend_callback();
	// Offene Debounce-Änderungen speichern, BEVOR cancel_ gesetzt wird
	// (save_state() bricht bei gesetztem cancel_ ab).
	flush_pending_save();
	// Kooperatives Abbruch-Flag vor sämtlichen weiteren Aufräumarbeiten setzen.
	if (cancel_)
		cancel_->store(true);
	if (import_job_cancel_)
		import_job_cancel_->store(true);
	auto it = g_dock_schedulers.find(this);
	if (it != g_dock_schedulers.end()) {
		if (it->second.timer && it->second.timer->isActive())
			it->second.timer->stop();
		g_dock_schedulers.erase(it);
	}
	// Karten-Quellen bleiben bewusst erhalten (siehe plugin-main.cpp: Browser-
	// Quellen gehören zur Szenensammlung, Entfernen wäre Data-Loss).
}

TextboxCard *TextboxDock::find_card_mut(const std::string &id)
{
	for (auto &c : state_.cards) {
		if (c.id == id)
			return &c;
	}
	return nullptr;
}

QIcon TextboxDock::palette_icon(const char *name) const
{
	if (icon_dir_.isEmpty())
		return QIcon();
	/* Mitgelieferte SVG-Glyphen werden beim Zeichnen in der Palette-Farbe
	 * (ButtonText, bzw. Disabled-ButtonText) eingefaerbt — folgt damit live
	 * dem in OBS gewaehlten Design. */
	return tb_palette::tinted_icon(icon_dir_ + QLatin1Char('/') + QLatin1String(name));
}

QListWidgetItem *TextboxDock::create_row_item(const TextboxCard &card)
{
	const int btn_sz = tb_bar_h(this); // Figma Group 1 (SVG): Chips/Felder 29
	const int fh = tb_bar_h(this); // Johann 01.12: alle Inputs/Dropdowns gleich groß wie die Icon-Buttons
	auto *item = new QListWidgetItem(); // früh deklariert: refresh_item capturen ihn
	// Johann 04.12: HandleLineWidget statt QWidget — durchgehende Idle-Linie der
	// Breite-Anfasser-Spalte (nur paintEvent, keine Layout-Metrik geaendert).
	auto *card_widget = new HandleLineWidget(this);
	card_widget->setProperty("tbCardId", QString::fromUtf8(card.id.c_str()));
	card_widget->setMinimumWidth(fontMetrics().averageCharWidth() * 18); // Johann 02.12: 28*acw≈490px war breiter als der 346px-Viewport -> ausgeklappte Karten liefen übers Dock
	// KEIN WA_TransparentForMouseEvents: sonst fallen alle Clicks durch die
	// Karte durch in den Viewport (QListWidget-Selektion = blau, Edit-Felder
	// und DragBars empfangen nie Mouse-Events — genau die gemeldeten Bugs).

	auto *inner_layout = new QVBoxLayout(card_widget);
	// Figma Group 1: Karte x=6 -> ID-Chip x=12, Actionbuttons enden 6 vor Kartenunterkante.
	inner_layout->setContentsMargins(tb_metrics::kCardPad, tb_metrics::kCardPad, tb_metrics::kCardPad,
					 tb_metrics::kCardPad);
	inner_layout->setSpacing(tb_metrics::kFrameGap); // Runde 13: Ebene 1 — Bloecke untereinander = Kartenrand

	auto *id_bar = new QFrame(card_widget);
	id_bar->setObjectName(QStringLiteral("tbIdBar"));
	id_bar->setAttribute(Qt::WA_StyledBackground, true);
	// ID-Bar exakt auf Button-Höhe — listen-item-stretch darf sie nicht aufblähen
	// (Johann 27.11: Luft oben/unten der ID-Eingabe).
	id_bar->setFixedHeight(btn_sz);
	auto *id_layout = new QHBoxLayout(id_bar);
	// Figma Runde 5: ID-Zeile ohne eigene Bar-Malerei (QFrame#tbIdBar transparent):
	// „ID"-Chip + Feld-Bar (tbFieldBar) + 3 gerahmte Chips, durchgehend Gap 8.
	id_layout->setContentsMargins(0, 0, 0, 0);
	id_layout->setSpacing(tb_metrics::kIdRowGap); // Runde 13: Ebene 1
	{
		/* Farben aus dem Dock-QSS (Palette-abgeleitet); hier nur Groessen fixieren. */
		id_bar->setStyleSheet(QStringLiteral("QPushButton { margin: 0px; padding: 0px; min-height: %1px; max-height: %1px; }").arg(btn_sz));
	}

	auto *id_prefix = new QLabel(QStringLiteral("ID"), id_bar);
	id_prefix->setObjectName(QStringLiteral("tbIdPrefix"));
	id_prefix->setFixedHeight(btn_sz);
	id_prefix->setFixedWidth(tb_metrics::kIdChipW); // Figma Group 1 (SVG): „ID"-Chip 28 breit
	id_prefix->setAlignment(Qt::AlignCenter);

	auto *id_edit = new QLineEdit(QString::fromUtf8(card.id.c_str()), id_bar);
	id_edit->setObjectName(QStringLiteral("tbIdValue"));
	id_edit->setToolTip(QStringLiteral("ID umbenennen (Enter); nur Buchstaben/Zahlen/-/_"));
	id_edit->setAccessibleName(QStringLiteral("Karten-ID"));
	id_edit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
	/* ID-Eingabe auf Button-Höhe begrenzen — sonst ragt das Feld über die
	 * ID-Zeile hinaus und wirkt zu hoch (Johann, 27.11). */
	id_edit->setFixedHeight(btn_sz); // Johann 01.12: exakt gleiche Höhe wie alle Buttons
	id_edit->setProperty("tbFieldBar", true); // Figma Runde 5: eigene inset-Feld-Bar

	auto *style_toggle_btn = new IconSquareButton(btn_sz, id_bar);
	style_toggle_btn->setObjectName(QStringLiteral("tbStyleToggle"));
	style_toggle_btn->setFixedSize(btn_sz, btn_sz);
	style_toggle_btn->setIcon(palette_icon("chevron_down.svg"));
	style_toggle_btn->setIconSize(QSize(18, 18));
	style_toggle_btn->setToolTip(QStringLiteral("Stil-Optionen einklappen"));
	style_toggle_btn->setAccessibleName(QStringLiteral("Stil-Optionen einklappen"));
	style_toggle_btn->setProperty("class", "iconbtn");
	style_toggle_btn->setProperty("tbChip", true);
	style_toggle_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29

	auto *dup_btn = new IconSquareButton(btn_sz, id_bar);
	dup_btn->setObjectName(QStringLiteral("tbDupBtn"));
	dup_btn->setFixedSize(btn_sz, btn_sz);
	dup_btn->setIcon(palette_icon("copy.svg"));
	dup_btn->setIconSize(QSize(18, 18));
	dup_btn->setToolTip(QStringLiteral("Karte duplizieren (neue ID, gleicher Inhalt + Stil)"));
	dup_btn->setAccessibleName(QStringLiteral("Karte duplizieren (neue ID, gleicher Inhalt + Stil)"));
	dup_btn->setProperty("class", "iconbtn");
	dup_btn->setProperty("tbChip", true);
	dup_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29

	auto *del_btn = new IconSquareButton(btn_sz, id_bar);
	del_btn->setObjectName(QStringLiteral("tbDelBtn"));
	del_btn->setFixedSize(btn_sz, btn_sz);
	del_btn->setIcon(palette_icon("trash.svg"));
	del_btn->setIconSize(QSize(18, 18));
	del_btn->setToolTip(QStringLiteral("Karte löschen"));
	del_btn->setAccessibleName(QStringLiteral("Karte löschen"));
	del_btn->setProperty("tbDanger", true);
	del_btn->setProperty("tbChip", true);
	del_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29

	// Figma Runde 5: „ID"-Chip, Feld-Bar, dann Kopieren/Duplizieren/Löschen als
	// separate gerahmte Chips außerhalb der Feld-Bar — durchgehend Gap 8.
	// Figma Group 1 (SVG): „ID"-Chip sitzt OHNE Luecke am ID-Feld (x40.5), danach
	// Gap 7 zu den drei 30x29-Chips (x276.5 / 313.5 / 350.5).
	auto *id_pair = new QHBoxLayout();
	id_pair->setContentsMargins(0, 0, 0, 0);
	id_pair->setSpacing(0);
	id_pair->addWidget(id_prefix, 0, Qt::AlignVCenter);
	id_pair->addWidget(id_edit, 1, Qt::AlignVCenter);
	id_layout->addLayout(id_pair, 1);
	id_layout->addWidget(style_toggle_btn);
	id_layout->addWidget(dup_btn);
	id_layout->addWidget(del_btn);
	inner_layout->addWidget(id_bar);
	// Runde 13: ID-Zeile -> SPEZIFISCHE = Ebene-1-Abstand (kein Extra-Spacer mehr,
	// solange kIdToFrameGap == kFrameGap).
	if (tb_metrics::kIdToFrameGap != tb_metrics::kFrameGap)
		inner_layout->addSpacing(tb_metrics::kIdToFrameGap - tb_metrics::kFrameGap);

	// IMP-G: Zeilen dynamisch (1..8) — Label + Wert, mit +/- Steuerung.
	const std::string card_id = card.id;
	auto schedule_save = [this, card_id]() {
		if (TextboxCard *c = find_card_mut(card_id)) {
			// Bearbeiten hebt ein vorheriges "Leeren" auf (Quelle zeigt wieder Text).
			c->cleared = false;
			push_card_live(*c, state_.settings);
				}
				mark_card_dirty_and_schedule(this, card_id);
			};

			auto refresh_item = [this, card_widget, item]() {
				// Item-Höhe nach Expand/Collapse/Row-Änderung neu berechnen — sonst bleibt das
				// Listen-Item auf alter Größe stehen und stretcht den Content (ID-Luft, Johann 27.11).
				// Breiten-Cap: tbCardList malt Items bei sizeHint().width() und ignoriert den
				// Viewport-Clip — ausgeklappte Regeln (17 Zeilen, HEX-Buttons) blähten die Karte
				// auf 490px und der Inhalt lief übers Dock (Johann 02.12: Spacing/Overflow).
				// Höhe bleibt ungecappt, Breite = Viewportbreite (ScrollArea passt sie ohnehin).
				card_widget->layout()->activate();
				card_widget->updateGeometry();
				// Johann 03.12 (Session 149): deterministische Breiten-Kappe auf Listenbreite-20 (fresh-Baseline 326px); contentsRect war nach Expand-Aufblaehung 334 und Collapse setzte sie nie zurueck.
				const int vw = tbCardList_->width() - tb_metrics::kCardWidthInset;
				QSize sh = card_widget->sizeHint();
				if (vw > 0)
					sh.setWidth(vw);
				item->setSizeHint(sh);
				update_card_list_height();
				tbCardList_->viewport()->update();
				// Frisch eingefuegte Widgets (neue Regelzeile) sind erst nach dem
				// naechsten Event-Loop gepolisht/sichtbar -> sizeHint war noch alt und
				// die Karte quetschte die Zeilen. Einmal nachmessen; Item ueber das
				// Widget suchen (ein Rebuild kann das Item inzwischen geloescht haben).
				// QLayout::addChildWidget zeigt neue Kinder erst per Queued-Call; deshalb
				// im naechsten Loop UND kurz danach messen.
				const auto remeasure = [this, card_widget]() {
					for (int i = 0; i < tbCardList_->count(); ++i) {
						QListWidgetItem *it = tbCardList_->item(i);
						if (tbCardList_->itemWidget(it) != card_widget)
							continue;
						card_widget->layout()->activate();
						card_widget->updateGeometry();
						QSize sh2 = card_widget->sizeHint();
						const int vw2 = tbCardList_->width() - tb_metrics::kCardWidthInset;
						if (vw2 > 0)
							sh2.setWidth(vw2);
						if (sh2 != it->sizeHint()) {
							it->setSizeHint(sh2);
							update_card_list_height();
							tbCardList_->viewport()->update();
						}
						break;
					}
				};
				QTimer::singleShot(0, card_widget, remeasure);
				QTimer::singleShot(60, card_widget, remeasure);
			};

	// Titel leer: der Header ist lbl_rows (mit Buttons). Der QGroupBox-Titel war ein
	// Duplikat der Zeile und blähte den Bereich unter der ID-Eingabe (Johann 27.11).
	auto *rows_frame = new HandleLineGroupBox(QString(), card_widget);
	// OBS-Theme-Shorthand-padding/margin inflationiert die Box nach unten/rechts —
	// nur padding-top:0 reichte nicht (Lücke zur nächsten Box 30px statt 8px, Johann
	// 03.12: "Spacing zwischen Boxen nicht gleich"). Voll override: Rand = Layout-margin.
	// Figma Group 1 (SVG): Section-Frame = card_bg + chip_border, Radius 4.
	rows_frame->setStyleSheet(QStringLiteral(
		"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; background-color: %2; }")
					  .arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg())));
	rows_frame->setProperty("tbNoHeaderBar", true); // Figma (SVG): nur die Pill, keine Kopfzeilen-Bar
	// Vertikal nie über sizeHint wachsen — Item-Stretch darf Zeilen nicht auseinanderziehen.
	rows_frame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	rows_frame->setAttribute(Qt::WA_StyledBackground, true);
	auto *rows_layout = new QVBoxLayout(rows_frame);
	// Figma Group 1 (SVG): Frame x12.5/y115 -> Pill x16.5/y119; letzte Zeile endet 5 vor Frame-Ende.
	rows_layout->setContentsMargins(tb_metrics::kFramePadL, tb_metrics::kFramePadT, tb_metrics::kFramePadR,
					tb_metrics::kFramePadB);
	rows_layout->setSpacing(tb_metrics::kRuleRowGap); // Runde 13: Ebene 2 — Zeilen untereinander = Frame-Rand
	// Sortier-Animation der Regelzeilen (Index 0 = Kopfbar, Zeilen ab 1).
	auto *rows_sorter = new RowSortAnimator(rows_frame, rows_layout, 1);

	auto *rows_bar = new QHBoxLayout();
	rows_bar->setContentsMargins(0, 0, 0, 0);
	rows_bar->setSpacing(tb_metrics::kChipGap); // Runde 13: Ebene 2
	// Johann 03.12: Collapse-Zustand pro Karte persistent — rebuild_rows
	// darf Aus-/Einklappt nicht zurücksetzen (halb-leere Box + Reset-Bug).
	auto rows_collapsed = std::make_shared<bool>(
		m_rows_collapsed.value(QString::fromStdString(card_id), false));
	auto *lbl_rows = make_section_toolbtn(
		*rows_collapsed ? QStringLiteral("▶ SPEZIFISCHE CSS-REGELN")
		                : QStringLiteral("▼ SPEZIFISCHE CSS-REGELN"),
		rows_frame);
	lbl_rows->setToolTip(QStringLiteral("Spezifische CSS-Regeln ein-/ausklappen"));
	lbl_rows->setProperty("tbPill", true); // Figma (SVG): Pill pill_bg, randlos
	auto *row_add_btn = new IconSquareButton(btn_sz, rows_frame);
	row_add_btn->setObjectName(QStringLiteral("tbRowAdd"));
	row_add_btn->setIcon(palette_icon("plus.svg"));
	row_add_btn->setIconSize(QSize(18, 18));
	row_add_btn->setToolTip(QStringLiteral("Zeile hinzufügen (max 8)"));
	row_add_btn->setAccessibleName(QStringLiteral("Zeile hinzufügen (max 8)"));
	row_add_btn->setProperty("class", "iconbtn");
	row_add_btn->setProperty("tbChip", true);
	row_add_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29
	auto *row_del_btn = new IconSquareButton(btn_sz, rows_frame);
	row_del_btn->setObjectName(QStringLiteral("tbRowDel"));
	row_del_btn->setIcon(palette_icon("trash.svg"));
	row_del_btn->setIconSize(QSize(18, 18));
	row_del_btn->setToolTip(QStringLiteral("Letzte Zeile entfernen (min 1)"));
	row_del_btn->setAccessibleName(QStringLiteral("Letzte Zeile entfernen (min 1)"));
	row_del_btn->setProperty("class", "iconbtn");
	row_del_btn->setProperty("tbDanger", true);
	row_del_btn->setProperty("tbChip", true);
	row_del_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29
	rows_bar->addWidget(lbl_rows);
	rows_bar->addStretch(1);
	// Figma (SVG): Pill 30 hoch (y119), Chips 29 hoch (y120) — unten buendig.
	rows_bar->addWidget(row_add_btn, 0, Qt::AlignBottom);
	rows_bar->addWidget(row_del_btn, 0, Qt::AlignBottom);
	rows_layout->addLayout(rows_bar);
	inner_layout->addWidget(rows_frame);

	// shared_ptr: die connect-Lambdas leben nach Funktionsende weiter.
	auto label_edits = std::make_shared<std::vector<QLineEdit *>>();
	auto value_edits = std::make_shared<std::vector<QLineEdit *>>();
	auto move_btns = std::make_shared<std::vector<QWidget *>>();

	connect(lbl_rows, &QToolButton::clicked, rows_frame,
		[this, card_id, rows_collapsed, lbl_rows]() {
			*rows_collapsed = !*rows_collapsed;
			m_rows_collapsed[QString::fromStdString(card_id)] = *rows_collapsed;
			const QString title = *rows_collapsed ? QStringLiteral("▶ SPEZIFISCHE CSS-REGELN")
						      : QStringLiteral("▼ SPEZIFISCHE CSS-REGELN");
			lbl_rows->setText(title);
			// Johann 03.12: kompletter Rebuild — Item-Höhe folgt dem neuen
			// sizeHint (versteckte Zeilen allein schrumpfen die Hint nicht).
			rebuild_deferred();
		});

	auto collect_rows = [this, card_id, label_edits, value_edits]() -> bool {
		TextboxCard *c = find_card_mut(card_id);
		if (!c)
			return false;
		std::vector<TextboxRow> new_rows;
		for (size_t i = 0; i < label_edits->size(); ++i) {
			TextboxRow r;
			r.label = label_edits->at(i)->text().toUtf8().toStdString();
			r.value = value_edits->at(i)->text().toUtf8().toStdString();
			new_rows.push_back(r);
		}
		c->rows = std::move(new_rows);
		// Legacy-Mirror synchron halten (Import-Check liest zeile1).
		c->zeile1 = c->rows.size() > 0 ? c->rows[0].value : std::string();
		c->zeile2 = c->rows.size() > 1 ? c->rows[1].value : std::string();
		c->zeile3 = c->rows.size() > 2 ? c->rows[2].value : std::string();
		return true;
	};

	auto add_row_edit = [this, card_id, card_widget, rows_frame, rows_layout, rows_sorter, rows_collapsed, move_btns, collect_rows,
		     label_edits, value_edits, schedule_save, fh,
		     btn_sz](const QString &label, const QString &value) {
		auto *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		// Runde 13: Ebene 2 — Label-Chip | Trennlinie | Wertfeld | Striche, sichtbar je
		// kRuleColGap; neben dem SplitHandle per Spacer (Linie mittig im 5er-Widget).
		row->setSpacing(0);
		auto *ledit = new QLineEdit(label, card_widget);
		ledit->setPlaceholderText(QStringLiteral("--zeile-N"));
		ledit->setToolTip(QStringLiteral(
			"CSS-Variablenname dieser Zeile (mit -- Präfix). Im gerenderten HTML als var(--…) referenzierbar; leer/ohne -- => --zeile-N."));
		ledit->setFixedWidth(m_split_rows_px > 0 ? m_split_rows_px
			: tb_metrics::kRuleLabelW);
		ledit->setFixedHeight(fh);
		// Figma Runde 4: Regel-Name als gerahmter inset-Chip (dock_qss tbChip).
		ledit->setProperty("tbChip", true);
		ledit->setProperty("tbRuleChip", true); // Figma Runde 7: border-Rolle als Fuellung, randlos
		auto *vedit = new QLineEdit(value, card_widget);
		vedit->setPlaceholderText(QStringLiteral("Text dieser Zeile"));
		// Figma Group 1 (SVG): Wertfeld 29 hoch wie der Label-Chip (inset_field + accent).
		vedit->setFixedHeight(fh + tb_metrics::kRuleFieldExtra);
		vedit->setProperty("tbFieldBar", true);
		// Johann 03.12: verticaler Drag-Strich zwischen Regel-Name und Wert-Box.
		auto *split = new SplitHandle(fh, card_widget,
			[ledit]() { return ledit->width(); },
			[this, ledit, card_widget, rows_frame](int w) {
				const int cw = std::clamp(w, 24, card_widget->width() - 150);
				// Johann 03.12: eine Zeile ziehen => alle Regelzeilen der Karte
				// bekommen sofort exakt dieselbe Breite (alle gleich groß).
				for (auto *e : card_widget->findChildren<QLineEdit*>())
					if (e->placeholderText() == QStringLiteral("--zeile-N"))
						e->setFixedWidth(cw);
				m_split_rows_px = cw;
				// Johann 04.12: Frame neu malen — die durchgehende Handle-Linie
				// folgt dem neuen Spaltenzentrum. Die Handles sitzen nach der
				// Layout-Installation in rows_frame, nicht in card_widget.
				rows_frame->update();
			});
		if (*rows_collapsed)
			split->setVisible(false);
		auto *drag_bar = new DragBar(btn_sz, card_widget);
		drag_bar->set_fixed_w(tb_metrics::kDragHandleW);
		drag_bar->sorter = rows_sorter;
		drag_bar->row_index_cb = [label_edits, ledit]() {
			for (size_t i = 0; i < label_edits->size(); ++i)
				if ((*label_edits)[i] == ledit)
					return int(i);
			return -1;
		};
		drag_bar->row_hit_cb = [label_edits](double global_y) {
			if (label_edits->empty())
				return -1;
			int best = 0;
			int best_dist = 999999;
			for (size_t i = 0; i < label_edits->size(); ++i) {
				auto ledit = (*label_edits)[i];
				const QPoint global_center = ledit->mapToGlobal(
					QPoint(0, ledit->height() / 2));
				const int dist = std::abs(global_center.y() - static_cast<int>(global_y));
				if (dist < best_dist) {
					best_dist = dist;
					best = static_cast<int>(i);
				}
			}
			return std::clamp(best, 0, static_cast<int>(label_edits->size()) - 1);
		};
		drag_bar->drag_to_cb = [label_edits, value_edits, move_btns, rows_layout, ledit](int target_raw) {
			auto &labs = *label_edits;
			auto &vals = *value_edits;
			auto &btns = *move_btns;
			size_t i = 0;
			bool found = false;
			for (; i < labs.size(); ++i)
				if (labs[i] == ledit) {
					found = true;
					break;
				}
			if (!found)
				return;
			const int sz = int(labs.size());
			const int target = std::clamp(target_raw, 0, sz - 1);
			// Keine Flächen-Hervorhebung der gezogenen Zeile (Johanns Regel).
			for (size_t k = 0; k < labs.size(); ++k) {
				labs[k]->setStyleSheet(QString());
				vals[k]->setStyleSheet(QString());
			}
			if (int(i) != target) {
				QLineEdit *l = labs[i];
				QLineEdit *v = vals[i];
				QWidget *b = btns[i];
				labs.erase(labs.begin() + i);
				labs.insert(labs.begin() + target, l);
				vals.erase(vals.begin() + i);
				vals.insert(vals.begin() + target, v);
				btns.erase(btns.begin() + i);
				btns.insert(btns.begin() + target, b);
				// Zeile physisch verschieben (Index 0 = Kopfbar, Zeilen ab 1)
				QLayoutItem *it = rows_layout->takeAt(int(i) + 1);
				rows_layout->insertItem(target + 1, it);
			}
		};
		drag_bar->drag_end_cb = [this, card_id, label_edits, value_edits, collect_rows, schedule_save]() {
			for (auto *e : *label_edits)
				e->setStyleSheet(QString());
			for (auto *e : *value_edits)
				e->setStyleSheet(QString());
			if (collect_rows())
				schedule_save();
			update_search_entry(card_id); // Zeilen-Reihenfolge bestimmt zeile3
		};
		if (*rows_collapsed) {
			ledit->setVisible(false);
			vedit->setVisible(false);
			drag_bar->setVisible(false);
		}
		row->addWidget(ledit, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - tb_metrics::kSplitLineInset);
		row->addWidget(split, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - (tb_metrics::kSplitW - 1 - tb_metrics::kSplitLineInset));
		row->addWidget(vedit, 1, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap);
		row->addWidget(drag_bar, 0, Qt::AlignVCenter);
		rows_layout->addLayout(row);
		move_btns->push_back(drag_bar);
		return std::make_pair(ledit, vedit);
	};

	// Sucheintrag folgt zeile3 (gleiche Regel wie refresh_top_row) — nicht dem
	// Text der zuletzt bearbeiteten Zeile.
	auto wire_row_edits = [this, card_id, label_edits, value_edits, schedule_save,
			       collect_rows](QLineEdit *ledit, QLineEdit *vedit) {
		connect(ledit, &QLineEdit::textChanged, this, [schedule_save, collect_rows](const QString &) {
			if (collect_rows())
				schedule_save();
		});
		connect(vedit, &QLineEdit::textChanged, this,
			[this, card_id, schedule_save, collect_rows](const QString &) {
				if (!collect_rows())
					return;
				schedule_save();
				update_search_entry(card_id);
			});
	};

	const auto init_rows = effective_rows(card);
	for (size_t i = 0; i < init_rows.size(); ++i) {
		const QString lbl = !init_rows[i].label.empty()
					    ? QString::fromUtf8(init_rows[i].label.c_str())
					    : QString::fromUtf8(kTextboxRowLabels[std::min(i, size_t(2))]);
		auto pr = add_row_edit(lbl, QString::fromUtf8(init_rows[i].value.c_str()));
		label_edits->push_back(pr.first);
		value_edits->push_back(pr.second);
		wire_row_edits(pr.first, pr.second);
	}

	connect(row_add_btn, &QPushButton::clicked, this,
		[this, card_id, label_edits, value_edits, add_row_edit, wire_row_edits, collect_rows, schedule_save, refresh_item]() {
			if (label_edits->size() >= kMaxCardRows)
				return;
			const size_t idx = label_edits->size();
			const QString lbl = QStringLiteral("--zeile-%1").arg(idx + 1);
			auto pr = add_row_edit(lbl, QString());
			label_edits->push_back(pr.first);
			value_edits->push_back(pr.second);
			wire_row_edits(pr.first, pr.second);
			if (collect_rows())
				schedule_save();
			update_search_entry(card_id);
			refresh_item();
			});

	connect(row_del_btn, &QPushButton::clicked, this,
		[this, card_id, label_edits, value_edits, move_btns, rows_layout, collect_rows, schedule_save, refresh_item]() {
			if (label_edits->size() <= 1)
				return;
			// Letzte Zeilen-HLayout entfernen (Header-Layout bleibt index 0).
			QLayout *row_l = rows_layout->itemAt(rows_layout->count() - 1)->layout();
			if (row_l) {
				for (int k = row_l->count() - 1; k >= 0; --k) {
					auto *item = row_l->takeAt(k);
					if (item->widget())
						item->widget()->deleteLater();
					delete item;
				}
				delete row_l;
			}
			label_edits->pop_back();
			value_edits->pop_back();
			if (!move_btns->empty())
				move_btns->pop_back();
			if (collect_rows())
				schedule_save();
			update_search_entry(card_id);
			refresh_item();
			});

	// Zeilen-Umordnung: vertauscht Inhalte zweier Reihen und die Edit-Pointer.
	auto *style_section = new QFrame(card_widget);
	style_section->setObjectName(QStringLiteral("tbStyleSection"));
	style_section->setAttribute(Qt::WA_StyledBackground, true);
	auto *style_layout = new QVBoxLayout(style_section);
	style_layout->setContentsMargins(0, 0, 0, 0);
	style_layout->setSpacing(tb_metrics::kFrameGap); // Runde 13: Ebene 1 — Bloecke untereinander

	// Karten-Farbprofil wird über Schnellprofile gesetzt (Header-Combo) — die
	// fruehere PROFIL-Sektion der Karte ist entfernt. card.profile bleibt im
	// Modell (alte Karten-JSON gueltig), wird hier nur nicht mehr editiert.

	// IMP-G: generelle CSS-Regeln (--variable = wert), einklappbar im Styling-Block.
	// Titel leer: lbl_css ist der Header. Der QGroupBox-Titel war ein Duplikat
	// direkt über der Toggle-Zeile (Johann 28.11: "Spacing komplett falsch").
	// Johann 04.12: HandleLineGroupBox statt QGroupBox — durchgehende Idle-Linie
	// der Breite-Anfasser-Spalte (nur paintEvent, keine Layout-Metrik geaendert).
	auto *css_frame = new HandleLineGroupBox(QString(), style_section);
	css_frame->setObjectName(QStringLiteral("tbCssRules"));
	css_frame->setAttribute(Qt::WA_StyledBackground, true);
	// Voll-padding/margin-override wie rows_frame — einheitliche 8px Boxabstände (Johann 03.12).
	css_frame->setStyleSheet(QStringLiteral(
		"QGroupBox { padding: 0px; margin: 0px; border: 1px solid %1; border-radius: 4px; background-color: %2; }")
					 .arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg())));
	css_frame->setProperty("tbNoHeaderBar", true); // Figma (SVG): nur die Pill, keine Kopfzeilen-Bar
	auto *css_layout = new QVBoxLayout(css_frame);
	// Figma Group 1 (SVG): eingeklappt h39 (y274..313), Pill y278.5 — wie rows_frame.
	css_layout->setContentsMargins(tb_metrics::kFramePadL, tb_metrics::kFramePadT, tb_metrics::kFramePadR,
				       tb_metrics::kFramePadB);
	css_layout->setSpacing(tb_metrics::kRuleRowGap);
	// Sortier-Animation der Regelzeilen (Index 0 = Kopfbar, Zeilen ab 1).
	auto *css_sorter = new RowSortAnimator(css_frame, css_layout, 1);
	auto *css_bar = new QHBoxLayout();
	css_bar->setContentsMargins(0, 0, 0, 0);
	css_bar->setSpacing(tb_metrics::kChipGap); // Runde 13: Ebene 2
	auto css_collapsed = std::make_shared<bool>(
		m_css_collapsed.value(QString::fromStdString(card_id), true));
	auto *lbl_css = make_section_toolbtn(
		*css_collapsed ? QStringLiteral("▶ GENERELLE CSS-REGELN")
		               : QStringLiteral("▼ GENERELLE CSS-REGELN"),
		css_frame);
	lbl_css->setToolTip(QStringLiteral("CSS-Regeln ein-/ausklappen"));
	lbl_css->setProperty("tbPill", true); // Figma (SVG): Pill pill_bg, randlos
	auto *css_add_btn = new IconSquareButton(btn_sz, css_frame);
	css_add_btn->setObjectName(QStringLiteral("tbCssAdd"));
	css_add_btn->setIcon(palette_icon("plus.svg"));
	css_add_btn->setIconSize(QSize(22, 22));
	css_add_btn->setToolTip(QStringLiteral("CSS-Regel hinzufügen (--variable = wert)"));
	css_add_btn->setAccessibleName(QStringLiteral("CSS-Regel hinzufügen (--variable = wert)"));
	css_add_btn->setProperty("class", "iconbtn");
	css_add_btn->setProperty("tbChip", true);
	css_add_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29
	auto *css_del_btn = new IconSquareButton(btn_sz, css_frame);
	css_del_btn->setObjectName(QStringLiteral("tbCssDel"));
	css_del_btn->setIcon(palette_icon("trash.svg"));
	css_del_btn->setIconSize(QSize(22, 22));
	css_del_btn->setToolTip(QStringLiteral("Letzte CSS-Regel entfernen"));
	css_del_btn->setAccessibleName(QStringLiteral("Letzte CSS-Regel entfernen"));
	css_del_btn->setProperty("class", "iconbtn");
	css_del_btn->setProperty("tbDanger", true);
	css_del_btn->setProperty("tbChip", true);
	css_del_btn->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29
	css_bar->addWidget(lbl_css);
	css_bar->addStretch(1);
	css_bar->addWidget(css_add_btn, 0, Qt::AlignBottom);
	css_bar->addWidget(css_del_btn, 0, Qt::AlignBottom);
	css_layout->addLayout(css_bar);
	style_layout->addWidget(css_frame);

	// Übliche Template-Variablen als Autovervollständigung für Regel-Namen.
	auto css_var_model = std::make_shared<QStringList>();
	for (const char *v : {"--tb-radius",
			      "--tb-padding",
			      "--tb-padding-top",
			      "--tb-padding-left",
			      "--tb-gap",
			      "--tb-min-width",
			      "--tb-max-width",
			      "--tb-text-align",
			      "--tb-font-family",
			      "--tb-font-first",
			      "--tb-font-first-weight",
			      "--tb-font-rest",
			      "--tb-font-rest-weight",
			      "--tb-corner-size",
			      "--tb-color-text",
			      "--tb-color-box",
			      "--tb-corner-color-a",
			      "--tb-corner-color-b",
			      "--tb-corner-opacity-a",
			      "--tb-corner-opacity-b",
			      "--tb-text-opacity",
			      "--tb-box-opacity",
			      "--tb-rainbow",
			      "--show-anim",
			      "--anim-file",
			      "--anim-scale",
			      "--anim-x",
			      "--anim-y",
			      "--box-x",
			      "--box-y",
			      "--box-scale"})
		css_var_model->append(QString::fromLatin1(v));

	auto paint_color_swatch = [](QPushButton *btn, const QString &hex) {
		const QColor col(hex);
		// Wahrgenommene Helligkeit (Rec. 601) statt r+g+b>160: sonst bekamen
		// z.B. #0000FF oder #505050 dunkle Schrift auf dunklem Grund.
		const bool light = (0.299 * col.red() + 0.587 * col.green() + 0.114 * col.blue()) > 140.0;
		QPalette pal = btn->palette();
		pal.setColor(QPalette::Button, col);
		pal.setColor(QPalette::ButtonText,
			     light ? QColor(Qt::black) : QColor(Qt::white)); // Kontrasttext auf Kartenfarbe (Inhalt, kein UI-Theme)
		btn->setPalette(pal);
		btn->setAutoFillBackground(true);
	};

	// Eine Regelzeile: Variablenname + Wert-Eingarte (Typ) + Wert-Widget.
	struct CssRuleRow {
		QLineEdit *name_edit = nullptr;
		QComboBox *type_combo = nullptr;
		QWidget *value_widget = nullptr;
		QWidget *drag_bar = nullptr;
		QHBoxLayout *row_layout = nullptr;
		std::function<QString()> getter;
	};
	auto css_rows = std::make_shared<std::vector<CssRuleRow>>();

	// Keine Flächen-Hervorhebung der gezogenen Zeile (Johanns Regel).
	auto set_dragged = [](CssRuleRow &r, bool on) {
		(void)on; // keine Drag-Hervorhebung (Johanns Regel: keine Press-Farbe)
		const QString s;
		QWidget *ws[4] = {r.name_edit, r.type_combo, r.value_widget, r.drag_bar};
		for (QWidget *w : ws)
			if (w) {
				w->setStyleSheet(s);
				w->update();
			}
	};

	// Einklappen/ausklappen der CSS-Regelzeilen.
	QObject::connect(lbl_css, &QToolButton::clicked, this, [this, card_id, lbl_css, css_collapsed]() {
		*css_collapsed = !*css_collapsed;
		m_css_collapsed[QString::fromStdString(card_id)] = *css_collapsed;
		const QString title = *css_collapsed ? QStringLiteral("▶ GENERELLE CSS-REGELN")
			: QStringLiteral("▼ GENERELLE CSS-REGELN");
		lbl_css->setText(title);
		// Johann 03.12: Collapse/Expand baut die Box komplett neu auf (halb leere Box gefixt).
		rebuild_deferred();
	});

	auto collect_css = [this, card_id, css_rows]() -> bool {
		TextboxCard *c = find_card_mut(card_id);
		if (!c)
			return false;
		std::vector<TextboxStyleRule> rules;
		std::vector<TextboxStyleRule> pending;
		for (auto &r : *css_rows) {
			TextboxStyleRule rule;
			rule.name = textbox_html::sanitize_css_var_name(r.name_edit->text().toUtf8().toStdString());
			rule.value = textbox_html::sanitize_css_value(r.getter().toUtf8().toStdString());
			rule.type = r.type_combo->currentData().toString().toUtf8().toStdString();
			if (rule.name.empty()) {
				// Unbenannte Zeile (z.B. frisch per "+"): nicht in card.style —
				// kein CSS/JSON —, aber im Dock behalten, bis sie benannt ist.
				rule.name = r.name_edit->text().toUtf8().toStdString();
				pending.push_back(rule);
				continue;
			}
			rules.push_back(rule);
		}
		const QString pend_key = QString::fromStdString(card_id);
		if (pending.empty())
			m_css_pending.remove(pend_key);
		else
			m_css_pending.insert(pend_key, pending);
		c->style = std::move(rules);
		apply_style_rules(*c); // bekannte Farb-/Deckkraft-Regeln auf Felder mappen
		return true;
	};

	auto build_value_widget =
		[css_frame, paint_color_swatch, this,
		 fh](const QString &type, const QString &value,
		     const std::function<void()> &on_change) -> std::pair<QWidget *, std::function<QString()>> {
		if (type == QLatin1String("num")) {
			auto *row = new QWidget(css_frame);
			auto *hl = new QHBoxLayout(row);
			hl->setContentsMargins(0, 0, 0, 0);
			hl->setSpacing(tb_metrics::kRuleColGap); // Runde 13: Ebene 2 (Regler | Zahl)
			auto *slider = new QSlider(Qt::Horizontal, row);
			row->setMinimumWidth(fontMetrics().averageCharWidth() * 7); // Johann 01.12: Slider-Zeile passt ins Dock
			slider->setRange(0, 255);
			bool ok = false;
			const int v = value.toInt(&ok);
			slider->setValue(ok ? std::clamp(v, 0, 255) : 255);
			auto *val = new QLabel(QString::number(slider->value()), row);
			val->setObjectName(QStringLiteral("tbFieldLabel"));
			val->setMinimumWidth(fontMetrics().averageCharWidth() * 3);
			val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
			hl->addWidget(slider, 1);
			hl->addWidget(val);
			QObject::connect(slider, &QSlider::valueChanged, row, [val, on_change](int s) {
				val->setText(QString::number(s));
				on_change();
			});
			return {row, [slider]() {
					return QString::number(slider->value());
				}};
		}
		if (type == QLatin1String("hex")) {
			const QString hex = value.startsWith(QLatin1String("#")) ? value : QStringLiteral("#ffffff");
			auto *btn = new QPushButton(hex.toUpper(), css_frame);
			btn->setObjectName(QStringLiteral("tbTextColor"));
			// Runde 13: Aussenhoehe fh wie Name/Typ/Striche (die generische QPushButton-
			// QSS machte den HEX-Button 31 hoch -> Zeile 31, Zeilenabstand 11 statt 9).
			new FixedHeightGuard(btn, fh);
			btn->setMinimumWidth(fontMetrics().averageCharWidth() * 5); // Johann 02.12: HEX-Button kleiner, kein Overflow
			paint_color_swatch(btn, hex);
			QObject::connect(btn, &QPushButton::clicked, btn, [btn, on_change, paint_color_swatch]() {
				const QColor chosen = QColorDialog::getColor(QColor(btn->text()), btn);
				if (chosen.isValid()) {
					const QString h = chosen.name(QColor::HexRgb);
					btn->setText(h.toUpper());
					paint_color_swatch(btn, h);
					on_change();
				}
			});
			return {btn, [btn]() {
					return btn->text();
				}};
		}
		if (type == QLatin1String("px")) {
			auto *combo = new QComboBox(css_frame);
			combo->setEditable(true);
			for (const char *p : {"0px", "2px", "4px", "6px", "8px", "10px", "12px", "14px", "16px", "20px",
					      "24px", "28px", "32px", "40px", "48px", "60px"})
				combo->addItem(QString::fromLatin1(p));
			if (!value.isEmpty() && combo->findText(value, Qt::MatchFixedString) < 0)
				combo->addItem(value);
			combo->setCurrentText(value.isEmpty() ? QStringLiteral("8px") : value);
			combo->setFixedHeight(fh);
			combo->setMinimumWidth(fontMetrics().averageCharWidth() * 6); // Johann 01.12: Wert-Dropdown auto-breit
			combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // Johann 02.12: Begrenzung statt sizeHint-Minimum
			combo->setMinimumContentsLength(4);
			QObject::connect(combo, &QComboBox::currentTextChanged, combo,
					[on_change](const QString &) { on_change(); });
			return {combo, [combo]() {
					return combo->currentText();
				}};
		}
		if (type == QLatin1String("bool")) {
			auto *cb = new QCheckBox(QStringLiteral("1 = an"), css_frame);
			cb->setFixedHeight(fh);
			cb->setChecked(value == QLatin1String("1"));
			QObject::connect(cb, &QCheckBox::toggled, cb, [on_change](bool) { on_change(); });
			return {cb, [cb]() {
					return cb->isChecked() ? QStringLiteral("1") : QStringLiteral("0");
				}};
		}
		if (type == QLatin1String("enum")) {
			// Skalierungs-Dropdown: 1x..12x, Wert als nackte Zahl.
			auto *combo = new QComboBox(css_frame);
			combo->setFixedHeight(fh);
			combo->setMinimumWidth(fontMetrics().averageCharWidth() * 6); // Johann 01.12: Wert-Dropdown auto-breit
			combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // Johann 02.12: Begrenzung statt sizeHint-Minimum
			combo->setMinimumContentsLength(4);
			const int kScaleValues[] = {1, 2, 3, 4, 6, 8, 10, 12};
			int sidx = 2; // Default "3x"
			for (int si = 0; si < 8; ++si) {
				combo->addItem(QStringLiteral("%1x").arg(kScaleValues[si]), kScaleValues[si]);
				if (kScaleValues[si] == value.toInt())
					sidx = si;
			}
			combo->setCurrentIndex(sidx);
			QObject::connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), combo,
					 [on_change](int) { on_change(); });
			return {combo, [combo]() {
					return QString::number(combo->currentData().toInt());
				}};
		}
		if (type == QLatin1String("file")) {
			auto *row = new QWidget(css_frame);
			auto *hl = new QHBoxLayout(row);
			hl->setContentsMargins(0, 0, 0, 0);
			hl->setSpacing(tb_metrics::kRuleColGap); // Runde 13: Ebene 2 (Feld | Picker)
			auto *edit = new QLineEdit(value, row);
			edit->setPlaceholderText(QStringLiteral("Dateiname, Pfad oder URL"));
			edit->setFixedHeight(fh);
			auto *pick = new IconSquareButton(fh, row);
			pick->setIcon(palette_icon("download.svg"));
			pick->setIconSize(QSize(22, 22));
			pick->setToolTip(QStringLiteral("Animationsdatei auswählen"));
			pick->setAccessibleName(QStringLiteral("Animationsdatei auswählen"));
			pick->setProperty("tbChip", true);
			hl->addWidget(edit, 1);
			hl->addWidget(pick);
			QObject::connect(edit, &QLineEdit::textChanged, edit,
					 [on_change](const QString &) { on_change(); });
			QObject::connect(pick, &QPushButton::clicked, row, [this, edit, on_change]() {
				const QString start_dir = QString::fromUtf8(state_.settings.animation_dir.c_str());
				const QString chosen = QFileDialog::getOpenFileName(
					this, QStringLiteral("Animationsdatei wählen"), start_dir,
					QStringLiteral(
						"Animationen (*.gif *.webm *.mp4 *.mov *.m4v);;Bilder (*.png *.jpg *.jpeg);;Alle Dateien (*.*)"),
					nullptr, dialog_options());
				if (!chosen.isEmpty()) {
					edit->setText(chosen);
					on_change();
				}
			});
			return {row, [edit]() {
					return edit->text();
				}};
		}
		auto *edit = new QLineEdit(value, css_frame);
		edit->setPlaceholderText(QStringLiteral("wert"));
		edit->setFixedHeight(fh);
		QObject::connect(edit, &QLineEdit::textChanged, edit, [on_change](const QString &) { on_change(); });
		return {edit, [edit]() {
				return edit->text();
			}};
	};

	auto make_rule_row = [this, fh, btn_sz, css_frame, css_layout, css_sorter, css_rows, css_var_model, build_value_widget, collect_css,
			      set_dragged,
			      schedule_save,
			      css_collapsed](const QString &name, const QString &type, const QString &value) {
		auto *row = new QHBoxLayout();
		row->setContentsMargins(0, 0, 0, 0);
		// Runde 13: Ebene 2 wie die SPEZIFISCHEN Zeilen (vorher 6) — Name | Linie | Wert |
		// Typ | Striche je kRuleColGap sichtbar, neben dem SplitHandle per Spacer.
		row->setSpacing(0);
		auto *nedit = new QLineEdit(name, css_frame);
		nedit->setPlaceholderText(QStringLiteral("--variable"));
		// Johann 03.12: festes Name-Feld — bei Typwechsel (0-255 -> px -> 0-255)
		// durfte das Feld sich nie mitumstellen; alle Zeilen bekommen exakt
		// dieselbe Breite.
		nedit->setFixedWidth(m_split_css_px > 0 ? m_split_css_px
			: fontMetrics().averageCharWidth() * 10);
		nedit->setFixedHeight(fh);
		// Runde 13: Namensanfang sichtbar — QLineEdit scrollt nach setText zum
		// Cursor am Ende (lange Namen zeigten nur „-color-text"). Cursor an den
		// Anfang, auch nach dem Bearbeiten; passt der Name nicht, wird rechts gekappt.
		nedit->setCursorPosition(0);
		QObject::connect(nedit, &QLineEdit::editingFinished, nedit, [nedit]() { nedit->setCursorPosition(0); });
		auto *comp = new QCompleter(*css_var_model, css_frame);
		comp->setCaseSensitivity(Qt::CaseInsensitive);
		tb_style_completer_popup(comp);
		nedit->setCompleter(comp);
		nedit->setAccessibleName(QStringLiteral("Name der CSS-Regel %1").arg(name));
		auto *tcombo = new QComboBox(css_frame);
		tcombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); // Johann 02.12: AdjustToContents machte Min-Breite = sizeHint -> Overflow
		tcombo->setMinimumContentsLength(6);
		// Johann 01.12: QComboBox hat minimumSize 0 — im schmalen Dock wurde der Typ-Dropdown
		// auf 0 px gepresst und verschwand. Festes Minimum hält ihn sichtbar.
		tcombo->setMinimumWidth(fontMetrics().averageCharWidth() * 7 + 12); // Johann 02.12: kleineres Minimum — ausgeklappte Zeilen passen jetzt ins Dock
		// Johann 03.12: feste Breite — der Auto-Adjust auf den aktuellen Text
		// ("px" vs "0-255") verschob sonst die Nachbarfelder.
		tcombo->setFixedWidth(fontMetrics().horizontalAdvance(QStringLiteral("0-255")) + fontMetrics().averageCharWidth() + 18);
		tcombo->setFixedHeight(fh);
		tcombo->setToolTip(QStringLiteral(
			"Wert-Eingarte: Text, Zahl 0-255 (Regler), HEX (Farbpicker), px (Dropdown), Bool, Enum (Dropdown), Datei (Picker)"));
		tcombo->setAccessibleName(QStringLiteral("Typ der CSS-Regel %1").arg(name));
		tcombo->addItem(QStringLiteral("Text"), QStringLiteral("text"));
		tcombo->addItem(QStringLiteral("0-255"), QStringLiteral("num"));
		tcombo->addItem(QStringLiteral("HEX"), QStringLiteral("hex"));
		tcombo->addItem(QStringLiteral("px"), QStringLiteral("px"));
		tcombo->addItem(QStringLiteral("Bool"), QStringLiteral("bool"));
		tcombo->addItem(QStringLiteral("Enum"), QStringLiteral("enum"));
		tcombo->addItem(QStringLiteral("Datei"), QStringLiteral("file"));
		const int ti = tcombo->findData(type);
		tcombo->setCurrentIndex(ti >= 0 ? ti : 0);
		new TbComboPopupFit(tcombo); // Popup so breit wie die Eintraege (nicht elidiert)

		CssRuleRow r;
		r.name_edit = nedit;
		r.type_combo = tcombo;
		r.row_layout = row;
		auto onchange = [collect_css, schedule_save]() {
			if (collect_css())
				schedule_save();
		};
		auto built = build_value_widget(tcombo->currentData().toString(), value, onchange);
		r.value_widget = built.first;
		if (r.value_widget && r.value_widget->inherits("QComboBox"))
			r.value_widget->setAccessibleName(QStringLiteral("Wert der CSS-Regel %1").arg(name));
		r.getter = built.second;
		if (*css_collapsed) {
			r.name_edit->hide();
			r.type_combo->hide();
			r.value_widget->hide();
		}
		// Johann 03.12: verticaler Drag-Strich zwischen Regel-Name und Wert-Box.
		auto *split = new SplitHandle(fh, css_frame,
			[nedit]() { return nedit->width(); },
			[this, nedit, css_frame](int w) {
				const int cw = std::clamp(w, 24, css_frame->width() - 170);
				// Johann 03.12: eine Zeile ziehen => alle generellen CSS-Zeilen
				// der Sektion bekommen sofort exakt dieselbe Breite.
				for (auto *e : css_frame->findChildren<QLineEdit*>())
					if (e->placeholderText() == QStringLiteral("--variable"))
						e->setFixedWidth(cw);
				m_split_css_px = cw;
				// Johann 04.12: Frame neu malen — die durchgehende Handle-Linie
				// folgt dem neuen Spaltenzentrum.
				css_frame->update();
			});
		if (*css_collapsed)
			split->hide();
		row->addWidget(r.name_edit, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - tb_metrics::kSplitLineInset);
		row->addWidget(split, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap - (tb_metrics::kSplitW - 1 - tb_metrics::kSplitLineInset));
		row->addWidget(r.value_widget, 1, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap);
		row->addWidget(r.type_combo, 0, Qt::AlignVCenter);
		row->addSpacing(tb_metrics::kRuleColGap);
		// Drag-Handle für Regelzeilen (Johann 28.11: verschiebbar machen).
		auto *css_drag = new DragBar(btn_sz, css_frame);
		css_drag->set_fixed_w(tb_metrics::kDragHandleW); // Runde 13: wie SPEZIFISCHE (Striche fuellen das Widget)
		css_drag->sorter = css_sorter;
		css_drag->row_hit_cb = [css_rows](double global_y) {
			if (css_rows->empty())
				return -1;
			int best = 0;
			int best_dist = 999999;
			for (size_t i = 0; i < css_rows->size(); ++i) {
				auto &r = (*css_rows)[i];
				const QPoint global_center = r.name_edit->mapToGlobal(
					QPoint(0, r.name_edit->height() / 2));
				const int dist = std::abs(global_center.y() - static_cast<int>(global_y));
				if (dist < best_dist) {
					best_dist = dist;
					best = static_cast<int>(i);
				}
			}
			return std::clamp(best, 0, static_cast<int>(css_rows->size()) - 1);
		};
		css_drag->setToolTip(QStringLiteral("Ziehen: CSS-Regel nach oben oder unten verschieben"));
		css_drag->row_index_cb = [css_rows, nedit]() {
			for (size_t i = 0; i < css_rows->size(); ++i)
				if ((*css_rows)[i].name_edit == nedit)
					return int(i);
			return -1;
		};
		css_drag->drag_to_cb = [css_rows, css_layout, nedit, set_dragged](int target_raw) {
			// Index immer per Widget-Zeiger suchen — er ändert sich nach jedem Move.
			size_t i = 0;
			bool found = false;
			for (; i < css_rows->size(); ++i)
				if ((*css_rows)[i].name_edit == nedit) {
					found = true;
					break;
				}
			if (!found)
				return;
			const int sz = int(css_rows->size());
			const int target = std::clamp(target_raw, 0, sz - 1);
			for (auto &r : *css_rows)
				set_dragged(r, false);
			if (int(i) != target) {
				const CssRuleRow r = (*css_rows)[i];
				css_rows->erase(css_rows->begin() + i);
				css_rows->insert(css_rows->begin() + target, r);
				// Layout-Zeile physisch verschieben (Index 0 = Kopfbar, Zeilen ab 1)
				QLayoutItem *it = css_layout->takeAt(int(i) + 1);
				css_layout->insertItem(target + 1, it);
			}
			set_dragged((*css_rows)[target], true);
		};
		css_drag->drag_end_cb = [css_rows, set_dragged, collect_css, schedule_save]() {
			// Save erst beim Loslassen; während des Drags nur live verschieben.
			for (auto &r : *css_rows)
				set_dragged(r, false);
			if (collect_css())
				schedule_save();
		};
		r.drag_bar = css_drag;
		if (*css_collapsed)
			css_drag->hide();
		row->addWidget(css_drag);
		css_layout->addLayout(row);
		css_rows->push_back(r);

		QObject::connect(nedit, &QLineEdit::textChanged, css_frame,
				 [onchange](const QString &) { onchange(); });

		// Typ-Wechsel: Wert-Widget neu aufbauen, bisherigen Wert übernehmen.
		// Johann 03.12: currentIndexChanged statt textActivated — Tastatur
		// (Down/Up im Dropdown) feuert textActivated nicht, sonst bleibt
		// das alte Wert-Widget stehen und der Typ wird nicht gespeichert.
		QObject::connect(tcombo, &QComboBox::currentIndexChanged, css_frame,
		 [css_rows, build_value_widget, collect_css, schedule_save, nedit](int) {
				 // Zeiger-Suche statt captured idx — nach Drag-Tausch ist der
				 // alte Index stale und würde die falsche Zeile neu aufbauen.
				 size_t k = 0;
				 bool found = false;
				 for (; k < css_rows->size(); ++k)
					 if ((*css_rows)[k].name_edit == nedit) {
						found = true;
						break;
					}
				 if (!found)
					return;
				 CssRuleRow &rr = css_rows->at(k);
					 const QString old = rr.getter();
					 QWidget *oldw = rr.value_widget;
					 QHBoxLayout *lay = rr.row_layout;
					 const int pos = lay ? lay->indexOf(oldw) : -1;
					 auto oc = [collect_css, schedule_save]() {
						 if (collect_css())
							 schedule_save();
					 };
					 auto built2 =
						 build_value_widget(rr.type_combo->currentData().toString(), old, oc);
					 rr.value_widget = built2.first;
					 rr.getter = built2.second;
					 // isHidden statt isVisible: bei ausgeblendetem Dock ist isVisible()
					 // immer false -> neues Wert-Widget blieb nach Reopen versteckt.
					 rr.value_widget->setVisible(!rr.name_edit->isHidden());
					 if (rr.value_widget->inherits("QComboBox"))
						 rr.value_widget->setAccessibleName(
							 QStringLiteral("Wert der CSS-Regel %1").arg(rr.name_edit->text()));
					 if (lay && pos >= 0)
						 lay->insertWidget(pos, built2.first, 1, Qt::AlignVCenter);
					 oldw->deleteLater();
					 // Typwechsel speichern (vorher nur UI — nach Neustart kam der alte Typ zurueck).
					 oc();
				 });
	};

	auto rebuild_css_rows = [this, card_id, css_layout, css_frame, css_rows, make_rule_row, css_collapsed, refresh_item]() {
		while (css_layout->count() > 1) {
			QLayoutItem *it = css_layout->takeAt(1);
			// Die Regelzeilen sind SUB-LAYOUTS (QHBoxLayout) — nur die Hülle zu
			// löschen ließ alle Widgets als Waisen im Frame stapeln (Johann 28.11:
			// "ohne Abstand, Elemente ineinander"). Contents recursive entsorgen.
			if (QLayout *sub = it->layout()) {
				while (QLayoutItem *si = sub->takeAt(0)) {
					if (QWidget *w = si->widget())
						w->deleteLater();
					delete si;
				}
			} else if (QWidget *w = it->widget()) {
				w->deleteLater();
			}
			delete it;
		}
		css_rows->clear();
		TextboxCard *c = find_card_mut(card_id);
		if (!c)
			return;
		for (const auto &rule : c->style) {
			QString type = QString::fromUtf8(rule.type.c_str());
			if (type.isEmpty())
				type = QString::fromUtf8(infer_style_type(rule.value).c_str());
			make_rule_row(QString::fromUtf8(rule.name.c_str()), type,
				      QString::fromUtf8(rule.value.c_str()));
		}
		// Bekannte Farb-/Deckkraft-Variablen als Regelzeilen seedieren,
		// damit Farben/Deckkraft/Rainbow immer als generelle Regeln sichtbar sind.
		auto has_var = [&](const char *n) {
			for (auto &r : *css_rows)
				if (r.name_edit->text() == QString::fromLatin1(n))
					return true;
			return false;
		};
		auto seed = [&](const char *n, const QString &type, const QString &v) {
			if (!has_var(n))
				make_rule_row(QString::fromLatin1(n), type, v);
		};
		seed("--tb-color-text", "hex",
		     QString::fromUtf8((c->text_color.empty() ? "#000000" : c->text_color).c_str()));
		seed("--tb-color-box", "hex",
		     QString::fromUtf8((c->box_color.empty() ? "#ffffff" : c->box_color).c_str()));
		seed("--tb-corner-color-a", "hex",
		     QString::fromUtf8((c->corner_color_a.empty() ? "#fce647" : c->corner_color_a).c_str()));
		seed("--tb-corner-color-b", "hex",
		     QString::fromUtf8((c->corner_color_b.empty() ? "#fce647" : c->corner_color_b).c_str()));
		seed("--tb-corner-opacity-a", "num", QString::number(c->corner_opacity_a));
		seed("--tb-corner-opacity-b", "num", QString::number(c->corner_opacity_b));
		seed("--tb-text-opacity", "num", QString::number(c->text_opacity));
		seed("--tb-box-opacity", "num", QString::number(c->box_opacity));
		seed("--tb-rainbow", "bool", c->rainbow_corners ? QStringLiteral("1") : QStringLiteral("0"));
		// IMP-H6: Animation als generelle CSS-Regelzeilen (Template nutzt --show-anim).
		seed("--show-anim", "bool", c->show_anim ? QStringLiteral("1") : QStringLiteral("0"));
		seed("--anim-file", "file", QString::fromUtf8(c->anim_file.c_str()));
		seed("--anim-scale", "enum", QString::number(c->anim_scale));
		seed("--anim-x", "px", QString::number(c->anim_x) + QStringLiteral("px"));
		seed("--anim-y", "px", QString::number(c->anim_y) + QStringLiteral("px"));
		// IMP-T: Box-Position/Skalierung als generelle CSS-Regelzeilen
		seed("--box-x", "px", QString::number(c->box_x) + QStringLiteral("px"));
		seed("--box-y", "px", QString::number(c->box_y) + QStringLiteral("px"));
		seed("--box-scale", "enum", QString::number(c->box_scale));
		// Noch unbenannte Zeilen (per "+" angelegt) bleiben bis zur Benennung sichtbar.
		const auto pend = m_css_pending.value(QString::fromStdString(card_id));
		for (const auto &pr : pend)
			make_rule_row(QString::fromUtf8(pr.name.c_str()),
				      QString::fromUtf8((pr.type.empty() ? std::string("text") : pr.type).c_str()),
				      QString::fromUtf8(pr.value.c_str()));
		// Runde 13: Default-Breite der Namensfelder (ohne gezogenen Split) = laengster
		// Name der Sektion, damit „--tb-color-text" usw. ganz lesbar sind. Alle Zeilen
		// gleich breit; gedeckelt, damit Wert/Typ/Striche weiter ins Dock passen.
		if (m_split_css_px <= 0 && !css_rows->empty()) {
			const QFontMetrics nfm = css_rows->front().name_edit->fontMetrics();
			int text_w = 0;
			for (const auto &r : *css_rows)
				text_w = std::max(text_w, nfm.horizontalAdvance(r.name_edit->text()));
			QLineEdit *probe = css_rows->front().name_edit;
			probe->ensurePolished();
			const int chrome = std::max(0, probe->sizeHint().width() - nfm.horizontalAdvance(QLatin1Char('x')) * 17);
			const int min_w = fontMetrics().averageCharWidth() * 10;
			const int list_w = tbCardList_ ? tbCardList_->width() : 0;
			const int frame_inner = list_w - tb_metrics::kCardWidthInset - 2 * tb_metrics::kCardPad - 2 -
						tb_metrics::kFramePadL - tb_metrics::kFramePadR;
			const int max_w = frame_inner > 0 ? std::max(min_w, frame_inner * 42 / 100) : text_w + chrome + 2;
			const int w = std::clamp(text_w + chrome + 2, min_w, max_w);
			for (const auto &r : *css_rows) {
				r.name_edit->setFixedWidth(w);
				r.name_edit->setCursorPosition(0);
			}
		}
		refresh_item(); // Johann 02.12: Zeilen neu gebaut — Item-Höhe neu
		};

	rebuild_css_rows();

	connect(css_add_btn, &QPushButton::clicked, this, [this, card_id, make_rule_row, collect_css, schedule_save]() {
		make_rule_row(QStringLiteral("--"), QStringLiteral("text"), QString());
		// collect_css merkt die unbenannte Zeile in m_css_pending vor — der
		// Rebuild baut sie wieder auf (vorher verschwand sie sofort wieder).
		if (collect_css())
			schedule_save();
		// Eingeklappt waere die neue Zeile unsichtbar: Section aufklappen.
		m_css_collapsed[QString::fromStdString(card_id)] = false;
		rebuild_deferred(); // Johann 03.12: neue Zeile -> Box neu aufbauen
	});

	connect(css_del_btn, &QPushButton::clicked, this,
		[this, card_id, css_layout, css_frame, css_rows, collect_css, schedule_save, refresh_item]() {
			if (css_rows->empty())
				return;
			QLayoutItem *it = css_layout->takeAt(css_layout->count() - 1);
			// Regelzeilen sind SUB-LAYOUTS — nur `delete it` ließ Kinder als Waisen
			// im Frame stapeln (Johann 02.12: "zusammengequetscht/ineinander").
			if (QLayout *sub = it->layout()) {
				while (QLayoutItem *si = sub->takeAt(0)) {
					if (QWidget *w = si->widget())
						w->deleteLater();
					delete si;
				}
			} else if (QWidget *w = it->widget()) {
				w->deleteLater();
			}
			delete it;
			css_rows->pop_back();
			if (collect_css())
				schedule_save();
			rebuild_deferred(); // Johann 03.12: geloeschte Zeile -> Box neu aufbauen
		});

	// IMP-H7: Karten-Vorlage per Pfad-Eingabe (statt Dropdown). leer =
	// klassischer Weg (template_id leer); einfacher Name = Vorlagen-Ordner;
	// voller Pfad = direkte .html-Datei anywhere. Wechsel -> write_card neu +
	// Browser-Source-Reload (spec: Document-Neuerstellung), gequetscht per Timer.
	auto *tpl_grp = new HandleLineGroupBox(QStringLiteral("VORLAGE"), style_section);
	// Figma Runde 5: die Box SELBST ist die inset-Bar (367×51): Label oben innen,
	// darunter Feld + Download-Chip — keine zusaetzliche Kopfzeilen-Bar.
	tpl_grp->setProperty("tbNoHeaderBar", true);
	tpl_grp->setToolTip(
		QStringLiteral("Pfad zur Vorlagen-HTML. Leer = index.html (classic). Einfacher Name (z.B. minimal) = "
			       "Vorlagen-Ordner; voller Pfad = direkte Datei. Ordner-Icon wählt eine .html."));
	tpl_grp->setAttribute(Qt::WA_StyledBackground, true);
	// VORLAGE-Frame = card_bg + chip_border, Radius 4. Runde 13: Ebene 2 — der
	// Titel ist das erste Element: Frame-Rand -> Titel-Schrift (sichtbare Ink-
	// Oberkante), Titel-Schrift -> Feld, Feld -> Rand (links/rechts/unten) und
	// Feld | Download-Chip sind alle kSpaceSection. Die Ink-Lage kommt aus den
	// Font-Metriken (Titel-Rect beginnt an der Innenkante, Text oben ausgerichtet).
	tpl_grp->ensurePolished();
	const QFontMetrics tpl_fm(tpl_grp->font());
	const QRect tpl_ink = tpl_fm.tightBoundingRect(QStringLiteral("VORLAGE"));
	const int tpl_ink_top = std::max(0, tpl_fm.ascent() + tpl_ink.top()); // Ink-Oberkante im Titel-Rect
	const int tpl_title_top = std::max(0, tb_metrics::kSpaceSection - tpl_ink_top);
	// Versalien enden auf der Zeile ueber der Baseline (Baseline = Titel-Oberkante + ascent).
	const int tpl_title_zone = tpl_title_top + tpl_fm.ascent() + tb_metrics::kSpaceSection;
	tpl_grp->setStyleSheet(QStringLiteral(
		"QGroupBox { padding: 0px; margin: 0px; padding-top: %3px; border: 1px solid %1; border-radius: 4px;"
		" background-color: %2; }"
		"QGroupBox::title { subcontrol-origin: padding; subcontrol-position: top left; left: %4px; top: %5px;"
		" padding: 0px; }")
			.arg(tb_group_border_color(), tb_palette::css(tb_palette::card_bg()))
			.arg(tpl_title_zone)
			.arg(tb_metrics::kGroupPadL)
			.arg(tpl_title_top));
	auto *tpl_grp_layout = new QVBoxLayout(tpl_grp);
	tpl_grp_layout->setContentsMargins(tb_metrics::kGroupPadL, 0, tb_metrics::kGroupPadR, tb_metrics::kFramePadB);
	tpl_grp_layout->setSpacing(tb_metrics::kGroupRowGap);
	auto *tpl_row = new QHBoxLayout();
	tpl_row->setContentsMargins(0, 0, 0, 0);
	tpl_row->setSpacing(tb_metrics::kGroupRowGap); // Runde 13: Ebene 2 — Feld | Download-Chip
	auto *tpl_edit = new QLineEdit(style_section);
	tpl_edit->setObjectName(QStringLiteral("tbTemplatePath"));
	tpl_edit->setPlaceholderText(QStringLiteral("index.html (leer = classic) oder Pfad zur Vorlage"));
	tpl_edit->setToolTip(tpl_grp->toolTip());
	tpl_edit->setFixedHeight(fh);
	tpl_edit->setProperty("tbInBar", true); // Figma Runde 4: randlos in der VORLAGE-inset-Bar
	tpl_edit->setProperty("tbFieldBar", true); // Figma Group 1 (SVG): eigenes Feld inset_field + accent (QSS-Regel nach tbInBar gewinnt)
	// Beim Laden: absoluten Pfad im Vorlagen-Ordner auf einfachen Namen normalisieren
	tpl_edit->setText(normalize_template_id(QString::fromUtf8(card.template_id.c_str())));
	tpl_edit->setCursorPosition(0);
	// ToolTip zeigt immer den vollen Pfad (unabhängig von der Anzeige)
	tpl_edit->setToolTip(QString::fromUtf8(card.template_id.c_str()));
	tpl_edit->setAccessibleName(
		QStringLiteral("Vorlagenpfad der Karte %1").arg(QString::fromUtf8(card.id.c_str())));
	auto *tpl_pick = new IconSquareButton(btn_sz, style_section);
	tpl_pick->setObjectName(QStringLiteral("tbTemplatePick"));
	tpl_pick->setIcon(palette_icon("download.svg"));
	tpl_pick->setIconSize(QSize(22, 22));
	tpl_pick->setToolTip(QStringLiteral("Vorlagen-Datei (.html) auswählen"));
	tpl_pick->setAccessibleName(QStringLiteral("Vorlagen-Datei (.html) auswählen"));
	tpl_pick->setProperty("class", "iconbtn");
	tpl_pick->setProperty("tbChip", true);
	tpl_pick->set_fixed_w(btn_sz + tb_metrics::kChipExtraW); // Figma: 30x29
	tpl_row->addWidget(tpl_edit, 1);
	tpl_row->addWidget(tpl_pick);
	tpl_grp_layout->addLayout(tpl_row);
	style_layout->addWidget(tpl_grp);
	// Für refresh_templates_ui() (State-Änderung von außen) am Row erreichbar.
	card_widget->setProperty("tbHasTemplate", true);

	// QCompleter listing all .html files in templates_dir() for quick pick.
	{
		const std::string tpl_dir = textbox_html::templates_dir();
		if (!tpl_dir.empty()) {
			QStringList html_files;
			std::error_code ec;
			for (const auto &entry :
			     std::filesystem::directory_iterator(std::filesystem::u8path(tpl_dir), ec)) {
				if (!entry.is_regular_file())
					continue;
				const std::string name = entry.path().filename().u8string();
				if (name.size() >= 6 && name.compare(name.size() - 5, 5, ".html") == 0) {
					html_files.append(QString::fromUtf8(name.c_str()));
				}
			}
			if (!html_files.isEmpty()) {
				html_files.sort(Qt::CaseInsensitive);
				auto *completer = new QCompleter(html_files, style_section);
				completer->setCaseSensitivity(Qt::CaseInsensitive);
				completer->setFilterMode(Qt::MatchContains);
				tb_style_completer_popup(completer);
				tpl_edit->setCompleter(completer);
			}
		}
	}

	// Runde 10: Collapse-Zustand des Stil-Bereichs persistent (wie die Sections) —
	// rebuild_rows nach ▼/▶ einer Section klappte ihn sonst wieder auf.
	const bool style_collapsed = m_style_collapsed.value(QString::fromStdString(card_id), false);
	style_section->setVisible(!style_collapsed);
	style_section->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
	inner_layout->addWidget(style_section);
	if (style_collapsed) {
		style_toggle_btn->setIcon(palette_icon("chevron_right.svg"));
		style_toggle_btn->setToolTip(QStringLiteral("Stil-Optionen ausklappen"));
	}

	connect(style_toggle_btn, &QPushButton::clicked, this,
		[this, card_id, style_section, style_toggle_btn, refresh_item]() {
		// M7-2: isHidden() statt isVisible() — isVisible() ist auch bei
		// verstecktem Dock-Parent false und flippt das Chevron-Icon vor dem
		// echten State-Change.
		const bool expand = style_section->isHidden();
		style_section->setVisible(expand);
		m_style_collapsed[QString::fromStdString(card_id)] = !expand;
		style_toggle_btn->setIcon(palette_icon(expand ? "chevron_down.svg" : "chevron_right.svg"));
		style_toggle_btn->setToolTip(expand ? QStringLiteral("Stil-Optionen einklappen")
					    : QStringLiteral("Stil-Optionen ausklappen"));
		refresh_item();
	});

	auto *actions_layout = new QHBoxLayout();
	actions_layout->setContentsMargins(0, 0, 0, 0);
	actions_layout->setSpacing(tb_metrics::kActionGap); // Runde 13: Ebene 1 — beide Buttons 50/50

	auto *to_scene_btn = new QPushButton(QStringLiteral("Zu Szene"), card_widget);
	to_scene_btn->setObjectName(QStringLiteral("tbBtnGreen"));
	to_scene_btn->setFixedHeight(fh + tb_metrics::kActionExtra); // Figma Group 1 (SVG): 31
	to_scene_btn->setToolTip(
		QStringLiteral("Karte als Text-Quelle in die aktuelle Szene legen oder aktualisieren"));

	auto *clear_src_btn = new QPushButton(QStringLiteral("Leeren"), card_widget);
	clear_src_btn->setObjectName(QStringLiteral("tbBtnRed"));
	clear_src_btn->setFixedHeight(fh + tb_metrics::kActionExtra); // Figma Group 1 (SVG): 31
	clear_src_btn->setToolTip(QStringLiteral("Text der Quelle auf leer setzen — die Quelle bleibt in der Szene"));
	clear_src_btn->setProperty("tbDanger", true);
	{
		/* Figma Runde 6: dock_qss begrenzt QPushButton auf die Bar-Hoehe (max-height) —
		 * die Aktions-Buttons lokal freigeben, nur Hoehe. Runde 13: QSS-min/max-height
		 * ist die INHALTS-Hoehe (ohne 1-px-Rahmen) — wie bei den Chips Aussenhoehe =
		 * setFixedHeight, sonst war der Button 33 statt 31 hoch und sass 5 px tiefer
		 * im Layout-Slot (Karten-Unterrand 5 statt kSpaceCard). */
		const QString h_qss = QStringLiteral("QPushButton { min-height: %1px; max-height: %1px; }")
					      .arg(fh + tb_metrics::kActionExtra - 2);
		to_scene_btn->setStyleSheet(h_qss);
		clear_src_btn->setStyleSheet(h_qss);
		// Runde 13: nach dem Polish (QSS setzt min/max) die Aussenhoehe fest
		// machen — max < min liess QLayout den Button im Slot versetzen.
		for (QPushButton *b : {to_scene_btn, clear_src_btn})
			new FixedHeightGuard(b, fh + tb_metrics::kActionExtra);
	}

	// Figma Group 1: exakt gleiche Breiten (50/50) unabhaengig von der Textlaenge.
	to_scene_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	clear_src_btn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	actions_layout->addWidget(to_scene_btn, 1);
	actions_layout->addWidget(clear_src_btn, 1);
	inner_layout->addLayout(actions_layout);

	// Kein Spacer unter den Buttons — Item-Höhe = Content-SizeHint, damit unter
	// „Zu Szene“/„Leeren“ kein Rest-Spacing steht (Johann 28.11).

	// IMP-H7: Pfad-Eingabe -> debounce (Tippen soll nicht jeden Character
	// reloaden), Picker -> sofort übernehmen.
	auto *tpl_timer = new QTimer(style_section);
	tpl_timer->setSingleShot(true);
	tpl_timer->setInterval(650);
	connect(tpl_edit, &QLineEdit::textChanged, tpl_timer, [tpl_timer]() { tpl_timer->start(); });
	connect(tpl_timer, &QTimer::timeout, this, [this, card_id, tpl_guard = QPointer<QLineEdit>(tpl_edit)]() {
		// IMP-S: style_section (und damit tpl_edit) kann vor dem Timeout
		// zerstört sein — QPointer guardet den dangling Zeiger.
		if (!tpl_guard)
			return;
		const QString t = tpl_guard->text().trimmed();
		// Beim Speichern: absoluten Pfad im Vorlagen-Ordner auf einfachen Namen normalisieren
		const QString normalized = normalize_template_id(t);
		TextboxCard *c = find_card_mut(card_id);
		if (!c || c->template_id == normalized.toUtf8().toStdString())
			return;
		apply_template_id(card_id, normalized.toUtf8().toStdString());
	});
	connect(tpl_pick, &QPushButton::clicked, this, [this, card_id, tpl_edit]() {
		const QString start = QString::fromUtf8(textbox_html::templates_dir().c_str());
		const QString chosen = QFileDialog::getOpenFileName(
			this, QStringLiteral("Vorlage wählen"), start,
			QStringLiteral("Vorlagen (*.html);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty()) {
			// Picker: absoluten Pfad im Vorlagen-Ordner auf einfachen Namen normalisieren
			const QString normalized = normalize_template_id(chosen);
			tpl_edit->setText(normalized);
			tpl_edit->setCursorPosition(0);
			apply_template_id(card_id, normalized.toUtf8().toStdString());
		}
	});

	connect(to_scene_btn, &QPushButton::clicked, this, [this, card_id]() {
		if (TextboxCard *c = find_card_mut(card_id)) {
			blog(LOG_INFO, "[textbox] Sende Karte '%s' an aktuelle Szene", card_id.c_str());
			// Explizites Senden hebt ein vorheriges "Leeren" auf und blendet das Item ein.
			if (c->cleared) {
				c->cleared = false;
				save_state();
			}
			textbox_scene::send_to_current_scene(*c, state_.settings, true);
		}
	});

	connect(clear_src_btn, &QPushButton::clicked, this, [this, card_id]() {
		if (TextboxCard *c = find_card_mut(card_id)) {
			capture_undo_snapshot(this, state_); // IMP-Q: Undo stellt den Text wieder her
			// Persistent leeren: Szenenwechsel, Neustart, Reload und Heal schreiben
			// die Quelle leer, bis "Zu Szene" oder eine Bearbeitung kommt.
			c->cleared = true;
			save_state();
			textbox_scene::update_everywhere(*c, true, state_.settings);
		}
	});

	connect(del_btn, &QPushButton::clicked, this, [this, card_id]() {
		if (state_.find(card_id))
			capture_undo_snapshot(this, state_);
		if (state_.remove_card(card_id)) {
			save_state();
		}
		// Karte weg -> HTML-Datei ebenfalls löschen, sonst bleiben Orphan-Dateien.
		std::error_code ec;
		std::filesystem::remove(std::filesystem::u8path(textbox_html::cards_dir() + "/" +
								textbox_html::sanitize_card_id(card_id) + ".html"),
					ec);
		// Platzierung sichern: Undo legt die Quelle dort wieder an, wo sie war.
		auto placements = textbox_scene::remove_everywhere(card_id);
		if (!placements.empty())
			g_removed_placements[card_id] = std::move(placements);
		rebuild_rows_keep_scroll(); // Nachbarkarten bleiben stehen, kein Sprung ans Ende
	});

	connect(dup_btn, &QPushButton::clicked, this, [this, card_id]() {
		const TextboxCard *src = find_card_mut(card_id);
		if (!src)
			return;
		capture_undo_snapshot(this, state_);
		TextboxCard copy = *src;
		TextboxCard &nc = state_.add_card();
		const std::string new_id = nc.id;
		nc = copy;
		nc.id = new_id;
		nc.cleared = false; // neue Karte: wie bisher mit Text senden
		create_row_item(nc);
		update_card_list_height();
		refresh_top_row();
		save_state();
		bool any_text = !nc.zeile1.empty() || !nc.zeile2.empty() || !nc.zeile3.empty();
		for (const auto &r : nc.rows)
			if (!r.value.empty())
				any_text = true;
		if (any_text)
			textbox_scene::send_to_current_scene(nc, state_.settings);
		else
			textbox_scene::reload_everywhere(nc, state_.settings);
	});

	// ID-Umbenennung: validate, alte HTML-Datei + Sources entfernen, Widget neu bauen.
	connect(id_edit, &QLineEdit::editingFinished, this, [this, card_id, id_edit, schedule_save]() {
		const QString t = id_edit->text().trimmed();
		static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));
		const std::string new_id = t.toStdString();
		if (new_id == card_id)
			return;
		if (!re.match(t).hasMatch() || find_card_mut(new_id)) {
			id_edit->setText(QString::fromUtf8(card_id.c_str()));
			return;
		}
		TextboxCard *c = find_card_mut(card_id);
		if (!c)
			return;
		capture_undo_snapshot(this, state_);
		std::error_code ec;
		std::filesystem::remove(std::filesystem::u8path(textbox_html::cards_dir() + "/" +
								textbox_html::sanitize_card_id(card_id) + ".html"),
					ec);
		const bool had_text = [&c]() {
			if (!c->zeile1.empty() || !c->zeile2.empty() || !c->zeile3.empty())
				return true;
			for (const auto &r : c->rows)
				if (!r.value.empty())
					return true;
			return false;
		}();
		c->id = new_id;
		save_state();
		// Vorhandene Quelle umbenennen (obs_source_set_name) statt löschen + neu
		// anlegen: alle Szenen-Items behalten Transform, Filter, Crop und Ebene.
		if (textbox_scene::rename_source(card_id, *c, state_.settings)) {
			textbox_scene::update_everywhere(*c, false, state_.settings);
		} else if (textbox_scene::source_exists(card_id)) {
			// Fallback (neuer Name schon belegt): bisheriges Verhalten.
			textbox_scene::remove_everywhere(card_id);
			if (had_text)
				textbox_scene::send_to_current_scene(*c, state_.settings);
			else
				textbox_scene::reload_everywhere(*c, state_.settings);
		} else {
			// Keine Quelle vorhanden: nur HTML unter der neuen ID schreiben.
			textbox_scene::reload_everywhere(*c, state_.settings);
		}
		// Widget mit neuer ID neu aufbauen (alte Handler capturen die alte ID).
		rebuild_rows();
		// IMP-R: Dirty-Eintrag mit der NEUEN ID (die alte ID existiert nicht mehr).
		mark_card_dirty_and_schedule(this, new_id);
	});

	// Als QListWidgetItem in die Liste einfügen
	item->setData(Qt::UserRole, QString::fromUtf8(card.id.c_str()));
	QSize sh0 = card_widget->sizeHint();
	// Johann 03.12 (Session 149): deterministische Breiten-Kappe wie refresh_item; contentsRect war nach Expand-Aufblaehung 334.
	const int vw0 = tbCardList_->width() - tb_metrics::kCardWidthInset;
	if (vw0 > 0)
		sh0.setWidth(vw0); // Breiten-Cap wie refresh_item
	item->setSizeHint(sh0);
	tbCardList_->addItem(item);
	tbCardList_->setItemWidget(item, card_widget);
	return item;
}

void TextboxDock::rebuild_rows()
{
	tbCardList_->clear();

	for (const auto &card : state_.cards) {
		create_row_item(card);
	}
	update_card_list_height();
	refresh_top_row();
	// Runde 9: Scrollbar kann nach Rebuild ein-/ausblenden -> Card-Flucht neu messen.
	QTimer::singleShot(0, this, [this] { apply_top_row_margins(); });
}

void TextboxDock::rebuild_rows_keep_scroll()
{
	// Undo/Loeschen bauen alle Karten neu. Lag der Fokus in einer Karte (oder auf
	// dem Undo-Button, der danach deaktiviert wird), schob Qt ihn zum naechsten
	// Widget der Fokuskette — den zuletzt gebauten Karten — und dock_scroll_
	// scrollte dorthin (Sprung ans Listenende). Fokus aufs Dock selbst (Strg+Z
	// bleibt aktiv) und die Scroll-Position ueber den Rebuild halten.
	if (QWidget *fw = QApplication::focusWidget(); fw && isAncestorOf(fw))
		setFocus(Qt::OtherFocusReason);
	QPointer<QScrollBar> vb = dock_scroll_ ? dock_scroll_->verticalScrollBar() : nullptr;
	const int keep = vb ? vb->value() : 0;
	rebuild_rows();
	if (!vb)
		return;
	vb->setValue(keep);
	// Die neue Content-Hoehe kommt erst mit dem naechsten Layout-Durchlauf an.
	QTimer::singleShot(0, this, [vb, keep] {
		if (vb)
			vb->setValue(keep);
	});
}

/* Johann 02.12: PTZ steuert seine quadratische Button-Groesse ueber den
 * gebpolishten Font des QDockWidget (Theme font-size, Density) und rechnet
 * sie im showEvent neu. Unser Dock mass im Konstruktor den ungepolishten
 * App-Font -> 30px statt der PTZ-Groesse. Jetzt identischer Mechanismus:
 * bei erstem Show (und Theme-Wechsel) Groesse neu rechnen, alle
 * IconSquareButtons/Combos/Edits/Textbuttons resize und Karten neu bauen. */
void TextboxDock::refresh_icon_sizes()
{
	const int sz = tb_bar_h(tbCardList_ ? static_cast<QWidget *>(tbCardList_) : static_cast<QWidget *>(this)); // Figma Group 1 (SVG): 29
	if (sz <= 0 || sz == m_icon_sz_applied)
		return;
	m_icon_sz_applied = sz;
	for (QPushButton *b : findChildren<QPushButton *>()) {
		if (auto *sb = dynamic_cast<IconSquareButton *>(b))
			sb->set_square_size(sz);
		else if (auto *g = b->findChild<QObject *>(QStringLiteral("tbFixedHeightGuard"), Qt::FindDirectChildrenOnly);
			 g && b->objectName() == QLatin1String("tbToolUndo"))
			static_cast<FixedHeightGuard *>(g)->set_height(b, sz); // Guard folgt der neuen Groesse
		else
			b->setFixedHeight(sz);
	}
	// Runde 11: Felder IN einer gerahmten Header-Bar (tbInBar-Combos) 2 px
	// kleiner — die Bar selbst bleibt so 29 hoch (SVG y27..56).
	for (QComboBox *c : findChildren<QComboBox *>())
		c->setFixedHeight(c->property("tbInBar").toBool() ? tb_inbar_h(sz) : sz);
	for (QLineEdit *e : findChildren<QLineEdit *>()) {
		// Der Edit einer Header-Combo wird von der Combo selbst platziert;
		// eine feste Hoehe liesse ihn unten aus der 27er-Combo ragen.
		auto *owner = qobject_cast<QComboBox *>(e->parentWidget());
		if (owner && owner->property("tbInBar").toBool())
			continue;
		e->setFixedHeight(sz);
	}
	if (auto *del = dynamic_cast<IconSquareButton *>(profil_del_btn_))
		del->set_square_size(tb_inbar_h(sz)); // Overlay so hoch wie die Combo
	position_profil_del_btn(); // Overlay-Papierkorb nach Groessenwechsel neu ausrichten
	rebuild_rows(); // Karten enthalten die Buttons mit neuer Groesse
}

void TextboxDock::showEvent(QShowEvent *event)
{
	QWidget::showEvent(event);
	// Ab-/Andocken oder Verschieben des OBS-Docks: Such-Popup schliessen (es ist
	// ein eigenes Fenster und wuerde sonst an der alten Position stehen bleiben).
	if (!dock_signals_connected_) {
		for (QWidget *p = parentWidget(); p; p = p->parentWidget()) {
			if (auto *dw = qobject_cast<QDockWidget *>(p)) {
				connect(dw, &QDockWidget::topLevelChanged, this, [this](bool) { hide_search_popup("dock floating changed"); });
				connect(dw, &QDockWidget::dockLocationChanged, this,
					[this](Qt::DockWidgetArea) { hide_search_popup("dock moved"); });
				dock_signals_connected_ = true;
				break;
			}
		}
	}
	refresh_icon_sizes();
	// Johann 02.12: Theme-Font propagiert erst nach dem ersten Show — ein
	// spaeter Check fangt die PTZ-Groesse (48px) verlaesslich.
	QTimer::singleShot(500, this, &TextboxDock::refresh_icon_sizes);
	QTimer::singleShot(2000, this, &TextboxDock::refresh_icon_sizes);
	QTimer::singleShot(4000, this, &TextboxDock::refresh_icon_sizes);
	// Runde 10: Dock-Toggle (aus-/einblenden) — Baender+Panel sofort im naechsten
	// Event-Loop an die Card-Flucht, nicht erst nach 500 ms (kein Layoutrest).
	QTimer::singleShot(0, this, [this] { apply_top_row_margins(); });
	QTimer::singleShot(500, this, [this] { apply_top_row_margins(); });
	QTimer::singleShot(2000, this, [this] { apply_top_row_margins(); });
}

void TextboxDock::apply_top_row_margins()
{
	// Johann 02.12: Top-Row rechter Rand = Karten-Rechter Rand (Viewport 6px
	// Padding + Scrollbar-Gutter abgezogen). Deferred aufgerufen, damit die
	// finale Widget-Groesse nach Resize-Propagation benutzt wird.
	if (!top_row_ || !tb_top_row_ || !tbCardList_)
		return;
	const int vw = tbCardList_->viewport()->width();
	// Karten-Paint endet bei viewport-rechts minus 6px Karten-Padding -> Top-Row-
	// Content muss exakt dort enden -> rm = (tw - vw) + 6 (Johann 03.12: Rand
	// bündig mit Karten; alte Formel tw-vw-2 liess die Top-Row 8px überstehen).
	(void)vw;
	top_row_->setContentsMargins(0, 0, 0, 0);
	// Runde 12: Header-/Toolbar-Band ueber die volle Dock-Breite (SVG x1..404):
	// Anker-Layouts ohne Seitenrand, die Baender fuellen das contentsRect des
	// Docks (innerhalb des 1-px-OBSDock-Rahmens) und schliessen links/rechts
	// buendig an die Dock-Kante an. Die Karten bleiben eingerueckt.
	if (top_anchor_)
		top_anchor_->setContentsMargins(0, 0, 0, 0);
	if (bottom_anchor_)
		bottom_anchor_->setContentsMargins(0, 0, 0, 0);
	// Card-Flucht (gemessene Karten-Item-Kante, Pane-x 12..402 bei 428er Pane;
	// ohne Karte die tb_metrics-Fallbacks) — nur noch fuer die Kartenflaeche.
	int anchor_l = tb_metrics::kCardAnchorL;
	int anchor_r = tb_metrics::kCardAnchorR;
	if (tbCardList_->count() > 0 && tbCardList_->viewport()) {
		const QRect ir = tbCardList_->visualItemRect(tbCardList_->item(0));
		if (ir.isValid() && ir.width() > 0) {
			const QPoint tl = tbCardList_->viewport()->mapTo(this, ir.topLeft());
			const int l = tl.x();
			const int r = width() - (tl.x() + ir.width());
			if (l >= 0 && r >= 0 && l + r < width()) {
				anchor_l = l;
				anchor_r = r;
			}
		}
	}
	// Kartenflaeche des Panels in der Card-Flucht (Pixelspalten, panel-lokal).
	if (panel_) {
		const int off = panel_->mapTo(this, QPoint(0, 0)).x();
		panel_->setProperty("tbFluchtL", anchor_l - off);
		panel_->setProperty("tbFluchtR", width() - anchor_r - 1 - off);
		panel_->update();
	}
	// Combo-Breiten aus den Stretch-Faktoren 149:235 im Header-Bar; der
	// Papierkorb liegt als Overlay in der Profil-Combo.
	position_profil_del_btn();
}

void TextboxDock::position_profil_del_btn()
{
	if (!profil_select_ || !profil_del_btn_)
		return;
	QLineEdit *le = profil_select_->lineEdit();
	const int bw = profil_del_btn_->width();
	const int bh = profil_del_btn_->height();
	// Rechtsbuendig an der Edit-Flaeche (= vor dem Dropdown-Pfeil), vertikal mittig.
	const int right = le ? le->geometry().right() + 1 : profil_select_->width() - 22;
	profil_del_btn_->move(qMax(0, right - bw), qMax(0, (profil_select_->height() - bh) / 2));
	profil_del_btn_->raise();
	if (le)
		le->setTextMargins(0, 0, bw, 0); // Text laeuft nicht unter den Papierkorb
}

void TextboxDock::resizeEvent(QResizeEvent *event)
{
	QWidget::resizeEvent(event);
	refresh_icon_sizes(); // Idempotenz ueber m_icon_sz_applied
	QTimer::singleShot(0, this, [this] { apply_top_row_margins(); });
}

void TextboxDock::update_card_list_height()
{
	if (!tbCardList_)
		return;
	// Qt6.8 berechnet den Scroll-Range von QListWidget mit Item-Widgets falsch
	// (nur ~12px statt voller Content — Johann 01.12: Scroll sprang first→last).
	// Die Liste bekommt daher ihre volle Content-Höhe als Minimum; der echte
	// Scroll läuft über dock_scroll_ (QScrollArea), dessen Range dadurch >0 wird.
	// Jeder Pfad, der Items hinzufuegt oder deren Hoehe aendert (Add, Duplizieren,
	// Reorder, Section-/Stil-Toggle, Regelzeilen) muss hierher.
	// QListView legt jedes Item mit spacing() ober- UND unterhalb ab (Item-Rect =
	// sizeHint + 2*spacing); die alte Summe (+spacing*(n-1)) war pro Karte ~4px
	// zu klein -> bei 14 Karten fehlten ~60px, die letzte Karte war abgeschnitten.
	const int n = tbCardList_->count();
	int h = 0;
	for (int i = 0; i < n; ++i)
		h += tbCardList_->item(i)->sizeHint().height();
	h += 2 * tbCardList_->spacing() * n;
	// Innenabstand Liste->Viewport (QSS padding-top, Rahmen) gemessen, sobald gelayoutet.
	// Runde 13: QSS-padding oben UND unten (kListPadTop/-Bottom) — letzte Karte ->
	// Toolbar-Band = Item-Spacing + kListPadBottom = kSpaceDock.
	int insets = tb_metrics::kListPadTop + tb_metrics::kListPadBottom;
	if (tbCardList_->isVisible() && tbCardList_->viewport())
		insets = std::max(insets, tbCardList_->height() - tbCardList_->viewport()->height());
	tbCardList_->setMinimumHeight(h + insets);
}

void TextboxDock::apply_search_filter()
{
	if (!card_search_)
		return;
	auto *v = static_cast<SearchReorderView *>(card_search_->view());
	if (!v)
		return;
	const QString q = card_search_->lineEdit() ? card_search_->lineEdit()->text().trimmed() : QString();
	for (int i = 0; i < card_search_->count(); ++i) {
		const bool match = q.isEmpty() || card_search_->itemText(i).contains(q, Qt::CaseInsensitive) ||
				   card_search_->itemData(i).toString().contains(q, Qt::CaseInsensitive);
		v->setRowHidden(i, !match);
	}
}

void TextboxDock::update_search_entry(const std::string &card_id)
{
	if (!card_search_)
		return;
	const TextboxCard *c = state_.find(card_id);
	if (!c)
		return;
	const QString id_q = QString::fromUtf8(card_id.c_str());
	// Gleiche Regel wie refresh_top_row/Reorder: id + zeile3.
	const QString label = card_search_label(id_q, QString::fromUtf8(c->zeile3.c_str()));
	const QSignalBlocker blocker(card_search_);
	const QString prev_text = card_search_->lineEdit() ? card_search_->lineEdit()->text() : QString();
	for (int j = 0; j < card_search_->count(); ++j) {
		if (card_search_->itemData(j).toString() == id_q) {
			if (card_search_->itemText(j) != label)
				card_search_->setItemText(j, label);
			break;
		}
	}
	if (card_search_->lineEdit() && card_search_->lineEdit()->text() != prev_text)
		card_search_->lineEdit()->setText(prev_text);
	apply_search_filter();
}

void TextboxDock::hide_search_popup(const char *why)
{
	if (search_popup_ && search_popup_->isVisible()) {
		blog(LOG_INFO, "[textbox] SearchPopup closed: %s", why);
		search_popup_->hide();
	}
}

void TextboxDock::hideEvent(QHideEvent *event)
{
	// Dock ausgeblendet/geschlossen/abgedockt: das Topmost-Popup (eigenes
	// Tool-Fenster) darf nicht allein stehen bleiben.
	hide_search_popup("dock hidden");
	QFrame::hideEvent(event);
}

void TextboxDock::rebuild_deferred()
{
	// Johann 03.12: Karten-Layout-Aenderungen (Collapse/Expand, Regel add/delete,
	// Profil-Wechsel) bauen alle Karten im naechsten Event-Loop neu — hide/show +
	// refresh_item liess Items mit altem SizeHint (halb leere Box). Deferred, damit
	// Signal-Handler ihre eigenen Widgets nicht mitten in der Execution loeschen.
	const int sv = tbCardList_->verticalScrollBar()->value();
	QTimer::singleShot(0, this, [this, sv]() {
		// Gescrollt wird dock_scroll_: Position halten, sonst sprang die Ansicht
		// beim Auf-/Zuklappen oder "+" (Fokus wanderte in eine andere Karte).
		rebuild_rows_keep_scroll();
		tbCardList_->verticalScrollBar()->setValue(sv);
	});
}

void TextboxDock::sync_profil_del_state()
{
	if (!profil_del_btn_ || !profil_select_)
		return;
	const int idx = profil_select_->currentIndex();
	const bool valid = idx > 0 && idx < profil_select_->count() &&
			   !profil_select_->itemData(idx).toString().isEmpty();
	profil_del_btn_->setEnabled(valid);
}

void TextboxDock::apply_template_id(const std::string &card_id, const std::string &template_id)
{
	TextboxCard *c = find_card_mut(card_id);
	if (!c)
		return;
	c->template_id = template_id;

	// Spec F2b: Template-Wechsel = Document-Neuerstellung -> Reload der
	// Browser-Quellen (farbliche Live-Pushes laufen über die CSS-Vars im Template).
	save_state();
	textbox_scene::reload_everywhere(*c, state_.settings);
	refresh_templates_ui();

	if (template_id.empty()) {
		set_dock_status(QStringLiteral("Karte %1: Vorlage „index.html“ (classic)")
					.arg(QString::fromUtf8(card_id.c_str())),
				false);
	} else if (textbox_html::render_template_html(*c, template_id, true).empty()) {
		// IMP-M: Pfad existiert/lesbar? Sonst fällt write_card still auf
		// classic zurück — ohne Hinweis wäre das für den Nutzer unsichtbar.
		set_dock_status(QStringLiteral("Vorlage \"%1\" nicht gefunden — Karte %2 nutzt „index.html“ (classic)")
					.arg(QString::fromUtf8(template_id.c_str()),
					     QString::fromUtf8(card_id.c_str())),
				true);
	} else {
		set_dock_status(QStringLiteral("Vorlage \"%1\" auf Karte %2 angewendet")
					.arg(QString::fromUtf8(template_id.c_str()),
					     QString::fromUtf8(card_id.c_str())),
				false);
	}
}

void TextboxDock::refresh_templates_ui()
{
	// IMP-H7: Vorlagen sind Pfad-Eingaben — spiegle nur den State-Wert in die
	// Felder (keine Ordner-Discovery mehr; der Pfad ist die Wahrheit).
	for (int i = 0; i < tbCardList_->count(); ++i) {
		QListWidgetItem *item = tbCardList_->item(i);
		if (!item)
			continue;
		QWidget *w = tbCardList_->itemWidget(item);
		if (!w || !w->property("tbHasTemplate").toBool())
			continue;
		QLineEdit *edit = w->findChild<QLineEdit *>(QStringLiteral("tbTemplatePath"));
		if (!edit)
			continue;
		const std::string card_id = w->property("tbCardId").toString().toUtf8().toStdString();
		const TextboxCard *card = find_card_mut(card_id);
		const QString cur = card ? QString::fromUtf8(card->template_id.c_str()) : QString();
		const QSignalBlocker blocker(edit);
		const QString display = normalize_template_id(cur);
		if (edit->text() != display) {
			edit->setText(display);
			edit->setCursorPosition(0);
		}
		// ToolTip immer mit vollem Pfad aktualisieren
		edit->setToolTip(cur);
	}
}

void TextboxDock::on_open_templates_folder()
{
	const std::string dir = textbox_html::templates_dir();
	if (dir.empty()) {
		set_dock_status(QStringLiteral("Vorlagen-Ordner konnte nicht bestimmt werden."), true);
		return;
	}

	// Beispiele seeden, wenn der user-Ordner noch leer ist (kopiert aus dem
	// builtin-Data-Verzeichnis; Überschreiben existierender Dateien = NO-OP).
	const std::string builtin = textbox_html::builtin_templates_dir();
	if (!builtin.empty()) {
		std::error_code ec;
		for (const auto &entry : std::filesystem::directory_iterator(builtin, ec)) {
			if (!entry.is_regular_file())
				continue;
			const std::filesystem::path dst = std::filesystem::u8path(dir) / entry.path().filename();
			if (std::filesystem::exists(dst, ec))
				continue;
			std::filesystem::copy_file(entry.path(), dst, std::filesystem::copy_options::overwrite_existing,
						   ec);
		}
	}
	refresh_templates_ui();

	const QUrl url = QUrl::fromLocalFile(QString::fromUtf8(dir.c_str()));
	if (!QDesktopServices::openUrl(url)) {
		set_dock_status(
			QStringLiteral("Ordner konnte nicht geöffnet werden: %1").arg(QString::fromUtf8(dir.c_str())),
			true);
		return;
	}
	set_dock_status(QStringLiteral("Vorlagen-Ordner geöffnet: %1").arg(QString::fromUtf8(dir.c_str())), false);
}

void TextboxDock::on_copy_template_from_classic()
{
	bool ok = false;
	const QString raw_name =
		QInputDialog::getText(this, QStringLiteral("Vorlage aus index.html (classic) kopieren"),
				      QStringLiteral("Vorlagename (Datei <name>.html im Vorlagen-Ordner):"),
				      QLineEdit::Normal, QStringLiteral("meine-vorlage"), &ok);
	if (!ok)
		return;
	QString name = raw_name.trimmed();
	name.replace(QRegularExpression(QStringLiteral("[^a-zA-Z0-9_-]")), QStringLiteral("_"));
	if (name.isEmpty()) {
		set_dock_status(QStringLiteral("Bitte einen Vorlagennamen eingeben."), true);
		return;
	}

	const std::string src_path = textbox_html::resolve_textbox_path(state_.settings);
	QFile src(QString::fromUtf8(src_path.c_str()));
	if (!src.open(QIODevice::ReadOnly)) {
		set_dock_status(
			QStringLiteral("index.html (classic) nicht lesbar: %1").arg(QString::fromUtf8(src_path.c_str())),
			true);
		return;
	}
	const QByteArray contents = src.readAll();
	src.close();
	if (contents.isEmpty()) {
		set_dock_status(QStringLiteral("index.html (classic) ist leer."), true);
		return;
	}

	const std::string dir = textbox_html::templates_dir();
	if (dir.empty()) {
		set_dock_status(QStringLiteral("Vorlagen-Ordner konnte nicht bestimmt werden."), true);
		return;
	}
	const QString dst = QString::fromUtf8(dir.c_str()) + "/" + name + ".html";
	QFile out(dst);
	if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
		set_dock_status(QStringLiteral("Vorlage konnte nicht geschrieben werden: %1").arg(dst), true);
		return;
	}
	out.write(contents);
	out.close();

	refresh_templates_ui();
	set_dock_status(QStringLiteral("Vorlage \"%1\" aus index.html kopiert").arg(name), false);
}

void TextboxDock::refresh_top_row()
{
	if (profil_select_) {
		const QSignalBlocker blocker(profil_select_);
		profil_select_->clear();
		profil_select_->addItem(QStringLiteral("(keines)"), QString());
		int active_idx = 0;
		for (std::size_t i = 0; i < state_.quick_profiles.size(); ++i) {
			const QString qname = QString::fromUtf8(state_.quick_profiles[i].name.c_str());
			profil_select_->addItem(qname, qname);
			if (state_.quick_profiles[i].name == state_.active_profile)
				active_idx = static_cast<int>(i) + 1;
		}
		profil_select_->setCurrentIndex(active_idx);
		sync_profil_del_state();
	}

	if (card_search_) {
		const QSignalBlocker blocker(card_search_);
		const QString prev_text = card_search_->currentText();
		card_search_->clear();
		for (const auto &card : state_.cards) {
			const QString id_q = QString::fromUtf8(card.id.c_str());
			card_search_->addItem(card_search_label(id_q, QString::fromUtf8(card.zeile3.c_str())), id_q);
		}
		card_search_->setCurrentIndex(-1);
		if (card_search_->lineEdit())
			card_search_->lineEdit()->setText(prev_text);
		// clear() hat die Zeilen-Hidden-Flags verworfen -> Filter neu anwenden.
		apply_search_filter();
	}
}

void TextboxDock::apply_quick_profile(const std::string &name)
{
	if (name.empty())
		return;

	std::vector<std::string> prev_ids;
	prev_ids.reserve(state_.cards.size());
	for (const auto &c : state_.cards)
		prev_ids.push_back(c.id);

	const bool exists = std::any_of(state_.quick_profiles.begin(), state_.quick_profiles.end(),
					[&name](const TextboxQuickProfile &qp) { return qp.name == name; });
	if (!exists)
		return;
	// Undo-Snapshot vor dem Anwenden: umfasst Karten UND active_profile.
	capture_undo_snapshot(this, state_);
	if (state_.apply_quick_profile(name)) {
		state_.active_profile = name;
		save_state();
		sync_all_cards_live(prev_ids);
		rebuild_rows();
		set_dock_status(QString("Profil \"%1\" geladen").arg(QString::fromStdString(name)), false);
	}
}

void TextboxDock::flash_row(const std::string &card_id)
{
	if (card_id.empty() || !tbCardList_)
		return;
	const QString target_id = QString::fromUtf8(card_id.c_str());
	for (int i = 0; i < tbCardList_->count(); ++i) {
		QListWidgetItem *item = tbCardList_->item(i);
		if (!item)
			continue;
		QWidget *w = tbCardList_->itemWidget(item);
		if (!w || w->property("tbCardId").toString() != target_id)
			continue;
		// Runde 13: die Liste hat keinen eigenen Scroll-Bereich (volle Content-
		// Hoehe, update_card_list_height) — gescrollt wird dock_scroll_. Karte
		// mittig, bzw. bei hoeher als der Viewport: Kartenoberkante kSpaceDock
		// unter dem Header-Band.
		if (dock_scroll_ && dock_scroll_->widget() && tbCardList_->viewport()) {
			if (QLayout *cl = dock_scroll_->widget()->layout())
				cl->activate();
			const QRect r = tbCardList_->visualItemRect(item);
			const QPoint top = tbCardList_->viewport()->mapTo(dock_scroll_->widget(), r.topLeft());
			QScrollBar *vb = dock_scroll_->verticalScrollBar();
			const int vh = dock_scroll_->viewport()->height();
			const int target = (r.height() + 2 * tb_metrics::kSpaceDock <= vh)
						   ? top.y() - (vh - r.height()) / 2
						   : top.y() - tb_metrics::kSpaceDock;
			vb->setValue(std::clamp(target, vb->minimum(), vb->maximum()));
		}
		w->setProperty("tbFlash", QStringLiteral("true"));
		if (QStyle *st = w->style()) {
			st->unpolish(w);
			st->polish(w);
		}
		w->update();
		QPointer<QWidget> w_ptr(w);
		QTimer::singleShot(1200, this, [w_ptr]() {
			if (!w_ptr)
				return;
			w_ptr->setProperty("tbFlash", QVariant());
			if (QStyle *st = w_ptr->style()) {
				st->unpolish(w_ptr.data());
				st->polish(w_ptr.data());
			}
			w_ptr->update();
		});
		break;
	}
}

void TextboxDock::on_add_card()
{
	const TextboxCard &card = state_.add_card();
	create_row_item(card);
	update_card_list_height();
	refresh_top_row();
	save_state();
}

void TextboxDock::sync_all_cards_live(const std::vector<std::string> &previous_ids)
{
	auto was_present = [&previous_ids](const std::string &id) {
		return std::find(previous_ids.begin(), previous_ids.end(), id) != previous_ids.end();
	};
	for (std::size_t i = 0; i < previous_ids.size(); ++i) {
		if (cancel_ && *cancel_)
			return;
		const std::string &old_id = previous_ids[i];
		if (state_.find(old_id))
			continue;
		// Undo einer ID-Umbenennung: an derselben Listenposition steht jetzt eine
		// ID ohne Quelle -> vorhandene Quelle umbenennen statt löschen + neu
		// anlegen (Szenen-Items behalten Transform/Filter/Crop).
		if (i < state_.cards.size()) {
			const TextboxCard &nc = state_.cards[i];
			if (!was_present(nc.id) && !textbox_scene::source_exists(nc.id) &&
			    textbox_scene::source_exists(old_id) &&
			    textbox_scene::rename_source(old_id, nc, state_.settings))
				continue;
		}
		auto placements = textbox_scene::remove_everywhere(old_id);
		if (!placements.empty())
			g_removed_placements[old_id] = std::move(placements);
	}
	for (const auto &card : state_.cards) {
		if (cancel_ && *cancel_)
			return;
		// IMP-L3: Nach Undo eines Löschens existiert die Browser-Quelle nicht
		// mehr — update_everywhere würde sie nie reanlegen. Neu angelegt wird
		// sie nur, wenn die Karte vorher eine hatte (gesicherte Platzierung) und
		// Text hat — dann dort, wo sie war. Leere Karten bekommen keine Quelle.
		// Eine geleerte Karte (cleared) hatte ihr Szenen-Item noch: es kommt an
		// derselben Stelle zurueck, write_card/push_update schreiben es leer.
		if (!textbox_scene::source_exists(card.id)) {
			auto it = g_removed_placements.find(card.id);
			if (it != g_removed_placements.end() && card_has_any_text(card) &&
			    textbox_scene::restore_source(card, state_.settings, it->second) > 0) {
				g_removed_placements.erase(it);
				continue;
			}
		}
		// Quelle vorhanden: live aktualisieren; sonst nur die Karten-HTML schreiben.
		textbox_scene::update_everywhere(card, false, state_.settings);
	}
}

void TextboxDock::set_dock_status(const QString &msg, bool is_error)
{
	if (!msg.isEmpty()) {
		tb_event_log(tb_event_log_dir_from_state_path(state_path_), msg.toUtf8().toStdString());
	}
	if (!dock_status_lbl_)
		return;
	dock_status_lbl_->setText(msg);
	{
		QPalette pal = dock_status_lbl_->palette();
		if (is_error) {
			pal.setColor(QPalette::WindowText, tb_palette::error_text());
		} else {
			pal.setColor(QPalette::WindowText, palette().color(QPalette::Mid));
		}
		dock_status_lbl_->setPalette(pal);
	}
	dock_status_lbl_->setVisible(!msg.isEmpty());
	if (dock_status_close_)
		dock_status_close_->setVisible(!msg.isEmpty());
	// c1: Auto-dismiss — Fehler bleiben 15 s sichtbar, Infos 6 s.
	if (!dock_status_timer_) {
		dock_status_timer_ = new QTimer(this);
		dock_status_timer_->setSingleShot(true);
		connect(dock_status_timer_, &QTimer::timeout, this, [this]() {
			if (dock_status_lbl_)
				dock_status_lbl_->setVisible(false);
			if (dock_status_close_)
				dock_status_close_->setVisible(false);
		});
	}
	dock_status_timer_->stop();
	dock_status_timer_->start(is_error ? 15000 : 6000);
}

void TextboxDock::apply_import_result(const textbox_import::TextboxImportResult &res)
{
	capture_undo_snapshot(this, state_);
	const auto &punkte = !res.punkte.empty() ? res.punkte : res.service.punkte;
	blog(LOG_INFO, "[textbox] Import übernommen: %zu Einträge", punkte.size());
	const std::size_t total_items = punkte.size();
	while (state_.cards.size() < total_items) {
		state_.add_card(); // IMP-T: next_id-vergabene IDs — indexbasierte IDs kollidierten mit bestehenden Karten nach Löschungen
	}
	if (static_cast<int>(state_.cards.size()) + 1 > state_.next_id)
		state_.next_id = static_cast<int>(state_.cards.size()) + 1;

	std::vector<textbox_ai::AiPoint> enriched;
	enriched.reserve(total_items);
	for (std::size_t i = 0; i < total_items; ++i) {
		enriched.push_back(textbox_ai::AiPoint{punkte[i].nr, punkte[i].zeilen, punkte[i].titel});
	}
	const auto ref_table = load_reference_table(state_.settings.referenz_path);
	if (!ref_table.empty()) {
		textbox_ai::enrich_titles_from_reference(enriched, ref_table);
	}

	for (std::size_t i = 0; i < total_items; ++i) {
		state_.cards[i].zeile1 = enriched[i].zeile1;
		state_.cards[i].zeile2 = enriched[i].zeile2;
		state_.cards[i].zeile3 = enriched[i].zeile3;
		// IMP-R: importierte Zeilen überschreiben alte rows (rows gewinnen
		// sonst in effective_rows und der Import wäre unsichtbar).
		state_.cards[i].rows.clear();
		state_.cards[i].cleared = false; // neuer Inhalt hebt "Leeren" auf
	}
	// Überzählige Bestandskarten bereinigen, damit keine alten Einträge stehen bleiben.
	for (std::size_t i = total_items; i < state_.cards.size(); ++i) {
		if (!is_standard_card(state_.cards[i], i))
			state_.cards[i].zeile1.clear();
		state_.cards[i].zeile2.clear();
		state_.cards[i].zeile3.clear();
		state_.cards[i].rows.clear();
	}

	save_state();
	for (std::size_t i = 0; i < state_.cards.size(); ++i) {
		if (cancel_ && *cancel_)
			return;
		textbox_scene::update_everywhere(state_.cards[i], false, state_.settings);
	}
	rebuild_rows();
}

void TextboxDock::on_open_import_dialog()
{
	set_dock_status(QStringLiteral("Datenarchiv geöffnet"), false);

	QWidget *mw = static_cast<QWidget *>(obs_frontend_get_main_window());
	QDialog dlg(mw ? mw : this);
	dlg.setProperty("tbPluginDialog", true); // Palette-Refresh: bei OBS-Design-Wechsel neu zeichnen
	dlg.setObjectName(QStringLiteral("tbImportDialog"));
	dlg.setWindowTitle(QStringLiteral("Datenarchiv"));
	dlg.setMinimumSize(fontMetrics().averageCharWidth() * 90, fontMetrics().height() * 24);

	/* 1.2.70: Querformat-Fenster mit linker Kategorie-Schiene — exakt das Muster
	 * des OBS-Settings-Fensters (QListWidget "listWidget" links +
	 * QStackedWidget "settingsPages", currentRowChanged -> setCurrentIndex).
	 * Jede Seite scrollt für sich: nach URL-Import wächst der Detail-Block über
	 * die Bildschirmhöhe hinaus, Buttons blieben sonst off-screen. */
	auto *dlg_layout = new QHBoxLayout(&dlg);
	dlg_layout->setContentsMargins(0, 0, 0, 0);
	dlg_layout->setSpacing(0);

	auto *rail = new QListWidget(&dlg);
	rail->setObjectName(QStringLiteral("tbImportRail"));
	rail->setAccessibleName(QStringLiteral("Datenarchiv-Kategorien"));
	rail->setAttribute(Qt::WA_MacShowFocusRect, false);
	rail->setFixedWidth(220);
	rail->setSpacing(0);
	rail->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	rail->setSelectionMode(QAbstractItemView::SingleSelection);
	/* Icons pro Kategorie wie die OBS-Settings-Sidebar. */
	rail->setIconSize(QSize(18, 18));
	rail->addItem(new QListWidgetItem(palette_icon("file.svg"), QStringLiteral("Datei-Import")));
	rail->addItem(new QListWidgetItem(palette_icon("globe.svg"), QStringLiteral("Daten von URL")));
	rail->addItem(new QListWidgetItem(palette_icon("spark.svg"), QStringLiteral("AI-Import")));
	dlg_layout->addWidget(rail);

	auto *pages = new QStackedWidget(&dlg);
	pages->setObjectName(QStringLiteral("tbImportPages"));
	auto *right_col = new QWidget(&dlg);
	right_col->setObjectName(QStringLiteral("tbImportRight"));
	auto *right_layout = new QVBoxLayout(right_col);
	right_layout->setContentsMargins(0, 0, 0, 0);
	right_layout->setSpacing(0);
	right_layout->addWidget(pages, 1);
	dlg_layout->addWidget(right_col, 1);
	connect(rail, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

	const QMargins page_margins(24, 24, 24, 16);
	QVBoxLayout *page_file = nullptr;
	QVBoxLayout *page_url = nullptr;
	QVBoxLayout *page_ai = nullptr;
	pages->addWidget(tb_make_dialog_page(QStringLiteral("tbImportPageFile"), page_margins, page_file));
	pages->addWidget(tb_make_dialog_page(QStringLiteral("tbImportPageUrl"), page_margins, page_url));
	pages->addWidget(tb_make_dialog_page(QStringLiteral("tbImportPageAi"), page_margins, page_ai));
	for (int i = 0; i < pages->count(); ++i)
		pages->widget(i)->setAccessibleName(rail->item(i)->text());

	// Gruppe 1: Daten von URL (+ Kopfdaten-Auswahl)
	auto *google_group = new QGroupBox(QStringLiteral("Daten von URL"), &dlg);
	auto *google_layout = new QVBoxLayout(google_group);
	google_layout->setContentsMargins(12, 16, 12, 12);
	google_layout->setSpacing(8);
	google_group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

	auto *google_info = new QLabel(QStringLiteral("JSON-Antworten von einer URL laden"), google_group);
	google_info->setWordWrap(true);

	auto *lbl_form_id = new QLabel(QStringLiteral("Form-ID"), google_group);
	lbl_form_id->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string init_form_id = state_.settings.google_form_id;
	auto *edit_form_id = new QLineEdit(QString::fromUtf8(init_form_id.c_str()), google_group);
	edit_form_id->setPlaceholderText(QStringLiteral("Google-Form-ID"));
	edit_form_id->setAccessibleName(QStringLiteral("Google-Form-ID"));

	auto *lbl_token_path = new QLabel(QStringLiteral("Token-Pfad"), google_group);
	lbl_token_path->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string init_token_path = state_.settings.token_path.empty()
						    ? textbox_import::default_token_path_str()
						    : state_.settings.token_path;
	auto *edit_token_path = new QLineEdit(QString::fromUtf8(init_token_path.c_str()), google_group);
	edit_token_path->setPlaceholderText(QString::fromUtf8(textbox_import::default_token_path_str()));
	edit_token_path->setAccessibleName(QStringLiteral("OAuth-Token-Pfad"));

	connect(edit_form_id, &QLineEdit::editingFinished, this, [this, edit_form_id]() {
		const std::string new_id = edit_form_id->text().trimmed().toUtf8().toStdString();
		if (state_.settings.google_form_id != new_id) {
			state_.settings.google_form_id = new_id;
			save_state();
			set_dock_status(QStringLiteral("Form-ID geändert"), false);
		}
	});

	connect(edit_token_path, &QLineEdit::editingFinished, this, [this, edit_token_path]() {
		std::string new_tp = edit_token_path->text().trimmed().toUtf8().toStdString();
		if (new_tp.empty())
			new_tp = textbox_import::default_token_path_str();
		if (state_.settings.token_path != new_tp) {
			state_.settings.token_path = new_tp;
			save_state();
			set_dock_status(QStringLiteral("Token-Pfad geändert"), false);
		}
	});

	auto *api_btn = new QPushButton(QStringLiteral("Daten von URL holen"), google_group);
	api_btn->setObjectName(QStringLiteral("tbBtnApiImport"));
	api_btn->setIcon(palette_icon("download.svg"));
	api_btn->setIconSize(QSize(22, 22));

	auto *status_lbl = new QLabel(QStringLiteral("Bereit."), google_group);
	status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	status_lbl->setWordWrap(true);

	// Kopfdaten-Container innerhalb Gruppe 1 (erst nach erfolgreichem Laden sichtbar)
	auto *kopf_group = new QWidget(google_group);
	kopf_group->setObjectName(QStringLiteral("tbKopfContainer"));
	auto *kopf_layout = new QVBoxLayout(kopf_group);
	kopf_layout->setContentsMargins(0, 6, 0, 0);
	kopf_layout->setSpacing(6);

	auto *lbl_service_select = new QLabel(QStringLiteral("Einreichung auswählen"), kopf_group);
	lbl_service_select->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *service_combo = new QComboBox(kopf_group);
	service_combo->setObjectName(QStringLiteral("tbServiceSelect"));
	service_combo->setFixedHeight(tb_icon_sz(this));
	service_combo->setAccessibleName(QStringLiteral("Einreichungsauswahl"));
	// Sehr lange Einreichungs-Items würden sonst das Content-Widget auf
	// mehrere tausend Pixel Breite aufblähen (QComboBox::minimumSizeHint =
	// längstes Item). Items werden vom Combo ohnehin elidiert.
	service_combo->setMinimumWidth(0);
	service_combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	service_combo->setMinimumContentsLength(16);

	auto *lbl_service_preview = new QLabel(kopf_group);
	lbl_service_preview->setObjectName(QStringLiteral("tbServicePreview"));
	lbl_service_preview->setWordWrap(true);

	auto *kopf_fields_row = new QHBoxLayout();
	kopf_fields_row->setContentsMargins(0, 0, 0, 0);
	kopf_fields_row->setSpacing(6);

	auto *kopf_fields_box = new QWidget(kopf_group);
	kopf_fields_box->setObjectName(QStringLiteral("tbKopfFieldsBox"));
	auto *kopf_fields_layout = new QVBoxLayout(kopf_fields_box);
	kopf_fields_layout->setContentsMargins(0, 0, 0, 0);
	kopf_fields_layout->setSpacing(4);

	auto *kopf_edit_btn = new QPushButton(kopf_group);
	kopf_edit_btn->setObjectName(QStringLiteral("tbBtnKopfEdit"));
	kopf_edit_btn->setFixedSize(tb_icon_sz(this), tb_icon_sz(this)); // Johann 01.12: einheitliche Quadratgröße
	kopf_edit_btn->setIcon(palette_icon("rename.svg"));
	kopf_edit_btn->setIconSize(QSize(22, 22));
	kopf_edit_btn->setToolTip(QStringLiteral("Anzuzeigende Kopfdaten-Felder auswählen"));
	kopf_edit_btn->setAccessibleName(QStringLiteral("Kopfdaten-Felder auswählen"));

	kopf_fields_row->addWidget(kopf_fields_box, 1);
	kopf_fields_row->addWidget(kopf_edit_btn, 0, Qt::AlignTop);

	auto *service_apply_btn = new QPushButton(QStringLiteral("In Karten übernehmen"), kopf_group);
	service_apply_btn->setObjectName(QStringLiteral("tbBtnServiceApply"));

	kopf_layout->addWidget(lbl_service_select);
	kopf_layout->addWidget(service_combo);
	kopf_layout->addWidget(lbl_service_preview);
	kopf_layout->addLayout(kopf_fields_row);
	kopf_layout->addWidget(service_apply_btn);
	kopf_group->setVisible(false);

	google_layout->addWidget(google_info);
	google_layout->addWidget(lbl_form_id);
	google_layout->addWidget(edit_form_id);
	google_layout->addWidget(lbl_token_path);
	google_layout->addWidget(edit_token_path);
	google_layout->addWidget(api_btn);
	google_layout->addWidget(status_lbl);
	google_layout->addWidget(kopf_group);
	page_url->addWidget(google_group);
	page_url->addStretch(1);

	// Seite „Datei-Import“ (CSV / XLSX / ZIP): Button vollbreit + Hinweis + Status
	auto *csv_btn = new QPushButton(QStringLiteral("Datei importieren (CSV / XLSX / ZIP) …"), &dlg);
	csv_btn->setObjectName(QStringLiteral("tbBtnCsvImport"));
	auto *csv_hint = new QLabel(QStringLiteral("CSV/XLSX-Tabellen oder ZIP-Archive werden als Karten importiert."),
				    &dlg);
	csv_hint->setObjectName(QStringLiteral("tbHint"));
	csv_hint->setWordWrap(true);
	/* Status des Datei-Imports auf der eigenen Seite; die Einreichungs-/
	 * Kopfdaten-Auswahl danach liegt (wie beim URL-Import) unter „Daten von URL“. */
	auto *file_status_lbl = new QLabel(&dlg);
	file_status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	file_status_lbl->setWordWrap(true);
	page_file->addWidget(csv_btn);
	page_file->addWidget(csv_hint);
	page_file->addWidget(file_status_lbl);
	page_file->addStretch(1);

	// Gruppe 3 (M5 D3): AI-Import (PDF/Dokument)
	auto *ai_group = new QGroupBox(QStringLiteral("AI-Import (PDF/Dokument)"), &dlg);
	ai_group->setObjectName(QStringLiteral("tbAiImportGroup"));
	auto *ai_layout = new QVBoxLayout(ai_group);
	ai_layout->setContentsMargins(12, 16, 12, 12);
	ai_layout->setSpacing(8);
	ai_group->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

	auto *lbl_ai_file = new QLabel(QStringLiteral("Dokument (PDF / DOCX)"), ai_group);
	lbl_ai_file->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *ai_file_row = new QHBoxLayout();
	ai_file_row->setSpacing(6);
	auto *ai_file_edit = new QLineEdit(ai_group);
	ai_file_edit->setObjectName(QStringLiteral("tbAiFilePath"));
	ai_file_edit->setPlaceholderText(QStringLiteral("PDF- oder DOCX-Datei auswählen …"));
	ai_file_edit->setAccessibleName(QStringLiteral("AI-Import-Dokumentpfad"));
	auto *ai_file_btn = new QPushButton(QStringLiteral("Datei wählen …"), ai_group);
	ai_file_btn->setObjectName(QStringLiteral("tbBtnAiFilePick"));
	ai_file_row->addWidget(ai_file_edit, 1);
	ai_file_row->addWidget(ai_file_btn);
	ai_layout->addWidget(lbl_ai_file);
	ai_layout->addLayout(ai_file_row);

	auto *lbl_ai_key = new QLabel(QStringLiteral("API-Key"), ai_group);
	lbl_ai_key->setObjectName(QStringLiteral("tbFieldLabel"));
	auto *ai_key_row = new QHBoxLayout();
	ai_key_row->setSpacing(6);
	std::string env_key_err;
	const std::string prefilled_key = textbox_ai::read_env_key(state_.settings.openrouter_key_path, env_key_err);
	auto *ai_key_edit = new QLineEdit(QString::fromUtf8(prefilled_key.c_str()), ai_group);
	ai_key_edit->setObjectName(QStringLiteral("tbAiApiKey"));
	ai_key_edit->setEchoMode(QLineEdit::Password);
	ai_key_edit->setAccessibleName(QStringLiteral("OpenRouter API-Key"));
	ai_key_edit->setPlaceholderText(QStringLiteral("OpenRouter API-Key (leer = lokale Offline-Analyse)"));
	/* Ui4: kein Auge-Emoji — natives Text-Toggle (OBS-Style: Text, kein Glyph). */
	auto *ai_key_toggle = new QPushButton(QStringLiteral("Key zeigen"), ai_group);
	ai_key_toggle->setObjectName(QStringLiteral("tbBtnAiKeyToggle"));
	ai_key_toggle->setToolTip(QStringLiteral("API-Key ein-/ausblenden"));
	ai_key_row->addWidget(ai_key_edit, 1);
	ai_key_row->addWidget(ai_key_toggle);
	ai_layout->addWidget(lbl_ai_key);
	ai_layout->addLayout(ai_key_row);

	connect(ai_key_toggle, &QPushButton::clicked, &dlg, [ai_key_edit, ai_key_toggle]() {
		const bool now_visible = ai_key_edit->echoMode() != QLineEdit::Password;
		ai_key_edit->setEchoMode(now_visible ? QLineEdit::Password : QLineEdit::Normal);
		ai_key_toggle->setText(now_visible ? QStringLiteral("Key zeigen") : QStringLiteral("Key verbergen"));
	});

	// Einklappbarer Master-Prompt (default ausgeklappt)
	auto *prompt_group = new QGroupBox(QStringLiteral("Master-Prompt"), ai_group);
	prompt_group->setObjectName(QStringLiteral("tbAnimGroup"));
	prompt_group->setCheckable(true);
	prompt_group->setChecked(true);
	prompt_group->setAccessibleName(QStringLiteral("Master-Prompt ein/ausklappen"));
	auto *prompt_group_layout = new QVBoxLayout(prompt_group);
	prompt_group_layout->setContentsMargins(8, 8, 8, 8);
	prompt_group_layout->setSpacing(6);

	auto *prompt_body = new QWidget(prompt_group);
	auto *prompt_body_layout = new QVBoxLayout(prompt_body);
	prompt_body_layout->setContentsMargins(0, 0, 0, 0);
	prompt_body_layout->setSpacing(6);

	const std::string init_prompt = state_.settings.ai_system_prompt.empty() ? textbox_ai::kDefaultSystemPrompt
										 : state_.settings.ai_system_prompt;
	QPlainTextEdit *ai_prompt_edit = new PromptTabEdit(QString::fromUtf8(init_prompt.c_str()), prompt_body);
	ai_prompt_edit->setObjectName(QStringLiteral("tbAiSystemPrompt"));
	ai_prompt_edit->setAccessibleName(QStringLiteral("Master-Prompt"));
	ai_prompt_edit->setFixedHeight(fontMetrics().height() * 8);

	auto *ai_prompt_reset_btn = new QPushButton(QStringLiteral("Zurücksetzen"), prompt_body);
	ai_prompt_reset_btn->setObjectName(QStringLiteral("tbBtnAiPromptReset"));
	prompt_body_layout->addWidget(ai_prompt_edit);
	prompt_body_layout->addWidget(ai_prompt_reset_btn);
	prompt_body->setVisible(true);
	prompt_group_layout->addWidget(prompt_body);
	connect(prompt_group, &QGroupBox::toggled, prompt_body, &QWidget::setVisible);
	ai_layout->addWidget(prompt_group);

	connect(ai_prompt_reset_btn, &QPushButton::clicked, &dlg, [this, ai_prompt_edit]() {
		ai_prompt_edit->setPlainText(QString::fromUtf8(textbox_ai::kDefaultSystemPrompt));
		state_.settings.ai_system_prompt.clear();
		save_state();
	});

	auto *ai_start_btn = new QPushButton(QStringLiteral("Starten"), ai_group);
	ai_start_btn->setObjectName(QStringLiteral("tbBtnAiStart"));
	ai_layout->addWidget(ai_start_btn);

	auto *ai_status_lbl = new QLabel(prefilled_key.empty() ? QStringLiteral("Kein API-Key – lokale Offline-Analyse")
							       : QStringLiteral("Bereit für AI-Import."),
					 ai_group);
	ai_status_lbl->setObjectName(QStringLiteral("tbImportStatus"));
	ai_status_lbl->setWordWrap(true);
	ai_layout->addWidget(ai_status_lbl);

	connect(ai_key_edit, &QLineEdit::textChanged, &dlg, [ai_status_lbl](const QString &txt) {
		if (txt.trimmed().isEmpty()) {
			ai_status_lbl->setText(QStringLiteral("Kein API-Key – lokale Offline-Analyse"));
		} else {
			ai_status_lbl->setText(QStringLiteral("Bereit für AI-Import."));
		}
	});

	// AI-Preview-Box (Tabelle + Quellen-Label + Übernehmen)
	auto *ai_preview_group = new QGroupBox(QStringLiteral("Vorschau"), ai_group);
	auto *ai_preview_layout = new QVBoxLayout(ai_preview_group);
	ai_preview_layout->setContentsMargins(10, 14, 10, 10);
	ai_preview_layout->setSpacing(8);

	auto *ai_source_lbl = new QLabel(ai_preview_group);
	ai_source_lbl->setObjectName(QStringLiteral("tbAiSourceLabel"));
	ai_source_lbl->setWordWrap(true);

	auto *ai_table = new QTableWidget(0, 3, ai_preview_group);
	ai_table->setObjectName(QStringLiteral("tbAiPreviewTable"));
	ai_table->setHorizontalHeaderLabels({
		QStringLiteral("Zeile 1"),
		QStringLiteral("Zeile 2"),
		QStringLiteral("Zeile 3"),
	});
	ai_table->horizontalHeader()->setStretchLastSection(true);
	ai_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
	ai_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
	ai_table->verticalHeader()->setVisible(false);
	ai_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
	ai_table->setSelectionBehavior(QAbstractItemView::SelectRows);
	ai_table->setMinimumHeight(fontMetrics().height() * 10);

	auto *ai_apply_btn = new QPushButton(QStringLiteral("Übernehmen"), ai_preview_group);
	ai_apply_btn->setObjectName(QStringLiteral("tbBtnAiApply"));

	ai_preview_layout->addWidget(ai_source_lbl);
	ai_preview_layout->addWidget(ai_table);
	ai_preview_layout->addWidget(ai_apply_btn);
	ai_preview_group->setVisible(false);
	ai_layout->addWidget(ai_preview_group);

	page_ai->addWidget(ai_group);
	page_ai->addStretch(1);

	// Ergebnis-/Fehler-Label unterhalb
	auto *error_lbl = new QLabel(&dlg);
	error_lbl->setObjectName(QStringLiteral("tbImportError"));
	error_lbl->setWordWrap(true);
	error_lbl->setVisible(false);
	error_lbl->setContentsMargins(24, 8, 24, 16);
	right_layout->addWidget(error_lbl); // dialogweit unter allen Seiten sichtbar
	{
		int w = 1280, h = 760;
		if (auto *scr = QGuiApplication::primaryScreen()) {
			const QRect avail = scr->availableGeometry();
			w = std::min(w, avail.width() - 40);
			h = std::min(h, avail.height() - 80);
		}
		dlg.resize(w, h);
	}

	auto pending_ai_res = std::make_shared<textbox_ai::AiResult>();
	auto loaded_services = std::make_shared<std::vector<textbox_import::TextboxService>>();

	auto get_service_fields =
		[](const textbox_import::TextboxService &svc) -> std::vector<std::pair<std::string, std::string>> {
		if (!svc.fields.empty())
			return svc.fields;
		std::vector<std::pair<std::string, std::string>> fb;
		if (!svc.zeitstempel.empty())
			fb.emplace_back("Zeitstempel", svc.zeitstempel);
		if (!svc.woche.empty())
			fb.emplace_back("Woche", svc.woche);
		if (!svc.tag.empty())
			fb.emplace_back("Tag", svc.tag);
		if (!svc.verantwortlich.empty())
			fb.emplace_back("Verantwortlich", svc.verantwortlich);
		return fb;
	};

	auto collect_all_field_names = [loaded_services, get_service_fields]() -> std::vector<std::string> {
		std::vector<std::string> names;
		for (const auto &svc : *loaded_services) {
			for (const auto &kv : get_service_fields(svc)) {
				if (!kv.first.empty() &&
				    std::find(names.begin(), names.end(), kv.first) == names.end()) {
					names.push_back(kv.first);
				}
			}
		}
		return names;
	};

	auto get_selected_fields_for_service =
		[this, get_service_fields, collect_all_field_names](
			const textbox_import::TextboxService &svc) -> std::vector<std::pair<std::string, std::string>> {
		const auto all_svc_fields = get_service_fields(svc);
		const auto &cfg = state_.settings.kopf_fields;
		if (cfg.empty())
			return all_svc_fields;
		const auto all_names = collect_all_field_names();
		bool any_match = false;
		for (const auto &n : all_names) {
			if (std::find(cfg.begin(), cfg.end(), n) != cfg.end()) {
				any_match = true;
				break;
			}
		}
		if (!any_match)
			return all_svc_fields;
		std::vector<std::pair<std::string, std::string>> out;
		for (const auto &kv : all_svc_fields) {
			if (std::find(cfg.begin(), cfg.end(), kv.first) != cfg.end())
				out.push_back(kv);
		}
		return out;
	};

	auto format_service_joined =
		[get_selected_fields_for_service](const textbox_import::TextboxService &svc) -> QString {
		const auto sel = get_selected_fields_for_service(svc);
		QStringList parts;
		for (const auto &kv : sel) {
			parts.append(QStringLiteral("%1: %2").arg(QString::fromUtf8(kv.first.c_str()),
								  QString::fromUtf8(kv.second.c_str())));
		}
		return parts.join(QStringLiteral(" · "));
	};

	// Aktualisiert die dynamischen Kopfdaten-Labels für die gewählte Einreichung.
	auto update_kopf_labels = [kopf_fields_box, kopf_fields_layout,
				   get_selected_fields_for_service](const textbox_import::TextboxService &svc) {
		while (QLayoutItem *it = kopf_fields_layout->takeAt(0)) {
			if (QWidget *w = it->widget())
				delete w;
			delete it;
		}
		const auto sel = get_selected_fields_for_service(svc);
		for (const auto &kv : sel) {
			auto *lbl = new QLabel(QStringLiteral("%1: %2").arg(QString::fromUtf8(kv.first.c_str()),
									    QString::fromUtf8(kv.second.c_str())),
					       kopf_fields_box);
			lbl->setWordWrap(true);
			kopf_fields_layout->addWidget(lbl);
		}
	};

	auto refresh_services_view = [loaded_services, service_combo, lbl_service_preview, format_service_joined,
				      update_kopf_labels](int keep_index = 0) {
		if (loaded_services->empty())
			return;
		const int clamped_idx = std::clamp(keep_index, 0, static_cast<int>(loaded_services->size()) - 1);
		{
			const QSignalBlocker blocker(service_combo);
			service_combo->clear();
			QStringList preview_lines;
			for (const auto &svc : *loaded_services) {
				const QString joined = format_service_joined(svc);
				service_combo->addItem(joined.isEmpty() ? QStringLiteral("—") : joined);
				const std::size_t n_entries = count_service_blocks(svc);
				if (joined.isEmpty()) {
					preview_lines.append(QStringLiteral("• %1 Einträge").arg(n_entries));
				} else {
					preview_lines.append(
						QStringLiteral("• %1 · %2 Einträge").arg(joined).arg(n_entries));
				}
			}
			service_combo->setCurrentIndex(clamped_idx);
			lbl_service_preview->setText(preview_lines.join(QLatin1Char('\n')));
		}
		update_kopf_labels((*loaded_services)[static_cast<std::size_t>(clamped_idx)]);
	};

	connect(kopf_edit_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, service_combo, collect_all_field_names, refresh_services_view]() {
			const auto all_names = collect_all_field_names();
			QDialog edit_dlg(&dlg);
			edit_dlg.setProperty("tbPluginDialog", true); // Palette-Refresh: bei OBS-Design-Wechsel neu zeichnen
			edit_dlg.setObjectName(QStringLiteral("tbKopfEditDialog"));
			edit_dlg.setWindowTitle(QStringLiteral("Kopfdaten-Felder auswählen"));
			edit_dlg.setMinimumWidth(fontMetrics().averageCharWidth() * 30);

			auto *lay = new QVBoxLayout(&edit_dlg);
			lay->setContentsMargins(14, 14, 14, 14);
			lay->setSpacing(8);

			const auto &cfg = state_.settings.kopf_fields;
			bool has_overlap = false;
			for (const auto &n : all_names) {
				if (std::find(cfg.begin(), cfg.end(), n) != cfg.end()) {
					has_overlap = true;
					break;
				}
			}

			std::vector<std::pair<std::string, QCheckBox *>> checks;
			for (const auto &n : all_names) {
				auto *cb = new QCheckBox(QString::fromUtf8(n.c_str()), &edit_dlg);
				const bool checked = cfg.empty() || !has_overlap ||
						     (std::find(cfg.begin(), cfg.end(), n) != cfg.end());
				cb->setChecked(checked);
				lay->addWidget(cb);
				checks.emplace_back(n, cb);
			}

			/* QDialogButtonBox: plattform-native Reihenfolge (Windows OK|Abbrechen,
			 * macOS Abbrechen|OK) und OK als Default-Button (Enter bestaetigt). */
			auto *btn_box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &edit_dlg);
			auto *ok_btn = btn_box->button(QDialogButtonBox::Ok);
			ok_btn->setText(QStringLiteral("OK"));
			ok_btn->setObjectName(QStringLiteral("tbBtnKopfEditOk"));
			ok_btn->setDefault(true);
			auto *cancel_btn = btn_box->button(QDialogButtonBox::Cancel);
			cancel_btn->setText(QStringLiteral("Abbrechen"));
			cancel_btn->setObjectName(QStringLiteral("tbBtnKopfEditCancel"));
			lay->addWidget(btn_box);

			connect(btn_box, &QDialogButtonBox::accepted, &edit_dlg, &QDialog::accept);
			connect(btn_box, &QDialogButtonBox::rejected, &edit_dlg, &QDialog::reject);

			if (edit_dlg.exec() == QDialog::Accepted) {
				std::vector<std::string> chosen;
				for (const auto &pr : checks) {
					if (pr.second->isChecked())
						chosen.push_back(pr.first);
				}
				state_.settings.kopf_fields = std::move(chosen);
				save_state();
				refresh_services_view(service_combo->currentIndex());
				set_dock_status(QStringLiteral("Kopfdaten-Felder gespeichert"), false);
			}
		});

	connect(service_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), &dlg,
		[loaded_services, update_kopf_labels](int idx) {
			if (idx >= 0 && static_cast<std::size_t>(idx) < loaded_services->size()) {
				update_kopf_labels((*loaded_services)[static_cast<std::size_t>(idx)]);
			}
		});

	connect(service_apply_btn, &QPushButton::clicked, &dlg,
		[this, service_combo, loaded_services, status_lbl, update_kopf_labels, format_service_joined]() {
			const int idx = service_combo->currentIndex();
			if (idx < 0 || static_cast<std::size_t>(idx) >= loaded_services->size())
				return;
			const auto &svc = (*loaded_services)[static_cast<std::size_t>(idx)];
			textbox_import::ImportResult single_res;
			single_res.service = svc;
			single_res.woche = svc.woche;
			single_res.tag = svc.tag;
			single_res.verantwortlich = svc.verantwortlich;
			single_res.zeitstempel = svc.zeitstempel;
			single_res.punkte = svc.punkte;
			single_res.services = {svc};
			apply_import_result(single_res);
			update_kopf_labels(svc);
			const QString joined = format_service_joined(svc);
			const QString msg = joined.isEmpty() ? QStringLiteral("Übernommen")
							     : QStringLiteral("Übernommen: %1").arg(joined);
			status_lbl->setText(msg);
			set_dock_status(msg, false);
		});

	connect(ai_file_btn, &QPushButton::clicked, &dlg, [&dlg, ai_file_edit]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Dokument auswählen"), ai_file_edit->text(),
			QStringLiteral("Dokumente (*.pdf *.docx);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty()) {
			ai_file_edit->setText(chosen);
		}
	});

	QPointer<QDialog> dlg_ptr(&dlg);
	QPointer<TextboxDock> self_ptr(this);
	const auto cancel = cancel_;
	// Abbruch-Flag der Import-Jobs dieses Dialogs: gesetzt beim Schliessen des
	// Dialogs und im Dock-Destruktor. Bricht laufende WinHTTP-Anfragen, den
	// markitdown-Prozess und LLM-Retries ab (Threads enden dann schnell).
	const auto job_cancel = std::make_shared<std::atomic<bool>>(false);
	if (import_job_cancel_)
		import_job_cancel_->store(true);
	import_job_cancel_ = job_cancel;

	auto handle_success = [cancel, self_ptr, kopf_group, loaded_services, refresh_services_view, status_lbl,
			       file_status_lbl, error_lbl](const textbox_import::TextboxImportResult &res,
					  const QString &source_name = QString()) {
		if (*cancel || !self_ptr)
			return;
		self_ptr->apply_import_result(res);
		if (*cancel || !self_ptr)
			return;

		loaded_services->clear();
		if (!res.services.empty()) {
			*loaded_services = res.services;
		} else {
			textbox_import::TextboxService fallback_svc = res.service;
			if (fallback_svc.punkte.empty()) {
				fallback_svc.woche = res.woche;
				fallback_svc.tag = res.tag;
				fallback_svc.verantwortlich = res.verantwortlich;
				fallback_svc.zeitstempel = res.zeitstempel;
				fallback_svc.punkte = res.punkte;
			}
			loaded_services->push_back(std::move(fallback_svc));
		}

		refresh_services_view(0);
		kopf_group->setVisible(true);
		error_lbl->clear();
		error_lbl->setVisible(false);
		const std::size_t svc_count = loaded_services->size();
		const QString count_str = QStringLiteral("%1 Einreichungen gefunden").arg(svc_count);
		const QString msg =
			source_name.isEmpty()
				? QStringLiteral(
					  "%1 — 12 Karten befüllt — im Dock editierbar, „Zu Szene“ legt sie in die Szene.")
					  .arg(count_str)
				: QStringLiteral("%1 — Importiert: %2 Einträge (Quelle: %3)")
					  .arg(count_str)
					  .arg(res.punkte.size())
					  .arg(source_name);
		status_lbl->setText(msg);
		if (!source_name.isEmpty())
			file_status_lbl->setText(
				msg + QStringLiteral(" — Einreichung/Kopfdaten wählen unter „Daten von URL“."));
		self_ptr->set_dock_status(msg, false);
	};

	auto handle_error = [cancel, self_ptr, status_lbl, file_status_lbl, error_lbl](const std::string &err_msg) {
		if (*cancel || !self_ptr)
			return;
		const QString qerr = QString::fromUtf8(err_msg.c_str());
		error_lbl->setText(qerr);
		error_lbl->setVisible(true);
		status_lbl->setText(qerr);
		file_status_lbl->setText(qerr);
		self_ptr->set_dock_status(qerr, true);
	};

	connect(ai_start_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, cancel, job_cancel, dlg_ptr, self_ptr, api_btn, csv_btn, ai_start_btn, ai_file_edit, ai_key_edit,
		 ai_prompt_edit, ai_status_lbl, status_lbl, error_lbl, ai_preview_group, ai_source_lbl, ai_table,
		 pending_ai_res]() {
			QString doc_file = ai_file_edit->text().trimmed();
			if (doc_file.isEmpty()) {
				doc_file = QFileDialog::getOpenFileName(
					&dlg, QStringLiteral("Dokument auswählen"), QString(),
					QStringLiteral("Dokumente (*.pdf *.docx);;Alle Dateien (*.*)"), nullptr,
					dialog_options());
				if (doc_file.isEmpty())
					return;
				ai_file_edit->setText(doc_file);
			}

			const std::string prompt_str = ai_prompt_edit->toPlainText().trimmed().toUtf8().toStdString();
			state_.settings.ai_system_prompt =
				(prompt_str == textbox_ai::kDefaultSystemPrompt) ? "" : prompt_str;
			save_state();

			const std::string file_utf8 = doc_file.toUtf8().toStdString();
			const std::filesystem::path doc_fsp = std::filesystem::u8path(file_utf8);
			set_dock_status(QStringLiteral("AI-Import gestartet: %1")
						.arg(QString::fromUtf8(doc_fsp.filename().u8string().c_str())),
					false);
			const std::string api_key = ai_key_edit->text().trimmed().toUtf8().toStdString();
			const std::string sys_prompt = prompt_str.empty() ? textbox_ai::kDefaultSystemPrompt
									  : prompt_str;
			const std::string python_exe = state_.settings.markitdown_python;
			const std::string referenz_path = state_.settings.referenz_path;

			api_btn->setEnabled(false);
			csv_btn->setEnabled(false);
			ai_start_btn->setEnabled(false);
			ai_preview_group->setVisible(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			ai_status_lbl->setText(QStringLiteral("Text aus Dokument extrahieren..."));
			status_lbl->setText(QStringLiteral("Text aus Dokument extrahieren..."));

			// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
			std::thread([cancel, job_cancel, self_ptr, dlg_ptr, api_btn, csv_btn, ai_start_btn, ai_status_lbl,
				     status_lbl, error_lbl, ai_preview_group, ai_source_lbl, ai_table, pending_ai_res,
				     file_utf8, api_key, sys_prompt, python_exe, referenz_path]() {
				ActiveJobGuard job_guard;
				if (*cancel || *job_cancel)
					return;
				textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

				auto post_progress = [cancel, self_ptr, dlg_ptr, ai_status_lbl,
						      status_lbl](const std::string &msg) {
					if (*cancel || !self_ptr)
						return;
					const QString qmsg = QString::fromUtf8(msg.c_str());
					QMetaObject::invokeMethod(
						self_ptr.data(),
						[cancel, self_ptr, dlg_ptr, ai_status_lbl, status_lbl, qmsg]() {
							if (*cancel || !self_ptr || !dlg_ptr)
								return;
							ai_status_lbl->setText(qmsg);
							status_lbl->setText(qmsg);
						},
						Qt::QueuedConnection);
				};

				textbox_ai::AiResult ai_res;
				std::string fatal_err;

				try {
					std::string ext_err;
					const std::string text = textbox_ai::extract_document_text(
						file_utf8, python_exe, ext_err, job_cancel);
					if (*cancel)
						return;
					if (text.empty()) {
						throw std::runtime_error(
							ext_err.empty() ? "Kein Text im Dokument gefunden." : ext_err);
					}

					if (!api_key.empty()) {
						blog(LOG_INFO, "[textbox] AI-Import: Verwende OpenRouter LLM");
						try {
							ai_res = textbox_ai::process_with_llm(api_key, text, sys_prompt,
											      referenz_path,
											      post_progress, job_cancel);
							if (*cancel)
								return;
						} catch (const std::exception &llm_ex) {
							if (*cancel)
								return;
							blog(LOG_INFO,
							     "[textbox] AI-Import: Wechsle auf Offline-Fallback-Parser");
							post_progress(
								"Free-Tier nicht erreichbar – nutze lokalen Offline-Parser...");
							auto local_items = textbox_ai::parse_textbox_locally(text);
							if (local_items.empty())
								throw std::runtime_error(llm_ex.what());
							ai_res.items = std::move(local_items);
							ai_res.model_label = "Offline-Fallback";
						}
					} else {
						blog(LOG_INFO, "[textbox] AI-Import: Verwende lokalen Offline-Parser");
						post_progress("Kein API-Key – lokale Offline-Analyse");
						auto local_items = textbox_ai::parse_textbox_locally(text);
						if (local_items.empty()) {
							throw std::runtime_error(
								"Weder API-Key vorhanden noch konnte der lokale Parser Einträge erkennen.");
						}
						ai_res.items = std::move(local_items);
						ai_res.model_label = "Lokal (ohne API-Key)";
					}

					if (*cancel)
						return;

					const auto ref_table = load_reference_table(referenz_path);
					if (*cancel)
						return;
					if (!ref_table.empty()) {
						textbox_ai::enrich_titles_from_reference(ai_res.items, ref_table);
					}

					if (ai_res.items.empty()) {
						throw std::runtime_error("Keine Einträge erkannt.");
					}
				} catch (const std::exception &ex) {
					fatal_err = ex.what();
				}

				if (*cancel || !self_ptr)
					return;

				QMetaObject::invokeMethod(
					self_ptr.data(),
					[cancel, self_ptr, dlg_ptr, api_btn, csv_btn, ai_start_btn, ai_status_lbl,
					 status_lbl, error_lbl, ai_preview_group, ai_source_lbl, ai_table,
					 pending_ai_res, ai_res = std::move(ai_res),
					 fatal_err = std::move(fatal_err)]() mutable {
						if (*cancel || !self_ptr || !dlg_ptr)
							return;
						api_btn->setEnabled(true);
						csv_btn->setEnabled(true);
						ai_start_btn->setEnabled(true);

						if (!fatal_err.empty()) {
							const QString qerr = QString::fromUtf8(fatal_err.c_str());
							error_lbl->setText(qerr);
							error_lbl->setVisible(true);
							ai_status_lbl->setText(qerr);
							status_lbl->setText(qerr);
							self_ptr->set_dock_status(qerr, true);
							return;
						}

						*pending_ai_res = std::move(ai_res);
						const QString src_tag =
							QStringLiteral("AI-Import (%1)")
								.arg(QString::fromUtf8(
									pending_ai_res->model_label.c_str()));
						ai_source_lbl->setText(src_tag);

						ai_table->setRowCount(static_cast<int>(pending_ai_res->items.size()));
						for (std::size_t r = 0; r < pending_ai_res->items.size(); ++r) {
							const auto &pt = pending_ai_res->items[r];
							ai_table->setItem(static_cast<int>(r), 0,
									  new QTableWidgetItem(QString::fromUtf8(
										  pt.zeile1.c_str())));
							ai_table->setItem(static_cast<int>(r), 1,
									  new QTableWidgetItem(QString::fromUtf8(
										  pt.zeile2.c_str())));
							ai_table->setItem(static_cast<int>(r), 2,
									  new QTableWidgetItem(QString::fromUtf8(
										  pt.zeile3.c_str())));
						}
						ai_preview_group->setVisible(true);
						const QString ok_msg = QStringLiteral("Vorschau: %1 Einträge (%2)")
									       .arg(pending_ai_res->items.size())
									       .arg(src_tag);
						ai_status_lbl->setText(ok_msg);
						status_lbl->setText(ok_msg);
					},
					Qt::QueuedConnection);
			}).detach();
		});

	connect(ai_apply_btn, &QPushButton::clicked, &dlg, [this, &dlg, pending_ai_res]() {
		if (pending_ai_res->items.empty())
			return;

		capture_undo_snapshot(this, state_);

		const std::size_t total_items = pending_ai_res->items.size();
		while (state_.cards.size() < total_items) {
			state_.add_card(); // IMP-T: next_id-vergabene IDs — indexbasierte IDs kollidierten mit bestehenden Karten nach Löschungen
		}
		if (static_cast<int>(state_.cards.size()) + 1 > state_.next_id)
			state_.next_id = static_cast<int>(state_.cards.size()) + 1;

		const std::size_t n = std::min(total_items, state_.cards.size());
		const std::size_t ignored = (total_items > n) ? (total_items - n) : 0;

		for (std::size_t i = 0; i < n; ++i) {
			state_.cards[i].zeile1 = pending_ai_res->items[i].zeile1;
			state_.cards[i].zeile2 = pending_ai_res->items[i].zeile2;
			state_.cards[i].zeile3 = pending_ai_res->items[i].zeile3;
			// IMP-R: rows fallen auf die neuen zeile1..3 zurueck.
			state_.cards[i].rows.clear();
			state_.cards[i].cleared = false; // neuer Inhalt hebt "Leeren" auf
		}
		// Überzählige Bestandskarten bereinigen, damit keine alten Einträge stehen bleiben.
		for (std::size_t i = n; i < state_.cards.size(); ++i) {
			if (!is_standard_card(state_.cards[i], i))
				state_.cards[i].zeile1.clear();
			state_.cards[i].zeile2.clear();
			state_.cards[i].zeile3.clear();
			state_.cards[i].rows.clear();
		}

		save_state();
		for (std::size_t i = 0; i < state_.cards.size(); ++i) {
			if (cancel_ && *cancel_)
				return;
			textbox_scene::update_everywhere(state_.cards[i], false, state_.settings);
		}
		rebuild_rows();

		const QString label_q = QString::fromUtf8(pending_ai_res->model_label.c_str());
		QString dock_msg = QStringLiteral("AI-Import: %1 Einträge (Quelle: %2)").arg(n).arg(label_q);
		if (ignored > 0) {
			dock_msg +=
				QStringLiteral(" — Übernommen: %1 Einträge (%2 weitere ignoriert)").arg(n).arg(ignored);
		}
		set_dock_status(dock_msg, false);
		dlg.accept();
	});

	connect(api_btn, &QPushButton::clicked, &dlg,
		[this, cancel, job_cancel, dlg_ptr, self_ptr, api_btn, csv_btn, edit_form_id, status_lbl, error_lbl, handle_success,
		 handle_error]() {
			const std::string form_id = edit_form_id->text().trimmed().toUtf8().toStdString();
			state_.settings.google_form_id = form_id;
			save_state();
			if (form_id.empty()) {
				const QString msg = QStringLiteral("Bitte zuerst eine FORM-ID eintragen");
				status_lbl->setText(msg);
				error_lbl->setText(msg);
				error_lbl->setVisible(true);
				set_dock_status(msg, true);
				return;
			}

			api_btn->setEnabled(false);
			csv_btn->setEnabled(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			status_lbl->setText(QStringLiteral("Lade …"));

			std::filesystem::path cache_path;
			if (!state_path_.empty()) {
				std::error_code ec;
				cache_path =
					std::filesystem::u8path(state_path_).parent_path() / "google_access_token.json";
			}

			const std::filesystem::path token_path = std::filesystem::u8path(
				state_.settings.token_path.empty() ? textbox_import::default_token_path_str()
								   : state_.settings.token_path);

			// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
			std::thread([cancel, job_cancel, self_ptr, dlg_ptr, api_btn, csv_btn, cache_path, token_path,
				     form_id, handle_success, handle_error]() {
				ActiveJobGuard job_guard;
				if (*cancel || *job_cancel)
					return;
				// WinHTTP-Anfragen brechen bei Dialog-Schliessen/Shutdown sofort ab.
				textbox_text::HttpCancelScope http_cancel(cancel.get(), job_cancel.get());

				std::string err_msg;
				auto res = textbox_import::import_from_api(&err_msg, cache_path, token_path, form_id);

				if (*cancel || !self_ptr)
					return;

				QMetaObject::invokeMethod(
					self_ptr.data(),
					[cancel, self_ptr, dlg_ptr, api_btn, csv_btn, res = std::move(res),
					 err_msg = std::move(err_msg), handle_success, handle_error]() {
						if (*cancel || !self_ptr || !dlg_ptr)
							return;
						api_btn->setEnabled(true);
						csv_btn->setEnabled(true);
						if (res) {
							handle_success(*res);
						} else {
							handle_error(err_msg);
						}
					},
					Qt::QueuedConnection);
			}).detach();
		});

	connect(csv_btn, &QPushButton::clicked, &dlg,
		[&dlg, cancel, job_cancel, dlg_ptr, self_ptr, api_btn, csv_btn, status_lbl, file_status_lbl, error_lbl,
		 handle_success, handle_error]() {
			const QString file_name = QFileDialog::getOpenFileName(
				&dlg, QStringLiteral("Datei importieren"), QString(),
				QStringLiteral(
					"CSV-Dateien (*.csv);;Excel-Dateien (*.xlsx);;ZIP-Archive (*.zip);;Alle Dateien (*.*)"),
				nullptr, dialog_options());
			if (file_name.isEmpty())
				return;

			api_btn->setEnabled(false);
			csv_btn->setEnabled(false);
			error_lbl->clear();
			error_lbl->setVisible(false);
			status_lbl->setText(QStringLiteral("Importiere Datei …"));
			file_status_lbl->setText(QStringLiteral("Importiere Datei …"));

			const std::filesystem::path path = std::filesystem::u8path(file_name.toUtf8().toStdString());
			const QString source_basename = QString::fromUtf8(path.filename().u8string().c_str());

			// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
			std::thread([cancel, job_cancel, self_ptr, dlg_ptr, api_btn, csv_btn, path, source_basename,
				     handle_success, handle_error]() {
				ActiveJobGuard job_guard;
				if (*cancel || *job_cancel)
					return;

				textbox_import::TextboxImportResult res;
				std::string err_msg;
				const auto err = textbox_import::parse_answers_file(path, res, nullptr, &err_msg);

				if (*cancel || !self_ptr)
					return;

				QMetaObject::invokeMethod(
					self_ptr.data(),
					[cancel, self_ptr, dlg_ptr, api_btn, csv_btn, err, res = std::move(res),
					 err_msg = std::move(err_msg), source_basename, handle_success,
					 handle_error]() {
						if (*cancel || !self_ptr || !dlg_ptr)
							return;
						api_btn->setEnabled(true);
						csv_btn->setEnabled(true);
						if (err == textbox_import::ImportError::None) {
							handle_success(res, source_basename);
						} else {
							const std::string base_utf8 =
								source_basename.toUtf8().toStdString();
							const std::string full_err =
								(!base_utf8.empty() &&
								 err_msg.find(base_utf8) == std::string::npos)
									? (base_utf8 + ": " + err_msg)
									: err_msg;
							handle_error(full_err);
						}
					},
					Qt::QueuedConnection);
			}).detach();
		});

	/* Enter in einem Eingabefeld darf keine beliebige Aktion ausloesen: QDialog
	 * macht sonst den ersten autoDefault-Button nach dem Fokusfeld zum Default
	 * (z.B. "Durchsuchen"). Native Dialoge haben nur einen expliziten Default. */
	for (auto *b : dlg.findChildren<QPushButton *>())
		b->setAutoDefault(false);

	/* Zuletzt gewählte Kategorie wiederherstellen/merken (obs_data, ui-state.json). */
	{
		const int last_page = tb_load_ui_int(state_path_, "importLastPage", 0);
		rail->setCurrentRow((last_page >= 0 && last_page < rail->count()) ? last_page : 0);
	}
	dlg.exec();
	// Dialog zu: laufende Import-Jobs abbrechen (ihr Ergebnis würde ohnehin
	// verworfen, da dlg_ptr dann null ist).
	job_cancel->store(true);
	tb_save_ui_int(state_path_, "importLastPage", rail->currentRow());
	if (dlg.result() == QDialog::Accepted) {
		tb_event_log(tb_event_log_dir_from_state_path(state_path_), "Datenarchiv geschlossen");
	} else {
		set_dock_status(QStringLiteral("Datenarchiv geschlossen"), false);
	}
}

QWidget *TextboxDock::build_quick_profiles_panel(QLabel *status_lbl)
{
	/* 1.2.70: ehemals eigener Dialog „Schnell-Profile“ (Zahnrad-Menü) — jetzt
	 * Panel im Tab „Profile“ des Einstellungen-Fensters. Gleiche Controls,
	 * objectNames, accessibleNames und Verhalten. */
	auto *panel = new QWidget();
	panel->setObjectName(QStringLiteral("tbQuickProfilesPanel"));
	auto *root = new QVBoxLayout(panel);
	root->setContentsMargins(0, 0, 0, 0);
	root->setSpacing(12);

	auto make_default_name = [this]() -> QString {
		const int next_num = static_cast<int>(state_.quick_profiles.size()) + 1;
		const QString date_str = QDate::currentDate().toString(QStringLiteral("dd.MM."));
		return QStringLiteral("Profil %1 (%2)").arg(next_num).arg(date_str);
	};

	// Gruppe 1: Aktuellen Stand als Schnell-Profil speichern
	auto *save_group = new QGroupBox(QStringLiteral("Aktuellen Stand speichern"), panel);
	auto *save_layout = new QVBoxLayout(save_group);
	save_layout->setContentsMargins(12, 16, 12, 12);
	save_layout->setSpacing(8);

	auto *lbl_name = new QLabel(QStringLiteral("Name"), save_group);
	lbl_name->setObjectName(QStringLiteral("tbFieldLabel"));

	auto *save_row = new QHBoxLayout();
	save_row->setSpacing(8);
	auto *name_edit = new QLineEdit(make_default_name(), save_group);
	name_edit->setPlaceholderText(QStringLiteral("Name des Schnell-Profils"));
	name_edit->setAccessibleName(QStringLiteral("Schnellprofil-Name"));
	auto *save_btn = new QPushButton(QStringLiteral("Speichern"), save_group);
	save_btn->setObjectName(QStringLiteral("tbBtnQuickSave"));
	save_row->addWidget(name_edit, 1);
	save_row->addWidget(save_btn);

	save_layout->addWidget(lbl_name);
	save_layout->addLayout(save_row);
	root->addWidget(save_group);

	// Gruppe 2: Gespeicherte Schnell-Profile verwalten
	auto *list_group = new QGroupBox(QStringLiteral("Gespeicherte Schnell-Profile"), panel);
	auto *list_layout = new QVBoxLayout(list_group);
	list_layout->setContentsMargins(12, 16, 12, 12);
	list_layout->setSpacing(8);

	auto *combo = new QComboBox(list_group);
	combo->setFixedHeight(tb_icon_sz(this));
	combo->setAccessibleName(QStringLiteral("Schnellprofil-Auswahl"));

	auto *action_row = new QHBoxLayout();
	action_row->setSpacing(8);
	auto *apply_btn = new QPushButton(QStringLiteral("Übernehmen"), list_group);
	apply_btn->setObjectName(QStringLiteral("tbBtnQuickApply"));
	auto *del_btn = new QPushButton(QStringLiteral("Löschen"), list_group);
	del_btn->setObjectName(QStringLiteral("tbBtnQuickDelete"));
	del_btn->setIcon(palette_icon("trash.svg"));
	del_btn->setIconSize(QSize(18, 18));
	del_btn->setProperty("tbDanger", true);
	action_row->addWidget(apply_btn, 1);
	action_row->addWidget(del_btn, 1);

	list_layout->addWidget(combo);
	list_layout->addLayout(action_row);
	root->addWidget(list_group);

	auto refresh_combo = [this, combo, apply_btn, del_btn]() {
		combo->clear();
		for (const auto &qp : state_.quick_profiles) {
			const QString label = QStringLiteral("%1 (%2 Karten)")
						      .arg(QString::fromUtf8(qp.name.c_str()))
						      .arg(qp.cards.size());
			combo->addItem(label);
		}
		const bool has_items = !state_.quick_profiles.empty();
		combo->setEnabled(has_items);
		apply_btn->setEnabled(has_items);
		del_btn->setEnabled(has_items);
	};

	refresh_combo();

	connect(save_btn, &QPushButton::clicked, panel, [this, name_edit, status_lbl, refresh_combo, make_default_name]() {
		const QString qname = name_edit->text().trimmed();
		const std::string name_utf8 = (qname.isEmpty() ? make_default_name() : qname).toUtf8().toStdString();
		state_.save_quick_profile(name_utf8);
		save_state();
		refresh_combo();
		name_edit->setText(make_default_name());
		refresh_top_row(); // Top-Combo kennt das neue Profil sofort (früher erst beim Dialog-Schließen)
		const QString msg =
			QStringLiteral("Schnell-Profil gespeichert: %1").arg(QString::fromUtf8(name_utf8.c_str()));
		status_lbl->setText(msg);
		set_dock_status(msg, false);
	});

	connect(apply_btn, &QPushButton::clicked, panel, [this, combo, status_lbl]() {
		const int idx = combo->currentIndex();
		if (idx < 0 || static_cast<std::size_t>(idx) >= state_.quick_profiles.size())
			return;

		const std::string prof_name = state_.quick_profiles[static_cast<std::size_t>(idx)].name;
		apply_quick_profile(prof_name);
		const QString msg =
			QStringLiteral("Schnell-Profil übernommen: %1").arg(QString::fromUtf8(prof_name.c_str()));
		status_lbl->setText(msg);
	});

	connect(del_btn, &QPushButton::clicked, panel, [this, combo, status_lbl, refresh_combo]() {
		const int idx = combo->currentIndex();
		if (idx < 0 || static_cast<std::size_t>(idx) >= state_.quick_profiles.size())
			return;

		const std::string prof_name = state_.quick_profiles[static_cast<std::size_t>(idx)].name;
		if (state_.remove_quick_profile(static_cast<std::size_t>(idx))) {
			save_state();
			refresh_combo();
			refresh_top_row();
			const QString msg =
				QStringLiteral("Schnell-Profil gelöscht: %1").arg(QString::fromUtf8(prof_name.c_str()));
			status_lbl->setText(msg);
			set_dock_status(msg, false);
		}
	});

	return panel;
}

void TextboxDock::on_backup_state()
{
	const QString file_name = QFileDialog::getSaveFileName(this, QStringLiteral("JSON-Backup speichern"),
							       QStringLiteral("textbox-backup.json"),
							       QStringLiteral("JSON-Backup (*.json)"), nullptr,
							       dialog_options());
	if (file_name.isEmpty())
		return;

	const std::string out_path = file_name.toUtf8().toStdString();
	const TextboxState snap = state_;
	const auto cancel = cancel_;
	QPointer<TextboxDock> self_ptr(this);

	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, self_ptr, snap, out_path, file_name]() {
		ActiveJobGuard job_guard;
		if (*cancel)
			return;
		const std::string err = snap.save(out_path);
		if (*cancel || !self_ptr)
			return;
		QMetaObject::invokeMethod(
			self_ptr.data(),
			[cancel, self_ptr, err, file_name]() {
				if (*cancel || !self_ptr)
					return;
				if (err.empty()) {
					self_ptr->set_dock_status(QStringLiteral("Backup nach %1").arg(file_name),
								  false);
				} else {
					self_ptr->set_dock_status(QStringLiteral("Backup fehlgeschlagen: %1")
									  .arg(QString::fromUtf8(err.c_str())),
								  true);
				}
			},
			Qt::QueuedConnection);
	}).detach();
}

void TextboxDock::on_restore_state()
{
	const QString file_name = QFileDialog::getOpenFileName(this, QStringLiteral("JSON-Backup wiederherstellen"),
							       QString(), QStringLiteral("JSON-Backup (*.json)"),
							       nullptr, dialog_options());
	if (file_name.isEmpty())
		return;
	restore_state_from_file(file_name);
}

void TextboxDock::restore_state_from_file(const QString &file_name)
{
	if (file_name.isEmpty())
		return;

	const std::string in_path = file_name.toUtf8().toStdString();
	const auto cancel = cancel_;
	QPointer<TextboxDock> self_ptr(this);

	// Hintergrund-Thread erfasst nur die Kopie von cancel_ (kein this).
	std::thread([cancel, self_ptr, in_path, file_name]() {
		ActiveJobGuard job_guard;
		if (*cancel)
			return;
		TextboxState restored;
		const std::string err = restored.restore_backup(in_path);
		if (*cancel || !self_ptr)
			return;
		QMetaObject::invokeMethod(
			self_ptr.data(),
			[cancel, self_ptr, err, restored = std::move(restored), file_name]() mutable {
				if (*cancel || !self_ptr)
					return;
				if (!err.empty()) {
					self_ptr->set_dock_status(QStringLiteral("Restore fehlgeschlagen: %1")
									  .arg(QString::fromUtf8(err.c_str())),
								  true);
					return;
				}

				std::vector<std::string> prev_ids;
				prev_ids.reserve(self_ptr->state_.cards.size());
				for (const auto &c : self_ptr->state_.cards)
					prev_ids.push_back(c.id);

				// Undo stellt den kompletten Vorher-Stand her (Karten, Einstellungen,
				// Schnell- und Farbprofile) — Restore ersetzt sie alle.
				TextboxUndoData prev = self_ptr->state_.undo_data();
				self_ptr->state_ = std::move(restored);
				capture_undo_snapshot(self_ptr.data(), self_ptr->state_);
				self_ptr->state_.undo_pre_ = std::move(prev);
				self_ptr->save_state();
				self_ptr->sync_all_cards_live(prev_ids);
				if (*cancel)
					return;
				self_ptr->rebuild_rows();
				self_ptr->set_dock_status(QStringLiteral("Restore erfolgreich: %1").arg(file_name),
							  false);
			},
			Qt::QueuedConnection);
	}).detach();
}

void TextboxDock::on_open_settings_dialog()
{
	set_dock_status(QStringLiteral("Einstellungen geöffnet"), false);

	QWidget *mw = static_cast<QWidget *>(obs_frontend_get_main_window());
	QDialog dlg(mw ? mw : this);
	dlg.setProperty("tbPluginDialog", true); // Palette-Refresh: bei OBS-Design-Wechsel neu zeichnen
	dlg.setObjectName(QStringLiteral("tbSettingsDialog"));
	dlg.setWindowTitle(QStringLiteral("Einstellungen"));
	dlg.setMinimumSize(fontMetrics().averageCharWidth() * 72, fontMetrics().height() * 24);
	/* 1.2.70: ein Haupt-Fenster mit Tabs oben (Muster: Advanced Scene Switcher,
	 * QTabWidget "tabWidget"); Größe wie der freigegebene Figma-Frame, aber nie
	 * größer als der Bildschirm. */
	{
		int w = 1000, h = 680;
		if (auto *scr = QGuiApplication::primaryScreen()) {
			const QRect avail = scr->availableGeometry();
			w = std::min(w, avail.width() - 40);
			h = std::min(h, avail.height() - 80);
		}
		dlg.resize(w, h);
	}

	auto *root = new QVBoxLayout(&dlg);
	root->setContentsMargins(16, 8, 16, 16);
	root->setSpacing(12);

	auto *tabs = new QTabWidget(&dlg);
	tabs->setObjectName(QStringLiteral("tbSettingsTabs"));
	tabs->setAccessibleName(QStringLiteral("Einstellungs-Kategorien"));
	tabs->tabBar()->setObjectName(QStringLiteral("tbSettingsTabBar"));
	tabs->tabBar()->setExpanding(false);
	tabs->tabBar()->setUsesScrollButtons(true);
	root->addWidget(tabs, 1);

	/* Jede Tab-Seite in einer eigenen Scroll-Area (wie die OBS-Settings-Seiten). */
	auto add_tab_page = [tabs](const QString &title, const QString &obj_name) -> QVBoxLayout * {
		QVBoxLayout *page_layout = nullptr;
		auto *page = tb_make_dialog_page(obj_name, QMargins(8, 16, 8, 8), page_layout);
		page->setAccessibleName(title);
		tabs->addTab(page, title);
		return page_layout;
	};
	auto *page_general = add_tab_page(QStringLiteral("Allgemein"), QStringLiteral("tbSettingsPageGeneral"));
	auto *page_templates = add_tab_page(QStringLiteral("Vorlagen"), QStringLiteral("tbSettingsPageTemplates"));
	auto *page_ai = add_tab_page(QStringLiteral("AI && Animationen"), QStringLiteral("tbSettingsPageAi"));
	auto *page_colors = add_tab_page(QStringLiteral("Farbprofile"), QStringLiteral("tbSettingsPageColors"));
	auto *page_profiles = add_tab_page(QStringLiteral("Profile"), QStringLiteral("tbSettingsPageProfiles"));
	auto *page_backup = add_tab_page(QStringLiteral("Backup"), QStringLiteral("tbSettingsPageBackup"));
	// Accessible-Name ohne Mnemonic-Escape (Tab-Titel braucht "&&" für ein "&").
	tabs->widget(2)->setAccessibleName(QStringLiteral("AI & Animationen"));

	const TextboxSettings def_settings;

	auto *oauth_group = new QGroupBox(QStringLiteral("Google-Forms-API && OAuth"), &dlg);
	auto *oauth_layout = new QVBoxLayout(oauth_group);
	oauth_layout->setContentsMargins(12, 16, 12, 12);
	oauth_layout->setSpacing(8);

	auto *lbl_form = new QLabel(QStringLiteral("Google-Form-ID"), oauth_group);
	lbl_form->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string cur_form_id = state_.settings.google_form_id;
	auto *edit_form = new QLineEdit(QString::fromUtf8(cur_form_id.c_str()), oauth_group);
	edit_form->setPlaceholderText(QStringLiteral("Google-Form-ID"));
	edit_form->setAccessibleName(QStringLiteral("Google-Form-ID"));

	auto *lbl_token = new QLabel(QStringLiteral("OAuth-Token-Pfad"), oauth_group);
	lbl_token->setObjectName(QStringLiteral("tbFieldLabel"));
	const std::string cur_token = state_.settings.token_path.empty() ? textbox_import::default_token_path_str()
									 : state_.settings.token_path;
	auto *token_row = new QHBoxLayout();
	token_row->setSpacing(8);
	auto *edit_token = new QLineEdit(QString::fromUtf8(cur_token.c_str()), oauth_group);
	edit_token->setPlaceholderText(QString::fromUtf8(textbox_import::default_token_path_str()));
	edit_token->setAccessibleName(QStringLiteral("OAuth-Token-Pfad"));
	/* Ui4: quadratischer Browse-Button (OBS-Properties-Idiom), Ordner-Icon. */
	auto *browse_btn = new IconSquareButton(tb_icon_sz(this), oauth_group);
	browse_btn->setObjectName(QStringLiteral("tbBtn"));
	browse_btn->setIcon(palette_icon("folder.svg"));
	browse_btn->setIconSize(QSize(16, 16));
	browse_btn->setToolTip(QStringLiteral("Datei wählen"));
	browse_btn->setAccessibleName(QStringLiteral("OAuth-Token-Datei wählen"));
	token_row->addWidget(edit_token, 1);
	token_row->addWidget(browse_btn);

	oauth_layout->addWidget(lbl_form);
	oauth_layout->addWidget(edit_form);
	oauth_layout->addWidget(lbl_token);
	oauth_layout->addLayout(token_row);
	page_general->addWidget(oauth_group);
	page_general->addStretch(1);

	// Gruppe (IMP-F / F2b): Karten-Vorlagen (Templates)
	auto *tpl_group = new QGroupBox(QStringLiteral("Karten-Vorlagen"), &dlg);
	auto *tpl_group_layout = new QVBoxLayout(tpl_group);
	tpl_group_layout->setContentsMargins(12, 16, 12, 12);
	tpl_group_layout->setSpacing(8);

	auto *tpl_info = new QLabel(
		QStringLiteral("Vorlagen sind .html-Dateien im Vorlagen-Ordner des Plugins; "
			       "jede Karte wählt seine Vorlage im Feld „VORLAGE“ (leer = index.html = Standard)."),
		tpl_group);
	tpl_info->setWordWrap(true);
	tpl_info->setObjectName(QStringLiteral("tbFieldLabel"));

	auto *tpl_btn_row = new QHBoxLayout();
	tpl_btn_row->setSpacing(8);
	auto *tpl_folder_btn = new QPushButton(QStringLiteral("Vorlagen-Ordner öffnen"), tpl_group);
	tpl_folder_btn->setObjectName(QStringLiteral("tbBtn"));
	auto *tpl_copy_btn = new QPushButton(QStringLiteral("Neue Vorlage aus index.html kopieren"), tpl_group);
	tpl_copy_btn->setObjectName(QStringLiteral("tbBtn"));
	tpl_btn_row->addWidget(tpl_folder_btn);
	tpl_btn_row->addWidget(tpl_copy_btn);
	tpl_btn_row->addStretch(1);

	tpl_group_layout->addWidget(tpl_info);
	tpl_group_layout->addLayout(tpl_btn_row);
	page_templates->addWidget(tpl_group);
	page_templates->addStretch(1);

	connect(tpl_folder_btn, &QPushButton::clicked, &dlg, [this]() { on_open_templates_folder(); });
	connect(tpl_copy_btn, &QPushButton::clicked, &dlg, [this]() { on_copy_template_from_classic(); });

	// Gruppe 2 (M5): AI-Import & Animationen Pfade
	auto *m5_group = new QGroupBox(QStringLiteral("AI-Import && Animationen"), &dlg);
	auto *m5_layout = new QVBoxLayout(m5_group);
	m5_layout->setContentsMargins(12, 16, 12, 12);
	m5_layout->setSpacing(8);

	auto make_path_row = [this, m5_group](QVBoxLayout *parent_l, const QString &label_txt, const std::string &cur_val,
					const std::string &def_val, QPushButton *&out_btn,
					const QString &acc_name) -> QLineEdit * {
		auto *lbl = new QLabel(label_txt, m5_group);
		lbl->setObjectName(QStringLiteral("tbFieldLabel"));
		auto *row = new QHBoxLayout();
		row->setSpacing(8);
		const std::string v = cur_val.empty() ? def_val : cur_val;
		auto *edit = new QLineEdit(QString::fromUtf8(v.c_str()), m5_group);
		edit->setPlaceholderText(QString::fromUtf8(def_val.c_str()));
		edit->setAccessibleName(acc_name);
		out_btn = new IconSquareButton(tb_icon_sz(m5_group), m5_group);
		out_btn->setObjectName(QStringLiteral("tbBtn"));
		out_btn->setIcon(palette_icon("folder.svg"));
		out_btn->setIconSize(QSize(16, 16));
		out_btn->setToolTip(QStringLiteral("Datei wählen"));
		out_btn->setAccessibleName(acc_name + QStringLiteral(" wählen"));
		row->addWidget(edit, 1);
		row->addWidget(out_btn);
		parent_l->addWidget(lbl);
		parent_l->addLayout(row);
		return edit;
	};

	QPushButton *browse_key_btn = nullptr;
	auto *edit_key_path = make_path_row(m5_layout, QStringLiteral("OPENROUTER-API-KEY-PFAD (api.env)"),
					    state_.settings.openrouter_key_path, def_settings.openrouter_key_path,
					    browse_key_btn, QStringLiteral("OpenRouter-API-Key-Pfad"));

	QPushButton *browse_py_btn = nullptr;
	auto *edit_py_path = make_path_row(m5_layout, QStringLiteral("MARKITDOWN-PYTHON-PFAD"),
					   state_.settings.markitdown_python, def_settings.markitdown_python,
					   browse_py_btn, QStringLiteral("Markitdown-Python-Pfad"));

	QPushButton *browse_anim_btn = nullptr;
	auto *edit_anim_dir = make_path_row(m5_layout, QStringLiteral("ANIMATIONS-ORDNER"),
					    state_.settings.animation_dir, def_settings.animation_dir, browse_anim_btn,
					    QStringLiteral("Animations-Ordner"));
	browse_anim_btn->setToolTip(QStringLiteral("Ordner wählen")); // getExistingDirectory, kein Datei-Dialog

	QPushButton *browse_referenz_btn = nullptr;
	auto *edit_referenz_path = make_path_row(m5_layout, QStringLiteral("REFERENZ-INDEX"),
						 state_.settings.referenz_path, def_settings.referenz_path,
						 browse_referenz_btn, QStringLiteral("Referenz-Index"));

	page_ai->addWidget(m5_group);
	page_ai->addStretch(1);

	// Gruppe 3 (M6-B2/B3 / F1): Eigene Karten-Farbprofile + YAML-Export/Import
	auto *profiles_group = new QGroupBox(QStringLiteral("Farbprofile"), &dlg);
	auto *profiles_layout = new QVBoxLayout(profiles_group);
	profiles_layout->setContentsMargins(12, 16, 12, 12);
	profiles_layout->setSpacing(8);

	auto *lbl_custom_profiles = new QLabel(QStringLiteral("Eigene Farbprofile"), profiles_group);
	lbl_custom_profiles->setObjectName(QStringLiteral("tbFieldLabel"));

	auto *profile_list = new QListWidget(profiles_group);
	profile_list->setObjectName(QStringLiteral("tbProfileList"));
	profile_list->setMinimumHeight(fontMetrics().height() * 6);
	profile_list->setMaximumHeight(fontMetrics().height() * 10);

	auto *del_prof_btn = new IconSquareButton(tb_icon_sz(this), profiles_group);
	del_prof_btn->setObjectName(QStringLiteral("tbBtnDeleteProfile"));
	del_prof_btn->setIcon(palette_icon("trash.svg"));
	del_prof_btn->setIconSize(QSize(22, 22));
	del_prof_btn->setProperty("tbDanger", true);
	del_prof_btn->setToolTip(QStringLiteral("Ausgewähltes Profil löschen"));
	del_prof_btn->setAccessibleName(QStringLiteral("Ausgewähltes Profil löschen"));
	del_prof_btn->setEnabled(false);

	auto *lbl_yaml_profiles = new QLabel(QStringLiteral("YAML-Export/-Import"), profiles_group);
	lbl_yaml_profiles->setObjectName(QStringLiteral("tbFieldLabel"));

	auto *yaml_combo = new QComboBox(profiles_group);
	yaml_combo->setObjectName(QStringLiteral("tbYamlProfileCombo"));
	yaml_combo->setAccessibleName(QStringLiteral("YAML-Profil-Auswahl"));
	yaml_combo->setFixedHeight(tb_icon_sz(this));

	auto *yaml_btn_row = new QHBoxLayout();
	yaml_btn_row->setSpacing(8);
	auto *export_yaml_btn = new QPushButton(QStringLiteral("YAML exportieren …"), profiles_group);
	export_yaml_btn->setObjectName(QStringLiteral("tbBtnExportYaml"));
	auto *import_yaml_btn = new QPushButton(QStringLiteral("YAML importieren …"), profiles_group);
	import_yaml_btn->setObjectName(QStringLiteral("tbBtnImportYaml"));
	yaml_btn_row->addWidget(export_yaml_btn, 1);
	yaml_btn_row->addWidget(import_yaml_btn, 1);

	profiles_layout->addWidget(lbl_custom_profiles);
	profiles_layout->addWidget(profile_list);
	profiles_layout->addWidget(del_prof_btn);
	profiles_layout->addWidget(lbl_yaml_profiles);
	profiles_layout->addWidget(yaml_combo);
	profiles_layout->addLayout(yaml_btn_row);
	page_colors->addWidget(profiles_group);
	page_colors->addStretch(1);

	/* Dialogweite Statuszeile über dem Footer: Meldungen aller Tabs. */
	auto *status_lbl = new QLabel(&dlg);
	status_lbl->setObjectName(QStringLiteral("tbSettingsStatus"));
	status_lbl->setWordWrap(true);
	root->addWidget(status_lbl);

	// Tab „Profile“: Schnell-Profile (ehemals Zahnrad-Menü „Schnell-Profile…“)
	page_profiles->addWidget(build_quick_profiles_panel(status_lbl));
	page_profiles->addStretch(1);

	// Tab „Backup“: Backup erstellen / wiederherstellen (ehemals Zahnrad-Menü)
	auto *backup_group = new QGroupBox(QStringLiteral("Backup"), &dlg);
	backup_group->setObjectName(QStringLiteral("tbBackupGroup"));
	auto *backup_layout = new QVBoxLayout(backup_group);
	backup_layout->setContentsMargins(12, 16, 12, 12);
	backup_layout->setSpacing(8);
	auto *backup_btn_row = new QHBoxLayout();
	backup_btn_row->setSpacing(8);
	auto *backup_btn = new QPushButton(QStringLiteral("Backup erstellen"), backup_group);
	backup_btn->setObjectName(QStringLiteral("tbBtnBackup"));
	auto *restore_btn = new QPushButton(QStringLiteral("Backup wiederherstellen …"), backup_group);
	restore_btn->setObjectName(QStringLiteral("tbBtnRestore"));
	restore_btn->setToolTip(
		QStringLiteral("Ersetzt Karten, Profile und Einstellungen durch das Backup; das Fenster schließt dabei."));
	backup_btn_row->addWidget(backup_btn);
	backup_btn_row->addWidget(restore_btn);
	backup_btn_row->addStretch(1);
	auto *backup_hint = new QLabel(QStringLiteral("JSON-Backup aller Karten, Profile und Einstellungen."), backup_group);
	backup_hint->setObjectName(QStringLiteral("tbHint"));
	backup_hint->setWordWrap(true);
	backup_layout->addLayout(backup_btn_row);
	backup_layout->addWidget(backup_hint);
	page_backup->addWidget(backup_group);
	page_backup->addStretch(1);

	connect(backup_btn, &QPushButton::clicked, &dlg, [this, status_lbl]() {
		on_backup_state();
		status_lbl->setText(QStringLiteral("Backup wird geschrieben — Ergebnis in der Dock-Statuszeile."));
	});
	/* Restore ersetzt den gesamten Zustand inkl. Einstellungen: Fenster ohne
	 * Speichern schließen, sonst würde „Speichern“ die wiederhergestellten
	 * Einstellungen mit den hier noch angezeigten alten Werten überschreiben. */
	connect(restore_btn, &QPushButton::clicked, &dlg, [this, &dlg]() {
		const QString file_name = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("JSON-Backup wiederherstellen"), QString(),
			QStringLiteral("JSON-Backup (*.json)"), nullptr, dialog_options());
		if (file_name.isEmpty())
			return;
		dlg.reject();
		restore_state_from_file(file_name);
	});

	auto refresh_profiles_ui = [this, profile_list, del_prof_btn, yaml_combo]() {
		profile_list->clear();
		for (const auto &cp : state_.color_profiles) {
			const QString tc_hex =
				QString::fromUtf8((cp.text_color.empty() ? "#000000" : cp.text_color).c_str()).toUpper();
			const QString bc_hex =
				QString::fromUtf8((cp.box_color.empty() ? "#ffffff" : cp.box_color).c_str()).toUpper();
			const QString item_txt = QStringLiteral("%1  —  TEXT %2 · BOX %3")
							 .arg(QString::fromUtf8(cp.name.c_str()), tc_hex, bc_hex);
			profile_list->addItem(item_txt);
		}
		del_prof_btn->setEnabled(profile_list->currentRow() >= 0);

		const QString prev_yaml = yaml_combo->currentText();
		yaml_combo->clear();
		for (const auto &sp : textbox_profiles()) {
			yaml_combo->addItem(QString::fromUtf8(sp.name.c_str()));
		}
		for (const auto &cp : state_.color_profiles) {
			yaml_combo->addItem(QString::fromUtf8(cp.name.c_str()));
		}
		const int prev_idx = yaml_combo->findText(prev_yaml);
		if (prev_idx >= 0)
			yaml_combo->setCurrentIndex(prev_idx);
	};

	refresh_profiles_ui();

	connect(profile_list, &QListWidget::currentRowChanged, &dlg,
		[del_prof_btn](int row) { del_prof_btn->setEnabled(row >= 0); });

	connect(del_prof_btn, &QPushButton::clicked, &dlg, [this, profile_list, status_lbl, refresh_profiles_ui]() {
		const int row = profile_list->currentRow();
		if (row < 0 || static_cast<std::size_t>(row) >= state_.color_profiles.size())
			return;
		const QString qname =
			QString::fromUtf8(state_.color_profiles[static_cast<std::size_t>(row)].name.c_str());
		state_.color_profiles.erase(state_.color_profiles.begin() + static_cast<std::ptrdiff_t>(row));
		// IMP-N: letztes Profil gelöscht -> Standardprofile nachsaaten,
		// sonst bleiben Karten ohne wählbares Profil (Combo leer).
		const bool reseeded = reconcile_profiles_after_delete(state_);
		save_state();
		rebuild_rows();
		refresh_profiles_ui();
		const QString msg =
			reseeded ? QStringLiteral("Farbprofil \"%1\" gelöscht — Standardprofile nachgesät").arg(qname)
				 : QStringLiteral("Farbprofil \"%1\" gelöscht").arg(qname);
		status_lbl->setText(msg);
		set_dock_status(msg, false);
	});

	connect(export_yaml_btn, &QPushButton::clicked, &dlg, [this, &dlg, yaml_combo, status_lbl]() {
		const std::string active_name = yaml_combo->currentText().toUtf8().toStdString();
		const TextboxProfile *prof = textbox_profile_lookup(active_name, state_.color_profiles);
		if (!prof)
			return;
		const QString qprof_name = QString::fromUtf8(prof->name.c_str());
		QString sanitized = qprof_name;
		sanitized.replace(QRegularExpression(QStringLiteral("[^a-zA-Z0-9_-]")), QStringLiteral("_"));
		const QString default_file = QStringLiteral("farbprofil_%1.yaml").arg(sanitized);
		const QString out_file = QFileDialog::getSaveFileName(
			&dlg, QStringLiteral("Farbprofil als YAML exportieren"), default_file,
			QStringLiteral("YAML-Dateien (*.yaml *.yml)"), nullptr, dialog_options());
		if (out_file.isEmpty())
			return;

		const std::string yaml_str = textbox_profile_to_yaml(*prof);
		QFile f(out_file);
		if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
			const QString err_msg = QStringLiteral("Export fehlgeschlagen: %1").arg(f.errorString());
			status_lbl->setText(err_msg);
			set_dock_status(err_msg, true);
			return;
		}
		const qint64 written = f.write(yaml_str.data(), static_cast<qint64>(yaml_str.size()));
		f.close();
		if (written != static_cast<qint64>(yaml_str.size())) {
			const QString err_msg = QStringLiteral("Export fehlgeschlagen: Schreibfehler.");
			status_lbl->setText(err_msg);
			set_dock_status(err_msg, true);
			return;
		}

		const QString msg = QStringLiteral("Profil \"%1\" exportiert").arg(qprof_name);
		status_lbl->setText(msg);
		set_dock_status(msg, false);
	});

	connect(import_yaml_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, yaml_combo, status_lbl, refresh_profiles_ui]() {
			const QString in_file = QFileDialog::getOpenFileName(
				&dlg, QStringLiteral("Farbprofil aus YAML importieren"), QString(),
				QStringLiteral("YAML-Dateien (*.yaml *.yml)"), nullptr, dialog_options());
			if (in_file.isEmpty())
				return;

			QFile f(in_file);
			if (!f.open(QIODevice::ReadOnly)) {
				const QString err_msg =
					QStringLiteral("Import fehlgeschlagen: %1").arg(f.errorString());
				status_lbl->setText(err_msg);
				set_dock_status(err_msg, true);
				return;
			}
			const QByteArray raw = f.readAll();
			f.close();

			TextboxProfile imported;
			std::string parse_err;
			if (!textbox_yaml_to_profile(raw.toStdString(), imported, parse_err)) {
				const QString qerr = QString::fromUtf8(parse_err.c_str());
				status_lbl->setText(qerr);
				set_dock_status(qerr, true);
				return;
			}

			if (textbox_is_default_profile(imported.name)) {
				imported.name += " (Import)";
			}

			auto it =
				std::find_if(state_.color_profiles.begin(), state_.color_profiles.end(),
					     [&imported](const TextboxProfile &p) { return p.name == imported.name; });
			if (it != state_.color_profiles.end()) {
				*it = imported;
			} else {
				state_.color_profiles.push_back(imported);
			}

			save_state();
			rebuild_rows();
			refresh_profiles_ui();
			const QString qimp_name = QString::fromUtf8(imported.name.c_str());
			const int imp_idx = yaml_combo->findText(qimp_name);
			if (imp_idx >= 0)
				yaml_combo->setCurrentIndex(imp_idx);

			const QString msg = QStringLiteral("Profil \"%1\" importiert").arg(qimp_name);
			status_lbl->setText(msg);
			set_dock_status(msg, false);
		});

	auto *btn_row = new QHBoxLayout();
	btn_row->setSpacing(8);
	auto *reset_btn = new QPushButton(QStringLiteral("Standardwerte"), &dlg);
	reset_btn->setObjectName(QStringLiteral("tbBtn"));
	auto *save_btn = new QPushButton(QStringLiteral("Speichern"), &dlg);
	save_btn->setObjectName(QStringLiteral("tbBtnAccent"));
	btn_row->addWidget(reset_btn);
	btn_row->addStretch(1);
	btn_row->addWidget(save_btn);
	root->addLayout(btn_row);

	connect(browse_btn, &QPushButton::clicked, &dlg, [&dlg, edit_token]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Google-OAuth-Token-Datei wählen"), edit_token->text(),
			QStringLiteral("JSON-Dateien (*.json);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_token->setText(chosen);
	});

	connect(browse_key_btn, &QPushButton::clicked, &dlg, [&dlg, edit_key_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("OpenRouter-Key-Datei (api.env) wählen"), edit_key_path->text(),
			QStringLiteral("Env-Dateien (*.env);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_key_path->setText(chosen);
	});

	connect(browse_py_btn, &QPushButton::clicked, &dlg, [&dlg, edit_py_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("MarkItDown-Python-Executable wählen"), edit_py_path->text(),
			QStringLiteral("Ausführbare Dateien (*.exe);;Alle Dateien (*.*)"), nullptr, dialog_options());
		if (!chosen.isEmpty())
			edit_py_path->setText(chosen);
	});

	connect(browse_anim_btn, &QPushButton::clicked, &dlg, [&dlg, edit_anim_dir]() {
		const QString chosen = QFileDialog::getExistingDirectory(
			&dlg, QStringLiteral("Animations-Ordner wählen"), edit_anim_dir->text(), dialog_options());
		if (!chosen.isEmpty())
			edit_anim_dir->setText(chosen);
	});

	connect(browse_referenz_btn, &QPushButton::clicked, &dlg, [&dlg, edit_referenz_path]() {
		const QString chosen = QFileDialog::getOpenFileName(
			&dlg, QStringLiteral("Referenz-Index-Datei wählen"), edit_referenz_path->text(),
			QStringLiteral("Markdown-Dateien (*.md);;Alle Dateien (*.*)"));
		if (!chosen.isEmpty())
			edit_referenz_path->setText(chosen);
	});

	connect(reset_btn, &QPushButton::clicked, &dlg,
		[edit_form, edit_token, edit_key_path, edit_py_path, edit_anim_dir, edit_referenz_path,
		 def_settings]() {
			edit_form->setText(QString());
			edit_token->setText(QString::fromUtf8(textbox_import::default_token_path_str()));
			edit_key_path->setText(QString::fromUtf8(def_settings.openrouter_key_path.c_str()));
			edit_py_path->setText(QString::fromUtf8(def_settings.markitdown_python.c_str()));
			edit_anim_dir->setText(QString::fromUtf8(def_settings.animation_dir.c_str()));
			edit_referenz_path->setText(QString::fromUtf8(def_settings.referenz_path.c_str()));
		});

	connect(save_btn, &QPushButton::clicked, &dlg,
		[this, &dlg, edit_form, edit_token, edit_key_path, edit_py_path, edit_anim_dir, edit_referenz_path,
		 def_settings]() {
			const std::string fid = edit_form->text().trimmed().toUtf8().toStdString();
			const std::string tpath = edit_token->text().trimmed().toUtf8().toStdString();
			const std::string kpath = edit_key_path->text().trimmed().toUtf8().toStdString();
			const std::string pypath = edit_py_path->text().trimmed().toUtf8().toStdString();
			const std::string adir = edit_anim_dir->text().trimmed().toUtf8().toStdString();
			const std::string lpath = edit_referenz_path->text().trimmed().toUtf8().toStdString();

			state_.settings.google_form_id = fid;
			state_.settings.token_path = tpath.empty() ? textbox_import::default_token_path_str() : tpath;
			state_.settings.openrouter_key_path = kpath.empty() ? def_settings.openrouter_key_path : kpath;
			state_.settings.markitdown_python = pypath.empty() ? def_settings.markitdown_python : pypath;
			state_.settings.animation_dir = adir.empty() ? def_settings.animation_dir : adir;
			state_.settings.referenz_path = lpath.empty() ? def_settings.referenz_path : lpath;

			save_state();
			set_dock_status(QStringLiteral("Einstellungen gespeichert."), false);
			dlg.accept();
		});

	/* "Speichern" explizit als Default (Enter bestaetigt) statt des ersten
	 * autoDefault-Buttons nach dem Fokusfeld (z.B. "Durchsuchen"). */
	for (auto *b : dlg.findChildren<QPushButton *>())
		b->setAutoDefault(b == save_btn);
	save_btn->setDefault(true);

	/* Zuletzt geöffneten Tab wiederherstellen/merken (ASW: SetCurrentTab /
	 * SaveLastOpenedTab), persistiert als obs_data in ui-state.json. */
	{
		const int last_tab = tb_load_ui_int(state_path_, "settingsLastTab", 0);
		tabs->setCurrentIndex((last_tab >= 0 && last_tab < tabs->count()) ? last_tab : 0);
	}
	dlg.exec();
	tb_save_ui_int(state_path_, "settingsLastTab", tabs->currentIndex());
	tb_event_log(tb_event_log_dir_from_state_path(state_path_), "Einstellungen geschlossen");
	refresh_top_row();
}

void TextboxDock::save_state()
{
	// IMP-S: Abbruch vor allen Writes prüfen — sonst bleibt bei Abbruch mitten
	// im Loop ein partial geschriebener Zustand (HTML ohne state.json) stehen.
	if (cancel_ && *cancel_)
		return;
	// Undo: das erste Speichern nach capture_undo_snapshot() ist das der
	// Aktion selbst (Nachher-Stand festhalten); jede spätere Abweichung davon
	// ist eine unabhängige Bearbeitung -> Undo verfällt, Button aus.
	if (state_.undo_available_) {
		if (!state_.undo_post_recorded_)
			state_.undo_record_post();
		else if (state_.undo_invalidate_if_stale())
			sync_undo_button(this, state_);
	}
	auto it = g_dock_schedulers.find(this);
	if (it != g_dock_schedulers.end()) {
		if (it->second.timer && it->second.timer->isActive())
			it->second.timer->stop();
		std::vector<std::string> ids;
		ids.swap(it->second.dirty_cards);
		for (const std::string &id : ids) {
			if (const TextboxCard *c = find_card_mut(id)) {
				std::string html_path;
				if (textbox_html::write_card(*c, html_path, state_.settings)) {
					tb_log("HTML geschrieben: " + html_path);
					// IMP-S: Live-Text/Farbe ohne Reload in alle Szenen pushen.
					textbox_scene::push_all_scenes(*c, state_.settings);
				}
			}
		}
	}
	if (!state_path_.empty()) {
		const std::string err = state_.save(state_path_);
		if (err.empty()) {
			tb_log("Zustand gespeichert (" + std::to_string(state_.cards.size()) + " Karten)");
			if (!last_save_error_.empty()) {
				last_save_error_.clear();
				blog(LOG_INFO, "[textbox] Speichern wieder erfolgreich");
				set_dock_status(QStringLiteral("Speichern wieder erfolgreich"), false);
			}
		} else {
			// Fehler nie still schlucken: Log (einmal je Fehlertext) + Dock-Status.
			if (err != last_save_error_)
				blog(LOG_WARNING, "[textbox] Speichern fehlgeschlagen: %s", err.c_str());
			last_save_error_ = err;
			set_dock_status(QStringLiteral("Speichern fehlgeschlagen: %1").arg(QString::fromUtf8(err.c_str())),
					true);
			// Erneut versuchen (z. B. Datei kurz gesperrt) — sonst bliebe der Stand
			// bis zur nächsten Bearbeitung ungespeichert.
			if (it != g_dock_schedulers.end() && it->second.timer)
				it->second.timer->start(3000);
		}
	}
}

void TextboxDock::show_startup_warning()
{
	// Warnungen aus dem Konstruktor (beschädigter Zustand) erneut zeigen, wenn
	// OBS fertig geladen ist — der Start dauert länger als die 15-s-Anzeige.
	if (startup_warning_.isEmpty())
		return;
	set_dock_status(startup_warning_, true);
	startup_warning_.clear();
}

void TextboxDock::flush_pending_save()
{
	if (cancel_ && *cancel_)
		return;
	auto it = g_dock_schedulers.find(this);
	if (it == g_dock_schedulers.end())
		return;
	const bool pending = (it->second.timer && it->second.timer->isActive()) || !it->second.dirty_cards.empty() ||
			     !last_save_error_.empty();
	if (pending) {
		blog(LOG_INFO, "[textbox] Offene Änderungen vor dem Beenden gespeichert");
		save_state();
	}
}

void TextboxDock::remove_frontend_callback()
{
#ifdef ENABLE_FRONTEND_API
	if (frontend_cb_added_) {
		frontend_cb_added_ = false;
		obs_frontend_remove_event_callback(&textbox_self_heal_event, this);
	}
#endif
}
