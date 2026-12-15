#pragma once

// Translation behind a swappable interface.
//
// To add another backend (DeepL, a local model, ...):
//   1. write a class that implements Translator, and
//   2. add a case to createTranslator() in Translator.cpp.

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

struct TranslationSettings;

class Translator {
  public:
    // Receives the full translation available so far. Backends stream the first translation
    // or an append to the displayed text. A replacement is returned when complete.
    using TextUpdate = std::function<void(std::string_view text)>;

    struct CaptionContext {
        std::string source;
        std::string translation;
        bool complete = false;
        std::span<const std::string> previousCaptions{};
    };

    virtual ~Translator() = default;

    // Translates `text` from the `source` language into the `target` language. May be called
    // from several threads at once.
    // The context holds the source and translation on screen and any earlier finalized captions.
    // The history is valid for the duration of this call.
    // Returns the complete translation, without surrounding spaces.
    // Throws UserFacingError (Problems.h) on failure.
    virtual std::string translate(
        const std::string& text,
        const std::string& source,
        const std::string& target,
        const CaptionContext& shown,
        const TextUpdate& onUpdate = {}
    ) = 0;
};

// Returns nullptr if translation is off or the provider needs more settings.
std::unique_ptr<Translator> createTranslator(const TranslationSettings& settings);

// A short explanation of a failed translation request for the user, based on the HTTP status
// (0 = the server couldn't be reached).
std::string translationFailureSummary(long httpStatus);

// `text` without spaces and line breaks at the start and end.
std::string trimmedText(std::string_view text);
