#pragma once

// Asks the operating system which font it recommends for text in a given language.
//
// Slint finds a font for characters its default font lacks, but without knowing the language.
// For Chinese, Japanese and Korean text that matters: they share characters, and on Windows a
// font for the wrong language can be picked, one that lacks some of the characters (they show
// as empty boxes).

#include <string>

namespace ui {

// The font Windows recommends for UI text in the language `languageTag` ("zh-CN", "ja", ...).
// Returns "" (Slint's default font) on other systems, or if Windows has no answer.
std::string systemFontFor(const std::string& languageTag);

} // namespace ui
