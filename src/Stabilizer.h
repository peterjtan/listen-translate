#pragma once

// Keeps the in-progress caption from jumping around. docs/stabilizer.md explains it with diagrams
// and examples.
//
// The speech engine re-guesses the current sentence several times a second, and each guess can
// differ from the previous one. Showing every guess as-is makes the text flicker. This class
// decides which words are "locked" (shown as final-looking text), which are "tentative" (shown
// dimmed) and which are not shown yet.
//
// It combines three ideas. The second and third come from Google's work on stabilizing live
// translation ("Re-translation versus Streaming for Simultaneous Translation", Arivazhagan et
// al., 2020;
// https://research.google/blog/stabilizing-live-speech-translation-in-google-translate/):
//
// 1. Local agreement: words at the start of the sentence that the last N guesses all agree on
//    (N = requiredAgreements) become locked. Locked words normally only grow. If N guesses in
//    a row agree on a different word, the correction is accepted, so rewrites still happen,
//    but deliberately. Words are compared ignoring capitals and punctuation, which
//    the engine changes often and which matter little to the reader.
//
// 2. Masking ("mask-k"): the last few words of a guess are the most likely to change, because
//    they depend on audio that hasn't arrived yet (often they are half-heard words). They are
//    held back until the sentence is finished or later guesses confirm them.
//
// 3. Biasing towards what is shown: Google biases its decoder towards the text already on
//    screen. We can't change the engine, so we do the closest thing from the outside: words on
//    screen are only removed when a new guess contradicts them, not merely because a guess came
//    out shorter, and they keep their on-screen spelling when a guess differs only in capitals
//    or punctuation.
//
// When the engine says a segment is finished, its final text always wins.
//
// It also decides where caption lines end. The engine only ends a segment at a pause or after
// about 13 seconds, so one segment can hold several sentences. Each sentence becomes a line of
// its own as soon as the last N guesses agree that it ended and that another one follows. This
// uses the engine's guesses, not the text on screen, and never the punctuation at the end of a
// guess: the engine puts a period there even in the middle of a sentence. Until the sentence end
// is confirmed, the words after it are not shown, so they never jump from one line to the next.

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
    // `words` without the words at the start that the previous segment already ended with.
    Words withoutRepeatedStart(const Words& words) const;
    // The part of a guess that isn't in a finished line yet.
    Words wordsAfterFinishedLines(const Words& words) const;
    // Where the current line can end, if the last guesses agree on it.
    std::optional<size_t> confirmedLineEnd(const Words& latestGuess) const;
    Caption finishLine(const Words& line);
    std::vector<Caption> finalLines(Words words);
    void rememberGuess(const Words& guess);
    void updateLockedWords(const Words& latestGuess);
    size_t countWordsLastGuessesAgreeOn(size_t guessCount) const;
    Words chooseWordsToShow(const Words& latestGuess) const;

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
