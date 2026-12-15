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

    Caption caption = stabilizer.update(guess("hello wor")).back();
    EXPECT_EQ(caption.stable, "");
    EXPECT_EQ(caption.tentative, "hello wor");

    caption = stabilizer.update(guess("hello world how")).back();
    EXPECT_EQ(caption.stable, "hello ");
    EXPECT_EQ(caption.tentative, "world how");

    caption = stabilizer.update(guess("hello world how are")).back();
    EXPECT_EQ(caption.stable, "hello world how");
}

TEST(Stabilizer, LockedWordsSurviveAOneOffFlicker) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the cat sat"));
    stabilizer.update(guess("the cat sat on"));

    Caption caption = stabilizer.update(guess("a cat sat on the")).back();

    EXPECT_EQ(caption.stable, "the cat sat");
}

TEST(Stabilizer, ConsistentCorrectionIsAccepted) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the cat sat"));
    stabilizer.update(guess("the cat sat on"));
    stabilizer.update(guess("the hat sat on"));

    Caption caption = stabilizer.update(guess("the hat sat on a")).back();

    EXPECT_EQ(caption.stable, "the hat sat on");
}

TEST(Stabilizer, DisagreementWithoutACommonReplacementKeepsLockedWords) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("so we went to the big"));
    stabilizer.update(guess("so we went to the big park"));

    // Two guesses contradict "big", but each with a different word.
    stabilizer.update(guess("so we went to the bag park"));
    Caption caption = stabilizer.update(guess("so we went to the bog park")).back();

    EXPECT_EQ(caption.stable, "so we went to the big");
}

TEST(Stabilizer, CapitalsAndPunctuationChangesDoNotFlicker) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("it was mind-blowing, really"));
    stabilizer.update(guess("it was mind-blowing, really fun"));

    Caption caption = stabilizer.update(guess("It was mindblowing really fun")).back();

    EXPECT_EQ(caption.fullText(), "it was mind-blowing, really fun");
}

TEST(Stabilizer, HoldsBackTheLastWords) {
    Stabilizer stabilizer(2, 2);

    Caption caption = stabilizer.update(guess("the quick brown fox")).back();

    EXPECT_EQ(caption.fullText(), "the quick");
}

TEST(Stabilizer, LockedWordsAreNeverHeldBack) {
    Stabilizer stabilizer(2, 2);
    stabilizer.update(guess("the quick brown"));
    stabilizer.update(guess("the quick brown"));

    Caption caption = stabilizer.update(guess("the quick brown")).back();

    EXPECT_EQ(caption.stable, "the quick brown");
}

TEST(Stabilizer, ShorterGuessDoesNotEraseShownWords) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the quick brown fox"));

    Caption caption = stabilizer.update(guess("the quick")).back();

    EXPECT_EQ(caption.fullText(), "the quick brown fox");
}

TEST(Stabilizer, ContradictingGuessReplacesTentativeWords) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("the quick brown fox"));

    Caption caption = stabilizer.update(guess("the quick bread")).back();

    EXPECT_EQ(caption.fullText(), "the quick bread");
}

TEST(Stabilizer, FinalTextAlwaysWins) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("hello wor"));

    Caption caption = stabilizer.update(finalText("Hello, world.")).back();

    EXPECT_EQ(caption.fullText(), "Hello, world.");
    EXPECT_TRUE(caption.isFinal);
}

TEST(Stabilizer, PunctuationAtTheEndOfAGuessIsNotShown) {
    Stabilizer stabilizer(2, 0);

    Caption caption = stabilizer.update(guess("Okay, so.")).back();
    EXPECT_EQ(caption.fullText(), "Okay, so");

    caption = stabilizer.update(guess("Okay, so we're... going.")).back();
    EXPECT_EQ(caption.fullText(), "Okay, so we're going");
}

TEST(Stabilizer, ASentenceBecomesALineOnceGuessesAgreeThatItEnded) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("This is not a drill."));
    std::vector<Caption> captions = stabilizer.update(guess("This is not a drill. Do."));
    ASSERT_EQ(captions.size(), 1u);
    uint64_t firstLine = captions[0].id;

    captions = stabilizer.update(guess("This is not a drill. Do not ignore."));
    ASSERT_EQ(captions.size(), 2u);
    EXPECT_EQ(captions[0].id, firstLine);
    EXPECT_TRUE(captions[0].isFinal);
    EXPECT_EQ(captions[0].fullText(), "This is not a drill.");
    EXPECT_GT(captions[1].id, firstLine);
    EXPECT_FALSE(captions[1].isFinal);
    EXPECT_EQ(captions[1].fullText(), "Do not ignore");

    captions = stabilizer.update(finalText("This is not a drill. Do not ignore this."));
    ASSERT_EQ(captions.size(), 1u);
    EXPECT_EQ(captions[0].fullText(), "Do not ignore this.");
}

