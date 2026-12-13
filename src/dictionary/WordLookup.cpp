#include "dictionary/WordLookup.h"

#include "Problems.h"
#include "dictionary/DictionaryServices.h"
#include "translate/Translator.h"

#include <chrono>
#include <spdlog/spdlog.h>

namespace {

bool isEnglish(const std::string& language) {
    return language == "en" || language.starts_with("en-") || language.starts_with("en_");
}

// The entry's pronunciation for `accent` ("US", "UK"), added if it has none yet.
Pronunciation& pronunciationFor(DictionaryEntry& entry, const std::string& accent) {
    for (Pronunciation& pronunciation : entry.pronunciations) {
        if (pronunciation.accent == accent) {
            return pronunciation;
        }
    }
    return entry.pronunciations.emplace_back(Pronunciation{.accent = accent});
}

bool hasContent(const DictionaryEntry& entry) {
    return !entry.senses.empty() || !entry.translation.empty() || !entry.pronunciations.empty();
}

} // namespace

WordLookup::WordLookup(
    const TranslationSettings& settings,
    std::string sourceLanguage,
    ResultHandler onResult
) :
    m_translator(createTranslator(settings)),
    m_sourceLanguage(std::move(sourceLanguage)),
    m_targetLanguage(settings.targetLanguage),
    m_onResult(std::move(onResult)) {
}

WordLookup::~WordLookup() {
    m_stopNewest.request_stop(); // then m_lookups waits for the lookups still running
}

void WordLookup::lookUp(const std::string& word) {
    m_stopNewest.request_stop();
    m_stopNewest = std::stop_source();
    std::erase_if(m_lookups, [](const std::future<void>& lookup) {
        return lookup.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    });

    m_lookups.push_back(
        std::async(std::launch::async, [=, this, stop = m_stopNewest.get_token()]() {
            lookUp(word, stop);
        })
    );
}

void WordLookup::lookUp(const std::string& word, std::stop_token stop) {
    const bool english = isEnglish(m_sourceLanguage);
    if (!english && m_translator == nullptr) {
        m_onResult(
            Result{
                .stop = stop,
                .problem = "The dictionary has English words only. Choose a translation provider "
                           "in Settings to see other words translated.",
            }
        );
        return;
    }

    auto report = [&](const DictionaryEntry& entry) {
        if (hasContent(entry)) {
            m_onResult(Result{.stop = stop, .entry = entry});
        }
    };

    // 1. The dictionary entry.
    DictionaryEntry entry{.word = word};
    if (english) {
        if (std::optional<DictionaryEntry> found = fetchEnglishEntry(word)) {
            entry = *found;
            report(entry);
        }
    }

    // 2. The translation.
    std::string translationProblem;
    if (m_translator != nullptr && !stop.stop_requested()) {
        try {
            entry.translation =
                m_translator->translate(word, m_sourceLanguage, m_targetLanguage, "");
            report(entry);
        } catch (const UserFacingError& error) {
            spdlog::warn("Word lookup: {} {}", error.summary(), error.what());
            translationProblem = error.summary();
        }
    }

    // 3. The pronunciation audio, for a word that was found or translated (not for gibberish).
    if (hasContent(entry) && !stop.stop_requested()) {
        addRecordings(entry);
        report(entry);
    }

    if (!hasContent(entry)) {
        m_onResult(
            Result{
                .stop = stop,
                .problem = !translationProblem.empty()
                               ? translationProblem
                               : "No dictionary entry for \"" + word + "\".",
            }
        );
    }
}

void WordLookup::addRecordings(DictionaryEntry& entry) {
    if (!isEnglish(m_sourceLanguage)) {
        pronunciationFor(entry, "").recording = fetchSpeech(entry.word, m_sourceLanguage);
        return;
    }
    for (const auto& [accent, language] : {std::pair{"US", "en-US"}, std::pair{"UK", "en-GB"}}) {
        pronunciationFor(entry, accent).recording = fetchSpeech(entry.word, language);
    }
}
