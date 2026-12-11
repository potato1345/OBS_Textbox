/*
 * test-textbox-state.cpp — Unit-Tests für TextboxState (v3).
 *
 * Zweck:
 *   - Verifiziert Laden, Speichern, Backup-Wiederherstellung und JSON-Serialisierung von Zuständen.
 *   - Prüft Kartenoperationen (Hinzufügen, Entfernen, ID-Eindeutigkeit).
 *   - Prüft das Laden alter Dateien (Farbprofile, Animations-Ordner) samt Migration.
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
		check(s.active_profile.empty(), "4c. active_profile ohne Key: kein Schnell-Profil aktiv");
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
			  s.cards[0].zeile1 == "175" && s.cards[0].zeile3 == "Abschluss!" && s.active_profile.empty() &&
			  s.settings == default_settings && s.quick_profiles.empty();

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
		const bool ok = err.empty() && s.cards.size() == 1 && s.active_profile == "OBS Dark" &&
				s.cards[0].profile == "Karte Dunkel" && s.cards[0].anim_file.empty() &&
				s.cards[0].show_anim == false && s.cards[0].anim_scale == 3 && s.cards[0].anim_x == 0 &&
				s.cards[0].anim_y == 0 && s.settings.google_form_id == "form_abc" &&
				s.settings.openrouter_key_path == def_settings.openrouter_key_path &&
				s.settings.markitdown_python == def_settings.markitdown_python &&
				s.settings.referenz_path == def_settings.referenz_path &&
				s.settings.ai_system_prompt.empty();
		check(ok, "17. M5 Backward-Compat: fehlende Anim-Felder und Settings-Keys erhalten Defaults", err);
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

	// 27. Alt-State mit Farbprofil-Name als active_profile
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
		check(err.empty() && s.active_profile == "Sunset Warm",
		      "27. active_profile ist ein Schnell-Profil-Name: Alt-Wert lädt unverändert", err);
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
		// Die Karte hat eine eigene Zeile: ihr Aufbau bleibt, Überzähliges wird angehängt.
		check(st.cards.size() == 3 && st.cards[0].id == id0 && st.cards[0].rows.size() == 1 &&
			      st.cards[0].rows[0].label == "--zeile-1" && st.cards[0].rows[0].value == "1 · 2 · 3" &&
			      st.cards[0].zeile1 == "1 · 2 · 3" && st.cards[0].zeile3.empty() && !st.cards[0].cleared,
		      "57a. apply_points: Karte 0 bekommt den Eintrag, Zeilen-Aufbau bleibt, Leeren aufgehoben");
		check(st.cards[1].zeile1 == "a1" && st.cards[1].zeile2.empty() && st.cards[1].rows.size() == 1 &&
			      st.cards[1].rows[0].value == "r" && st.cards[2].zeile1.empty() &&
			      st.cards[2].zeile3.empty() && st.cards[2].rows.size() == 1 &&
			      st.cards[2].rows[0].value.empty(),
		      "57b. apply_points: ueberzaehlige Karten geleert (Zeilen-Namen bleiben), zeile1 per keep_zeile1");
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

	// 59. Alt-Datei mit Farbprofilen, profiles_seeded und Animations-Ordner: lädt ohne
	// Fehler, Karten unverändert, die entfernten Keys werden nicht mehr geschrieben.
	{
		const std::string legacy = R"({
  "version": 1, "next_id": 9, "active_profile": "", "profiles_seeded": true,
  "color_profiles": [{"name": "ujhuh", "text_color": "#123456", "box_color": "#abcdef", "style": [{"name": "--tb-radius", "value": "4px"}]}],
  "settings": {"google_form_id": "f1", "animation_dir": "", "markitdown_python": "py.exe"},
  "quick_profiles": [{"name": "Q", "cards": [{"id": "box1", "zeile1": "q", "profile": "ujhuh", "text_color": "#eff0f1", "box_color": "#3C404D"}]}],
  "cards": [
    {"id": "box1", "zeile1": "A", "profile": "Karte Dunkel", "text_color": "#EFF0F1", "box_color": "#3C404D",
     "style": [{"name": "--tb-color-text", "value": "#EFF0F1", "type": "hex"}]},
    {"id": "box2", "zeile1": "B", "profile": "ujhuh", "text_color": "#ffffff", "box_color": "#222222", "style": []}
  ]
})";
		TextboxState s;
		const std::string err = s.deserialize_json(legacy);
		const bool load_ok = err.empty() && s.cards.size() == 2 && s.quick_profiles.size() == 1 &&
				     s.settings.google_form_id == "f1" && s.settings.markitdown_python == "py.exe" &&
				     s.cards[0].style.size() == 1 && s.cards[1].style.empty() &&
				     s.cards[1].text_color == "#ffffff" && s.cards[1].box_color == "#222222" &&
				     s.quick_profiles[0].cards[0].style.empty();
		check(load_ok,
		      "59a. Alt-JSON mit color_profiles/profiles_seeded/animation_dir lädt, Karten unverändert", err);
		const nlohmann::json out = nlohmann::json::parse(s.serialize_json());
		check(!out.contains("color_profiles") && !out.contains("profiles_seeded") &&
			      !out["settings"].contains("animation_dir"),
		      "59b. Entfernte Keys werden nicht mehr geschrieben");
		TextboxState s2;
		check(s2.deserialize_json(s.serialize_json()).empty() && s2 == s,
		      "59c. Gespeicherter neuer Stand lädt identisch (Roundtrip stabil)");
	}

	// 60. Karten ohne eigene Farbfelder (sehr alte Dateien) bekommen die Werte ihres
	// Farbprofils als CSS-Regeln; eigenes Profil vor Standardprofil, Aliase gelten.
	{
		const std::string legacy = R"({
  "color_profiles": [{"name": "Gold", "text_color": "#fce647", "box_color": "#2a1f0d", "box_opacity": 200,
                      "style": [{"name": "--tb-radius", "value": "12px"}]}],
  "cards": [
    {"id": "box1", "zeile1": "A", "profile": "Gold"},
    {"id": "box2", "zeile1": "B", "profile": "OBS Light"},
    {"id": "box3", "zeile1": "C", "profile": "Gold", "style": [{"name": "--tb-color-box", "value": "#010203"}]},
    {"id": "box4", "zeile1": "D", "profile": "Unbekannt"}
  ]
})";
		TextboxState s;
		const std::string err = s.deserialize_json(legacy);
		auto rule = [](const TextboxCard &c, const std::string &name) -> std::string {
			for (const auto &r : c.style)
				if (r.name == name)
					return r.value;
			return "<fehlt>";
		};
		const bool ok =
			err.empty() && s.cards.size() == 4 && rule(s.cards[0], "--tb-color-text") == "#fce647" &&
			rule(s.cards[0], "--tb-color-box") == "#2a1f0d" &&
			rule(s.cards[0], "--tb-box-opacity") == "200" && rule(s.cards[0], "--tb-radius") == "12px" &&
			s.cards[0].box_color == "#2a1f0d" && s.cards[0].box_opacity == 200 &&
			rule(s.cards[1], "--tb-color-box") == "#d5d5d5" && s.cards[1].text_color == "#1a1a1a";
		check(ok, "60a. Farbprofil-Werte werden zu CSS-Regeln der Karte (eigenes Profil, Alias)", err);
		check(s.cards[2].style.size() == 1 && rule(s.cards[2], "--tb-color-box") == "#010203",
		      "60b. Karte mit eigener Farbregel bleibt unverändert");
		check(s.cards[3].style.empty() && s.cards[3].box_color == "#ffffff",
		      "60c. Unbekanntes Profil: keine Regeln, Lade-Defaults wie bisher");
	}

	// 61. Relative Animationsdateien des alten Animations-Ordners werden absolut;
	// fremde/fehlende/ausbrechende Pfade bleiben unverändert.
	{
		const std::filesystem::path anim = temp_dir / "legacy_anim";
		std::filesystem::create_directories(anim, ec);
		{
			std::ofstream f(anim / "x.gif", std::ios::binary | std::ios::trunc);
			f << "GIF89a";
		}
		const std::string dir_json = nlohmann::json(anim.u8string()).dump();
		const std::string legacy = R"({
  "settings": {"animation_dir": )" + dir_json +
					   R"(},
  "quick_profiles": [{"name": "Q", "cards": [{"id": "box9", "anim_file": "x.gif"}]}],
  "cards": [
    {"id": "box1", "anim_file": "x.gif", "style": [{"name": "--anim-file", "value": "x.gif", "type": "file"},
                                                    {"name": "--logo", "value": "x.gif", "type": "file"}]},
    {"id": "box2", "anim_file": "pulse.webp"},
    {"id": "box3", "anim_file": "../x.gif"},
    {"id": "box4", "anim_file": "https://example.org/a.gif"}
  ]
})";
		TextboxState s;
		const std::string err = s.deserialize_json(legacy);
		const std::string want = std::filesystem::absolute(anim / "x.gif").generic_u8string();
		const bool ok = err.empty() && s.cards.size() == 4 && s.cards[0].anim_file == want &&
				s.cards[0].style.size() == 2 && s.cards[0].style[0].value == want &&
				s.cards[0].style[1].value == want && s.cards[1].anim_file == "pulse.webp" &&
				s.cards[2].anim_file == "../x.gif" &&
				s.cards[3].anim_file == "https://example.org/a.gif" && s.quick_profiles.size() == 1 &&
				s.quick_profiles[0].cards[0].anim_file == want;
		check(ok, "61. Alt-Animations-Ordner: relative Dateien werden absolut, Rest unverändert",
		      err + " | " + want + " | " +
			      (s.cards.size() < 4 ? std::string()
						  : s.cards[0].style[1].value + " | " + s.cards[2].anim_file + " | " +
							    s.quick_profiles[0].cards[0].anim_file));
	}

	// 62. Neue AI-/URL-Einstellungen: Round-trip, operator==, Alt-State -> Defaults,
	//     abgeleitete URL-Quelle für Bestandsnutzer mit Google-Formular.
	{
		TextboxState a;
		a.settings.ai_prompt_file = "C:/p/prompt.md";
		a.settings.openrouter_model = "anbieter/modell:free";
		a.settings.data_url = "https://example.org/a.json";
		a.settings.url_source = "url";
		TextboxState b;
		const std::string err = b.deserialize_json(a.serialize_json());
		TextboxSettings changed = b.settings;
		changed.openrouter_model = "x";
		TextboxState legacy;
		const std::string err2 = legacy.deserialize_json(
			R"({"version":1,"cards":[{"id":"box1"}],"settings":{"google_form_id":"f"}})");
		TextboxSettings plain;
		TextboxSettings both;
		both.google_form_id = "f";
		both.data_url = "https://x";
		TextboxSettings forced;
		forced.google_form_id = "f";
		forced.url_source = "url";
		const bool ok = err.empty() && b.settings == a.settings && !(changed == b.settings) &&
				b.settings.ai_prompt_file == "C:/p/prompt.md" &&
				b.settings.openrouter_model == "anbieter/modell:free" &&
				b.settings.data_url == "https://example.org/a.json" && b.settings.url_source == "url" &&
				err2.empty() && legacy.settings.ai_prompt_file.empty() &&
				legacy.settings.openrouter_model.empty() && legacy.settings.url_source.empty() &&
				effective_url_source(legacy.settings) == "google" &&
				effective_url_source(plain) == "url" && effective_url_source(both) == "url" &&
				effective_url_source(forced) == "url";
		check(ok, "62. AI-/URL-Einstellungen: Round-trip, Alt-State, effective_url_source", err + err2);
	}

	// 63. Alter im Dialog gespeicherter Prompt wandert in eine Prompt-Datei; vorhandene
	//     Dateien werden nicht überschrieben, gesetzte Prompt-Datei bleibt unangetastet.
	{
		const auto dir = std::filesystem::temp_directory_path() / "textbox_state_prompt_mig";
		std::filesystem::remove_all(dir, ec);
		std::filesystem::create_directories(dir, ec);
		{
			std::ofstream out(dir / "master-prompt.txt", std::ios::binary);
			out << "fremd";
		}
		TextboxSettings s1;
		s1.ai_system_prompt = "Alter Prompt äöü";
		std::string written;
		// Gemischte Trenner wie beim echten State-Pfad (APPDATA + "/plugin_config/…").
		const bool moved = migrate_legacy_ai_prompt(
			s1, dir.parent_path().u8string() + "/" + dir.filename().u8string(), written);
		std::string content;
		{
			std::ifstream in(std::filesystem::u8path(written), std::ios::binary);
			content.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		}
		std::string foreign;
		{
			std::ifstream in(dir / "master-prompt.txt", std::ios::binary);
			foreign.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
		}
		TextboxSettings s2;
		s2.ai_system_prompt = "x";
		s2.ai_prompt_file = "C:/eigen.md";
		std::string w2;
		const bool moved2 = migrate_legacy_ai_prompt(s2, dir.u8string(), w2);
		TextboxSettings s3;
		std::string w3;
		const bool moved3 = migrate_legacy_ai_prompt(s3, dir.u8string(), w3);
		const bool ok = moved && content == "Alter Prompt äöü" && foreign == "fremd" &&
				s1.ai_prompt_file == written && s1.ai_system_prompt.empty() &&
				written.find("master-prompt-2.txt") != std::string::npos &&
#ifdef _WIN32
				written.find('/') == std::string::npos &&
#endif
				!moved2 && s2.ai_system_prompt == "x" && s2.ai_prompt_file == "C:/eigen.md" &&
				!moved3 && w3.empty();
		check(ok, "63. migrate_legacy_ai_prompt: Datei angelegt, nichts überschrieben", written);
		std::filesystem::remove_all(dir, ec);
	}

	// 64. AI-Anbieter: alter Zustand (nur openrouter_key_path/openrouter_model) wird zu
	//     Anbieter "openrouter" mit denselben Werten, und eine erneute Serialisierung
	//     schreibt keine neuen Schlüssel (byte-gleicher Round-trip).
	{
		const std::string old_json =
			R"({"version":1,"cards":[{"id":"box1"}],"settings":{"openrouter_key_path":"C:/k/api.env",)"
			R"("openrouter_model":"anbieter/modell:free"}})";
		TextboxState legacy;
		const std::string err = legacy.deserialize_json(old_json);
		const AiProviderSettings or_ps = ai_provider_settings(legacy.settings, "openrouter");
		const std::string again = legacy.serialize_json();
		TextboxState legacy2;
		const std::string err2 = legacy2.deserialize_json(again);
		const bool ok = err.empty() && err2.empty() && effective_ai_provider(legacy.settings) == "openrouter" &&
				legacy.settings.ai_provider.empty() && legacy.settings.ai_providers.empty() &&
				or_ps.key_path == "C:/k/api.env" && or_ps.model == "anbieter/modell:free" &&
				or_ps.base_url.empty() && again.find("ai_provider") == std::string::npos &&
				legacy2.settings == legacy.settings && legacy2.serialize_json() == again;
		check(ok, "64. AI-Anbieter: Alt-Zustand -> openrouter mit gleichen Werten, keine neuen Schlüssel", err);
	}

	// 65. AI-Anbieter: set/get je Anbieter, OpenRouter schreibt in die Alt-Felder,
	//     Round-trip von ai_provider/ai_providers, leere Einträge entfallen.
	{
		TextboxState a;
		set_ai_provider_settings(a.settings, "openrouter", {"", "C:/k/or.env", "deepseek/deepseek-v4.1-flash"});
		set_ai_provider_settings(a.settings, "ollama", {"http://localhost:11434/v1", "", "llama3.2"});
		set_ai_provider_settings(a.settings, "strata", {"", "", ""});
		set_ai_provider_settings(a.settings, "anthropic", {"", "C:/k/anthropic.env", ""});
		a.settings.ai_provider = "ollama";
		TextboxState b;
		const std::string err = b.deserialize_json(a.serialize_json());
		const AiProviderSettings ol = ai_provider_settings(b.settings, "ollama");
		const AiProviderSettings orp = ai_provider_settings(b.settings, "openrouter");
		const AiProviderSettings unknown = ai_provider_settings(b.settings, "gibt-es-nicht");
		// Falsch typisierte Einträge werden ignoriert, der Rest lädt.
		TextboxState c;
		const std::string err3 = c.deserialize_json(
			R"({"version":1,"cards":[{"id":"box1"}],"settings":{"ai_provider":5,)"
			R"("ai_providers":{"ollama":"kaputt","strata":{"base_url":"http://127.0.0.1:9090/v1","model":7}}}})");
		const bool ok = err.empty() && err3.empty() && b.settings == a.settings &&
				effective_ai_provider(b.settings) == "ollama" && ol.model == "llama3.2" &&
				ol.base_url == "http://localhost:11434/v1" && orp.key_path == "C:/k/or.env" &&
				orp.model == "deepseek/deepseek-v4.1-flash" &&
				b.settings.openrouter_key_path == "C:/k/or.env" &&
				b.settings.ai_providers.count("openrouter") == 0 &&
				b.settings.ai_providers.count("strata") == 0 && unknown.empty() &&
				ai_provider_settings(b.settings, "anthropic").key_path == "C:/k/anthropic.env" &&
				c.settings.ai_provider.empty() && c.settings.ai_providers.count("ollama") == 0 &&
				ai_provider_settings(c.settings, "strata").base_url == "http://127.0.0.1:9090/v1" &&
				ai_provider_settings(c.settings, "strata").model.empty();
		check(ok, "65. AI-Anbieter: set/get, Alt-Felder für OpenRouter, Round-trip, Typfehler", err + err3);
	}

	// 66. Import-Platzierung: ab Karte N, Rest behalten oder leeren, neue Karten am Ende
	{
		auto make_state = [](int n) {
			TextboxState st;
			st.cards.clear();
			st.next_id = 1;
			for (int k = 0; k < n; ++k) {
				TextboxCard &c = st.add_card();
				c.zeile1 = "alt" + std::to_string(k);
				c.zeile2 = "z2";
				c.zeile3 = "z3";
				c.rows = {{"--zeile-1", "r" + std::to_string(k)}};
			}
			return st;
		};
		TextboxState a = make_state(4);
		const TextboxCard a0 = a.cards[0];
		const TextboxCard a3 = a.cards[3];
		apply_lines_to_cards(a, {{"n1", "", ""}, {"n2", "x", "y"}}, ImportPlacement{1, false}, nullptr);
		check(a.cards.size() == 4 && a.cards[0] == a0 && a.cards[1].zeile1 == "n1" &&
			      a.cards[1].rows.size() == 1 && a.cards[1].rows[0].value == "n1" &&
			      a.cards[2].rows[0].value == "n2 · x · y" && a.cards[3] == a3,
		      "66a. Platzierung ab Karte 2: Karte davor und Karte dahinter unveraendert");

		TextboxState b = make_state(4);
		const TextboxCard b0 = b.cards[0];
		apply_lines_to_cards(b, {{"n1", "", ""}}, ImportPlacement{1, true},
				     [](const TextboxCard &c, std::size_t i) { return i == 3 && c.zeile1 == "alt3"; });
		check(b.cards[0] == b0 && b.cards[1].zeile1 == "n1" && b.cards[2].zeile1.empty() &&
			      b.cards[2].zeile2.empty() && b.cards[2].rows.size() == 1 &&
			      b.cards[2].rows[0].value.empty() && b.cards[3].zeile1 == "alt3" &&
			      b.cards[3].zeile3.empty(),
		      "66b. Restliche Karten leeren: nur hinter dem Bereich, Karte davor bleibt, keep_zeile1 gilt");

		TextboxState c = make_state(3);
		apply_lines_to_cards(c, {{"p", "", ""}, {"q", "", ""}, {"r", "", ""}}, ImportPlacement{2, false},
				     nullptr);
		std::set<std::string> ids;
		for (const auto &card : c.cards)
			ids.insert(card.id);
		check(c.cards.size() == 5 && ids.size() == 5 && c.cards[1].zeile1 == "alt1" &&
			      c.cards[2].zeile1 == "p" && c.cards[4].zeile1 == "r" && c.next_id >= 6,
		      "66c. Mehr Eintraege als Karten: neue Karten mit eindeutigen IDs angehaengt");

		TextboxState d = make_state(2);
		apply_lines_to_cards(d, {{"e", "", ""}}, ImportPlacement{10, true}, nullptr);
		check(d.cards.size() == 3 && d.cards[0].zeile1 == "alt0" && d.cards[1].zeile1 == "alt1" &&
			      d.cards[2].zeile1 == "e",
		      "66d. Start hinter der letzten Karte haengt an, Bestandskarten bleiben");

		TextboxState e = make_state(3);
		TextboxState f = make_state(3);
		apply_points_to_cards(e, {{"k", "", ""}}, nullptr);
		apply_lines_to_cards(f, {{"k", "", ""}}, ImportPlacement{0, true}, nullptr);
		check(e.cards == f.cards && e.cards[1].zeile1.empty() && e.cards[2].zeile1.empty(),
		      "66e. Frueheres Verhalten (ab Karte 1, Rest leeren) bleibt erreichbar");
	}

	// 66f-k. Zuordnung über Namen, Aufbau aus der Karte, neue Karten wie die letzte
	{
		TextboxState st;
		st.cards.clear();
		st.next_id = 1;
		TextboxCard &k = st.add_card();
		k.rows = {{"--titel", "alt"}, {"--sprecher", "alt"}, {"--zeit", "alt"}};
		k.template_id = "lower-third";
		k.style = {{"--farbe", "#ff0000", "hex"}};
		// Spalten in anderer Reihenfolge und mit anderer Schreibweise als die Kartenzeilen.
		apply_lines_to_cards(st,
				     {ImportEntry({"10:00", "Begrüßung", "Anna", "Notiz"},
						  {"Zeit", "Titel", "Sprecher", "Bemerkung"}),
				      ImportEntry({"10:05", "Lied"}, {"zeit", "TITEL"})},
				     ImportPlacement{0, false}, nullptr);
		const TextboxCard &c0 = st.cards[0];
		check(c0.rows.size() == 3 && c0.rows[0].value == "Begrüßung" && c0.rows[1].value == "Anna" &&
			      c0.rows[2].value == "10:00 · Notiz" && c0.template_id == "lower-third",
		      "66f. Werte per Namen in gleichnamige Zeilen, Rest an die letzte Zeile, Vorlage bleibt",
		      c0.rows[2].value);
		const TextboxCard &c1 = st.cards.size() > 1 ? st.cards[1] : c0;
		check(st.cards.size() == 2 && c1.id != c0.id && c1.template_id == "lower-third" &&
			      c1.style == c0.style && c1.rows.size() == 3 && c1.rows[0].label == "--titel" &&
			      c1.rows[0].value == "Lied" && c1.rows[1].value.empty() && c1.rows[2].value == "10:05",
		      "66g. Neue Karte übernimmt Aufbau (Zeilen-Namen, Vorlage, CSS-Regeln) der letzten Karte");

		TextboxState legacy;
		legacy.cards.clear();
		legacy.next_id = 1;
		legacy.add_card();
		apply_lines_to_cards(legacy, {{"a", "b", "c", "d"}}, ImportPlacement{0, false}, nullptr);
		check(legacy.cards[0].rows.empty() && legacy.cards[0].zeile1 == "a" &&
			      legacy.cards[0].zeile3 == "c · d",
		      "66h. Karte ohne eigene Zeilen bleibt im Standard-Aufbau (zeile1..3)");

		TextboxState pos;
		pos.cards.clear();
		pos.next_id = 1;
		pos.add_card();
		apply_lines_to_cards(pos, {{"310", "", "Tochter Zion"}}, ImportPlacement{0, false}, nullptr);
		check(pos.cards[0].zeile1 == "310" && pos.cards[0].zeile2.empty() &&
			      pos.cards[0].zeile3 == "Tochter Zion",
		      "66i. Leerer Wert hält seinen Platz");

		const auto names = card_field_names(st.cards);
		check(names == std::vector<std::string>{"titel", "sprecher", "zeit"} &&
			      card_field_names({}) == std::vector<std::string>{"zeile-1", "zeile-2", "zeile-3"},
		      "66k. card_field_names: Zeilen-Namen der Karten, ohne Karten die Standard-Zeilen");
	}

	// 67. Google-Forms-Gruppe in den Einstellungen: nur bei Quelle Google oder gesetzter Form-ID
	{
		TextboxSettings fresh;
		TextboxSettings url_only;
		url_only.url_source = "url";
		url_only.data_url = "https://example.org/a.json";
		TextboxSettings google;
		google.url_source = "google";
		TextboxSettings legacy; // alter Zustand: nur Form-ID, keine gewählte Quelle
		legacy.google_form_id = "abc";
		TextboxSettings url_with_id = url_only;
		url_with_id.google_form_id = "abc";
		check(!google_forms_in_use(fresh) && !google_forms_in_use(url_only) && google_forms_in_use(google) &&
			      google_forms_in_use(legacy) && google_forms_in_use(url_with_id),
		      "67. google_forms_in_use: Quelle Google oder Form-ID gesetzt, sonst ausgeblendet");
	}

	// 68. Szenen-Records: JSON rueckwaertskompatibel und Regeln fuer das Wiederanlegen
	{
		// 68a. Alte Datei ohne "scene_records": laedt leer, Speichern schreibt keinen Key.
		TextboxState old_state;
		const std::string old_json = R"({"version":1,"next_id":3,"cards":[{"id":"box1","zeile1":"a"}]})";
		const std::string err = old_state.deserialize_json(old_json);
		check(err.empty() && old_state.scene_records.empty() &&
			      old_state.serialize_json().find("scene_records") == std::string::npos,
		      "68a. Zustand ohne scene_records: leer geladen, beim Speichern kein neuer Key");

		// 68b. Round-Trip mit allen Feldern, zwei Sammlungen.
		TextboxState st;
		st.add_card();
		TextboxScenePlacement pl;
		pl.scene = "Szene A";
		pl.pos_x = 12.5;
		pl.pos_y = -3.0;
		pl.rot = 90.0;
		pl.scale_x = 0.5;
		pl.scale_y = 2.0;
		pl.alignment = 0;
		pl.bounds_type = 2;
		pl.bounds_alignment = 4;
		pl.bounds_x = 800.0;
		pl.bounds_y = 600.0;
		pl.crop_to_bounds = true;
		pl.crop_left = 1;
		pl.crop_top = 2;
		pl.crop_right = 3;
		pl.crop_bottom = 4;
		pl.visible = false;
		pl.order = 7;
		TextboxScenePlacement pl2;
		pl2.scene = "Gruppe 1";
		const std::string id = st.cards[0].id;
		check(scene_record_set(st, id, "Sammlung", {pl, pl2}) && scene_record_set(st, id, "Andere", {pl2}) &&
			      !scene_record_set(st, id, "Sammlung", {pl, pl2}),
		      "68b. scene_record_set meldet nur echte Aenderungen");
		TextboxState back;
		const std::string err2 = back.deserialize_json(st.serialize_json());
		check(err2.empty() && back.scene_records == st.scene_records && back == st,
		      "68c. scene_records Round-Trip (alle Felder, mehrere Sammlungen)");

		// 68d. Defekte Eintraege werden uebersprungen, der Rest laedt.
		TextboxState bad;
		const std::string bad_json =
			R"({"version":1,"next_id":2,"cards":[{"id":"box1"}],"scene_records":{"box1":{"S":[{"scene":"X","pos":"kaputt"},{"pos":[1,2]},42]},"box2":[],"":{"S":[{"scene":"Y"}]}}})";
		const std::string err3 = bad.deserialize_json(bad_json);
		check(err3.empty() && bad.scene_records.size() == 1 && bad.scene_records["box1"]["S"].size() == 1 &&
			      bad.scene_records["box1"]["S"][0].scene == "X" &&
			      bad.scene_records["box1"]["S"][0].pos_x == 0.0,
		      "68d. defekte scene_records-Eintraege werden uebersprungen");

		// 68e. Leere Liste entfernt die Sammlung, letzte Sammlung entfernt die Karte.
		TextboxState r = st;
		check(scene_record_set(r, id, "Andere", {}) && r.scene_records[id].size() == 1 &&
			      scene_record_set(r, id, "Sammlung", {}) && r.scene_records.count(id) == 0 &&
			      !scene_record_set(r, id, "Sammlung", {}),
		      "68e. leerer Record entfernt Sammlung bzw. Karte");

		// 68f. Karte loeschen / umbenennen / Sammlung umbenennen / Prune.
		TextboxState f = st;
		check(scene_record_forget(f, id) && f.scene_records.empty() && !scene_record_forget(f, id),
		      "68f. scene_record_forget verwirft alle Sammlungen der Karte");
		TextboxState g = st;
		check(scene_record_rename_card(g, id, "neu") && g.scene_records.count(id) == 0 &&
			      g.scene_records["neu"].size() == 2,
		      "68g. Records gehen mit der ID-Umbenennung mit");
		TextboxState h = st;
		check(scene_record_rename_collection(h, "Sammlung", "Umbenannt") &&
			      h.scene_records[id].count("Sammlung") == 0 &&
			      h.scene_records[id]["Umbenannt"].size() == 2 && h.scene_records[id]["Andere"].size() == 1,
		      "68h. Sammlung umbenannt: nur deren Records wandern");
		TextboxState k = st;
		scene_record_set(k, "geloescht", "Sammlung", {pl});
		check(scene_records_prune(k) && k.scene_records.count("geloescht") == 0 &&
			      k.scene_records.count(id) == 1,
		      "68i. Prune verwirft Records ohne Karte");

		// 68j. Wiederanlegen: nur existierende Szenen ohne die Karten-Quelle.
		TextboxScenePlacement a, b, c, d;
		a.scene = "A"; // fehlt -> anlegen
		b.scene = "B"; // Quelle liegt dort noch -> nicht anfassen
		c.scene = "C"; // Szene geloescht -> nicht anlegen
		d.scene = "A"; // zweite Kopie in A -> ebenfalls anlegen
		const auto todo = scene_placements_to_recreate(
			{a, b, c, d}, [](const std::string &sc) { return sc != "C"; },
			[](const std::string &sc) { return sc == "B"; });
		check(todo.size() == 2 && todo[0].scene == "A" && todo[1].scene == "A",
		      "68j. Wiederanlegen nur in vorhandenen Szenen, in denen die Quelle fehlt");
		check(scene_placements_to_recreate({}, nullptr, nullptr).empty(),
		      "68k. Ohne Record (Erststart, nie platziert) wird nichts angelegt");

		// 68l. Records sind nicht Teil von Undo.
		TextboxState u = st;
		u.undo_capture();
		u.undo_record_post();
		scene_record_set(u, id, "Sammlung", {pl2});
		check(u.undo_valid(), "68l. Record-Aenderung laesst Undo gueltig");

		// 68m. reset() verwirft Records.
		TextboxState z = st;
		z.reset();
		check(z.scene_records.empty(), "68m. reset() leert scene_records");
	}

	// 69. Regelzeile per "+" ist ein eigener Undo-Schritt (wie im Dock: capture vor dem
	// Anlegen). Ein spaeterer Import ersetzt diesen Schritt; sein Undo stellt genau den
	// Stand vor dem Import her, die Zeile also wieder mit.
	{
		TextboxState s;
		TextboxCard &c = s.add_card();
		c.rows = {{"--zeile-1", "A"}, {"--zeile-2", "B"}, {"--zeile-3", "C"}};
		s.undo_capture(); // Zeilen-"+"
		s.cards[0].rows.push_back({"--zeile-4", ""});
		s.undo_note_save();
		check(s.undo_valid() && s.undo_apply() && s.cards[0].rows.size() == 3,
		      "69a. Undo nach Zeilen-\"+\" entfernt die neue leere Zeile");

		s.cards[0].rows.push_back({"--zeile-4", ""});
		s.undo_capture(); // Import
		apply_lines_to_cards(s, {{"X", "Y", "Z"}}, ImportPlacement{0, false}, nullptr);
		s.undo_note_save();
		const bool kept = s.cards[0].rows.size() == 4 && s.cards[0].rows[0].value == "X" &&
				  s.cards[0].rows[2].value == "Z" && s.cards[0].rows[3].value.empty() &&
				  s.cards[0].zeile1 == "X";
		check(kept && s.undo_apply() && s.cards[0].rows.size() == 4 && s.cards[0].rows[0].value == "A",
		      "69b. Undo eines Imports stellt den Stand davor her, samt leerer Zeile");
	}
	{
		// Unbenannte CSS-Zeilen (pending_style) gehoeren zum Undo-Stand.
		TextboxState s;
		s.add_card();
		s.undo_capture(); // CSS-"+"
		s.pending_style["box1"] = {{"--", "", "text"}};
		const bool first = s.undo_note_save();
		check(!first && s.undo_valid() && s.undo_apply() && s.pending_style.empty(),
		      "69c. Undo nach CSS-\"+\" entfernt die unbenannte Zeile");

		s.pending_style["box1"] = {{"--", "", "text"}};
		s.undo_capture(); // Import
		s.cards[0].zeile1 = "X";
		s.pending_style.clear();
		s.undo_note_save();
		check(s.undo_apply() && s.pending_style.count("box1") == 1 && s.cards[0].zeile1.empty(),
		      "69d. Undo stellt unbenannte Zeilen so her, wie sie vor der Aktion waren");

		s.undo_capture();
		s.cards[0].zeile1 = "Y";
		s.undo_note_save();
		s.pending_style["box1"][0].value = "rot"; // Bearbeitung nur in der unbenannten Zeile
		check(s.undo_note_save() && !s.undo_available(),
		      "69e. Bearbeiten einer unbenannten Zeile laesst Undo verfallen");

		const TextboxState before = s;
		TextboxState r;
		const std::string err = r.deserialize_json(s.serialize_json());
		check(err.empty() && r.pending_style.empty() && s.serialize_json().find("\"--\"") == std::string::npos,
		      "69f. Unbenannte Zeilen landen nie im JSON");
		s.reset();
		check(s.pending_style.empty() && before.pending_style.size() == 1, "69g. reset() leert pending_style");
	}

	if (g_failures > 0) {
		std::cerr << g_failures << " test(s) failed.\n";
		return 1;
	}
	std::cout << "All checks passed.\n";
	return 0;
}
