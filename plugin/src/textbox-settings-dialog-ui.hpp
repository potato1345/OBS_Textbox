/*
 * textbox-settings-dialog-ui.hpp — fields of the settings window that the
 * tab builders (textbox-settings-dialog.cpp, textbox-settings-ai.cpp) create and
 * that the footer or the wiring need later. Plugin-internal only.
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
	// The AI tab manages the provider fields itself (drafts per provider); the footer
	// takes them over on save or resets them.
	std::function<void(TextboxSettings &)> commit_ai;
	std::function<void()> reset_ai;
};
