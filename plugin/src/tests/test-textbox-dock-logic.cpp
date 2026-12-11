/*
 * test-textbox-dock-logic.cpp — Unit-Tests für textbox-dock-logic (reine Dock-Logik)
 * und die Abstands-Invarianten von tb_metrics. Die Erwartungen halten das
 * Verhalten fest, das der Dock-Code vor der Extraktion hatte.
 */

#include "../textbox-dock-logic.hpp"
#include "../textbox-dock-metrics.hpp"

#include <QDir>

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void check(bool cond, const char *name, const std::string &detail = "")
{
	if (cond) {
		std::cout << "[PASS] " << name << "\n";
	} else {
		std::cerr << "[FAIL] " << name;
		if (!detail.empty())
			std::cerr << " — " << detail;
		std::cerr << "\n";
		++g_failures;
	}
}

std::string join(const std::vector<int> &v)
{
	std::string s;
	for (int x : v)
		s += std::to_string(x) + ",";
	return s;
}

using namespace tb::logic;

void test_move_item()
{
	std::vector<int> v{0, 1, 2, 3, 4};
	check(move_item(v, 1, 3) && v == std::vector<int>{0, 2, 3, 1, 4}, "move_item: nach unten", join(v));
	v = {0, 1, 2, 3, 4};
	check(move_item(v, 4, 0) && v == std::vector<int>{4, 0, 1, 2, 3}, "move_item: letzte nach oben", join(v));
	v = {0, 1, 2, 3, 4};
	check(move_item(v, 0, 4) && v == std::vector<int>{1, 2, 3, 4, 0}, "move_item: erste nach unten", join(v));
	v = {0, 1, 2};
	check(!move_item(v, 1, 1) && v == std::vector<int>{0, 1, 2}, "move_item: gleicher Index ändert nichts");
	check(!move_item(v, -1, 0) && !move_item(v, 0, 3) && !move_item(v, 3, 0) && v == std::vector<int>{0, 1, 2},
	      "move_item: Index außerhalb ändert nichts");
	std::vector<int> empty;
	check(!move_item(empty, 0, 0), "move_item: leerer Vektor");

	// Gleiche Wirkung wie die frühere erase/insert-Folge der Drag-Handler.
	bool same = true;
	for (int from = 0; from < 5; ++from)
		for (int to = 0; to < 5; ++to) {
			std::vector<int> a{10, 11, 12, 13, 14};
			std::vector<int> b = a;
			if (from != to) {
				const int x = a[from];
				a.erase(a.begin() + from);
				a.insert(a.begin() + to, x);
			}
			move_item(b, from, to);
			if (a != b)
				same = false;
		}
	check(same, "move_item == erase/insert für alle from/to (n=5)");

	// Gekoppelte Spalten (frühere 3 Parallel-Vektoren) bleiben im Gleichschritt.
	struct Rule {
		int label, value, handle;
	};
	std::vector<Rule> rows{{0, 100, 200}, {1, 101, 201}, {2, 102, 202}};
	move_item(rows, 2, 0);
	check(rows[0].label == 2 && rows[0].value == 102 && rows[0].handle == 202 && rows[1].label == 0 &&
		      rows[2].handle == 201,
	      "move_item: Zeilen-Struct bewegt Label, Wert und Handle gemeinsam");
}

