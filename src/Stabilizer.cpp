#include "Stabilizer.h"

#include <algorithm>
#include <cctype>
#include <utf8.h>

namespace {

using Words = std::vector<std::string>;

// True for characters of scripts that are written without spaces between words.
bool isCjkCharacter(uint32_t codePoint) {
    return (codePoint >= 0x3040 && codePoint <= 0x30FF)       // Japanese kana
           || (codePoint >= 0x3400 && codePoint <= 0x4DBF)    // CJK extension A
           || (codePoint >= 0x4E00 && codePoint <= 0x9FFF)    // CJK unified ideographs
           || (codePoint >= 0xAC00 && codePoint <= 0xD7AF)    // Korean syllables
           || (codePoint >= 0xF900 && codePoint <= 0xFAFF)    // CJK compatibility ideographs
           || (codePoint >= 0x20000 && codePoint <= 0x2FFFF); // CJK extensions B and later
}

bool isSpace(uint32_t codePoint) {
    return codePoint == ' ' || codePoint == '\t' || codePoint == '\n' || codePoint == 0x3000;
}

// splitIntoWords() keeps spaces as items of their own; this tells them apart from real words.
bool isSpaceItem(const std::string& item) {
    auto position = item.begin();
    return position != item.end() && isSpace(utf8::next(position, item.end()));
}

// The word without capitals and punctuation: "There's," and "theres" both become "theres".
// The engine often changes only these between guesses ("ever," / "ever"); comparing words this
// way keeps such changes from counting as disagreement. Non-ASCII letters are kept as they are.
std::string normalized(const std::string& word) {
    std::string result;
    for (char character : word) {
        auto byte = static_cast<unsigned char>(character);
        bool isAsciiPunctuation = byte < 0x80 && std::ispunct(byte);
        if (!isAsciiPunctuation) {
            result += static_cast<char>(byte < 0x80 ? std::tolower(byte) : byte);
        }
    }
    return result;
}

// Counts how many words at the start of both lists are the same (see isSameWord).
size_t countMatchingLeadingWords(const Words& first, const Words& second) {
    size_t count = 0;
    while (count < first.size() && count < second.size() &&
           isSameWord(first[count], second[count])) {
        count++;
    }
    return count;
}

bool startsWith(const Words& words, const Words& prefix) {
    return countMatchingLeadingWords(words, prefix) == prefix.size();
}

// Removes the last `count` real words, and the spaces around them, from the end of `words`.
void dropLastWordsFrom(Words& words, size_t count) {
    auto dropTrailingSpaces = [&]() {
        while (!words.empty() && isSpaceItem(words.back())) {
            words.pop_back();
        }
    };

    dropTrailingSpaces();
    for (size_t dropped = 0; dropped < count && !words.empty(); dropped++) {
        words.pop_back();
        dropTrailingSpaces();
    }
}

std::string join(Words::const_iterator begin, Words::const_iterator end) {
    std::string text;
    for (auto word = begin; word != end; word++) {
        text += *word;
    }
    return text;
}

Words realWordsOf(const std::string& text) {
    Words words = splitIntoWords(text);
    std::erase_if(words, isSpaceItem);
    return words;
}

// Counts the words at the start of both lists that are exactly identical (for measuring).
size_t countIdenticalLeadingWords(const Words& first, const Words& second) {
    size_t count = 0;
    while (count < first.size() && count < second.size() && first[count] == second[count]) {
        count++;
    }
    return count;
}

} // namespace

std::string Caption::fullText() const {
    return stable + tentative;
}

// ----- Stabilizer -----

Stabilizer::Stabilizer(int requiredAgreements, int heldBackWords) :
    m_requiredAgreements(std::max(requiredAgreements, 1)),
    m_heldBackWords(std::max(heldBackWords, 0)) {
}

Caption Stabilizer::update(const Segment& segment) {
    bool isNewSegment = m_currentSegmentId != segment.id;
    if (isNewSegment) {
        startNewSegment(segment.id);
    }

    if (segment.isFinal) {
        // The engine is done with this sentence: show its final text, no questions asked.
        m_currentSegmentId.reset();
        return Caption{
            .id = segment.id,
            .stable = segment.text,
            .tentative = "",
            .isFinal = true,
        };
    }

    Words latestGuess = splitIntoWords(segment.text);
    rememberGuess(latestGuess);
    updateLockedWords(latestGuess);
    m_shownWords = chooseWordsToShow(latestGuess);

    // chooseWordsToShow() always starts with the locked words; the rest is tentative.
    auto tentativeStart = m_shownWords.begin() + static_cast<long>(m_lockedWords.size());
    return Caption{
        .id = segment.id,
        .stable = join(m_shownWords.begin(), tentativeStart),
        .tentative = join(tentativeStart, m_shownWords.end()),
        .isFinal = false,
    };
}

void Stabilizer::startNewSegment(uint64_t segmentId) {
    m_currentSegmentId = segmentId;
    m_recentGuesses.clear();
    m_lockedWords.clear();
    m_shownWords.clear();
}

void Stabilizer::rememberGuess(const Words& guess) {
    m_recentGuesses.push_back(guess);
    while (m_recentGuesses.size() > m_requiredAgreements) {
        m_recentGuesses.pop_front();
    }
}

