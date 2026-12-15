#include "Stabilizer.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <utf8.h>
#include <utility>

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

// Sentences with fewer words than this share a line with the next one. Otherwise every "Okay."
// would push an older line off the screen.
constexpr size_t s_minWordsPerLine = 3;
constexpr size_t s_preferClauseAfter = 12;
constexpr size_t s_maxWordsPerLine = 16;

// How many words the engine can hear twice when it cuts continuous speech (about half a second).
constexpr size_t s_maxRepeatedWords = 3;

bool endsWithAnyOf(const std::string& word, const std::vector<std::string>& endings) {
    return std::any_of(endings.begin(), endings.end(), [&](const std::string& ending) {
        return word.ends_with(ending);
    });
}

// True for words whose period doesn't end a sentence: "Dr.", "U.S.", "J.".
bool isAbbreviation(const std::string& word) {
    static const std::vector<std::string> s_titles = {"Mr.", "Mrs.", "Ms.", "Dr.", "St.", "vs."};
    bool isTitle = std::find(s_titles.begin(), s_titles.end(), word) != s_titles.end();
    bool endsWithSingleLetter = word.size() >= 2 && word.back() == '.' &&
                                std::isupper(static_cast<unsigned char>(word[word.size() - 2])) &&
                                (word.size() == 2 || word[word.size() - 3] == '.');
    return isTitle || endsWithSingleLetter;
}

bool endsSentence(const std::string& word) {
    static const std::vector<std::string> s_sentenceEnds = {".", "?", "!", "。", "？", "！"};
    // The engine writes "..." where the speaker hesitates, not where a sentence ends.
    return endsWithAnyOf(word, s_sentenceEnds) && !word.ends_with("...") && !isAbbreviation(word);
}

// The index of the first real word after `index`, or words.size() if there is none.
size_t nextRealWord(const Words& words, size_t index) {
    size_t next = index + 1;
    while (next < words.size() && isSpaceItem(words[next])) {
        next++;
    }
    return next;
}

// Prefer sentence endings. In long sentences, use a clause boundary or the word limit.
std::optional<size_t> firstLineEnd(const Words& words) {
    static const std::vector<std::string> s_clauseEnds = {",", ";", ":", "，", "；", "："};
    size_t count = 0;
    for (size_t index = 0; index < words.size(); ++index) {
        const auto& word = words[index];
        if (isSpaceItem(word)) {
            continue;
        }
        ++count;
        const size_t next = nextRealWord(words, index);
        if (next == words.size()) {
            break;
        }
        if (count >= s_maxWordsPerLine) {
            return index;
        }
        if (count >= s_preferClauseAfter && endsWithAnyOf(word, s_clauseEnds)) {
            return index;
        }
        if (count >= s_minWordsPerLine && endsSentence(word)) {
            // A lowercase continuation can follow a spurious period ("the age. of wisdom").
            const auto firstByte = static_cast<unsigned char>(words[next].front());
            if (firstByte >= 0x80 || !std::islower(firstByte)) {
                return index;
            }
        }
    }
    return std::nullopt;
}

