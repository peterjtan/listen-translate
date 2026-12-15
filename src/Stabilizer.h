#pragma once

// Each recognition guess updates the current caption. Repeated guesses lock words,
// confirm corrections and decide where to split sentences. The engine's final text wins.
// See docs/stabilizer.md for the rules, examples and measurements.

#include "asr/SpeechRecognizer.h"

#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

// What the UI shows for one caption line, usually a sentence.
struct Caption {
    // Stays the same while the line changes, so the UI can update it. Newer lines have higher
    // ids. (Not the Segment's id: one segment can become several lines.)
    uint64_t id = 0;

    // Words that are not expected to change any more.
    std::string stable;

    // Words after `stable` that may still be corrected.
    std::string tentative;

    // True when this line will not change any more.
    bool isFinal = false;

    std::string fullText() const;
};

class Stabilizer {
  public:
    // `requiredAgreements`: how many guesses in a row must agree before words are locked.
    // `heldBackWords`: how many words at the end of an unfinished guess are not shown.
    Stabilizer(int requiredAgreements, int heldBackWords);

    // Takes the engine's latest guess for a segment and returns the lines that changed, oldest
    // first: any that are now finished, then the one still being spoken.
    std::vector<Caption> update(const Segment& segment);

  private:
    using Words = std::vector<std::string>;

    void startNewSegment(const Segment& segment);
    void startNewLine();
    size_t repeatedWordCount(const Words& guess) const;
    void removeRepeatedStart(Words& words) const;
    size_t finishedWordCount(const Words& words, const std::vector<size_t>& positions) const;
    void removeFinishedLines(Words& words) const;
    // Where the current line can end, if the last guesses agree on it.
    std::optional<size_t> confirmedLineEnd(const Words& latestGuess) const;
    // Consume the line through end (inclusive), leaving the next sentence in words.
    Caption finishLine(Words& words, size_t end);
    std::vector<Caption> finalLines(Words words);
    void updateLockedWords(const Words& guess);
    size_t agreedPrefixLength() const;
    Words chooseWordsToShow(Words candidate) const;

    // How many consecutive guesses must agree before words are locked.
    size_t m_requiredAgreements;

    // How many words at the end of each unfinished guess are held back.
    size_t m_heldBackWords;

    // The segment we are currently tracking.
    std::optional<uint64_t> m_currentSegmentId;

    // The words of this segment that are in finished lines, without spaces.
    Words m_finishedWords;

    // The last words of the previous segment if this one can repeat them, otherwise empty.
    Words m_wordsBeforeCut;

    uint64_t m_currentLineId = 0;

    // The most recent guesses for the current line, oldest first, each split into words.
    std::deque<Words> m_recentGuesses;

    // Words at the start of the line that we have locked.
    Words m_lockedWords;

    // Everything currently on screen for this line (locked words first).
    Words m_shownWords;
};

// Splits text into words. Spaces between words are kept as their own items, so joining the
// result gives back the original text. Chinese/Japanese/Korean characters (which are written
// without spaces) each count as one word.
std::vector<std::string> splitIntoWords(const std::string& text);

// True if two words differ at most in capitals and punctuation ("There's," / "theres").
bool isSameWord(const std::string& first, const std::string& second);

// Measures flicker the way Google's research does: "erasure" is the number of words that were
// shown and then erased, per word of the final text. 0 means text only ever grew; Google aims
// for less than 0.2 (fewer than 2 words erased for every 10 shown).
class ErasureCounter {
  public:
    // Call with every text shown for a sentence, in order. A new `segmentId` starts a new
    // sentence. Call with the final text too: its words count as the sentence's final words.
    void recordShownText(uint64_t segmentId, const std::string& text, bool isFinal);

    size_t erasedWords() const;
    size_t finalWords() const;

    // erasedWords / finalWords (0 if no sentence has finished yet).
    double erasure() const;

  private:
    // The words last shown for each unfinished sentence.
    std::map<uint64_t, std::vector<std::string>> m_shownWords;
    size_t m_erasedWords = 0;
    size_t m_finalWords = 0;
};
