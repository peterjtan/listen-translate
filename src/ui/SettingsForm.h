#pragma once

// Converts between Settings (what we save to disk) and UiSettings (what the settings window
// edits). The form uses plain strings for enums (their names) and an empty string for "not set".

#include "Settings.h"
#include "listen_translate_ui.h" // generated from ui/listen_translate_ui.slint

#include <string>
#include <vector>

namespace ui {

// Shown in the audio device dropdown for "no specific device".
inline const std::string s_systemDefaultDevice = "System default";

// The translation provider names shown in the dropdown, in order.
std::vector<std::string> translatorChoices();

// The dropdown name of the OpenAI-compatible provider (the window shows extra fields for it).
std::string openAiCompatibleChoice();

// Parses colors written as "#RRGGBB". Returns `fallback` for anything else.
slint::Color parseHexColor(const std::string& text, slint::Color fallback);

// The fonts the Appearance tab offers: the default plus fonts that come with this OS.
std::vector<FontChoice> fontChoices();

// The color presets the Appearance tab offers (caption, translation and background color).
std::vector<ThemeChoice> themeChoices();

UiSettings settingsToForm(const Settings& settings);

// Builds new settings from the form. Starts from `current`, so anything the form doesn't show
// is kept.
Settings formToSettings(const UiSettings& form, const Settings& current);

} // namespace ui
