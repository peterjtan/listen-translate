#pragma once

// The pipeline queues captions in submit(). Worker threads take requests from the queue
// and stream the answers to the listener. Requests for the same line can run concurrently.

#include "BlockingQueue.h"
#include "PipelineListener.h"
#include "Settings.h"
#include "Stabilizer.h"
#include "translate/Translator.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

class TranslationWorker {
  public:
    TranslationWorker(
        std::unique_ptr<Translator> translator,
        const TranslationSettings& settings,
        const std::string& sourceLanguage,
        int pipelineId,
        PipelineListener& listener
    );

    // Stops the threads and waits for requests in progress to finish.
    ~TranslationWorker();

    // Decides whether this caption needs translating now and, if so, queues it.
    // Must always be called from the same thread (the pipeline thread).
    void submit(const Caption& caption);

  private:
    using Clock = std::chrono::steady_clock;

    struct LineState {
        // Only submit() needs the previous caption for debouncing.
        std::string lastQueuedText;
        Clock::time_point lastQueuedAt;

        // Guarded by m_mutex. An in-flight request can still update the line until a
        // newer answer reaches the screen.
        uint64_t latestQueuedRequest = 0;
        uint64_t shownRequest = 0;
        Translator::CaptionContext shown;
    };

    struct Request {
        uint64_t captionId;
        uint64_t requestNumber;
        std::string text;
        bool isFinal;
        Clock::time_point queuedAt;
        std::shared_ptr<LineState> line;
        std::vector<std::string> previousCaptions;
    };

    void run();
    bool hasNewerRequest(const Request& request);
    void translate(const Request& request);
    void updateTranslation(
        const Request& request,
        std::string_view answer,
        std::optional<uint64_t> streamBase = std::nullopt
    );

    std::unique_ptr<Translator> m_translator;
    TranslationSettings m_settings;
    std::string m_sourceLanguage;
    int m_pipelineId;
    PipelineListener& m_listener;

    // Only submit() uses the map. Each queued or running request keeps its line alive.
    std::map<uint64_t, std::shared_ptr<LineState>> m_openLines;
    std::vector<std::string> m_recentCaptions; // Only submit() updates the history.
    uint64_t m_nextRequestNumber = 1;

    std::mutex m_mutex; // Protects shared line state and the erasure counter.
    ErasureCounter m_erasure;

    BlockingQueue<Request> m_queue;

    // Declared last so everything above exists before the threads start.
    std::vector<std::thread> m_threads;
};