TEST(Stabilizer, APeriodInsideASentenceDoesNotEndTheLine) {
    for (const char* text : {"It was the age. of wisdom", "I went to Dr. Smith today"}) {
        Stabilizer stabilizer(2, 0);
        stabilizer.update(guess(text));

        std::vector<Caption> captions = stabilizer.update(guess(text));

        ASSERT_EQ(captions.size(), 1u) << text;
        EXPECT_FALSE(captions[0].isFinal) << text;
    }
}

TEST(Stabilizer, FinishedLinesAreNotRepeatedWhenTheEngineRevisesThem) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("We are going to the park. Then we eat"));
    stabilizer.update(guess("We are going to the park. Then we eat"));

    // One word fewer in the finished sentence.
    std::vector<Caption> captions =
        stabilizer.update(finalText("We're going to the park. Then we eat lunch."));

    ASSERT_EQ(captions.size(), 1u);
    EXPECT_EQ(captions[0].fullText(), "Then we eat lunch.");
}

TEST(Stabilizer, FinalTextIsSplitIntoSentencesButShortOnesStayTogether) {
    Stabilizer stabilizer(2, 0);

    std::vector<Caption> captions =
        stabilizer.update(finalText("Rule one. I try everything. Then we rank them."));

    ASSERT_EQ(captions.size(), 2u);
    EXPECT_EQ(captions[0].fullText(), "Rule one. I try everything.");
    EXPECT_EQ(captions[1].fullText(), "Then we rank them.");
}

TEST(Stabilizer, LongLinesPreferAClauseAfterTwelveWords) {
    Stabilizer stabilizer(2, 0);
    const std::string clause = "When we left, the rain had already stopped and the sun returned,";
    const std::string rest = "so we walked home.";
    const auto captions = stabilizer.update(finalText(clause + " " + rest));
    ASSERT_EQ(captions.size(), 2u);
    EXPECT_EQ(captions[0].fullText(), clause);
    EXPECT_EQ(captions[1].fullText(), rest);
}

TEST(Stabilizer, AnUnpunctuatedLineBreaksAfterSixteenWordsOnceConfirmed) {
    Stabilizer stabilizer(2, 0);
    const std::string line = "one two three four five six seven eight nine ten eleven twelve "
                             "thirteen fourteen fifteen sixteen";
    const std::string text = line + " seventeen eighteen";
    auto captions = stabilizer.update(guess(text));
    ASSERT_EQ(captions.size(), 1u);
    EXPECT_EQ(captions[0].fullText(), line);
    EXPECT_FALSE(captions[0].isFinal);

    captions = stabilizer.update(guess(text));
    ASSERT_EQ(captions.size(), 2u);
    EXPECT_TRUE(captions[0].isFinal);
    EXPECT_EQ(captions[0].stable, line);
    EXPECT_EQ(captions[1].fullText(), "seventeen eighteen");

    captions = stabilizer.update(finalText(text));
    ASSERT_EQ(captions.size(), 1u);
    EXPECT_EQ(captions[0].stable, "seventeen eighteen");
}

TEST(Stabilizer, WordsAfterASentenceEndWaitUntilItIsConfirmed) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("This is not a drill."));

    // "Do" would jump to the next line if it was shown now.
    Caption caption = stabilizer.update(guess("This is not a drill. Do")).back();
    EXPECT_EQ(caption.fullText(), "This is not a drill");

    // The next guess decides that the sentence goes on.
    caption = stabilizer.update(guess("This is not a drill do not ignore")).back();
    EXPECT_EQ(caption.fullText(), "This is not a drill do not ignore");
}

TEST(Stabilizer, WordsHeardTwiceAtACutAreShownOnce) {
    const auto textAfter = [](const std::string& before, const std::string& after, bool overlaps) {
        Stabilizer stabilizer(2, 0);
        stabilizer.update(Segment{.id = 1, .text = before, .isFinal = true});
        std::vector<Caption> captions = stabilizer.update(
            Segment{.id = 2, .text = after, .isFinal = false, .overlapsPrevious = overlaps}
        );
        return captions.empty() ? "" : captions.back().fullText();
    };

    EXPECT_EQ(textAfter("a threat to encryption.", "Encryption. Keeping it", true), "Keeping it");
    EXPECT_EQ(textAfter("relies on to protect.", "to protect internet", true), "internet");
    EXPECT_EQ(textAfter("started poking holes in", "10 holes in the", true), "the");
    EXPECT_EQ(textAfter("relies on to protect.", "to", true), ""); // the guess has just begun
    EXPECT_EQ(textAfter("the world is big.", "Then we go", true), "Then we go");
    // Really said twice, after a pause.
    EXPECT_EQ(textAfter("we made it.", "It is great", false), "It is great");
}

TEST(Stabilizer, WorksForChineseWithoutSpaces) {
    Stabilizer stabilizer(2, 0);
    stabilizer.update(guess("今天天气"));

    Caption caption = stabilizer.update(guess("今天天气很好")).back();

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
