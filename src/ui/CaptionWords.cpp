#include "ui/CaptionWords.h"

#include "Stabilizer.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <utf8.h>

namespace ui {

namespace {

bool isPunctuation(uint32_t codePoint) {
    if (codePoint < 0x80) {
        return std::ispunct(static_cast<int>(codePoint)) != 0;
    }
    return (codePoint >= 0x2010 && codePoint <= 0x205E)    // dashes, quotes, ellipsis, ...
           || (codePoint >= 0x3000 && codePoint <= 0x303F) // CJK punctuation: 、。「」
           || (codePoint >= 0xFF01 && codePoint <= 0xFF0F) // full-width ！＂＃ ... ／
           || (codePoint >= 0xFF1A && codePoint <= 0xFF20) // full-width ：；＜＝＞？＠
           || codePoint == 0x00A1 || codePoint == 0x00AB || codePoint == 0x00BB ||
           codePoint == 0x00BF; // ¡ « » ¿
}

// splitIntoWords() keeps runs of spaces as pieces of their own.
bool isSpacePiece(const std::string& piece) {
    if (piece == "　") { // ideographic space
        return true;
    }
    return !piece.empty() && std::all_of(piece.begin(), piece.end(), [](char character) {
        return character == ' ' || character == '\t' || character == '\n';
    });
}

} // namespace

std::string lookupForm(const std::string& word) {
    std::vector<uint32_t> codePoints;
    utf8::utf8to32(word.begin(), word.end(), std::back_inserter(codePoints));

    auto first = std::find_if_not(codePoints.begin(), codePoints.end(), isPunctuation);
    auto last = std::find_if_not(codePoints.rbegin(), codePoints.rend(), isPunctuation).base();
    if (first >= last) {
        return "";
    }
    std::string result;
    utf8::utf32to8(first, last, std::back_inserter(result));
    return result;
}

std::vector<CaptionWordPiece> captionWords(
    const std::string& stable,
    const std::string& tentative
) {
    std::vector<CaptionWordPiece> pieces;
    size_t offset = 0; // where the current piece starts in stable + tentative
    for (const std::string& piece : splitIntoWords(stable + tentative)) {
        size_t start = offset;
        offset += piece.size();
        if (isSpacePiece(piece)) {
            if (!pieces.empty()) {
                pieces.back().spaceAfter = true;
            }
            continue;
        }
        pieces.push_back(
            CaptionWordPiece{
                .text = piece,
                .lookup = lookupForm(piece),
                .stable = start + piece.size() <= stable.size(),
            }
        );
    }
    return pieces;
}

} // namespace ui