void test_row_sort()
{
	// 3 Zeilen à 29 px, Abstand 4 (Pitch 33), erste ab y=40.
	const std::vector<SortRow> rows{{40, 29}, {73, 29}, {106, 29}};
	check(sort_clamp_offset(rows, 0, -50) == 0.0, "sort_clamp_offset: erste Zeile nicht über den Anfang");
	check(sort_clamp_offset(rows, 0, 500) == 66.0, "sort_clamp_offset: erste Zeile höchstens an die letzte Stelle");
	check(sort_clamp_offset(rows, 2, -500) == -66.0, "sort_clamp_offset: letzte Zeile höchstens nach oben");
	check(sort_clamp_offset(rows, 1, 10.5) == 10.5, "sort_clamp_offset: innerhalb unverändert");

	// Ruhezustand: Zielslot = eigener Index.
	for (int d = 0; d < 3; ++d) {
		const double top = rows[d].top;
		check(sort_target_slot(rows, d, top, top + rows[d].h) == d, "sort_target_slot: Ruhe = eigener Slot",
		      std::to_string(d));
	}
	// Zeile 0 nach unten: Unterkante überschreitet Mitte von Zeile 1 (73+14.5=87.5).
	check(sort_target_slot(rows, 0, 40 + 18.5, 40 + 18.5 + 29) == 0,
	      "sort_target_slot: Unterkante genau auf Mitte -> noch nicht überholt");
	check(sort_target_slot(rows, 0, 40 + 19, 40 + 19 + 29) == 1, "sort_target_slot: Mitte überschritten -> Slot 1");
	check(sort_target_slot(rows, 0, 106, 135) == 2, "sort_target_slot: ganz unten -> letzter Slot");
	// Zeile 2 nach oben: Oberkante unterschreitet Mitte von Zeile 1 (87.5).
	check(sort_target_slot(rows, 2, 87.5, 116.5) == 2, "sort_target_slot: Oberkante genau auf Mitte -> bleibt");
	check(sort_target_slot(rows, 2, 87.4, 116.4) == 1, "sort_target_slot: Oberkante über Mitte -> Slot 1");
	check(sort_target_slot(rows, 2, 40, 69) == 0, "sort_target_slot: ganz oben -> Slot 0");

	check(join(sort_order_for(3, 0, 0)) == "0,1,2,", "sort_order_for: Ruhe");
	check(join(sort_order_for(3, 0, 2)) == "1,2,0,", "sort_order_for: erste ans Ende");
	check(join(sort_order_for(3, 2, 0)) == "2,0,1,", "sort_order_for: letzte an den Anfang");
	check(join(sort_order_for(4, 1, 2)) == "0,2,1,3,", "sort_order_for: eins weiter");
	check(join(sort_order_for(3, 1, 9)) == "0,2,1,", "sort_order_for: Ziel wird begrenzt (oben)");
	check(join(sort_order_for(3, 1, -4)) == "1,0,2,", "sort_order_for: Ziel wird begrenzt (unten)");

	const auto rest = sort_slot_offsets(rows, sort_order_for(3, 0, 0), 4);
	check(rest == std::vector<double>{0.0, 0.0, 0.0}, "sort_slot_offsets: Ruhe = kein Versatz");
	const auto moved = sort_slot_offsets(rows, sort_order_for(3, 0, 2), 4);
	check(moved == std::vector<double>{66.0, -33.0, -33.0}, "sort_slot_offsets: erste ans Ende");
	// Unterschiedliche Höhen: die nachrückende Zeile übernimmt die Oberkante.
	const std::vector<SortRow> mixed{{0, 10}, {14, 30}, {48, 10}};
	const auto mm = sort_slot_offsets(mixed, sort_order_for(3, 1, 0), 4);
	check(mm == std::vector<double>{34.0, -14.0, 0.0}, "sort_slot_offsets: gemischte Höhen");
}

void test_card_list_height()
{
	// 3 Karten, Item-Spacing 3: jede Karte + 2*3.
	check(card_list_min_height({100, 200, 50}, 3, 3, 3, std::nullopt) == 350 + 18 + 6,
	      "card_list_min_height: Summe + 2*spacing*n + Padding");
	check(card_list_min_height({100}, 3, 3, 3, 2) == 100 + 6 + 6,
	      "card_list_min_height: Messwert kleiner -> Padding");
	check(card_list_min_height({100}, 3, 3, 3, 9) == 100 + 6 + 9, "card_list_min_height: Messwert größer gewinnt");
	check(card_list_min_height({}, 3, 3, 3, std::nullopt) == 6, "card_list_min_height: leere Liste = Padding");
}

