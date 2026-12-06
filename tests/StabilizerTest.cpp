#include "Stabilizer.h"

#include <gtest/gtest.h>

namespace {

Segment guess(const std::string& text) {
    return Segment{
        .id = 1,
        .text = text,
        .isFinal = false,
    };
}

Segment finalText(const std::string& text) {
    return Segment{
        .id = 1,
        .text = text,
        .isFinal = true,
    };
}

} // namespace

TEST(Stabilizer, LocksWordsAfterTwoGuessesAgree) {
    Stabilizer stabilizer(2, 0);

    Caption caption = stabilizer.update(guess("hello wor"));
    EXPECT_EQ(caption.stable, "");
    EXPECT_EQ(caption.tentative, "hello wor");

    caption = stabilizer.update(guess("hello world how"));
    EXPECT_EQ(caption.stable, "hello ");
    EXPECT_EQ(caption.tentative, "world how");

    caption = stabilizer.update(guess("hello world how are"));
    EXPECT_EQ(caption.stable, "hello world how");
}

TEST(Stabilizer, LockedWordsSurviveAOneOffFlicker) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the cat sat"));
    stabilizer.update(guess("the cat sat on"));

    Caption caption = stabilizer.update(guess("a cat sat on the"));

    EXPECT_EQ(caption.stable, "the cat sat");
}

TEST(Stabilizer, ConsistentCorrectionIsAccepted) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the cat sat"));
    stabilizer.update(guess("the cat sat on"));
    stabilizer.update(guess("the hat sat on"));

    Caption caption = stabilizer.update(guess("the hat sat on a"));

    EXPECT_EQ(caption.stable, "the hat sat on");
}

TEST(Stabilizer, DisagreementWithoutACommonReplacementKeepsLockedWords) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("so we went to the big"));
    stabilizer.update(guess("so we went to the big park"));

    // Two guesses contradict "big", but each with a different word.
    stabilizer.update(guess("so we went to the bag park"));
    Caption caption = stabilizer.update(guess("so we went to the bog park"));

    EXPECT_EQ(caption.stable, "so we went to the big");
}

TEST(Stabilizer, CapitalsAndPunctuationChangesDoNotFlicker) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("it was mind-blowing, really"));
    stabilizer.update(guess("it was mind-blowing, really fun"));

    Caption caption = stabilizer.update(guess("It was mindblowing really fun"));

    EXPECT_EQ(caption.fullText(), "it was mind-blowing, really fun");
}

TEST(Stabilizer, HoldsBackTheLastWords) {
    Stabilizer stabilizer(2, 2);

    Caption caption = stabilizer.update(guess("the quick brown fox"));

    EXPECT_EQ(caption.fullText(), "the quick");
}

TEST(Stabilizer, LockedWordsAreNeverHeldBack) {
    Stabilizer stabilizer(2, 2);
    stabilizer.update(guess("the quick brown"));
    stabilizer.update(guess("the quick brown"));

    Caption caption = stabilizer.update(guess("the quick brown"));

    EXPECT_EQ(caption.stable, "the quick brown");
}

TEST(Stabilizer, ShorterGuessDoesNotEraseShownWords) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the quick brown fox"));

    Caption caption = stabilizer.update(guess("the quick"));

    EXPECT_EQ(caption.fullText(), "the quick brown fox");
}

TEST(Stabilizer, ContradictingGuessReplacesTentativeWords) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the quick brown fox"));

    Caption caption = stabilizer.update(guess("the quick bread"));

    EXPECT_EQ(caption.fullText(), "the quick bread");
}

TEST(Stabilizer, FinalTextAlwaysWins) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("hello wor"));

    Caption caption = stabilizer.update(finalText("Hello, world."));

    EXPECT_EQ(caption.fullText(), "Hello, world.");
    EXPECT_TRUE(caption.isFinal);
}

TEST(Stabilizer, WorksForChineseWithoutSpaces) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("今天天气"));

    Caption caption = stabilizer.update(guess("今天天气很好"));

    EXPECT_EQ(caption.stable, "今天天气");
    EXPECT_EQ(caption.tentative, "很好");
}

TEST(ErasureCounter, CountsWordsThatWereShownAndThenReplaced) {
    ErasureCounter counter;
    counter.recordShownText(1, "the cat", false);
    counter.recordShownText(1, "the cat sat", false); // grew: nothing erased
    counter.recordShownText(1, "a cat sat", false);   // "the cat sat" replaced: 3 erased
    counter.recordShownText(1, "a cat sat down", true);

    EXPECT_EQ(counter.erasedWords(), 3u);
    EXPECT_EQ(counter.finalWords(), 4u);
    EXPECT_DOUBLE_EQ(counter.erasure(), 0.75);
}

TEST(SplitIntoWords, KeepsSpacesSoTextCanBeRebuilt) {
    std::vector<std::string> words = splitIntoWords("Hi there, 你好");

    std::vector<std::string> expected = {"Hi", " ", "there,", " ", "你", "好"};
    EXPECT_EQ(words, expected);
}
