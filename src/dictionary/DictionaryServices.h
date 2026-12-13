#pragma once

// The web services behind the dictionary card, both free and without a key:
//
// - The Free Dictionary API (https://dictionaryapi.dev): English entries from Wiktionary, with
//   IPA, parts of speech, definitions, examples and synonyms. Measured on 16 words: all found,
//   22–74 ms; 11 have IPA, labeled US or UK only where Wiktionary has a recording (US 7, UK 4).
// - Google Translate's speech: the word spoken in any language or accent ("en-US", "en-GB"), as
//   MP3. Not an official API (see AGENTS.md): it can stop working without notice. Measured on 7
//   words: all spoken in both accents, 65–208 ms each.
//
// Failures are logged and give empty results: a missing entry or recording isn't worth
// bothering the user about.

#include "dictionary/DictionaryEntry.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// ----- Entries (dictionaryapi.dev) -----

// Reads a dictionaryapi.dev answer: an array of entries, each with "phonetics" and "meanings".
// Each meaning becomes a Sense, with all its definitions. Nothing for
// {"title": "No Definitions Found", ...} or anything unreadable.
std::optional<DictionaryEntry> parseFreeDictionaryEntry(const std::string& answer);

std::optional<DictionaryEntry> fetchEnglishEntry(const std::string& word);

// ----- Speech (Google Translate) -----

// `text` (at most 200 characters) spoken in `language`, a language tag such as "en-US",
// "en-GB" or "tr", as MP3. Nothing if Google doesn't answer with audio (logged).
std::vector<uint8_t> fetchSpeech(const std::string& text, const std::string& language);