void test_card_reorder()
{
	using V = std::vector<std::string>;
	const auto none = cards_to_reinsert(V{"a", "b", "c"}, V{"a", "b", "c"});
	check(none && none->empty(), "cards_to_reinsert: gleiche Reihenfolge baut nichts neu");
	// Such-Popup-Drag: eine Karte wandert, nur sie wird neu gebaut.
	const auto up = cards_to_reinsert(V{"a", "b", "c", "d"}, V{"d", "a", "b", "c"});
	check(up && *up == std::vector<int>{0}, "cards_to_reinsert: letzte nach oben = nur diese",
	      up ? join(*up) : "nullopt");
	const auto down = cards_to_reinsert(V{"a", "b", "c", "d", "e"}, V{"b", "c", "d", "a", "e"});
	check(down && *down == std::vector<int>{3}, "cards_to_reinsert: erste nach unten = nur diese",
	      down ? join(*down) : "nullopt");
	const auto rev = cards_to_reinsert(V{"a", "b", "c"}, V{"c", "b", "a"});
	check(rev && rev->size() == 2, "cards_to_reinsert: umgedreht = alle bis auf eine",
	      rev ? join(*rev) : "nullopt");
	const auto empty = cards_to_reinsert(V{}, V{});
	check(empty && empty->empty(), "cards_to_reinsert: leere Liste");
	check(!cards_to_reinsert(V{"a", "b"}, V{"a", "b", "c"}), "cards_to_reinsert: andere Anzahl -> Neuaufbau");
	check(!cards_to_reinsert(V{"a", "x"}, V{"a", "b"}), "cards_to_reinsert: fremde ID -> Neuaufbau");
	check(!cards_to_reinsert(V{"a", "a"}, V{"a", "b"}), "cards_to_reinsert: doppelte ID angezeigt -> Neuaufbau");
	check(!cards_to_reinsert(V{"a", "b"}, V{"a", "a"}), "cards_to_reinsert: doppelte ID gewuenscht -> Neuaufbau");
	// Ergebnis anwenden muss genau wanted ergeben (wie TextboxDock::apply_card_order).
	const V shown{"e", "a", "d", "b", "c", "f"};
	const V wanted{"a", "b", "c", "d", "e", "f"};
	const auto mv = cards_to_reinsert(shown, wanted);
	V sim;
	if (mv) {
		for (const auto &id : shown)
			if (std::none_of(mv->begin(), mv->end(), [&](int i) { return wanted[std::size_t(i)] == id; }))
				sim.push_back(id);
		for (int i : *mv)
			sim.insert(sim.begin() + i, wanted[std::size_t(i)]);
	}
	check(mv && sim == wanted && mv->size() == 2, "cards_to_reinsert: Einfuegen aufsteigend ergibt wanted",
	      mv ? join(*mv) : "nullopt");
}

