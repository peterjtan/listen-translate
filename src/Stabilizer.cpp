#include "Stabilizer.h"

#include <algorithm>
#include <cctype>
#include <iterator>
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

// Sentences with fewer words than this share a line with the next one. Otherwise every "Okay."
// would push an older line off the screen.
constexpr size_t s_minWordsPerLine = 3;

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

// True if a sentence ends at `index` and another one follows. A lowercase word after the period
// means the sentence goes on ("It was the age. of wisdom").
bool isSentenceBreak(const Words& words, size_t index) {
    size_t next = nextRealWord(words, index);
    if (!endsSentence(words[index]) || next >= words.size()) {
        return false;
    }
    auto firstByte = static_cast<unsigned char>(words[next].front());
    bool sentenceGoesOn = firstByte < 0x80 && std::islower(firstByte);
    return !sentenceGoesOn;
}

// True if the words up to and including `index` should be a caption line of their own.
bool isLineEnd(const Words& words, size_t index) {
    auto lineEnd = words.begin() + static_cast<long>(index) + 1;
    auto spaces = std::count_if(words.begin(), lineEnd, isSpaceItem);
    size_t realWords = index + 1 - static_cast<size_t>(spaces);
    return realWords >= s_minWordsPerLine && isSentenceBreak(words, index);
}

