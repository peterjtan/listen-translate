#include "ui/CaptionBoard.h"

#include <gtest/gtest.h>

namespace {

Caption caption(uint64_t id, const std::string& stable, bool isFinal = false) {
    return Caption{
        .id = id,
        .stable = stable,
        .tentative = "",
        .isFinal = isFinal,
    };
}

} // namespace

using ui::CaptionBoard;
using ui::DisplayLine;

TEST(CaptionBoard, UpdatesTheSameLineForTheSameCaption) {
    CaptionBoard board(2);

    board.applyCaption(caption(1, "hello"));
    board.applyCaption(caption(1, "hello world"));

    std::vector<DisplayLine> lines = board.displayLines();
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].stable, "hello world");
}

TEST(CaptionBoard, KeepsOnlyTheNewestLines) {
    CaptionBoard board(2);

    board.applyCaption(caption(1, "first", true));
    board.applyCaption(caption(2, "second", true));
    board.applyCaption(caption(3, "third"));

    std::vector<DisplayLine> lines = board.displayLines();
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0].stable, "second");
    EXPECT_EQ(lines[1].stable, "third");
}

TEST(CaptionBoard, IgnoresTranslationsThatArriveOutOfOrder) {
    CaptionBoard board(2);
    board.applyCaption(caption(1, "hello world"));

    board.applyTranslation(1, 2, "newer translation");
    board.applyTranslation(1, 1, "older translation");

    EXPECT_EQ(board.displayLines()[0].translation, "newer translation");
}

TEST(CaptionBoard, AppliesSuccessiveUpdatesFromTheSameTranslationRequest) {
    CaptionBoard board(2);
    board.applyCaption(caption(1, "hello world", true));

    board.applyTranslation(1, 2, "bonjour");
    EXPECT_EQ(board.displayLines()[0].translation, "bonjour");

    board.applyTranslation(1, 2, "bonjour le monde");
    board.applyTranslation(1, 1, "older translation");
    EXPECT_EQ(board.displayLines()[0].translation, "bonjour le monde");
}

TEST(CaptionBoard, IgnoresTranslationsForLinesThatScrolledAway) {
    CaptionBoard board(1);
    board.applyCaption(caption(1, "old line", true));
    board.applyCaption(caption(2, "new line"));

    board.applyTranslation(1, 1, "translation of old line");

    std::vector<DisplayLine> lines = board.displayLines();
    ASSERT_EQ(lines.size(), 1u);
    EXPECT_EQ(lines[0].translation, "");
}