void test_wheel()
{
	check(wheel_step(120, 0.0) == 60 && wheel_step(-120, 0.0) == -60 && wheel_step(240, 0.0) == 120,
	      "wheel_step: Raster-Rad 60 px je Tick");
	check(wheel_step(60, 0.0) == 30 && wheel_step(-119, 0.0) == -59 && wheel_step(-15, 0.0) == -7,
	      "wheel_step: Teil-Raste ohne pixelDelta anteilig, Vorzeichen bleibt");
	check(wheel_step(1, 0.0) == 1 && wheel_step(-1, 0.0) == -1 && wheel_step(0, 0.0) == 0,
	      "wheel_step: kleinste Teil-Raste mind. 1 px in ihre Richtung");
	check(wheel_step(120, -37.9) == -37 && wheel_step(0, 15.0) == 15, "wheel_step: pixelDelta hat Vorrang");
	check(wheel_step(0, -40.0) == -40 && capped_step(wheel_step(0, -900.0), 412) == -412,
	      "wheel_step: reines pixelDelta (Touchpad) wird geglaettet und gekappt");
	check(wheel_pitch(0) == 40 && wheel_pitch(-3) == 40 && wheel_pitch(412) == 412,
	      "wheel_pitch: erste Karte, sonst 40");
	check(capped_step(60, 412) == 60 && capped_step(-60, 412) == -60, "capped_step: kleiner Schritt unverändert");
	check(capped_step(5000, 412) == 412 && capped_step(-5000, 412) == -412, "capped_step: höchstens ein Pitch");
	check(capped_step(0, 412) == 0, "capped_step: 0 bleibt 0 (kein Schritt in falsche Richtung)");
	// Hochaufloesendes Rad, Teil-Raste nach unten: Ziel waechst (frueher 1 px nach oben).
	check(wheel_target(500, capped_step(wheel_step(-15, 0.0), 412), 0, 2000) > 500,
	      "wheel_target: Teil-Raste nach unten scrollt nach unten");
	check(wheel_target(500, 60, 0, 2000) == 440 && wheel_target(500, -60, 0, 2000) == 560,
	      "wheel_target: Rad hoch = kleinerer Wert");
	check(wheel_target(30, 60, 0, 2000) == 0 && wheel_target(1990, -60, 0, 2000) == 2000,
	      "wheel_target: auf Bereich begrenzt");
	// Kumulierter Burst: jeder Tick setzt am laufenden Ziel an.
	int target = 1000;
	for (int i = 0; i < 5; ++i)
		target = wheel_target(target, capped_step(wheel_step(-120, 0.0), 412), 0, 5000);
	check(target == 1300, "wheel_target: 5 Ticks kumulieren auf das laufende Ziel", std::to_string(target));

	int acc = 0;
	check(wheel_row_step(-120, 0, acc, 24) == 1 && wheel_row_step(120, 0, acc, 24) == -1 && acc == 0,
	      "wheel_row_step: Raster-Rad eine Zeile je Tick");
	int moved = 0;
	for (int i = 0; i < 6; ++i)
		moved += wheel_row_step(0, -10, acc, 24);
	check(moved == 2 && acc == -12, "wheel_row_step: reines pixelDelta sammelt bis zur Zeilenhoehe",
	      std::to_string(moved) + "/" + std::to_string(acc));
	check(wheel_row_step(0, 5, acc, 24) == 0 && acc == 5, "wheel_row_step: Richtungswechsel verwirft den Rest");
	check(wheel_row_step(0, 30, acc, 24) == -1, "wheel_row_step: Touchpad nach oben");
	check(wheel_row_step(0, 0, acc, 24) == 0, "wheel_row_step: kein Delta, kein Schritt");
}

void test_search()
{
	check(card_search_label("box1", "") == "box1", "card_search_label: leerer Titel = nur id");
	check(card_search_label("box1", "   ") == "box1", "card_search_label: Leerraum-Titel = nur id");
	check(card_search_label("box1", " Hallo ") == QStringLiteral("box1 · Hallo"), "card_search_label: getrimmt");
	check(card_search_label("box1", "12345678901234567890") == QStringLiteral("box1 · 12345678901234567890"),
	      "card_search_label: genau 20 Zeichen ungekürzt");
	check(card_search_label("box1", "123456789012345678901234") == QStringLiteral("box1 · 12345678901234567890"),
	      "card_search_label: auf 20 gekürzt, ohne Auslassungszeichen");
	check(card_search_label("box2", QStringLiteral("Übermorgen ÄÖÜ")) == QStringLiteral("box2 · Übermorgen ÄÖÜ"),
	      "card_search_label: Umlaute");
	{
		// 19 Zeichen + Emoji an Stelle 20: das Surrogatpaar bleibt ganz (left(20) halbierte es).
		const QString emoji = QString::fromUtf8("\xF0\x9F\x98\x80"); // U+1F600
		const QString t = QString(19, QLatin1Char('a')) + emoji + QStringLiteral("bcd");
		const QString got = card_search_label("box3", t);
		check(got == QStringLiteral("box3 · ") + QString(19, QLatin1Char('a')) + emoji,
		      "card_search_label: Emoji an der Schnittstelle bleibt ganz", got.toStdString());
		bool lone = false;
		for (qsizetype i = 0; i < got.size(); ++i)
			if (got.at(i).isHighSurrogate() && (i + 1 >= got.size() || !got.at(i + 1).isLowSurrogate()))
				lone = true;
		check(!lone, "card_search_label: kein einzelnes Surrogat");
		const QString many = emoji.repeated(25);
		check(card_search_label("box4", many) == QStringLiteral("box4 · ") + emoji.repeated(20),
		      "card_search_label: 20 Emoji = 20 Zeichen (40 UTF-16-Einheiten)");
		// e + kombinierender Akut = ein sichtbares Zeichen
		const QString e_acute = QStringLiteral("e") + QChar(0x0301);
		check(card_search_label("box5", e_acute.repeated(25)) ==
			      QStringLiteral("box5 · ") + e_acute.repeated(20),
		      "card_search_label: Akzent-Kombination wird nicht getrennt");
	}

	check(search_matches("", "box1 · Hallo", "box1"), "search_matches: leere Suche zeigt alles");
	check(search_matches("hal", "box1 · Hallo", "box1"), "search_matches: Text, ohne Groß-/Kleinschreibung");
	check(search_matches("BOX1", "x", "box1"), "search_matches: id");
	check(!search_matches("box2", "box1 · Hallo", "box1"), "search_matches: kein Treffer");
	check(search_matches(QStringLiteral("über"), QStringLiteral("box2 · Übermorgen"), "box2"),
	      "search_matches: Umlaut ohne Groß-/Kleinschreibung");
	check(!search_matches("hal ", "box1 · Hallo", "box1"), "search_matches: Query wird nicht selbst getrimmt");
}