// The words up to the first sentence end, or all of them if there is none.
Words upToFirstLineEnd(const Words& words) {
    for (size_t index = 0; index < words.size(); index++) {
        if (isLineEnd(words, index)) {
            return Words(words.begin(), words.begin() + static_cast<long>(index) + 1);
        }
    }
    return words;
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
    bool isNewSegment = m_currentSegmentId != segment.id;
    if (isNewSegment) {
        startNewSegment(segment);
    }

    Words words = wordsAfterFinishedLines(withoutRepeatedStart(splitIntoWords(segment.text)));
    if (segment.isFinal) {
        m_currentSegmentId.reset();
        return finalLines(words);
    }

    std::vector<Caption> captions;
    Words latestGuess = withoutGuessedPunctuation(std::move(words));
    rememberGuess(latestGuess);
    updateLockedWords(latestGuess);

    if (std::optional<size_t> lineEnd = confirmedLineEnd(latestGuess)) {
        auto afterLine = latestGuess.begin() + static_cast<long>(*lineEnd) + 1;
        captions.push_back(finishLine(Words(latestGuess.begin(), afterLine)));

        // The words after the sentence start the next line.
        auto nextLine =
            latestGuess.begin() + static_cast<long>(nextRealWord(latestGuess, *lineEnd));
        latestGuess.erase(latestGuess.begin(), nextLine);
        rememberGuess(latestGuess);
        updateLockedWords(latestGuess);
    }

    // If the guess contains another sentence end, it isn't confirmed yet. The words after it wait
    // for the next guess.
    m_shownWords = chooseWordsToShow(upToFirstLineEnd(latestGuess));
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

Stabilizer::Words Stabilizer::withoutRepeatedStart(const Words& words) const {
    if (m_wordsBeforeCut.empty()) {
        return words;
    }
    Words realWords = words;
    std::erase_if(realWords, isSpaceItem);

    // Compares the last `count` words before the cut with the words from `start` on. A guess that
    // has only just begun can be shorter; then all of it must match.
    const auto repeats = [&](size_t count, size_t start) {
        if (start >= realWords.size()) {
            return false;
        }
        size_t wordsToCompare = std::min(count, realWords.size() - start);
        return std::equal(
            realWords.begin() + static_cast<long>(start),
            realWords.begin() + static_cast<long>(start + wordsToCompare),
            m_wordsBeforeCut.end() - static_cast<long>(count),
            isSameWord
        );
    };

    size_t repeatedWords = 0;
    for (size_t count = m_wordsBeforeCut.size(); count > 0 && repeatedWords == 0; count--) {
        if (repeats(count, 0)) {
            repeatedWords = count;
        } else if (count >= 2 && realWords.size() > count && repeats(count, 1)) {
            // The first word was cut in half and heard wrong ("poking holes in" / "10 holes in").
            repeatedWords = count + 1;
        }
    }

    size_t firstKept = 0;
    for (size_t word = 0; word < repeatedWords && firstKept < words.size(); word++) {
        firstKept = nextRealWord(words, firstKept);
    }
    return Words(words.begin() + static_cast<long>(firstKept), words.end());
}

Stabilizer::Words Stabilizer::wordsAfterFinishedLines(const Words& words) const {
    if (m_finishedWords.empty()) {
        return words;
    }

    std::vector<size_t> realWords; // their positions in `words`
    for (size_t index = 0; index < words.size(); index++) {
        if (!isSpaceItem(words[index])) {
            realWords.push_back(index);
        }
    }

    // True if the last two finished words are the ones just before position `count`.
    const auto finishedLinesEndAt = [&](size_t count) {
        size_t wordsToCompare = std::min<size_t>(2, m_finishedWords.size());
        if (count < wordsToCompare || count > realWords.size()) {
            return false;
        }
        for (size_t back = 1; back <= wordsToCompare; back++) {
            const std::string& finished = m_finishedWords[m_finishedWords.size() - back];
            if (!isSameWord(words[realWords[count - back]], finished)) {
                return false;
            }
        }
        return true;
    };

    // The engine can still revise the finished part, adding or removing a few words, so look for
    // its end around the expected place too.
    size_t finishedCount = m_finishedWords.size();
    const size_t maxShift = 3;
    for (size_t shift = 0; shift <= maxShift; shift++) {
        if (finishedLinesEndAt(m_finishedWords.size() + shift)) {
            finishedCount = m_finishedWords.size() + shift;
            break;
        }
        if (m_finishedWords.size() > shift && finishedLinesEndAt(m_finishedWords.size() - shift)) {
            finishedCount = m_finishedWords.size() - shift;
            break;
        }
    }

    if (finishedCount >= realWords.size()) {
        return {};
    }
    return Words(words.begin() + static_cast<long>(realWords[finishedCount]), words.end());
}

std::optional<size_t> Stabilizer::confirmedLineEnd(const Words& latestGuess) const {
    if (m_recentGuesses.size() < m_requiredAgreements || !startsWith(latestGuess, m_lockedWords)) {
        return std::nullopt;
    }
    for (size_t index = 0; index < m_lockedWords.size(); index++) {
        // Locking ignores punctuation, so check that the guesses agree on the sentence end too.
        bool guessesAgree =
            std::all_of(m_recentGuesses.begin(), m_recentGuesses.end(), [&](const Words& guess) {
                return index < guess.size() && isLineEnd(guess, index);
            });
        if (guessesAgree) {
            return index;
        }
    }
    return std::nullopt;
}

Caption Stabilizer::finishLine(const Words& line) {
    std::copy_if(
        line.begin(),
        line.end(),
        std::back_inserter(m_finishedWords),
        [](const std::string& item) {
            return !isSpaceItem(item);
        }
    );
    Caption caption{
        .id = m_currentLineId,
        .stable = join(line.begin(), line.end()),
        .tentative = "",
        .isFinal = true,
    };
    startNewLine();
    return caption;
}

std::vector<Caption> Stabilizer::finalLines(Words words) {
    if (words.empty() && !m_shownWords.empty()) {
        // The final text has nothing beyond the finished lines: end the open line as it is.
        words = m_shownWords;
    }

    std::vector<Caption> captions;
    size_t index = 0;
    while (index < words.size()) {
        if (!isLineEnd(words, index)) {
            index++;
            continue;
        }
        auto afterLine = words.begin() + static_cast<long>(index) + 1;
        captions.push_back(finishLine(Words(words.begin(), afterLine)));
        words.erase(words.begin(), words.begin() + static_cast<long>(nextRealWord(words, index)));
        index = 0;
    }
    if (!words.empty()) {
        captions.push_back(finishLine(words));
    }
    return captions;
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
    // - Except the last word on screen: its punctuation was left out until more words followed
    //   (see withoutGuessedPunctuation), so now it gets the guess's.
    size_t sameAsShown = countMatchingLeadingWords(candidate, m_shownWords);
    bool lastShownWordIncluded = sameAsShown > 0 && sameAsShown == m_shownWords.size();
    if (lastShownWordIncluded) {
        sameAsShown--;
    }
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
