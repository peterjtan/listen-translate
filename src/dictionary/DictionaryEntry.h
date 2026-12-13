#pragma once

// What the dictionary card shows for a word clicked in the captions (see WordLookup.h).
//
// For example, "water" looks up to this (written as JSON for illustration). Sense and Definition
// have the shape of dictionaryapi.dev's answer and are read straight from it
// (DictionaryServices.cpp); the rest is filled in by WordLookup.
//
//   {
//     "word": "water",
//     "pronunciations": [
//       {"accent": "US", "ipa": "/ˈwɔtəɹ/", "recording": <17,789 bytes of MP3>},
//       {"accent": "UK", "ipa": "/ˈwɔːtə/", "recording": <MP3>}
//     ],
//     "translation": "水",
//     "senses": [
//       {
//         "partOfSpeech": "noun",
//         "definitions": [
//           {
//             "definition": "A substance found as a clear liquid.",
//             "example": "Water is wet.",
//             "synonyms": ["H2O"]
//           }
//         ]
//       },
//       {
//         "partOfSpeech": "verb",
//         "definitions": [
//           {"definition": "To pour water into the soil.", "example": "", "synonyms": []}
//         ]
//       }
//     ]
//   }

#include <cstdint>
#include <string>
#include <vector>

struct Pronunciation {
    // "US" or "UK"; empty when the dictionary doesn't say which accent.
    std::string accent;
    // IPA such as "/ˈwɔtəɹ/"; may be empty when there is only a recording.
    std::string ipa;
    // The word spoken by Google Translate (MP3); empty when there is none.
    std::vector<uint8_t> recording;

    bool operator==(const Pronunciation& other) const = default;
};

struct Definition {
    std::string definition;
    std::string example;
    std::vector<std::string> synonyms;

    bool operator==(const Definition& other) const = default;
};

// The word's meanings for one part of speech.
struct Sense {
    std::string partOfSpeech; // "noun", "verb", ...
    std::vector<Definition> definitions;

    bool operator==(const Sense& other) const = default;
};

struct DictionaryEntry {
    std::string word;
    std::vector<Pronunciation> pronunciations;
    // The word in the target language, from the translation provider.
    std::string translation;
    std::vector<Sense> senses;

    bool operator==(const DictionaryEntry& other) const = default;
};