void test_template_id()
{
	const QString tpl = QDir::cleanPath(QDir::tempPath() + QStringLiteral("/textbox_logic_tpl"));
	check(normalize_template_id(QString(), tpl).isEmpty(), "normalize_template_id: leer bleibt leer");
	check(normalize_template_id("C:/x/a.html", QString()) == "C:/x/a.html",
	      "normalize_template_id: ohne Vorlagen-Ordner unverändert");
	check(normalize_template_id("lower-third", tpl) == "lower-third",
	      "normalize_template_id: einfacher Name unverändert");
	check(normalize_template_id(tpl + "/lower-third.html", tpl) == "lower-third",
	      "normalize_template_id: im Vorlagen-Ordner -> Basisname");
	check(normalize_template_id(tpl.toUpper() + "/X.v2.html", tpl) == "X.v2",
	      "normalize_template_id: Groß-/Kleinschreibung egal, nur letzte Endung weg");
	check(normalize_template_id(tpl + "/sub/a.html", tpl) == "a",
	      "normalize_template_id: Unterordner -> Basisname");
	const QString outside = QDir::cleanPath(QDir::tempPath() + QStringLiteral("/textbox_logic_tpl_other/a.html"));
	check(normalize_template_id(outside, tpl) == outside,
	      "normalize_template_id: Nachbarordner mit gleichem Präfix unverändert");
}

void test_split_rules()
{
	const auto sanitize = [](const std::string &n) {
		// Wie sanitize_css_var_name im Kern: nur "--" + Name gilt.
		return n.size() > 2 && n.rfind("--", 0) == 0 ? n : std::string();
	};
	const std::vector<TextboxStyleRule> raw{{"--a", "1", "text"},
						{"--", "", "text"},
						{"--b", "2", "px"},
						{"", "x", ""}};
	const RuleSplit s = split_valid_rules(raw, sanitize);
	check(s.valid.size() == 2 && s.valid[0].name == "--a" && s.valid[1].name == "--b" && s.valid[1].type == "px",
	      "split_valid_rules: benannte Regeln in Reihenfolge");
	check(s.pending.size() == 2 && s.pending[0].name == "--" && s.pending[1].name.empty() &&
		      s.pending[1].value == "x",
	      "split_valid_rules: unbenannte behalten Rohname und Wert");
	const auto upper = [](const std::string &n) {
		return n == "--x" ? std::string("--X") : std::string();
	};
	const RuleSplit u = split_valid_rules({{"--x", "v", "text"}}, upper);
	check(u.valid.size() == 1 && u.valid[0].name == "--X", "split_valid_rules: gültige Namen bereinigt");
	check(split_valid_rules({}, sanitize).valid.empty(), "split_valid_rules: leer");
}

