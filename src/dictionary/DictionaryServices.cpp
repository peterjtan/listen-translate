#include "dictionary/DictionaryServices.h"

#include <cpr/cpr.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

// The card's Sense and Definition have the shape of dictionaryapi.dev's "meanings" (see the
// example below), so they are read straight from its answer. (These lines must be outside the
// anonymous namespace: the JSON library finds them next to the structs, in the global one.)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Definition, definition, example, synonyms)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Sense, partOfSpeech, definitions)

namespace {

constexpr int s_timeoutMs = 5000;

// Names the app to the services, so they can tell who is calling.
const cpr::UserAgent s_userAgent{
    "listen-translate (https://github.com/peterjtan/listen-translate)"
};

// ----- The services' answers, as far as we read them -----
// Each NLOHMANN_... line maps a struct to JSON (as in Settings.h). "WITH_DEFAULT": fields
// missing from the answer keep their defaults; other fields in the answer are ignored.

// dictionaryapi.dev, for "water" (shortened; one entry per etymology):
//
//   [
//     {
//       "word": "water",
//       "phonetic": "/ˈwoːtə/",
//       "phonetics": [
//         {
//           "text": "/ˈwɔtəɹ/",
//           "audio": "https://api.dictionaryapi.dev/media/pronunciations/en/water-us.mp3"
//         }
//       ],
//       "meanings": [
//         {
//           "partOfSpeech": "noun",
//           "definitions": [
//             {
//               "definition": "A substance found as a clear liquid.",
//               "example": "Water is wet.",
//               "synonyms": ["H2O"]
//             }
//           ]
//         }
//       ]
//     }
//   ]
struct FreeDictionaryPhonetic {
    std::string text;
    std::string audio;
};

struct FreeDictionaryEntry {
    std::string word;
    std::string phonetic;
    std::vector<FreeDictionaryPhonetic> phonetics;
    std::vector<Sense> meanings;
};

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(FreeDictionaryPhonetic, text, audio)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(
    FreeDictionaryEntry,
    word,
    phonetic,
    phonetics,
    meanings
)

// Reads `text` as T. Nothing if it isn't JSON or doesn't have T's shape (logged).
template <typename T> std::optional<T> parseAs(const std::string& text) {
    try {
        return nlohmann::json::parse(text).get<T>();
    } catch (const nlohmann::json::exception& error) {
        spdlog::warn("Dictionary: unexpected answer ({}): {}", error.what(), text.substr(0, 300));
        return std::nullopt;
    }
}

// ----- Helpers -----

// Failures other than 404 ("not found") are logged.
cpr::Response get(const std::string& url) {
    cpr::Response response = cpr::Get(cpr::Url{url}, s_userAgent, cpr::Timeout{s_timeoutMs});
    if (response.status_code != 200 && response.status_code != 404) {
        spdlog::warn(
            "Dictionary: {} gave HTTP {} {}",
            url,
            response.status_code,
            response.error.message
        );
    }
    return response;
}

std::string urlEncoded(const std::string& text) {
    auto encoded = cpr::util::urlEncode(text); // a string with cpr's own allocator
    return std::string(encoded.begin(), encoded.end());
}

std::vector<Pronunciation> pronunciationsIn(const std::vector<FreeDictionaryEntry>& entries) {
    // Wiktionary labels the accent only through the recording's file name (".../water-us.mp3").
    std::string us;
    std::string uk;
    std::string unlabeled;
    for (const FreeDictionaryEntry& entry : entries) {
        if (unlabeled.empty()) {
            unlabeled = entry.phonetic;
        }
        for (const FreeDictionaryPhonetic& phonetic : entry.phonetics) {
            if (phonetic.text.empty()) {
                continue;
            }
            if (us.empty() && phonetic.audio.ends_with("-us.mp3")) {
                us = phonetic.text;
            } else if (uk.empty() && phonetic.audio.ends_with("-uk.mp3")) {
                uk = phonetic.text;
            } else if (unlabeled.empty()) {
                unlabeled = phonetic.text;
            }
        }
    }

    std::vector<Pronunciation> pronunciations;
    if (!us.empty()) {
        pronunciations.push_back({.accent = "US", .ipa = us});
    }
    if (!uk.empty()) {
        pronunciations.push_back({.accent = "UK", .ipa = uk});
    }
    if (pronunciations.empty() && !unlabeled.empty()) {
        pronunciations.push_back({.ipa = unlabeled});
    }
    return pronunciations;
}

} // namespace

// ----- Entries -----

std::optional<DictionaryEntry> parseFreeDictionaryEntry(const std::string& answer) {
    std::optional<std::vector<FreeDictionaryEntry>> entries =
        parseAs<std::vector<FreeDictionaryEntry>>(answer);
    if (!entries.has_value() || entries->empty()) {
        return std::nullopt;
    }

    DictionaryEntry result{
        .word = entries->front().word,
        .pronunciations = pronunciationsIn(*entries),
    };
    for (const FreeDictionaryEntry& entry : *entries) {
        result.senses.insert(result.senses.end(), entry.meanings.begin(), entry.meanings.end());
    }
    if (result.word.empty() || result.senses.empty()) {
        return std::nullopt;
    }
    return result;
}

std::optional<DictionaryEntry> fetchEnglishEntry(const std::string& word) {
    cpr::Response response =
        get("https://api.dictionaryapi.dev/api/v2/entries/en/" + urlEncoded(word));
    if (response.status_code != 200) {
        return std::nullopt; // 404: not in the dictionary
    }
    return parseFreeDictionaryEntry(response.text);
}

// ----- Speech -----

std::vector<uint8_t> fetchSpeech(const std::string& text, const std::string& language) {
    // Google Translate's own speech link. Without a "client" value Google treats the request as
    // a bot and redirects to its "unusual traffic" page.
    cpr::Response response =
        get("https://translate.google.com/translate_tts?ie=UTF-8&client=gtx&tl=" +
            urlEncoded(language) + "&q=" + urlEncoded(text));
    if (response.status_code != 200) {
        return {};
    }
    return std::vector<uint8_t>(response.text.begin(), response.text.end());
}
