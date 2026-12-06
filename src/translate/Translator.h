#pragma once

// Translation behind a swappable interface.
//
// To add another backend (DeepL, a local model, ...):
//   1. write a class that implements Translator, and
//   2. add a case to createTranslator() in Translator.cpp.

#include <functional>
#include <memory>
#include <string>
#include <string_view>

struct TranslationSettings;

class Translator {
  public:
    // Receives each new piece of the answer (a few characters) while it streams in, on the
    // thread that called translate(). Backends that don't stream never call it.
    using TextDelta = std::function<void(std::string_view delta)>;

    virtual ~Translator() = default;

    // Translates `text` from the `source` language into the `target` language. May be called
    // from several threads at once.
    // `shownTranslation` is what the screen shows for an earlier version of the same line ("" if
    // nothing yet). A backend that can should keep it where it still fits, so the line doesn't
    // flicker between different wordings of the same meaning.
    // Blocks until the answer is complete and returns it, without surrounding spaces.
    // Throws UserFacingError (Problems.h) on failure.
    virtual std::string translate(
        const std::string& text,
        const std::string& source,
        const std::string& target,
        const std::string& shownTranslation,
        const TextDelta& onDelta = {}
    ) = 0;
};

// Creates the translator chosen in the settings, or nullptr when translation is turned off.
std::unique_ptr<Translator> createTranslator(const TranslationSettings& settings);

// A short explanation of a failed translation request for the user, based on the HTTP status
// (0 = the server couldn't be reached).
std::string translationFailureSummary(long httpStatus);

// `text` without spaces and line breaks at the start and end.
std::string trimmedText(std::string_view text);