void test_metrics()
{
	namespace m = tb::ui::tb_metrics;
	// Split-Handle: 1-px-Linie bei kSplitLineInset im kSplitW-Widget, Rest transparent.
	const int left_visible = (m::kRuleColGap - m::kSplitLineInset) + m::kSplitLineInset;
	const int right_visible =
		(m::kRuleColGap - (m::kSplitW - 1 - m::kSplitLineInset)) + (m::kSplitW - 1 - m::kSplitLineInset);
	check(left_visible == m::kSpaceSection && right_visible == m::kSpaceSection,
	      "tb_metrics: sichtbare Lücke Feld|Linie|Feld = kSpaceSection");
	check(m::kRuleColGap - m::kSplitLineInset >= 0 && m::kRuleColGap - (m::kSplitW - 1 - m::kSplitLineInset) >= 0,
	      "tb_metrics: Spacer neben dem Split-Handle nicht negativ");
	check(m::kSplitW % 2 == 1 && m::kSplitLineInset * 2 + 1 == m::kSplitW, "tb_metrics: Split-Linie mittig");
	check(2 * m::kListItemSpacing == m::kSpaceDock, "tb_metrics: Karte->Karte = kSpaceDock");
	check(m::kListPadTop + m::kListItemSpacing == m::kSpaceDock &&
		      m::kListPadBottom + m::kListItemSpacing == m::kSpaceDock,
	      "tb_metrics: Band->erste Karte und letzte Karte->Band = kSpaceDock");
	check(m::kListPadX + m::kListItemSpacing == m::kSpaceDock, "tb_metrics: Dock-Rand->Karte = kSpaceDock");
	check(m::kFramePadL == m::kSpaceSection && m::kFramePadT == m::kSpaceSection &&
		      m::kFramePadR == m::kSpaceSection && m::kFramePadB == m::kSpaceSection &&
		      m::kRuleRowGap == m::kSpaceSection && m::kChipGap == m::kSpaceSection,
	      "tb_metrics: Ebene 2 überall kSpaceSection");
	check(m::kCardPad == m::kSpaceCard && m::kFrameGap == m::kSpaceCard && m::kActionGap == m::kSpaceCard &&
		      m::kIdRowGap == m::kSpaceCard,
	      "tb_metrics: Ebene 1 überall kSpaceCard");
}

void test_legacy_settings_tab()
{
	// Alte 6er-Reihenfolge: Index 3 war „Farbprofile“ (entfernt), danach Profile/Backup.
	check(legacy_settings_tab(0) == "tbSettingsPageGeneral" && legacy_settings_tab(2) == "tbSettingsPageAi",
	      "legacy_settings_tab: unveränderte Tabs vor der Lücke");
	check(legacy_settings_tab(3).empty(), "legacy_settings_tab: entfernter Tab Farbprofile -> leer");
	check(legacy_settings_tab(4) == "tbSettingsPageProfiles" && legacy_settings_tab(5) == "tbSettingsPageBackup",
	      "legacy_settings_tab: Tabs nach der Lücke behalten ihr Ziel");
	check(legacy_settings_tab(-1).empty() && legacy_settings_tab(6).empty(),
	      "legacy_settings_tab: Index außerhalb -> leer");
}

void test_count_noun()
{
	const QString e1 = QStringLiteral("Eintrag"), en = QStringLiteral("Einträge");
	check(count_noun(1, e1, en) == QStringLiteral("1 Eintrag"), "count_noun: 1 -> Singular");
	check(count_noun(0, e1, en) == QStringLiteral("0 Einträge"), "count_noun: 0 -> Plural");
	check(count_noun(2, e1, en) == QStringLiteral("2 Einträge") &&
		      count_noun(21, QStringLiteral("Einreichung"), QStringLiteral("Einreichungen")) ==
			      QStringLiteral("21 Einreichungen"),
	      "count_noun: >1 -> Plural");
}

