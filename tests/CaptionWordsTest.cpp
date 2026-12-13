#include "ui/CaptionWords.h"

#include <gtest/gtest.h>

using ui::CaptionWordPiece;
using ui::captionWords;
using ui::lookupForm;

TEST(CaptionWords, SplitsAtSpacesAndMarksLockedWords) {
    std::vector<CaptionWordPiece> words = captionWords("Hello, big ", "world.");

    ASSERT_EQ(words.size(), 3u);
    EXPECT_EQ(words[0], (CaptionWordPiece{"Hello,", "Hello", true, true}));
    EXPECT_EQ(words[1], (CaptionWordPiece{"big", "big", true, true}));
    EXPECT_EQ(words[2], (CaptionWordPiece{"world.", "world", false, false}));
}

TEST(CaptionWords, EachChineseCharacterIsAWord) {
    std::vector<CaptionWordPiece> words = captionWords("你好。", "");

    ASSERT_EQ(words.size(), 3u);
    EXPECT_EQ(words[0].lookup, "你");
    EXPECT_FALSE(words[0].spaceAfter);
    EXPECT_EQ(words[2].text, "。");
    EXPECT_EQ(words[2].lookup, ""); // punctuation can't be clicked
}

TEST(CaptionWords, LookupFormDropsSurroundingPunctuationOnly) {
    EXPECT_EQ(lookupForm("(world,"), "world");
    EXPECT_EQ(lookupForm("don't"), "don't");
    EXPECT_EQ(lookupForm("“quoted”"), "quoted");
    EXPECT_EQ(lookupForm("—"), "");
    EXPECT_EQ(lookupForm("¿qué?"), "qué");
}
