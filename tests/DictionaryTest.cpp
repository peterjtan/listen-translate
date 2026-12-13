#include "dictionary/DictionaryServices.h"

#include <gtest/gtest.h>

TEST(FreeDictionary, ReadsAnEntry) {
    // Shortened from a real dictionaryapi.dev answer for "water" (two entries, as it gives).
    std::optional<DictionaryEntry> entry = parseFreeDictionaryEntry(R"([
        {"word": "water", "phonetic": "/ˈwoːtə/",
         "phonetics": [
            {"text": "/ˈwoːtə/", "audio": ""},
            {"text": "/ˈwɔːtə/", "audio": "https://api.dictionaryapi.dev/media/pronunciations/en/water-uk.mp3",
             "sourceUrl": "https://commons.wikimedia.org/w/index.php?curid=9028948"},
            {"text": "/ˈwɔtəɹ/", "audio": "https://api.dictionaryapi.dev/media/pronunciations/en/water-us.mp3"}],
         "meanings": [
            {"partOfSpeech": "noun", "definitions": [
                {"definition": "A substance found as a clear liquid.", "synonyms": ["H2O"],
                 "antonyms": [], "example": "Water is wet."},
                {"definition": "A body of water.", "synonyms": [], "antonyms": []},
                {"definition": "Urine.", "synonyms": [], "antonyms": []},
                {"definition": "Amniotic fluid.", "synonyms": [], "antonyms": []}],
             "synonyms": [], "antonyms": []}],
         "license": {"name": "CC BY-SA 3.0"}},
        {"word": "water", "phonetics": [],
         "meanings": [
            {"partOfSpeech": "verb", "definitions": [{"definition": "To pour water into the soil."}]}]}
    ])");

    ASSERT_TRUE(entry.has_value());
    EXPECT_EQ(entry->word, "water");
    ASSERT_EQ(entry->pronunciations.size(), 2u); // the labeled ones; the unlabeled one is dropped
    EXPECT_EQ(entry->pronunciations[0], (Pronunciation{.accent = "US", .ipa = "/ˈwɔtəɹ/"}));
    EXPECT_EQ(entry->pronunciations[1], (Pronunciation{.accent = "UK", .ipa = "/ˈwɔːtə/"}));

    ASSERT_EQ(entry->senses.size(), 2u); // the noun from the first entry, the verb from the second
    EXPECT_EQ(entry->senses[0].partOfSpeech, "noun");
    ASSERT_EQ(entry->senses[0].definitions.size(), 4u); // all of them
    EXPECT_EQ(
        entry->senses[0].definitions[0],
        (Definition{
            .definition = "A substance found as a clear liquid.",
            .example = "Water is wet.",
            .synonyms = {"H2O"},
        })
    );
    EXPECT_EQ(entry->senses[1].partOfSpeech, "verb");
}

TEST(FreeDictionary, KeepsAnUnlabeledPronunciationWhenThereIsNoOther) {
    std::optional<DictionaryEntry> entry = parseFreeDictionaryEntry(R"([{"word": "either",
        "phonetics": [{"text": "/ˈaɪð.ə(ɹ)/", "audio": ""}],
        "meanings": [{"partOfSpeech": "adverb", "definitions": [{"definition": "Likewise."}]}]}])");

    ASSERT_TRUE(entry.has_value());
    ASSERT_EQ(entry->pronunciations.size(), 1u);
    EXPECT_EQ(entry->pronunciations[0], (Pronunciation{.accent = "", .ipa = "/ˈaɪð.ə(ɹ)/"}));
}

TEST(FreeDictionary, NothingForUnknownWordsOrOddAnswers) {
    EXPECT_FALSE(parseFreeDictionaryEntry(R"({"title": "No Definitions Found"})").has_value());
    EXPECT_FALSE(parseFreeDictionaryEntry("not json").has_value());
    EXPECT_FALSE(parseFreeDictionaryEntry("[]").has_value());
    // A field of the wrong type: the whole answer is rejected rather than misread.
    EXPECT_FALSE(parseFreeDictionaryEntry(R"([{"word": 7, "meanings": []}])").has_value());
}