void test_diff_card_list()
{
	auto card = [](const char *id, const char *z1) {
		TextboxCard c;
		c.id = id;
		c.zeile1 = z1;
		return c;
	};
	const std::vector<TextboxCard> before = {card("a", "1"), card("b", "2"), card("c", "3")};
	auto d = diff_card_list(before, before);
	check(!d.structural && d.changed.empty() && d.added.empty(), "diff_card_list: unveraendert -> nichts");

	std::vector<TextboxCard> after = before;
	after[1].zeile1 = "neu";
	after.push_back(card("d", "4"));
	d = diff_card_list(before, after);
	check(!d.structural && d.changed == std::vector<std::size_t>{1} && d.added == std::vector<std::size_t>{3},
	      "diff_card_list: geaenderte + angehaengte Karte");

	after = before;
	std::swap(after[0], after[1]);
	check(diff_card_list(before, after).structural, "diff_card_list: Reihenfolge geaendert -> alles neu");
	after = {before[0], before[1]};
	check(diff_card_list(before, after).structural, "diff_card_list: Karte entfernt -> alles neu");
	check(!diff_card_list({}, before).structural && diff_card_list({}, before).added.size() == 3,
	      "diff_card_list: leere Liste -> alle neu angehaengt");
}

void test_preview_column_widths()
{
	// Viewport 600: Deckel 210; Kopf-Minimum 60.
	auto w = preview_column_widths({100, 900}, {60, 60}, 600);
	check(w.size() == 2 && w[0] == 100 && w[1] == 210, "preview_column_widths: Inhalt bzw. Deckel", join(w));
	w = preview_column_widths({10, 20}, {60, 70}, 600);
	check(w[0] == 60 && w[1] == 70, "preview_column_widths: Kopf-Minimum", join(w));
	w = preview_column_widths({900, 900}, {60, 60}, 600);
	check(w[0] + w[1] <= 600 * 70 / 100 + 1, "preview_column_widths: letzte Spalte behaelt >= 30 %", join(w));
	w = preview_column_widths({900, 50}, {60, 60}, 0);
	check(w[0] == 900 && w[1] == 60, "preview_column_widths: ohne Viewport ungedeckelt", join(w));
	w = preview_column_widths({50, 50}, {300, 300}, 400);
	check(w[0] == 300 && w[1] == 300, "preview_column_widths: Kopf-Minimum schlaegt Deckel", join(w));
}

void test_collapse_states()
{
	QHash<QString, bool> rows, css, style;
	rows.insert("a", true);
	css.insert("a", false);
	style.insert("b", true);
	rows.insert("geloescht", true);
	const QString json = collapse_states_to_json(rows, css, style, {"a", "b", "c"});

	QHash<QString, bool> r2, c2, s2;
	collapse_states_from_json(json, r2, c2, s2);
	check(r2.value("a") == true && c2.value("a") == false && !s2.contains("a"),
	      "collapse_states: Rundreise Karte a (rows/css, style fehlt)");
	check(s2.value("b") == true && !r2.contains("b") && !c2.contains("b"),
	      "collapse_states: Rundreise Karte b (nur style)");
	check(!r2.contains("geloescht") && !r2.contains("c"),
	      "collapse_states: unbekannte Karte entfaellt, Karte ohne Eintrag bleibt Standard");

	QHash<QString, bool> r3, c3, s3;
	collapse_states_from_json(QString(), r3, c3, s3);
	collapse_states_from_json("kein json", r3, c3, s3);
	collapse_states_from_json("[1,2]", r3, c3, s3);
	check(r3.isEmpty() && c3.isEmpty() && s3.isEmpty(), "collapse_states: leer/ungueltig -> nichts geladen");

	collapse_states_from_json(R"({"x":{"rows":"ja","css":1,"style":false},"":{"rows":true},"y":5})", r3, c3, s3);
	check(r3.isEmpty() && c3.isEmpty() && s3.size() == 1 && s3.value("x") == false,
	      "collapse_states: falsche Typen werden einzeln ignoriert");

	check(collapse_states_to_json({}, {}, {}, {"a"}) == "{}", "collapse_states: ohne Umschaltungen -> {}");
}

} // namespace

int main()
{
	test_move_item();
	test_row_sort();
	test_card_list_height();
	test_card_reorder();
	test_wheel();
	test_search();
	test_template_id();
	test_split_rules();
	test_metrics();
	test_legacy_settings_tab();
	test_collapse_states();
	test_count_noun();
	test_preview_column_widths();
	test_diff_card_list();

	if (g_failures > 0) {
		std::cerr << g_failures << " test(s) failed.\n";
		return 1;
	}
	std::cout << "All checks passed.\n";
	return 0;
}
