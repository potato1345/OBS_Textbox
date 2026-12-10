/*
 * test-textbox-state.cpp — Unit-Tests für TextboxState und YAML-Profil-Konvertierung (v3).
 *
 * Zweck:
 *   - Verifiziert Laden, Speichern, Backup-Wiederherstellung und JSON-Serialisierung von Zuständen.
 *   - Prüft Kartenoperationen (Hinzufügen, Entfernen, ID-Eindeutigkeit).
 *   - Prüft YAML-Export und -Import von Farbprofilen auf Korrektheit und Fehlertoleranz.
 */

#ifndef _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#define _SILENCE_CXX20_U8PATH_DEPRECATION_WARNING
#endif

#include "../textbox-events.hpp"
#include "../textbox-profiles.hpp"
#include "../textbox-state.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>
#include <set>
#include <string>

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

std::filesystem::path make_temp_dir()
{
	std::filesystem::path dir = std::filesystem::temp_directory_path() / "textbox_m1_tests";
	std::error_code ec;
	std::filesystem::remove_all(dir, ec);
	std::filesystem::create_directories(dir, ec);
	return dir;
}

} // namespace

int main()
{
	const std::filesystem::path temp_dir = make_temp_dir();

	// 1. save->load Roundtrip (inkl. Umlaut in zeile3, z. B. "Übermorgen 1")
	{
		const std::string path = (temp_dir / "roundtrip.json").u8string();
		TextboxState s1;
		s1.next_id = 5;

		TextboxCard c;
		c.id = "box1";
		c.zeile1 = "467";
		c.zeile2 = "1+3";
		c.zeile3 = "Übermorgen 1 — Freu dich sehr, o meine Seele";
		c.profile = "Karte Wald";
		c.text_color = "#d4e0d0";
		c.text_opacity = 240;
		c.box_color = "#344530";
		c.box_opacity = 200;
		s1.cards.push_back(c);

		const std::string save_err = s1.save(path);
		TextboxState s2;
		const std::string load_err = s2.load(path);

		bool ok = save_err.empty() && load_err.empty() && s2.cards.size() == 1 && s2.next_id == 5 &&
			  s2.cards[0].id == c.id && s2.cards[0].zeile1 == c.zeile1 && s2.cards[0].zeile2 == c.zeile2 &&
			  s2.cards[0].zeile3 == c.zeile3 && s2.cards[0].profile == c.profile &&
			  s2.cards[0].text_color == c.text_color && s2.cards[0].text_opacity == c.text_opacity &&
			  s2.cards[0].box_color == c.box_color && s2.cards[0].box_opacity == c.box_opacity;
		check(ok, "1. save->load Roundtrip inkl. Umlaut in zeile3", save_err + " " + load_err);

		// 1b. optionales Feld "cleared": alte Dateien (ohne Feld) -> false; true überlebt Roundtrip
		const bool old_default = load_err.empty() && s2.cards.size() == 1 && !s2.cards[0].cleared;
		std::string raw;
		{
			std::ifstream in(std::filesystem::u8path(path), std::ios::binary);
			std::ostringstream ss;
			ss << in.rdbuf();
			raw = ss.str();
		}
		s1.cards[0].cleared = true;
		const std::string save_err2 = s1.save(path);
		TextboxState s3;
		const std::string load_err3 = s3.load(path);
		check(old_default && raw.find("\"cleared\"") == std::string::npos && save_err2.empty() &&
			      load_err3.empty() && s3.cards.size() == 1 && s3.cards[0].cleared &&
			      s3.cards[0].zeile1 == c.zeile1,
		      "1b. cleared: Default false, nur bei true geschrieben, Roundtrip erhält Text",
		      save_err2 + " " + load_err3);
	}

	// 2. load() auf nicht existierender Datei -> leerer State, Rückgabe ""
	{
		const std::string path = (temp_dir / "does_not_exist.json").u8string();
		TextboxState s;
		s.add_card();
		const std::string err = s.load(path);
		check(err.empty() && s.cards.empty() && s.next_id == 1,
		      "2. load() auf nicht existierender Datei liefert leeren State und \"\"", err);
	}

	// 3. load() mit kaputtem JSON -> leerer State, Rückgabe != ""
	{
		const std::filesystem::path fs_path = temp_dir / "broken.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
			out << "{ \"version\": 1, \"cards\": [ broken json ";
		}
		TextboxState s;
		const std::string err = s.load(fs_path.u8string());
		check(!err.empty() && s.cards.empty() && s.next_id == 1,
		      "3. load() mit kaputtem JSON liefert leeren State und Fehler-String", err);
	}

	// 4. unknown Feld im JSON wird ignoriert, bekannte bleiben erhalten
	{
		const std::filesystem::path fs_path = temp_dir / "unknown_fields.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
			out << R"({
  "version": 1,
  "future_root_field": {"nested": true},
  "next_id": 7,
  "cards": [
    {
      "id": "box2",
      "zeile1": "100",
      "zeile2": "1-4",
      "zeile3": "Lobet den Herrn",
      "profile": "OBS Dark",
      "text_color": "#eff0f1",
      "text_opacity": 255,
      "box_color": "#3C404D",
      "box_opacity": 255,
      "future_card_field": 42
    }
  ]
})";
		}
		TextboxState s;
		const std::string err = s.load(fs_path.u8string());
		bool ok = err.empty() && s.next_id == 7 && s.cards.size() == 1 && s.cards[0].id == "box2" &&
			  s.cards[0].zeile1 == "100" && s.cards[0].zeile2 == "1-4" &&
			  s.cards[0].zeile3 == "Lobet den Herrn";
		check(ok, "4. unknown Felder im JSON werden ignoriert, bekannte bleiben erhalten", err);
		// F1-Migration: Legacy-String "OBS Dark" im alten JSON -> kanonischer neuer Name
		check(s.cards.size() == 1 && s.cards[0].profile == "Karte Dunkel",
		      "4b. F1 Legacy-Migration: Karten-Profil -> kanonischer Name", s.cards[0].profile);
		check(s.active_profile == "Karte Dunkel",
		      "4c. F1 Legacy-Migration: active_profile Default -> Karte Dunkel");
	}

	// 5. 3 Karten anlegen (Box-Id-Regel): box1, box2, box3; box1 löschen; neu anlegen -> box4
	{
		TextboxState s;
		const std::string id1 = s.add_card().id;
		const std::string id2 = s.add_card().id;
		const std::string id3 = s.add_card().id;
		const bool removed = s.remove_card("box1");
		const std::string id4 = s.add_card().id;
		bool ok = (id1 == "box1" && id2 == "box2" && id3 == "box3" && removed && id4 == "box4" &&
			   s.cards.size() == 3 && s.next_id == 5);
		check(ok, "5. Box-Id-Regel: box1..box3, box1 löschen, neu -> box4");
	}

	// 6. next_id überlebt save/load (auch wenn letzte Karte gelöscht wurde)
	{
		const std::string path = (temp_dir / "next_id.json").u8string();
		TextboxState s1;
		s1.add_card(); // box1
		s1.add_card(); // box2
		s1.add_card(); // box3
		s1.remove_card("box3");
		const std::string save_err = s1.save(path);

		TextboxState s2;
		const std::string load_err = s2.load(path);
		const std::string new_id = s2.add_card().id;
		bool ok = save_err.empty() && load_err.empty() && new_id == "box4" && s2.next_id == 5;
		check(ok, "6. next_id überlebt save/load", save_err + " " + load_err);
	}

	// 7. textbox_profiles(): genau 6 Profile, Namen + 2 Farben stimmen
	{
		const auto &profiles = textbox_profiles();
		bool ok = (profiles.size() == 6) &&
			  (profiles[0].name == "Karte Dunkel" && profiles[0].text_color == "#eff0f1" &&
			   profiles[0].box_color == "#3C404D") &&
			  (profiles[1].name == "Karte Hell" && profiles[1].text_color == "#1a1a1a" &&
			   profiles[1].box_color == "#d5d5d5") &&
			  (profiles[2].name == "Karte Mitternacht" && profiles[2].text_color == "#c9d1d9" &&
			   profiles[2].box_color == "#252d3a") &&
			  (profiles[3].name == "Karte Wald" && profiles[3].text_color == "#d4e0d0" &&
			   profiles[3].box_color == "#344530") &&
			  (profiles[4].name == "Karte Sonne" && profiles[4].text_color == "#f0ddd0" &&
			   profiles[4].box_color == "#3d2a20") &&
			  (profiles[5].name == "Karte Kontrast" && profiles[5].text_color == "#ffffff" &&
			   profiles[5].box_color == "#222222");
		// F1: erweiterte Felder haben Karten-Defaults
		for (const auto &p : profiles)
			ok = ok && p.corner_a == "#fce647" && p.corner_b == "#fce647" && p.corner_op_a == 255 &&
			     p.corner_op_b == 255 && p.text_opacity == 255 && p.box_opacity == 255 &&
			     p.rainbow == false;
		check(ok, "7. textbox_profiles(): genau 6 Profile \"Karte …\" mit exakten Farben und Ecken-Defaults");
	}

	// 8. profile_by_name("nicht da") -> nullptr (+ bekannter Name wird gefunden)
	{
		const TextboxProfile *missing = profile_by_name("nicht da");
		const TextboxProfile *hc = profile_by_name("Karte Kontrast");
		bool ok = (missing == nullptr) && (hc != nullptr) && (hc->text_color == "#ffffff") &&
			  (hc->box_color == "#222222");
		check(ok, "8. profile_by_name(\"nicht da\") -> nullptr");
	}

	// 8b. textbox_ensure_profiles_available() — leere Profilliste
	//     wird mit den 6 Standardprofilen nachgesät; nicht-leere bleibt unverändert.
	{
		std::vector<TextboxProfile> empty;
		bool reseeded = textbox_ensure_profiles_available(empty);
		bool ok = reseeded && empty.size() == 6 && empty[0].name == "Karte Dunkel";
		std::vector<TextboxProfile> custom = {{"Nur Eins", "#112233", "#445566"}};
		ok = ok && !textbox_ensure_profiles_available(custom) && custom.size() == 1 &&
		     custom[0].name == "Nur Eins";
		check(ok, "8b. Profil-Nachsaat: leer -> 6 Defaults, gefüllt -> unverändert");
	}

	// 9. TextboxState::find() für vorhandene und nicht vorhandene IDs
	{
		TextboxState s;
		s.add_card().zeile3 = "Erster Eintrag";
		s.add_card().zeile3 = "Zweiter Eintrag";
		const TextboxCard *found = s.find("box2");
		const TextboxCard *not_found = s.find("box99");
		bool ok = (found != nullptr && found->zeile3 == "Zweiter Eintrag" && not_found == nullptr);
		check(ok, "9. TextboxState::find() liefert Zeiger bzw. nullptr");
	}

	// 10. load() auf leerer Datei (0 Bytes) -> leerer State, Rückgabe ""
	{
		const std::filesystem::path fs_path = temp_dir / "empty.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
		}
		TextboxState s;
		s.add_card();
		const std::string err = s.load(fs_path.u8string());
		check(err.empty() && s.cards.empty() && s.next_id == 1,
		      "10. load() auf leerer Datei liefert leeren State und \"\"", err);
	}

	// 11. Ui2/M2b Roundtrip: Card mit nicht-default Corner-Werten + rainbow_corners=true
	{
		const std::string path = (temp_dir / "roundtrip_m2b.json").u8string();
		TextboxState s1;
		s1.next_id = 3;

		TextboxCard c;
		c.id = "box2";
		c.zeile1 = "123";
		c.zeile2 = "1-2";
		c.zeile3 = "Lobe den Herren";
		c.profile = "Karte Mitternacht";
		c.text_color = "#c9d1d9";
		c.text_opacity = 220;
		c.box_color = "#252d3a";
		c.box_opacity = 210;
		c.corner_color_a = "#123456";
		c.corner_color_b = "#abcdef";
		c.corner_opacity_a = 128;
		c.corner_opacity_b = 17;
		c.rainbow_corners = true;
		s1.cards.push_back(c);

		const std::string save_err = s1.save(path);
		TextboxState s2;
		const std::string load_err = s2.load(path);

		bool ok = save_err.empty() && load_err.empty() && s2.cards.size() == 1 && s2.next_id == 3 &&
			  s2.cards[0].id == c.id && s2.cards[0].zeile1 == c.zeile1 && s2.cards[0].zeile2 == c.zeile2 &&
			  s2.cards[0].zeile3 == c.zeile3 && s2.cards[0].profile == c.profile &&
			  s2.cards[0].text_color == c.text_color && s2.cards[0].text_opacity == c.text_opacity &&
			  s2.cards[0].box_color == c.box_color && s2.cards[0].box_opacity == c.box_opacity &&
			  s2.cards[0].corner_color_a == "#123456" && s2.cards[0].corner_color_b == "#abcdef" &&
			  s2.cards[0].corner_opacity_a == 128 && s2.cards[0].corner_opacity_b == 17 &&
			  s2.cards[0].rainbow_corners == true;
		check(ok, "11. Ui2/M2b Roundtrip: Corner-Colors, Opacities und rainbow_corners bleiben erhalten",
		      save_err + " " + load_err);
	}

	// 12. Ui2/M2b Alte-Datei-Test: JSON ohne die neuen Felder -> Defaults (#fce647, 255/255, false)
	{
		const std::filesystem::path fs_path = temp_dir / "legacy_no_corners.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
			out << R"({
  "version": 1,
  "next_id": 4,
  "cards": [
    {
      "id": "box3",
      "zeile1": "290",
      "zeile2": "1-4",
      "zeile3": "Gemeinsame Planungsrunde",
      "profile": "OBS Dark",
      "text_color": "#eff0f1",
      "text_opacity": 255,
      "box_color": "#3C404D",
      "box_opacity": 200
    }
  ]
})";
		}
		TextboxState s;
		const std::string err = s.load(fs_path.u8string());
		bool ok = err.empty() && s.next_id == 4 && s.cards.size() == 1 && s.cards[0].id == "box3" &&
			  s.cards[0].zeile1 == "290" && s.cards[0].zeile2 == "1-4" &&
			  s.cards[0].zeile3 == "Gemeinsame Planungsrunde" && s.cards[0].profile == "Karte Dunkel" &&
			  s.cards[0].text_color == "#eff0f1" && s.cards[0].text_opacity == 255 &&
			  s.cards[0].box_color == "#3C404D" && s.cards[0].box_opacity == 200 &&
			  s.cards[0].corner_color_a == "#fce647" && s.cards[0].corner_color_b == "#fce647" &&
			  s.cards[0].corner_opacity_a == 255 && s.cards[0].corner_opacity_b == 255 &&
			  s.cards[0].rainbow_corners == false;
		check(ok,
		      "12. Ui2/M2b Alte-Datei-Test: fehlende Ecken-Felder erhalten Defaults (#fce647, 255/255, false)",
		      err);
	}

	// 13. (M4 #8) Backup-Roundtrip: State anlegen (cards + quick_profiles + settings) -> serialisieren -> deserialisieren -> == (nlohmann ==)
	{
		const std::string backup_path = (temp_dir / "backup_m4.json").u8string();
		TextboxState s1;
		s1.active_profile = "Karte Mitternacht";
		s1.settings.google_form_id = "custom_form_id_123";
		s1.settings.token_path = "C:\\custom\\path\\token.json";

		TextboxCard &c1 = s1.add_card();
		c1.zeile1 = "144";
		c1.zeile2 = "1+4+6";
		c1.zeile3 = "Kickoff";
		c1.rainbow_corners = true;

		TextboxCard &c2 = s1.add_card();
		c2.zeile1 = "356";
		c2.zeile3 = "Kickoff und Start";

		s1.save_quick_profile("So 19.10.");

		const std::string save_err = s1.save(backup_path);
		TextboxState s2;
		const std::string restore_err = s2.restore_backup(backup_path);

		const nlohmann::json j1 = nlohmann::json::parse(s1.serialize_json());
		const nlohmann::json j2 = nlohmann::json::parse(s2.serialize_json());
		const bool ok = save_err.empty() && restore_err.empty() && (j1 == j2) && (s1 == s2) &&
				(s2.settings.google_form_id == "custom_form_id_123") &&
				(s2.settings.token_path == "C:\\custom\\path\\token.json") &&
				(s2.active_profile == "Karte Mitternacht") && (s2.quick_profiles.size() == 1);
		check(ok, "13. M4 Backup-Roundtrip: Tiefenvergleich (nlohmann == und struct ==)",
		      save_err + " " + restore_err);
	}

	// 14. (M4 #9) Schnellprofil-Roundtrip: quick_profiles +{ name, cards } -> serialisieren -> laden -> apply ersetzt cards komplett
	{
		const std::string path = (temp_dir / "quick_profiles_m4.json").u8string();
		TextboxState s1;
		TextboxCard &c1 = s1.add_card();
		c1.zeile1 = "144";
		c1.zeile2 = "1-3";
		c1.zeile3 = "Eintrag B";
		c1.profile = "Karte Wald";
		s1.save_quick_profile("So 19.10.");

		// Jetzt aktuellen State verändern (andere Karten)
		s1.cards[0].zeile1 = "999";
		s1.cards[0].zeile3 = "Geändert";
		s1.add_card().zeile3 = "Zusatzkarte";

		const std::string save_err = s1.save(path);
		TextboxState s2;
		const std::string load_err = s2.load(path);

		const bool before_apply = load_err.empty() && s2.cards.size() == 2 && s2.cards[0].zeile1 == "999" &&
					  s2.quick_profiles.size() == 1 && s2.quick_profiles[0].name == "So 19.10." &&
					  s2.quick_profiles[0].cards.size() == 1 &&
					  s2.quick_profiles[0].cards[0].zeile1 == "144";

		const bool apply_ok = s2.apply_quick_profile(0);
		const bool after_apply = apply_ok && s2.cards.size() == 1 && s2.cards[0].id == "box1" &&
					 s2.cards[0].zeile1 == "144" && s2.cards[0].zeile2 == "1-3" &&
					 s2.cards[0].zeile3 == "Eintrag B" && s2.cards[0].profile == "Karte Wald";

		check(save_err.empty() && before_apply && after_apply,
		      "14. M4 Schnellprofil-Roundtrip: Speichern, Laden und Apply ersetzt cards komplett",
		      save_err + " " + load_err);
	}

	// 15. (M4 #10) Backward-Compat: JSON OHNE die drei neuen Top-Level-Keys -> lädt sauber mit Defaults, alte cards unverändert
	{
		const std::filesystem::path fs_path = temp_dir / "legacy_m3_state.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
			out << R"({
  "version": 1,
  "next_id": 3,
  "cards": [
    {
      "id": "box1",
      "zeile1": "175",
      "zeile2": "1",
      "zeile3": "Abschluss!",
      "profile": "OBS Dark",
      "text_color": "#eff0f1",
      "text_opacity": 255,
      "box_color": "#3C404D",
      "box_opacity": 255,
      "corner_color_a": "#fce647",
      "corner_color_b": "#fce647",
      "corner_opacity_a": 255,
      "corner_opacity_b": 255,
      "rainbow_corners": false
    }
  ]
})";
		}
		TextboxState s;
		const std::string err = s.load(fs_path.u8string());
		const TextboxSettings default_settings;
		bool ok = err.empty() && s.next_id == 3 && s.cards.size() == 1 && s.cards[0].id == "box1" &&
			  s.cards[0].zeile1 == "175" && s.cards[0].zeile3 == "Abschluss!" &&
			  s.active_profile == "Karte Dunkel" && s.settings == default_settings &&
			  s.quick_profiles.empty();

		// Zusätzlich: kaputtes Backup bei restore_backup verändert bestehenden State NICHT
		const std::string restore_err = s.restore_backup((temp_dir / "broken.json").u8string());
		ok = ok && !restore_err.empty() && s.cards.size() == 1 && s.cards[0].zeile1 == "175";

		check(ok, "15. M4 Backward-Compat: JSON ohne active_profile/settings/quick_profiles lädt mit Defaults",
		      err);
	}

	// 16. (M5 #11) Anim-Roundtrip + Settings-Roundtrip: Karte mit allen 5 Anim-Feldern + Settings mit 5 neuen Feldern -> save -> load -> ==
	{
		const std::string path = (temp_dir / "roundtrip_m5_anim.json").u8string();
		TextboxState s1;
		s1.settings.openrouter_key_path = "C:\\custom\\api.env";
		s1.settings.markitdown_python = "C:\\custom\\python.exe";
		s1.settings.animation_dir = "C:\\custom\\anim";
		s1.settings.referenz_path = "C:\\custom\\referenz.md";
		s1.settings.ai_system_prompt = "Custom Prompt 123";

		TextboxCard &c = s1.add_card();
		c.zeile1 = "Beginn";
		c.zeile2 = "101, 1-3";
		c.zeile3 = "Kickoff";
		c.anim_file = "C:\\Users\\Johann\\Desktop\\GitHub\\OBS_Textbox\\animation\\1_loop.gif";
		c.show_anim = true;
		c.anim_scale = 4;
		c.anim_x = -50;
		c.anim_y = 120;

		s1.save_quick_profile("Standard-Profil");

		const std::string save_err = s1.save(path);
		TextboxState s2;
		const std::string load_err = s2.load(path);

		const bool ok = save_err.empty() && load_err.empty() && (s1 == s2) && s2.cards.size() == 1 &&
				s2.cards[0].anim_file == c.anim_file && s2.cards[0].show_anim == true &&
				s2.cards[0].anim_scale == 4 && s2.cards[0].anim_x == -50 && s2.cards[0].anim_y == 120 &&
				s2.quick_profiles.size() == 1 &&
				s2.quick_profiles[0].cards[0].anim_file == c.anim_file &&
				s2.settings.ai_system_prompt == "Custom Prompt 123";
		check(ok,
		      "16. M5 Anim- & Settings-Roundtrip: alle 5 Anim-Felder + 5 Settings-Felder identisch nach save/load",
		      save_err + " " + load_err);
	}

	// 17. (M5 #12) M5 Backward-Compat: State-JSON OHNE Anim-Felder und Settings OHNE die 5 neuen Keys -> Defaults
	{
		const std::filesystem::path fs_path = temp_dir / "legacy_m4_no_anim.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
			out << R"({
  "version": 1,
  "next_id": 2,
  "active_profile": "OBS Dark",
  "settings": {
    "google_form_id": "form_abc",
    "token_path": "C:\\token.json"
  },
  "cards": [
    {
      "id": "box1",
      "zeile1": "144",
      "zeile2": "1",
      "zeile3": "Eintrag",
      "profile": "OBS Dark",
      "text_color": "#eff0f1",
      "text_opacity": 255,
      "box_color": "#3C404D",
      "box_opacity": 255,
      "corner_color_a": "#fce647",
      "corner_color_b": "#fce647",
      "corner_opacity_a": 255,
      "corner_opacity_b": 255,
      "rainbow_corners": false
    }
  ]
})";
		}
		TextboxState s;
		const std::string err = s.load(fs_path.u8string());
		const TextboxSettings def_settings;
		const bool ok = err.empty() && s.cards.size() == 1 && s.active_profile == "Karte Dunkel" &&
				s.cards[0].profile == "Karte Dunkel" && s.cards[0].anim_file.empty() &&
				s.cards[0].show_anim == false && s.cards[0].anim_scale == 3 && s.cards[0].anim_x == 0 &&
				s.cards[0].anim_y == 0 && s.settings.google_form_id == "form_abc" &&
				s.settings.openrouter_key_path == def_settings.openrouter_key_path &&
				s.settings.markitdown_python == def_settings.markitdown_python &&
				s.settings.animation_dir == def_settings.animation_dir &&
				s.settings.referenz_path == def_settings.referenz_path &&
				s.settings.ai_system_prompt.empty();
		check(ok, "17. M5 Backward-Compat: fehlende Anim-Felder und Settings-Keys erhalten Defaults", err);
	}

	// 18. (M6-B3 #1) YAML-Roundtrip: Profil {Mein Profil, #aabbcc, #ddeeff} -> to_yaml -> yaml_to_profile -> identisch
	{
		const TextboxProfile orig{"Mein Profil", "#aabbcc", "#ddeeff"};
		const std::string yaml = textbox_profile_to_yaml(orig);
		TextboxProfile parsed;
		std::string err;
		const bool ok = textbox_yaml_to_profile(yaml, parsed, err) && err.empty() && (parsed == orig);
		check(ok, "18. M6-B3 YAML-Roundtrip: textbox_profile_to_yaml -> textbox_yaml_to_profile identisch",
		      err);
	}

	// 19. (M6-B3 #2) v2-18-Key-YAML-Import: alle 18 COLOR_KEYS + Kommentare -> extrahiert exakt textColor + cardOuterBg
	{
		const std::string v2_yaml = R"(# ============================================================
# OBS Textbox Farbprofil (v2 18-Key Export)
# ============================================================
name: "Karte Mitternacht"
colors:
  bgPrimary: "#0d1117"
  bgPrimaryOpacity: 255
  bgSecondary: "#161b22"
  bgSecondaryOpacity: 255
  panelBg: "#1c2333"
  panelBgOpacity: 255
  border: "#30363d"
  borderOpacity: 255
  cardOuterBg: "#252d3a"
  cardOuterBgOpacity: 255
  panelBgAlt: "#2a3342"
  panelBgAltOpacity: 255
  btnHoverBg: "#2d3748"
  btnHoverBgOpacity: 255
  textColor: "#c9d1d9"
  textColorOpacity: 255
  accentBlue: "#58a6ff"
  accentBlueOpacity: 255
)";
		TextboxProfile parsed;
		std::string err;
		const bool ok = textbox_yaml_to_profile(v2_yaml, parsed, err) && err.empty() &&
				parsed.name == "Karte Mitternacht" && parsed.text_color == "#c9d1d9" &&
				parsed.box_color == "#252d3a";
		check(ok,
		      "19. M6-B3 v2-18-Key-YAML-Import: extrahiert exakt textColor + cardOuterBg, ignoriert übrige 16 Keys",
		      err);
	}

	// 20. (M6-B3 #3) YAML-Fehlerpfade: leerer Name, keine Color-Keys, ungültiges Hex-Format
	{
		TextboxProfile p1, p2, p3;
		std::string err1, err2, err3;
		const bool res1 = textbox_yaml_to_profile(
			"name: \"\"\ncolors:\n  textColor: \"#112233\"\n  cardOuterBg: \"#445566\"\n", p1, err1);
		const bool res2 =
			textbox_yaml_to_profile("name: \"Ohne Farben\"\ncolors:\n  bgPrimary: \"#112233\"\n", p2, err2);
		const bool res3 = textbox_yaml_to_profile(
			"name: \"Defekt\"\ncolors:\n  textColor: \"zzz\"\n  cardOuterBg: \"#445566\"\n", p3, err3);

		const bool ok = !res1 && err1 == "Profilname fehlt." && !res2 && err2.rfind("Keine Farben", 0) == 0 &&
				!res3 && err3.rfind("Ungültige Farbformat", 0) == 0;
		check(ok, "20. M6-B3 YAML-Fehlerpfade: leerer Name, keine Farben, ungültiges Farbformat",
		      err1 + " | " + err2 + " | " + err3);
	}

	// 21. (M6-B3 #4) YAML-Defaults/Quoting: 3-Digit-Hex, '-Quotes, fehlendes box_color -> #ffffff-Default
	{
		const std::string yaml_single = "name: 'Single Quoted'\ncolors:\n  textColor: '#AbC'\n";
		TextboxProfile parsed;
		std::string err;
		const bool ok = textbox_yaml_to_profile(yaml_single, parsed, err) && err.empty() &&
				parsed.name == "Single Quoted" && parsed.text_color == "#AbC" &&
				parsed.box_color == "#ffffff";
		check(ok,
		      "21. M6-B3 YAML-Defaults/Quoting: 3-Digit-Hex, '-Quotes und #ffffff-Default bei fehlendem cardOuterBg",
		      err);
	}

	// 22. Lookup: Custom vor Standard (materialisierte Profile
	// sind die Wahrheit; Standard nur Fallback), Custom gefunden, unbekannt -> nullptr
	{
		const std::vector<TextboxProfile> custom = {
			{"Karte Dunkel", "#111111", "#222222"},
			{"Gold-Akzent", "#fce647", "#2a1f0d"},
		};
		const TextboxProfile *std_hit = textbox_profile_lookup("Karte Dunkel", custom);
		const TextboxProfile *cust_hit = textbox_profile_lookup("Gold-Akzent", custom);
		const TextboxProfile *miss = textbox_profile_lookup("Unbekannt", custom);

		const bool ok =
			(std_hit != nullptr && std_hit->text_color == "#111111" && std_hit->box_color == "#222222") &&
			(cust_hit != nullptr && cust_hit->text_color == "#fce647" &&
			 cust_hit->box_color == "#2a1f0d") &&
			(miss == nullptr);
		check(ok, "22. M6-B2/IMP-H5 Lookup: Custom vor Standard, Custom wird gefunden, Unbekannt -> nullptr");

		// F1: Legacy-Aliase funktionieren in Lookup und profile_by_name (case-insensitive)
		const TextboxProfile *alias1 = profile_by_name("OBS Dark");
		const TextboxProfile *alias2 = profile_by_name("high contrast");
		const TextboxProfile *alias3 = textbox_profile_lookup("Forest Green", custom);
		check(alias1 != nullptr && alias1->name == "Karte Dunkel" && alias1->box_color == "#3C404D",
		      "22b. F1 Alias profile_by_name(\"OBS Dark\") -> Karte Dunkel");
		check(alias2 != nullptr && alias2->name == "Karte Kontrast",
		      "22c. F1 Alias case-insensitive -> Karte Kontrast");
		check(alias3 != nullptr && alias3->name == "Karte Wald",
		      "22d. F1 Alias lookup(\"Forest Green\") -> Karte Wald");

		// 22e/22f: Profilwechsel übernimmt Farb-Regeln, behält Nicht-Farb-Regeln;
		// typisierte Profil-Stilregeln + profiles_seeded überleben den JSON-Roundtrip.
		TextboxCard sc;
		sc.style = {{"--tb-radius", "14px", "px"}, {"--tb-color-box", "#3D1806", "hex"}};
		const TextboxProfile sp{"Testprofil", "#eff0f1", "#3C404D"};
		profile_switch(sp, sc);
		bool box_ok = false;
		bool radius_ok = false;
		for (const auto &r : sc.style) {
			if (r.name == "--tb-color-box" && r.value == "#3C404D" && r.type == "hex")
				box_ok = true;
			if (r.name == "--tb-radius" && r.value == "14px")
				radius_ok = true;
		}
		check(box_ok && radius_ok && sc.box_color == "#3C404D",
		      "22e. IMP-H5 profile_switch: Farb-Regeln werden übernommen, Radius-Regel bleibt");

		TextboxState ss;
		ss.color_profiles.push_back({"S",
					     "#111111",
					     "#222222",
					     "#fce647",
					     "#fce647",
					     255,
					     255,
					     255,
					     255,
					     false,
					     {{"--tb-radius", "10px", "px"}}});
		ss.profiles_seeded = true;
		TextboxState ss2;
		const std::string derr = ss2.deserialize_json(ss.serialize_json());
		check(derr.empty() && ss2.color_profiles.size() == 1 && ss2.color_profiles[0].style.size() == 1 &&
			      ss2.color_profiles[0].style[0].type == "px" && ss2.profiles_seeded,
		      "22f. IMP-H5 Profil-Stil (typisiert) + profiles_seeded JSON-Roundtrip");

		// 22g: Animations-CSS-Regeln mappen auf Kartenfelder.
		TextboxCard ac;
		ac.style = {{"--anim-show", "1", "bool"},
			    {"--anim-file", "spin.gif", "file"},
			    {"--anim-scale", "4x", "enum"},
			    {"--anim-x", "-120px", "px"},
			    {"--anim-y", "40px", "px"}};
		apply_style_rules(ac);
		check(ac.show_anim && ac.anim_file == "spin.gif" && ac.anim_scale == 4 && ac.anim_x == -120 &&
			      ac.anim_y == 40,
		      "22g. IMP-H6 Anim-Regeln (--anim-show/file/scale/x/y) mappen auf Felder");

		// 22h: Bruch-Scales via parse_double (--anim-scale 2.5, --box-scale 0.75);
		// parse_int truncierte 0.75 zu 0 und ließ box_scale damit auf default 1.
		TextboxCard bc;
		bc.style = {{"--anim-scale", "2.5", "enum"},
			    {"--box-scale", "0.75", "enum"},
			    {"--box-x", "10px", "px"},
			    {"--box-y", "-20px", "px"}};
		apply_style_rules(bc);
		check(bc.anim_scale == 2.5 && bc.box_scale == 0.75 && bc.box_x == 10 && bc.box_y == -20,
		      "22h. Bruch-Scale-Regeln (--anim-scale 2.5, --box-scale 0.75) + box-x/y");
	}

	// 23. (M6-B2 #6) State-Seriale: 2 Custom-Profile -> save -> load -> identisch; JSON ohne Key -> leer; reset() -> leer
	{
		const std::string path = (temp_dir / "roundtrip_m6_profiles.json").u8string();
		TextboxState s1;
		s1.color_profiles.push_back({"Profil A", "#112233", "#445566"});
		s1.color_profiles.push_back({"Profil B", "#aabbcc", "#ddeeff"});

		const std::string save_err = s1.save(path);
		TextboxState s2;
		const std::string load_err = s2.load(path);

		const bool roundtrip_ok = save_err.empty() && load_err.empty() && (s1 == s2) &&
					  s2.color_profiles.size() == 2 &&
					  s2.color_profiles[0] == TextboxProfile{"Profil A", "#112233", "#445566"} &&
					  s2.color_profiles[1] == TextboxProfile{"Profil B", "#aabbcc", "#ddeeff"};

		// JSON ohne "color_profiles"-Key -> leer (Backward-Compat)
		TextboxState s3;
		s3.color_profiles.push_back({"Alt", "#000000", "#ffffff"});
		const std::string back_err = s3.load((temp_dir / "legacy_m4_no_anim.json").u8string());
		const bool back_ok = back_err.empty() && s3.color_profiles.empty();

		// reset() -> leer
		s2.reset();
		const bool reset_ok = s2.color_profiles.empty() && s2.cards.empty() && s2.next_id == 1;

		check(roundtrip_ok && back_ok && reset_ok,
		      "23. M6-B2 State-Seriale: save->load mit 2 Custom-Profilen, JSON ohne Key -> leer, reset() -> leer",
		      save_err + " " + load_err + " " + back_err);
	}

	// 24. (F1) YAML-Roundtrip mit erweiterten Feldern + 2-Feld-Profil ohne Extra-Keys -> Defaults
	{
		const TextboxProfile ext{"Goldprofil", "#fce647", "#2a1f0d", "#ff0000", "#00ff00",
					 128,          64,        220,       200,       true};
		const std::string yaml_ext = textbox_profile_to_yaml(ext);
		TextboxProfile parsed_ext;
		std::string err_ext;
		const bool ext_ok = textbox_yaml_to_profile(yaml_ext, parsed_ext, err_ext) && err_ext.empty() &&
				    (parsed_ext == ext);

		const TextboxProfile duo{"Zweifelder", "#aabbcc", "#ddeeff"};
		const std::string yaml_duo = textbox_profile_to_yaml(duo);
		TextboxProfile parsed_duo;
		std::string err_duo;
		const bool duo_ok = textbox_yaml_to_profile(yaml_duo, parsed_duo, err_duo) && err_duo.empty() &&
				    (parsed_duo == duo) && parsed_duo.corner_a == "#fce647" &&
				    parsed_duo.rainbow == false;
		check(ext_ok && duo_ok, "24. F1 YAML-Roundtrip: erweiterte Felder + 2-Feld-Profil -> Defaults",
		      err_ext + " | " + err_duo);
	}

	// 25. (F1) profile_apply schreibt alle Kartenfelder; 2-Feld-Profil -> Defaults; operator== vergleicht Ecken
	{
		TextboxCard card;
		const TextboxProfile ext{"P", "#112233", "#445566", "#ff0000", "#00ff00", 10, 20, 200, 150, true};
		profile_apply(ext, card);
		card.profile = ext.name; // wie im Dock-Handler: Profilname separat gesetzt
		const bool apply_ok = card.profile == "P" && card.text_color == "#112233" &&
				      card.box_color == "#445566" && card.corner_color_a == "#ff0000" &&
				      card.corner_color_b == "#00ff00" && card.corner_opacity_a == 10 &&
				      card.corner_opacity_b == 20 && card.text_opacity == 200 &&
				      card.box_opacity == 150 && card.rainbow_corners == true;

		TextboxCard card2;
		card2.corner_color_a = "#abcdef";
		profile_apply({"Q", "#aabbcc", "#ddeeff"}, card2);
		const bool legacy_reset = card2.corner_color_a == "#fce647" && card2.corner_opacity_a == 255 &&
					  card2.text_opacity == 255 && card2.rainbow_corners == false;

		const TextboxProfile base{"R", "#112233", "#445566"};
		TextboxProfile other = base;
		other.corner_a = "#000000";
		const bool neq = !(base == other);

		check(apply_ok && legacy_reset && neq,
		      "25. F1 profile_apply: alle Felder, Legacy-Reset auf Defaults, operator== incl. Ecken");
	}

	// 26. (F1) State-JSON-Seriale der erweiterten color_profiles
	{
		const std::string path = (temp_dir / "roundtrip_f1_profiles.json").u8string();
		TextboxState s1;
		s1.color_profiles.push_back({"Ext", "#112233", "#445566", "#ff0000", "#00ff00", 10, 20, 30, 40, true});
		const std::string save_err = s1.save(path);
		TextboxState s2;
		const std::string load_err = s2.load(path);
		const bool ok = save_err.empty() && load_err.empty() && (s1 == s2) && s2.color_profiles.size() == 1 &&
				s2.color_profiles[0].corner_a == "#ff0000" && s2.color_profiles[0].rainbow == true;
		check(ok, "26. F1 State-JSON: erweiterte color_profiles save->load identisch",
		      save_err + " " + load_err);
	}

	// 27. (F1) Alias-Migration im Dock-State: aktives Profil "Karte Dunkel" nach Load eines Alt-States
	{
		const std::filesystem::path fs_path = temp_dir / "legacy_f1_active.json";
		{
			std::ofstream out(fs_path, std::ios::binary | std::ios::trunc);
			out << R"({
  "version": 1,
  "next_id": 2,
  "active_profile": "Sunset Warm",
  "cards": []
})";
		}
		TextboxState s;
		const std::string err = s.load(fs_path.u8string());
		check(err.empty() && s.active_profile == "Karte Sonne",
		      "27. F1 Migration active_profile \"Sunset Warm\" -> Karte Sonne", err);
	}

	// 28. (F2a) template_id Round-trip + Alt-State-Migration (fehlendes template_id -> "")
	{
		TextboxState s1;
		TextboxCard &c = s1.add_card();
		c.zeile1 = "Beginn";
		c.template_id = "rounded";
		s1.save_quick_profile("Template-Quick");

		const std::string json_str = s1.serialize_json();
		TextboxState s2;
		const std::string err = s2.deserialize_json(json_str);

		TextboxCard c_diff = c;
		c_diff.template_id = "frame";
		const bool roundtrip_ok = err.empty() && (s1 == s2) && s2.cards.size() == 1 &&
					  s2.cards[0].template_id == "rounded" && s2.quick_profiles.size() == 1 &&
					  s2.quick_profiles[0].cards[0].template_id == "rounded" && !(c == c_diff);

		// Alt-State ohne template_id -> "" (classic)
		TextboxState s_legacy;
		const std::string leg_err = s_legacy.load((temp_dir / "legacy_m4_no_anim.json").u8string());
		const bool legacy_ok = leg_err.empty() && s_legacy.cards.size() == 1 &&
				       s_legacy.cards[0].template_id.empty();

		check(roundtrip_ok && legacy_ok,
		      "28. F2a template_id Round-trip (Cards + QuickProfile + operator==) und Alt-State-Migration -> \"\"",
		      err + " " + leg_err);
	}

	// 29. settings.kopf_fields JSON-Roundtrip, operator== und Backward-Compat + leere Default-Form-ID
	{
		const std::string path = (temp_dir / "roundtrip_x4_kopf_fields.json").u8string();
		TextboxState s1;
		s1.settings.kopf_fields = {"Tag", "Verantwortlich", "Raum"};
		const std::string save_err = s1.save(path);

		TextboxState s2;
		const std::string load_err = s2.load(path);

		TextboxSettings diff = s1.settings;
		diff.kopf_fields = {"Tag", "Verantwortlich"};

		TextboxState s_legacy;
		const std::string leg_err = s_legacy.load((temp_dir / "legacy_m4_no_anim.json").u8string());

		const TextboxSettings def_settings;
		const bool ok =
			save_err.empty() && load_err.empty() && (s1 == s2) &&
			(s2.settings.kopf_fields == std::vector<std::string>{"Tag", "Verantwortlich", "Raum"}) &&
			!(s1.settings == diff) && leg_err.empty() && s_legacy.settings.kopf_fields.empty() &&
			def_settings.google_form_id.empty();
		check(ok,
		      "29. IMP-X4/X2 settings.kopf_fields Round-trip, operator==, Alt-State -> leer, Default google_form_id -> \"\"",
		      save_err + " " + load_err + " " + leg_err);
	}

	// 30. tb_event_log: ISO-Zeitstempel, Append und >1-MB-Trim auf <= 400 Zeilen
	{
		const std::filesystem::path log_dir = temp_dir / "event_log_test";
		tb_event_log(log_dir, "Erste Meldung");
		tb_event_log(log_dir, "Zweite Meldung");

		const std::filesystem::path log_file = log_dir / "events.log";
		std::vector<std::string> initial_lines;
		{
			std::ifstream in(log_file);
			std::string line;
			while (std::getline(in, line)) {
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				if (!line.empty())
					initial_lines.push_back(line);
			}
		}
		const bool init_ok = (initial_lines.size() == 2) && (initial_lines[0].size() > 23) &&
				     (initial_lines[0][4] == '-') && (initial_lines[0][7] == '-') &&
				     (initial_lines[0][10] == 'T') && (initial_lines[0][19] == 'Z') &&
				     (initial_lines[0].find(" | Erste Meldung") != std::string::npos) &&
				     (initial_lines[1].find(" | Zweite Meldung") != std::string::npos);

		// Schreibe > 1 MB direkt in events.log und rufe tb_event_log erneut auf
		{
			std::ofstream out(log_file, std::ios::binary | std::ios::app);
			const std::string filler(100, 'x');
			for (int i = 0; i < 11000; ++i)
				out << "2026-10-20T00:00:00Z | " << filler << "\n";
		}
		tb_event_log(log_dir, "Nach Trim");

		std::vector<std::string> trimmed_lines;
		{
			std::ifstream in(log_file);
			std::string line;
			while (std::getline(in, line)) {
				if (!line.empty() && line.back() == '\r')
					line.pop_back();
				if (!line.empty())
					trimmed_lines.push_back(line);
			}
		}
		const bool trim_ok = !trimmed_lines.empty() && (trimmed_lines.size() <= 400) &&
				     (trimmed_lines.back().find(" | Nach Trim") != std::string::npos);
		check(init_ok && trim_ok,
		      "30. IMP-X5 tb_event_log: ISO-UTC-Format, Append und >1-MB-Trim auf <= 400 Zeilen");
	}

	// 31a. Legacy-Mirror-Heal: rows überschreiben vertauschte zeile1..3 bei Load
	{
		const std::string json = R"({
  "version": 1,
  "next_id": 42,
  "cards": [
    {
      "id": "box_t1",
      "zeile1": "t2",
      "zeile2": "1-2",
      "zeile3": "102",
      "rows": [
        {"label": "--zeile-1", "value": "102"},
        {"label": "--zeile-2", "value": "1-2"},
        {"label": "--zeile-3", "value": "t2"}
      ]
    }
  ]
})";
		TextboxState s;
		const std::string err = s.deserialize_json(json);
		bool ok = err.empty() && s.cards.size() == 1 && s.cards[0].zeile1 == "102" &&
			  s.cards[0].zeile2 == "1-2" && s.cards[0].zeile3 == "t2";
		check(ok, "31a. Legacy-Mirror-Heal: rows überschreiben vertauschte zeile1..3 bei Load", err);
	}

	// 31b. Legacy-Mirror-Heal: ohne rows bleiben zeile1..3 authoritative
	{
		const std::string json = R"({
  "version": 1,
  "next_id": 43,
  "cards": [
    {
      "id": "box_t2",
      "zeile1": "x1",
      "zeile2": "x2",
      "zeile3": "x3"
    }
  ]
})";
		TextboxState s;
		const std::string err = s.deserialize_json(json);
		bool ok = err.empty() && s.cards.size() == 1 && s.cards[0].zeile1 == "x1" &&
			  s.cards[0].zeile2 == "x2" && s.cards[0].zeile3 == "x3";
		check(ok, "31b. Legacy-Mirror-Heal: ohne rows bleiben zeile1..3 authoritative", err);
	}

	// 31c. Legacy-Mirror-Heal Roundtrip: card_from_json(swapped) -> card_to_json -> card_from_json stabil
	{
		const std::string json = R"({
  "version": 1,
  "next_id": 44,
  "cards": [
    {
      "id": "box_t3",
      "zeile1": "t2",
      "zeile2": "1-2",
      "zeile3": "102",
      "rows": [
        {"label": "--zeile-1", "value": "102"},
        {"label": "--zeile-2", "value": "1-2"},
        {"label": "--zeile-3", "value": "t2"}
      ]
    }
  ]
})";
		TextboxState s1;
		s1.deserialize_json(json);
		const std::string s1_json = s1.serialize_json();
		TextboxState s2;
		const std::string err2 = s2.deserialize_json(s1_json);
		bool ok = err2.empty() && s2.cards.size() == 1 && s2.cards[0].zeile1 == "102" &&
			  s2.cards[0].zeile2 == "1-2" && s2.cards[0].zeile3 == "t2";
		check(ok,
		      "31c. Legacy-Mirror-Heal Roundtrip: Werte stabil nach card_from_json -> card_to_json -> card_from_json",
		      err2);
	}

	// 40. save(): rotiertes Backup (.bak = Vorversion, erst nach erfolgreichem Speichern)
	{
		const std::filesystem::path dir = temp_dir / "bak";
		std::filesystem::create_directories(dir);
		const std::string path = (dir / "state.json").u8string();
		auto read_all = [](const std::string &p) {
			std::ifstream in(std::filesystem::u8path(p), std::ios::binary);
			return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		};
		TextboxState s;
		s.add_card().zeile1 = "v1";
		const std::string e1 = s.save(path);
		const bool no_bak_first = !std::filesystem::exists(path + ".bak");
		const std::string v1 = read_all(path);
		s.cards[0].zeile1 = "v2";
		const std::string e2 = s.save(path);
		const bool bak_is_v1 = read_all(path + ".bak") == v1;
		const std::string v2 = read_all(path);
		// unveränderter Stand: weder Datei noch Backup werden angefasst
		const std::string e3 = s.save(path);
		const bool bak_still_v1 = read_all(path + ".bak") == v1 && read_all(path) == v2;
		s.cards[0].zeile1 = "v3";
		const std::string e4 = s.save(path);
		const bool bak_is_v2 = read_all(path + ".bak") == v2;
		const bool no_tmp = !std::filesystem::exists(path + ".tmp") &&
				    !std::filesystem::exists(path + ".bak.tmp");
		check(e1.empty() && e2.empty() && e3.empty() && e4.empty() && no_bak_first && bak_is_v1 &&
			      bak_still_v1 && bak_is_v2 && no_tmp,
		      "40. save(): .bak rotiert die Vorversion, unveraenderter Stand schreibt nichts");

		// 41. beschädigte Hauptdatei wird NICHT ins Backup rotiert
		{
			std::ofstream(std::filesystem::u8path(path), std::ios::binary | std::ios::trunc) << "{kaputt";
		}
		s.cards[0].zeile1 = "v4";
		const std::string e5 = s.save(path);
		check(e5.empty() && read_all(path + ".bak") == v2,
		      "41. save(): beschaedigte Datei ueberschreibt das gute Backup nicht");

		// 42. Speichern schlägt fehl (tmp-Pfad nicht beschreibbar: dort liegt ein
		// Ordner): Fehler zurück, Datei + Backup unverändert, nichts liegen gelassen.
		const std::string before = read_all(path);
		std::filesystem::create_directories(std::filesystem::u8path(path + ".tmp"));
		s.cards[0].zeile1 = "v5";
		const std::string e6 = s.save(path);
		const bool unchanged = read_all(path) == before && read_all(path + ".bak") == v2;
		std::error_code rm_ec;
		std::filesystem::remove_all(std::filesystem::u8path(path + ".tmp"), rm_ec);
		const std::string e7 = s.save(path);
		check(!e6.empty() && unchanged && e7.empty() && read_all(path + ".bak") == before,
		      "42. save(): Schreibfehler wird gemeldet, Datei und Backup bleiben unveraendert", e6 + "|" + e7);
	}

	// 43. Undo: Vorher-Stand wiederherstellen, next_id läuft nie zurück
	{
		TextboxState s;
		s.add_card().zeile1 = "A";
		s.add_card().zeile1 = "B";
		s.undo_capture();
		s.remove_card("box1");
		s.undo_record_post(); // Speichern der Aktion selbst
		const bool valid = s.undo_valid();
		const std::string dup_id = s.add_card().id; // weitere ID-Vergabe vor dem Undo ...
		s.remove_card(dup_id);                      // ... wieder entfernt -> Stand wie nach der Aktion
		const int nid = s.next_id;
		const bool applied = s.undo_apply();
		check(valid && applied && s.cards.size() == 2 && s.cards[0].id == "box1" && s.next_id == nid &&
			      !s.undo_available(),
		      "43. Undo stellt geloeschte Karte her, next_id bleibt");
	}

	// 44. Undo verfällt bei unabhängiger Bearbeitung nach der Aktion
	{
		TextboxState s;
		s.add_card().zeile1 = "A";
		s.add_card().zeile1 = "B";
		s.undo_capture();
		s.remove_card("box1");
		s.undo_record_post();
		s.cards[0].zeile1 = "B geaendert"; // Text in Karte B tippen
		const bool stale = !s.undo_valid();
		const bool inval = s.undo_invalidate_if_stale();
		const bool apply_refused = !s.undo_apply();
		check(stale && inval && apply_refused && !s.undo_available() && s.cards.size() == 1 &&
			      s.cards[0].zeile1 == "B geaendert",
		      "44. Undo verfaellt nach spaeterer Bearbeitung (B bleibt, A nicht zurueck)");
	}

	// 45. Undo deckt Einstellungen und Profile ab (Restore / Schnell-Profil)
	{
		TextboxState s;
		s.add_card().zeile1 = "A";
		s.settings.google_form_id = "alt";
		s.active_profile = "P1";
		s.quick_profiles.push_back({"P1", s.cards});
		s.undo_capture();
		TextboxState restored;
		restored.add_card().zeile1 = "X";
		restored.settings.google_form_id = "neu";
		const TextboxUndoData pre = s.undo_pre();
		s = restored; // Restore ersetzt alles
		s.undo_capture_from(pre);
		s.undo_record_post();
		const bool applied = s.undo_apply();
		check(applied && s.settings.google_form_id == "alt" && s.active_profile == "P1" &&
			      s.quick_profiles.size() == 1 && s.cards.size() == 1 && s.cards[0].zeile1 == "A",
		      "45. Undo nach Restore stellt Karten, Einstellungen und Profile her");
	}

	// 46. Undo: unveränderter Speichervorgang (No-op) lässt Undo gültig
	{
		TextboxState s;
		s.add_card();
		s.undo_capture();
		s.cards[0].cleared = true;
		s.undo_record_post();
		s.undo_record_post(); // zweites Speichern ohne Aenderung
		check(s.undo_valid() && !s.undo_invalidate_if_stale(),
		      "46. Undo bleibt gueltig, solange nichts weiter geaendert wurde");
	}

	// 47. Umbenennen auf box<next_id> -> nächste neue Karte bekommt eine andere ID
	{
		TextboxState s;
		s.add_card();           // box1
		s.add_card();           // box2, next_id = 3
		s.cards[1].id = "box3"; // Umbenennung ohne Nachziehen von next_id
		const std::string added = s.add_card().id;
		check(added == "box4" && s.next_id == 5 && s.cards[1].id == "box3",
		      "47. Umbenennen auf box<next_id>: add_card überspringt die vergebene ID", added);
	}

	// 48. Duplizieren nach Umbenennen auf eine höhere ID -> keine Doppelvergabe
	{
		TextboxState s;
		s.add_card();           // box1
		s.cards[0].id = "box9"; // next_id steht noch auf 2
		TextboxCard copy = s.cards[0];
		TextboxCard &nc = s.add_card(); // so legt der Duplizieren-Knopf die Karte an
		const std::string new_id = nc.id;
		nc = copy;
		nc.id = new_id;
		check(new_id == "box10" && s.cards[0].id != s.cards[1].id,
		      "48. Duplizieren nach Umbenennen auf box9 -> box10", new_id);
	}

	// 49. sync_next_id: numerische boxN heben an, andere Namen lassen next_id unverändert
	{
		TextboxState s;
		s.add_card(); // box1, next_id = 2
		s.cards[0].id = "intro";
		s.sync_next_id();
		const int after_text = s.next_id;
		s.cards[0].id = "box12";
		s.sync_next_id();
		const int after_num = s.next_id;
		s.cards[0].id = "box3"; // kleiner: next_id läuft nie zurück
		s.sync_next_id();
		check(after_text == 2 && after_num == 13 && s.next_id == 13,
		      "49. sync_next_id hebt nur an (boxN), nie zurück");
	}

	// 50. Alle IDs bleiben eindeutig, auch wenn mehrere Karten auf künftige IDs umbenannt sind
	{
		TextboxState s;
		s.add_card(); // box1
		s.add_card(); // box2
		s.cards[0].id = "box3";
		s.cards[1].id = "box4";
		for (int i = 0; i < 3; ++i)
			s.add_card();
		bool unique = true;
		for (std::size_t a = 0; a < s.cards.size(); ++a)
			for (std::size_t b = a + 1; b < s.cards.size(); ++b)
				if (s.cards[a].id == s.cards[b].id)
					unique = false;
		check(unique && s.cards.size() == 5 && s.cards[4].id == "box7",
		      "50. Mehrere Umbenennungen: neue Karten box5..box7, alle IDs eindeutig");
	}

	// 51. Rückwärtskompatibel: alter State mit zu kleinem next_id lädt und vergibt freie IDs
	{
		TextboxState s;
		const std::string err =
			s.deserialize_json(R"({"next_id": 1, "cards": [{"id": "box1"}, {"id": "box2"}]})");
		const std::string added = s.add_card().id;
		check(err.empty() && added == "box3" && s.next_id == 4,
		      "51. Alter State mit veraltetem next_id: neue Karte box3", err + " " + added);
	}

	// 52. D18: beide "hat Text"-Prüfungen festhalten (gleich bei konsistenten Karten)
	{
		TextboxCard empty;
		TextboxCard legacy;
		legacy.zeile2 = "x";
		TextboxCard rows;
		rows.rows = {{"--zeile-1", ""}, {"--zeile-2", "y"}};
		TextboxCard rows_empty;
		rows_empty.rows = {{"--zeile-1", ""}};
		check(!card_rows_have_text(empty) && !card_any_text_field(empty),
		      "52a. hat-Text: leere Karte -> beide false");
		check(card_rows_have_text(legacy) && card_any_text_field(legacy),
		      "52b. hat-Text: nur Legacy zeile2 -> beide true");
		check(card_rows_have_text(rows) && card_any_text_field(rows),
		      "52c. hat-Text: rows mit Wert -> beide true");
		check(!card_rows_have_text(rows_empty) && !card_any_text_field(rows_empty),
		      "52d. hat-Text: rows ohne Wert -> beide false");
	}

	// 53. D18: Abweichung — rows gesetzt (leer), Alt-Text in zeile1: die Varianten
	// unterscheiden sich, deshalb bleiben es zwei Helfer.
	{
		TextboxCard c;
		c.rows = {{"--zeile-1", ""}, {"--zeile-2", ""}};
		c.zeile1 = "alt";
		check(!card_rows_have_text(c) && card_any_text_field(c),
		      "53. hat-Text: rows leer + zeile1 belegt -> effective_rows false, Felder true");
	}

	// 54. assess_load: alle Ladefälle des Dock-Starts
	{
		int reads = 0;
		const auto reader = [&reads](const std::string &raw) {
			return [&reads, raw]() {
				++reads;
				return raw;
			};
		};
		LoadVerdict v = assess_load("", true, 100, false, reader("{}"));
		check(!v.suspect && !v.skip_prune && reads == 0,
		      "54a. assess_load: Karten geladen -> ok, keine Datei gelesen");
		v = assess_load("Parse-Fehler", true, 100, true, reader("{"));
		check(v.suspect && v.skip_prune && reads == 0, "54b. assess_load: Ladefehler -> suspect + skip_prune");
		v = assess_load("", false, 0, true, reader(""));
		check(!v.suspect && !v.skip_prune && reads == 0,
		      "54c. assess_load: keine Datei -> ok (Standardkarten)");
		v = assess_load("", true, 0, true, reader(""));
		check(!v.suspect && !v.skip_prune && reads == 0, "54d. assess_load: leere Datei (0 Byte) -> ok");
		v = assess_load("", true, 50, true, reader(R"({"cards": [], "next_id": 3})"));
		check(!v.suspect && v.skip_prune && reads == 1,
		      "54e. assess_load: gültige leere Kartenliste -> nicht suspect, aber kein Prune");
		v = assess_load("", true, 50, true, reader(R"({"next_id": 3})"));
		check(v.suspect && v.skip_prune, "54f. assess_load: cards fehlt -> suspect");
		v = assess_load("", true, 50, true, reader(R"({"cards": {}})"));
		check(v.suspect && v.skip_prune, "54g. assess_load: cards kein Array -> suspect");
		v = assess_load("", true, 50, true, reader("[1,2]"));
		check(v.suspect && v.skip_prune, "54h. assess_load: Wurzel kein Objekt -> suspect");
		v = assess_load("", true, 50, true, reader("kaputt"));
		check(v.suspect && v.skip_prune, "54i. assess_load: kein JSON -> suspect");
	}

	// 55. seed_default_profiles: einmalig säen, gelöschte bleiben weg, leere Liste nachsäen
	{
		TextboxState s;
		TextboxProfile own = textbox_profiles().front();
		own.text_color = "#123456";
		s.color_profiles.push_back(own); // gleichnamiges, geändertes Profil bleibt erhalten
		const auto r1 = s.seed_default_profiles();
		const bool first_ok = r1 == TextboxState::ProfileSeed::Seeded && s.profiles_seeded &&
				      s.color_profiles.size() == textbox_profiles().size() &&
				      s.color_profiles.front().text_color == "#123456";
		check(first_ok, "55a. seed: fehlende Standardprofile ergänzt, vorhandene unverändert");
		s.color_profiles.pop_back();
		const std::size_t after_delete = s.color_profiles.size();
		const auto r2 = s.seed_default_profiles();
		check(r2 == TextboxState::ProfileSeed::None && s.color_profiles.size() == after_delete,
		      "55b. seed: einzeln gelöschtes Profil kommt nicht zurück");
		s.color_profiles.clear();
		const auto r3 = s.seed_default_profiles();
		check(r3 == TextboxState::ProfileSeed::Reseeded &&
			      s.color_profiles.size() == textbox_profiles().size() && s.profiles_seeded,
		      "55c. seed: leere Liste -> Standardprofile nachgesät");
	}

	// 56. Undo-Lebenszyklus wie im Dock: capture -> erstes Speichern hält den
	// Nachher-Stand fest -> weiteres Speichern ohne Änderung -> Bearbeitung lässt verfallen
	{
		TextboxState s;
		s.add_card().zeile1 = "A";
		s.undo_capture();
		s.cards[0].zeile1 = ""; // Aktion (z. B. Leeren)
		const bool first = s.undo_note_save();
		const bool recorded = s.undo_post_recorded() && s.undo_valid();
		const bool second = s.undo_note_save(); // unverändert gespeichert
		s.cards[0].zeile1 = "B";                // unabhängige Bearbeitung
		const bool stale = s.undo_note_save();
		check(!first && recorded && !second && stale && !s.undo_available(),
		      "56a. Undo-Lebenszyklus: capture -> post -> no-op -> Bearbeitung verfällt");
		check(!s.undo_note_save(), "56b. Undo: Speichern ohne Undo meldet nichts");
	}
	{
		TextboxState s;
		s.add_card().zeile1 = "A";
		s.undo_capture();
		s.remove_card("box1");
		s.undo_note_save();
		s.undo_note_save();
		const bool applied = s.undo_apply();
		check(applied && s.cards.size() == 1 && s.cards[0].zeile1 == "A" && !s.undo_available() &&
			      s.next_id == 2,
		      "56c. Undo-Lebenszyklus: nach Speichern anwendbar, next_id läuft nicht zurück");
	}

	std::error_code ec;
	std::filesystem::remove_all(temp_dir, ec);

	// 57. apply_points_to_cards: gemeinsame Import-/AI-Regel (Q3)
	{
		TextboxState st;
		st.cards.clear();
		st.next_id = 1;
		for (int k = 0; k < 3; ++k) {
			TextboxCard &c = st.add_card();
			c.zeile1 = "a" + std::to_string(k);
			c.zeile2 = "b";
			c.zeile3 = "c";
			c.rows = {{"--zeile-1", "r"}};
			c.cleared = true;
		}
		const std::string id0 = st.cards[0].id;
		apply_points_to_cards(st, {{"1", "2", "3"}},
				      [](const TextboxCard &c, std::size_t i) { return i == 1 && c.zeile1 == "a1"; });
		check(st.cards.size() == 3 && st.cards[0].id == id0 && st.cards[0].zeile1 == "1" &&
			      st.cards[0].zeile3 == "3" && st.cards[0].rows.empty() && !st.cards[0].cleared,
		      "57a. apply_points: Karte 0 bekommt den Punkt, rows leer, Leeren aufgehoben");
		check(st.cards[1].zeile1 == "a1" && st.cards[1].zeile2.empty() && st.cards[1].rows.empty() &&
			      st.cards[2].zeile1.empty() && st.cards[2].zeile3.empty(),
		      "57b. apply_points: ueberzaehlige Karten geleert, zeile1 nur per keep_zeile1");
		const int before = st.next_id;
		apply_points_to_cards(st, {{"x", "", ""}, {"y", "", ""}, {"z", "", ""}, {"w", "", ""}, {"v", "", ""}},
				      nullptr);
		std::set<std::string> ids;
		for (const auto &c : st.cards)
			ids.insert(c.id);
		check(st.cards.size() == 5 && ids.size() == 5 && st.cards[4].zeile1 == "v" && st.next_id > before &&
			      st.next_id >= 6,
		      "57c. apply_points: fehlende Karten mit eindeutigen IDs angelegt, next_id waechst");
	}

	// 58. card_search_title: Zeile mit Label --zeile-3, nicht Position 3
	{
		TextboxCard c;
		c.rows = {{"--zeile-3", "t4"}, {"--zeile-1", "104"}, {"--zeile-2", "1-2"}};
		c.zeile1 = "t4";
		c.zeile2 = "104";
		c.zeile3 = "1-2"; // Positions-Spiegel nach dem Umsortieren
		check(card_search_title(c) == "t4", "58a. card_search_title: umsortierte rows -> Zeile --zeile-3",
		      card_search_title(c));
		TextboxCard legacy;
		legacy.zeile3 = "Titel";
		check(card_search_title(legacy) == "Titel", "58b. card_search_title: Legacy zeile3");
		TextboxCard renamed;
		renamed.rows = {{"--a", "1"}, {"--b", "2"}, {"--c", "3"}, {"--d", "4"}};
		check(card_search_title(renamed) == "3", "58c. card_search_title: ohne --zeile-3 die dritte Zeile");
		TextboxCard short_rows;
		short_rows.rows = {{"--a", "1"}};
		check(card_search_title(short_rows).empty(), "58d. card_search_title: weniger als 3 Zeilen -> leer");
	}

	if (g_failures > 0) {
		std::cerr << g_failures << " test(s) failed.\n";
		return 1;
	}
	std::cout << "All checks passed.\n";
	return 0;
}