void Stabilizer::updateLockedWords(const Words& latestGuess) {
    size_t lockedCount = m_lockedWords.size();
    size_t wordsMatchingLocked = countMatchingLeadingWords(latestGuess, m_lockedWords);
    bool latestGuessKeepsLockedWords = wordsMatchingLocked == lockedCount;

    if (latestGuessKeepsLockedWords) {
        // Lock more words once the last N guesses agree on more than is locked.
        size_t agreed = countWordsLastGuessesAgreeOn(m_requiredAgreements);
        if (agreed > lockedCount) {
            m_lockedWords.assign(latestGuess.begin(), latestGuess.begin() + agreed);
        }
        return;
    }

    // The latest guess contradicts a locked word. Accept the correction only if the last N
    // guesses agree on the replacement word itself; if they merely disagree among themselves,
    // keep the locked words rather than cutting them short.
    size_t agreed = countWordsLastGuessesAgreeOn(m_requiredAgreements);
    bool guessesAgreeOnReplacement = agreed > wordsMatchingLocked;
    if (guessesAgreeOnReplacement) {
        m_lockedWords.assign(latestGuess.begin(), latestGuess.begin() + agreed);
    }
}

size_t Stabilizer::countWordsLastGuessesAgreeOn(size_t guessCount) const {
    if (m_recentGuesses.size() < guessCount) {
        return 0;
    }
    auto first = m_recentGuesses.end() - static_cast<long>(guessCount);
    size_t agreedWordCount = first->size();
    for (auto guess = first + 1; guess != m_recentGuesses.end(); guess++) {
        agreedWordCount = std::min(agreedWordCount, countMatchingLeadingWords(*first, *guess));
    }
    return agreedWordCount;
}

Stabilizer::Words Stabilizer::chooseWordsToShow(const Words& latestGuess) const {
    // Locked words are always shown. If the guess contradicts them (a one-off flicker), show
    // nothing else from it.
    Words candidate = m_lockedWords;

    if (startsWith(latestGuess, m_lockedWords)) {
        // Masking: hold back the last few words of the guess. Words that are already locked
        // are never held back: later guesses have confirmed them.
        Words masked = latestGuess;
        dropLastWordsFrom(masked, m_heldBackWords);
        if (masked.size() > candidate.size()) {
            candidate = std::move(masked);
        }
    }

    // Biasing towards what is on screen:
    // - If everything we would show is already on screen, keep the screen as it is. The guess
    //   merely came out shorter; that is no reason to erase words the reader may have read.
    // - Words on screen that the guess only spells differently ("ever," / "ever") keep the
    //   form on screen, so they don't flicker. The final text decides in the end.
    bool alreadyShown = startsWith(m_shownWords, candidate);
    if (alreadyShown) {
        return m_shownWords;
    }
    size_t sameAsShown = countMatchingLeadingWords(candidate, m_shownWords);
    std::copy_n(m_shownWords.begin(), sameAsShown, candidate.begin());
    return candidate;
}

// ----- Free functions -----

bool isSameWord(const std::string& first, const std::string& second) {
    return first == second || normalized(first) == normalized(second);
}

std::vector<std::string> splitIntoWords(const std::string& text) {
    enum class Kind { None, Word, Space };

    std::vector<std::string> words;
    std::string currentWord;
    Kind currentKind = Kind::None;

    auto finishCurrentWord = [&]() {
        if (!currentWord.empty()) {
            words.push_back(currentWord);
            currentWord.clear();
        }
        currentKind = Kind::None;
    };

    auto position = text.begin();
    while (position != text.end()) {
        auto characterStart = position;
        uint32_t codePoint = utf8::next(position, text.end()); // advances `position`
        std::string character(characterStart, position);

        if (isCjkCharacter(codePoint)) {
            // Each CJK character is a word on its own.
            finishCurrentWord();
            words.push_back(character);
            continue;
        }

        Kind kind = isSpace(codePoint) ? Kind::Space : Kind::Word;
        if (kind != currentKind) {
            finishCurrentWord();
            currentKind = kind;
        }
        currentWord += character;
    }
    finishCurrentWord();
    return words;
}

// ----- ErasureCounter -----

void ErasureCounter::recordShownText(uint64_t segmentId, const std::string& text, bool isFinal) {
    Words words = realWordsOf(text);

    // Words shown before that are not at the same place in the new text count as erased.
    Words& previousWords = m_shownWords[segmentId];
    size_t keptWords = countIdenticalLeadingWords(previousWords, words);
    m_erasedWords += previousWords.size() - keptWords;
    previousWords = words;

    if (isFinal) {
        m_finalWords += words.size();
        m_shownWords.erase(segmentId);
    }
}

size_t ErasureCounter::erasedWords() const {
    return m_erasedWords;
}

size_t ErasureCounter::finalWords() const {
    return m_finalWords;
}

double ErasureCounter::erasure() const {
    if (m_finalWords == 0) {
        return 0.0;
    }
    return static_cast<double>(m_erasedWords) / static_cast<double>(m_finalWords);
}