// Removes punctuation the engine makes up while a sentence is still being spoken: it ends most
// unfinished guesses with a period, and writes "..." at pauses. On screen it looks wrong
// ("Okay, so. we're going"), and the translator takes it for the end of a sentence.
Words withoutGuessedPunctuation(Words guess) {
    static const std::vector<std::string> s_marks = {".", ",", "?", "!", "。", "，", "？", "！"};

    for (std::string& word : guess) {
        if (word.size() > 3 && word.ends_with("...")) {
            word.resize(word.size() - 3);
        }
    }

    dropLastWordsFrom(guess, 0); // only trailing spaces
    if (guess.empty()) {
        return guess;
    }
    std::string& lastWord = guess.back();
    while (!isAbbreviation(lastWord) && endsWithAnyOf(lastWord, s_marks)) {
        // Remove one character, which can be several bytes long.
        auto lastCharacter = lastWord.end();
        utf8::prior(lastCharacter, lastWord.begin());
        lastWord.erase(lastCharacter, lastWord.end());
    }
    if (lastWord.empty()) {
        dropLastWordsFrom(guess, 1);
    }
    return guess;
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

std::vector<Caption> Stabilizer::update(const Segment& segment) {
    if (m_currentSegmentId != segment.id) {
        startNewSegment(segment);
    }

    Words words = splitIntoWords(segment.text);
    removeRepeatedStart(words);
    removeFinishedLines(words);
    if (segment.isFinal) {
        m_currentSegmentId.reset();
        return finalLines(std::move(words));
    }

    std::vector<Caption> captions;
    Words guess = withoutGuessedPunctuation(std::move(words));
    updateLockedWords(guess);
    if (auto end = confirmedLineEnd(guess)) {
        captions.push_back(finishLine(guess, *end));
        updateLockedWords(guess);
    }

    // Keep the full guess in the history, but hide words after an unconfirmed break.
    if (auto end = firstLineEnd(guess)) {
        guess.resize(*end + 1);
    }
    m_shownWords = chooseWordsToShow(std::move(guess));
    if (m_shownWords.empty()) {
        return captions;
    }

    // chooseWordsToShow() always starts with the locked words; the rest is tentative.
    auto tentativeStart = m_shownWords.begin() + static_cast<long>(m_lockedWords.size());
    captions.push_back(
        Caption{
            .id = m_currentLineId,
            .stable = join(m_shownWords.begin(), tentativeStart),
            .tentative = join(tentativeStart, m_shownWords.end()),
            .isFinal = false,
        }
    );
    return captions;
}

void Stabilizer::startNewSegment(const Segment& segment) {
    m_currentSegmentId = segment.id;
    m_wordsBeforeCut.clear();
    if (segment.overlapsPrevious) {
        size_t count = std::min(m_finishedWords.size(), s_maxRepeatedWords);
        m_wordsBeforeCut.assign(
            m_finishedWords.end() - static_cast<long>(count),
            m_finishedWords.end()
        );
    }
    m_finishedWords.clear();
    startNewLine();
}

void Stabilizer::startNewLine() {
    m_currentLineId++;
    m_recentGuesses.clear();
    m_lockedWords.clear();
    m_shownWords.clear();
}

size_t Stabilizer::repeatedWordCount(const Words& guess) const {
    if (guess.empty()) {
        return 0;
    }
    // Try the longest overlap first. A short guess can repeat just the beginning
    // of the overlap, so compare only the words we have heard so far.
    for (size_t count = m_wordsBeforeCut.size(); count > 0; --count) {
        const auto previous = m_wordsBeforeCut.end() - count;
        const size_t available = std::min(count, guess.size());
        if (std::equal(guess.begin(), guess.begin() + available, previous, isSameWord)) {
            return count;
        }

        // A cut can garble the first word ("poking holes in" becomes "10 holes in").
        // Skip it only if at least two complete words after it match.
        if (count >= 2 && guess.size() > count) {
            const auto afterFragment = guess.begin() + 1;
            if (std::equal(afterFragment, afterFragment + count, previous, isSameWord)) {
                return count + 1;
            }
        }
    }
    return 0;
}

void Stabilizer::removeRepeatedStart(Words& words) const {
    if (m_wordsBeforeCut.empty()) {
        return;
    }
    Words guess = words;
    std::erase_if(guess, isSpaceItem);
    const size_t repeated = repeatedWordCount(guess);
    size_t firstKept = 0;
    for (size_t word = 0; word < repeated && firstKept < words.size(); ++word) {
        firstKept = nextRealWord(words, firstKept);
    }
    words.erase(words.begin(), words.begin() + firstKept);
}

size_t Stabilizer::finishedWordCount(
    const Words& words,
    const std::vector<size_t>& positions
) const {
    // The engine may have inserted or dropped words in a sentence we already finished.
    // Find its last two words near the expected boundary, trying closer matches first.
    const auto expected = std::ssize(m_finishedWords);
    const auto matchesEnd = [&](auto end) {
        if (end < 1 || end > std::ssize(positions)) {
            return false;
        }
        if (!isSameWord(words[positions[end - 1]], m_finishedWords.back())) {
            return false;
        }
        if (expected == 1) {
            return true;
        }
        return end >= 2 && isSameWord(words[positions[end - 2]], m_finishedWords[expected - 2]);
    };

    for (int offset : {0, 1, -1, 2, -2, 3, -3}) {
        if (matchesEnd(expected + offset)) {
            return static_cast<size_t>(expected + offset);
        }
    }
    return m_finishedWords.size();
}

void Stabilizer::removeFinishedLines(Words& words) const {
    if (m_finishedWords.empty()) {
        return;
    }

    // Match real words, then use their original positions to preserve spacing.
    std::vector<size_t> positions;
    for (size_t index = 0; index < words.size(); ++index) {
        if (!isSpaceItem(words[index])) {
            positions.push_back(index);
        }
    }
    const size_t finished = finishedWordCount(words, positions);
    if (finished >= positions.size()) {
        words.clear();
        return;
    }
    words.erase(words.begin(), words.begin() + positions[finished]);
}

std::optional<size_t> Stabilizer::confirmedLineEnd(const Words& latestGuess) const {
    if (m_recentGuesses.size() < m_requiredAgreements || !startsWith(latestGuess, m_lockedWords)) {
        return std::nullopt;
    }
    const auto end = firstLineEnd(latestGuess);
    if (!end || *end >= m_lockedWords.size()) {
        return std::nullopt;
    }
    // Word agreement ignores punctuation. Confirm the break separately.
    for (const auto& guess : m_recentGuesses) {
        if (firstLineEnd(guess) != end) {
            return std::nullopt;
        }
    }
    return end;
}

Caption Stabilizer::finishLine(Words& words, size_t end) {
    const auto afterLine = words.begin() + end + 1;
    Caption caption{
        .id = m_currentLineId,
        .stable = join(words.begin(), afterLine),
        .isFinal = true,
    };

    // Later guesses repeat the whole segment. Remember where this line ended.
    for (auto word = words.begin(); word != afterLine; ++word) {
        if (!isSpaceItem(*word)) {
            m_finishedWords.push_back(*word);
        }
    }
    words.erase(words.begin(), words.begin() + nextRealWord(words, end));
    startNewLine();
    return caption;
}

std::vector<Caption> Stabilizer::finalLines(Words words) {
    if (words.empty()) {
        // The engine sometimes ends a segment by repeating only the finished lines.
        words = m_shownWords;
    }

    std::vector<Caption> captions;
    while (!words.empty()) {
        const size_t end = firstLineEnd(words).value_or(words.size() - 1);
        captions.push_back(finishLine(words, end));
    }
    return captions;
}

void Stabilizer::updateLockedWords(const Words& guess) {
    m_recentGuesses.push_back(guess);
    if (m_recentGuesses.size() < m_requiredAgreements) {
        return;
    }
    if (m_recentGuesses.size() > m_requiredAgreements) {
        m_recentGuesses.pop_front();
    }

    // Extend the locked text or correct it only when the guesses agree past the
    // first difference. A shorter guess alone cannot erase a locked word.
    const size_t matching = countMatchingLeadingWords(guess, m_lockedWords);
    size_t agreed = agreedPrefixLength();
    // A long guess can already contain words for the next line.
    if (auto end = firstLineEnd(guess)) {
        agreed = std::min(agreed, *end + 1);
    }
    if (agreed > matching) {
        m_lockedWords.assign(guess.begin(), guess.begin() + agreed);
    }
}

size_t Stabilizer::agreedPrefixLength() const {
    const Words& first = m_recentGuesses.front();
    size_t length = first.size();
    for (size_t i = 1; i < m_recentGuesses.size(); ++i) {
        length = std::min(length, countMatchingLeadingWords(first, m_recentGuesses[i]));
    }
    return length;
}

Stabilizer::Words Stabilizer::chooseWordsToShow(Words candidate) const {
    // Hold back uncertain words, always keeping the locked prefix.
    dropLastWordsFrom(candidate, m_heldBackWords);
    if (candidate.size() <= m_lockedWords.size() || !startsWith(candidate, m_lockedWords)) {
        candidate = m_lockedWords;
    }

    size_t matching = countMatchingLeadingWords(candidate, m_shownWords);
    if (matching == candidate.size()) {
        return m_shownWords;
    }

    // Preserve spelling already on screen. When the line grows, let the previous
    // last word gain punctuation that was hidden while it was at the end.
    if (matching > 0 && matching == m_shownWords.size()) {
        --matching;
    }
    std::copy_n(m_shownWords.begin(), matching, candidate.begin());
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
