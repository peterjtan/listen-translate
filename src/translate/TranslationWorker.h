#pragma once

// Translates captions on background threads, so slow network calls never delay the captions.
//
// - Finished lines are always translated (once).
// - Lines still being spoken are translated only if enabled, and at most once per
//   `partialDebounceMs`, which limits API calls (cost).
// - Several requests run at once, so new text never waits for an older request to finish.
//   A request that is already outdated (a newer one for its line was submitted) before it
//   starts is skipped, and a translation older than the one shown is never shown.
// - Each request includes the translation the line shows now, so the model keeps its wording
//   instead of rephrasing the line on every update (the main cause of translation flicker).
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

    // What a line shows, and from which request.
    struct ShownTranslation {
        std::string text;
        uint64_t requestNumber = 0;
    };

    bool shouldTranslate(const Caption& caption, const std::string& textToTranslate) const;

    // Each worker thread's main loop.
    void run();
    bool isOutdated(const Request& request);
    void translate(const Request& request);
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
