/*
 * textbox-settings-dialog-ui.hpp — Felder des Einstellungen-Fensters, die die
 * Tab-Builder (textbox-settings-dialog.cpp, textbox-settings-ai.cpp) anlegen und
 * Footer bzw. Verdrahtung später brauchen. Nur innerhalb des Plugins.
 */

#pragma once

#include "textbox-dock.hpp"

#include <functional>

class QLineEdit;
class QPushButton;

struct TextboxDock::SettingsDialogUi {
	QLineEdit *edit_form = nullptr;
	QLineEdit *edit_token = nullptr;
	QPushButton *browse_btn = nullptr;
	QLineEdit *edit_py_path = nullptr;
	QPushButton *browse_py_btn = nullptr;
	QLineEdit *edit_referenz_path = nullptr;
	QPushButton *browse_referenz_btn = nullptr;
	QLineEdit *edit_prompt_path = nullptr;
	QPushButton *browse_prompt_btn = nullptr;
	// Anbieter-Felder verwaltet der AI-Tab selbst (Entwürfe je Anbieter);
	// der Footer übernimmt sie beim Speichern bzw. setzt sie zurück.
	std::function<void(TextboxSettings &)> commit_ai;
	std::function<void()> reset_ai;
};
