#pragma once

// Splits a caption line into words the caption window draws one by one, so each word can be
// clicked to look it up.

#include <string>
#include <vector>

namespace ui {

struct CaptionWordPiece {
    // The word as shown, punctuation included ("world,").
    std::string text;
    // What to look up ("world"); empty for pure punctuation, which can't be clicked.
    std::string lookup;
    // A space follows the word on screen.
    bool spaceAfter = false;
    // Part of the locked text (won't change any more).
    bool stable = false;

    bool operator==(const CaptionWordPiece& other) const = default;
};

// `stable` and `tentative` as in Caption. Chinese, Japanese and Korean characters each become a
// piece of their own (see splitIntoWords in Stabilizer.h).
std::vector<CaptionWordPiece> captionWords(const std::string& stable, const std::string& tentative);

// `word` without the punctuation around it: "(world," → "world", "don't" stays "don't".
std::string lookupForm(const std::string& word);

} // namespace ui
