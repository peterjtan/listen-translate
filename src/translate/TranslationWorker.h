#pragma once

// Translates captions on background threads, so slow network calls never delay the captions.
//
// - Finished lines are always translated (once).
// - Lines still being spoken are translated only if enabled, and at most once per
//   `partialDebounceMs`, which limits API calls (cost). Only their locked words are sent, not
//   the dimmed ones that may still change.
// - Several requests run at once, so new text never waits for an older request to finish.
//   A request that is already outdated (a newer one for its line was submitted) before it
//   starts is skipped, and a translation older than the one shown is never shown.
// - Each request includes the translation the line shows now, so the model keeps its wording
//   instead of rephrasing the line on every update (the main cause of translation flicker).
//   When the line got shorter because its last words moved to the next line, only the fixed
//   start (see below) is included: the model would keep the translation of those words too.
// - Models don't always keep it, and requests running at the same time start from different
//   wordings. So the first wording shown wins: once an answer is complete, the start of it is
//   fixed, and answers that change it are not shown, because the reader would have to start the
//   line again. Exceptions: speech recognition corrected the words it was made from, the answer
//   before it was already rejected for this, or it is the final answer for the line.
// - The translation streams in: the line grows as the pieces arrive. A newer request for a
//   line that already shows a translation starts from nothing, so its text replaces what is
//   shown only once it has caught up (or is complete). Otherwise every new request would
//   shrink the line to a few characters and grow it back.

#include "BlockingQueue.h"
#include "PipelineListener.h"
#include "Settings.h"
#include "Stabilizer.h"

#include <chrono>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

class Translator;

class TranslationWorker {
  public:
    TranslationWorker(
        std::unique_ptr<Translator> translator,
        const TranslationSettings& settings,
        const std::string& sourceLanguage,
        int pipelineId,
        PipelineListener& listener
    );

    // Stops the threads. Waits for requests in progress to finish (at most the HTTP timeout).
    ~TranslationWorker();

    // Decides whether this caption needs translating now and, if so, queues it.
    // Must always be called from the same thread (the pipeline thread).
    void submit(const Caption& caption);

  private:
    using Clock = std::chrono::steady_clock;

    struct Request {
        uint64_t captionId = 0;
        uint64_t requestNumber = 0;
        std::string text;
        bool isFinal = false;
        Clock::time_point submittedAt;
    };

    struct PreviousRequest {
        std::string text;
        Clock::time_point sentAt;
    };

    using Words = std::vector<std::string>;

    // The start of a translation that stays as it is while the caption starts with `sourceWords`.
    struct FixedStart {
        std::string text;
        Words sourceWords;
    };

    // What a line shows, which caption text it translates, and from which request it is.
    struct ShownTranslation {
        std::string text;
        std::string sourceText;
        uint64_t requestNumber = 0;
        std::vector<FixedStart> fixedStarts; // each one extends the one before it
        int rejectedAnswers = 0;             // in a row, for changing the fixed start
    };

    bool shouldTranslate(const Caption& caption, const std::string& textToTranslate) const;

    // Each worker thread's main loop.
    void run();
    bool isOutdated(const Request& request);
    void translate(const Request& request);
    // The longest fixed start that still applies to the caption `text` ("" if none).
    static std::string fixedStartFor(const ShownTranslation& shown, const std::string& text);
    // Fixes the start of the complete translation the line shows now.
    static void fixStart(ShownTranslation& shown);
    // Shows (the visible part of) `translation` for the request's line, if it should replace
    // what the line shows now. `complete` is true for the finished answer.
    void show(const Request& request, const std::string& translation, bool complete);

    std::unique_ptr<Translator> m_translator;
    TranslationSettings m_settings;
    std::string m_sourceLanguage;
    int m_pipelineId;
    PipelineListener& m_listener;

    // Only touched by the thread calling submit().
    std::map<uint64_t, PreviousRequest> m_previousRequests;
    uint64_t m_nextRequestNumber = 1;

    // Shared by all threads, guarded by m_mutex.
    std::mutex m_mutex;
    std::map<uint64_t, uint64_t> m_newestRequestNumbers;      // by caption id
    std::map<uint64_t, ShownTranslation> m_shownTranslations; // by caption id
    ErasureCounter m_erasure; // how much shown translation text was replaced (for the log)

    BlockingQueue<Request> m_queue;

    // Declared last so everything above exists before the threads start.
    std::vector<std::thread> m_threads;
};
