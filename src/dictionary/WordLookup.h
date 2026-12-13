#pragma once

// Looks up words clicked in the captions, in the background (std::async), in three steps:
//
// 1. For English, the dictionary entry from dictionaryapi.dev (DictionaryServices.h): IPA,
//    definitions, examples, synonyms. About 25 ms.
// 2. The word in the target language, from the selected translation provider (Google or
//    OpenAI Compatible), if there is one. Works for any spoken language.
// 3. The word spoken by Google Translate (US and UK for English, otherwise in the spoken
//    language), downloaded so the pronunciation buttons play at once.
//
// The card fills in as the steps finish: each result carries the whole entry so far. Only the
// newest lookup matters: clicking another word stops the running one (std::stop_source) after
// its current step.

#include "Settings.h"
#include "dictionary/DictionaryEntry.h"

#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

class Translator;

class WordLookup {
  public:
    struct Result {
        // Its lookup's stop token. Check it on the UI thread when the result arrives, and ignore
        // the result if stop_requested(): another word was clicked (or the lookup was dropped)
        // since it was sent.
        std::stop_token stop;
        // Empty when nothing was found.
        std::optional<DictionaryEntry> entry;
        // Why nothing was found, for the user (the details are in the log).
        std::string problem;
    };

    // Called on a background thread.
    using ResultHandler = std::function<void(const Result& result)>;

    // With the OpenAI-compatible provider, its API key must already be set (setOpenAiApiKey).
    WordLookup(
        const TranslationSettings& settings,
        std::string sourceLanguage,
        ResultHandler onResult
    );

    // Stops the running lookup and waits for it to finish its current step (at most the HTTP
    // timeouts).
    ~WordLookup();

    // Stops the running lookup and starts looking up `word`.
    void lookUp(const std::string& word);

  private:
    void lookUp(const std::string& word, std::stop_token stop);
    void addRecordings(DictionaryEntry& entry);

    std::unique_ptr<Translator> m_translator; // nullptr when translation is off
    std::string m_sourceLanguage;
    std::string m_targetLanguage;
    ResultHandler m_onResult;

    // Stops the newest lookup (when another word is clicked, or this object is destroyed).
    std::stop_source m_stopNewest;

    // Lookups still running: usually none or one. A std::async future waits for its task when
    // destroyed, so a stopped lookup is kept here until it finishes its current step, rather than
    // making the click wait for it. Declared last: destroyed (waited for) first, while
    // everything the lookups use still exists.
    std::vector<std::future<void>> m_lookups;
};
