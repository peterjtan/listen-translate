#include "translate/TranslationWorker.h"

#include "Problems.h"
#include "translate/Translator.h"

#include <optional>
#include <spdlog/spdlog.h>
#include <utility>

namespace {

// How many translation requests may run at the same time. Requests take about as long as the
// model needs to answer (often 0.5 s or more), while captions change every ~100 ms.
constexpr int s_maxRequestsInFlight = 3;
constexpr std::size_t s_contextCaptions = 5;

} // namespace

TranslationWorker::TranslationWorker(
    std::unique_ptr<Translator> translator,
    const TranslationSettings& settings,
    const std::string& sourceLanguage,
    int pipelineId,
    PipelineListener& listener
) :
    m_translator(std::move(translator)),
    m_settings(settings),
    m_sourceLanguage(sourceLanguage),
    m_pipelineId(pipelineId),
    m_listener(listener) {
    for (int index = 0; index < s_maxRequestsInFlight; index++) {
        m_threads.emplace_back([&]() {
            run();
        });
    }
}

TranslationWorker::~TranslationWorker() {
    m_queue.close();
    for (std::thread& thread : m_threads) {
        thread.join();
    }
}

void TranslationWorker::submit(const Caption& caption) {
    if (!caption.isFinal && !m_settings.translatePartials) {
        return;
    }

    // Tentative words can still change while the speaker is talking.
    std::string text = caption.isFinal ? caption.fullText() : trimmedText(caption.stable);
    if (text.find_first_not_of(" \t\r\n") == std::string::npos) {
        return;
    }

    const auto now = Clock::now();
    auto& line = m_openLines[caption.id];
    if (!line) {
        line = std::make_shared<LineState>();
    } else if (!caption.isFinal) {
        const auto interval = std::chrono::milliseconds(m_settings.partialDebounceMs);
        if (text == line->lastQueuedText || now - line->lastQueuedAt < interval) {
            return;
        }
    }

    Request request{
        .captionId = caption.id,
        .requestNumber = m_nextRequestNumber++,
        .text = std::move(text),
        .isFinal = caption.isFinal,
        .queuedAt = now,
        .line = line,
        .previousCaptions = m_recentCaptions,
    };
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        line->latestQueuedRequest = request.requestNumber;
    }
    if (caption.isFinal) {
        if (m_recentCaptions.size() == s_contextCaptions) {
            m_recentCaptions.erase(m_recentCaptions.begin());
        }
        m_recentCaptions.push_back(request.text);

        // A new speech segment can leave an earlier line without a final update.
        m_openLines.erase(m_openLines.begin(), m_openLines.upper_bound(caption.id));
    } else {
        line->lastQueuedText = request.text;
        line->lastQueuedAt = now;
    }
    m_queue.push(std::move(request));
}

void TranslationWorker::run() {
    // Nothing returned means the worker is shutting down.
    while (std::optional<Request> request = m_queue.pop()) {
        if (hasNewerRequest(*request)) {
            continue;
        }
        try {
            translate(*request);
        } catch (const UserFacingError& error) {
            if (hasNewerRequest(*request)) {
                // A newer request covers this text, so the user misses nothing.
                spdlog::info("An outdated translation request failed: {}", error.what());
            } else {
                reportWarning(error.summary(), error.what());
            }
        } catch (const std::exception& error) {
            reportWarning("Translation failed.", error.what());
        }
    }
}

bool TranslationWorker::hasNewerRequest(const Request& request) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return request.requestNumber < request.line->latestQueuedRequest;
}

void TranslationWorker::translate(const Request& request) {
    const Clock::time_point startedAt = Clock::now();
    std::optional<Clock::time_point> firstTextAt;
    Translator::CaptionContext context;
    uint64_t streamBase;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        context = request.line->shown;
        streamBase = request.line->shownRequest;
    }
    context.previousCaptions = request.previousCaptions;

    const auto onUpdate = [&](std::string_view text) {
        if (!firstTextAt) {
            firstTextAt = Clock::now();
        }
        updateTranslation(request, text, streamBase);
    };
    const std::string answer = m_translator->translate(
        request.text,
        m_sourceLanguage,
        m_settings.targetLanguage,
        context,
        onUpdate
    );
    updateTranslation(request, answer);

    const auto milliseconds = [&](Clock::duration elapsed) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
    };
    const auto totalMs = milliseconds(Clock::now() - startedAt);
    const auto queueMs = milliseconds(startedAt - request.queuedAt);
    const auto firstTextMs = firstTextAt ? milliseconds(*firstTextAt - startedAt) : -1;
    spdlog::debug(
        "Translated {} in {} ms (queued {} ms, first text after {} ms): {}",
        request.isFinal ? "line" : "partial line",
        totalMs,
        queueMs,
        firstTextMs,
        answer
    );
}

void TranslationWorker::updateTranslation(
    const Request& request,
    std::string_view answer,
    std::optional<uint64_t> streamBase
) {
    if (m_queue.isClosed()) {
        return;
    }
    const std::string text = trimmedText(answer);
    if (text.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    LineState& line = *request.line;
    if (request.requestNumber < line.shownRequest) {
        return;
    }
    // If another request changed the line in the meantime, wait for the full answer.
    if (streamBase && line.shownRequest != *streamBase &&
        line.shownRequest != request.requestNumber) {
        return;
    }

    const bool answerComplete = !streamBase;
    const bool textChanged = text != line.shown.translation;
    line.shown = {request.text, text, answerComplete};
    line.shownRequest = request.requestNumber;
    if (textChanged) {
        m_listener.onTranslation(m_pipelineId, request.captionId, request.requestNumber, text);
    }
    const bool lineFinished = request.isFinal && answerComplete;
    if (textChanged || lineFinished) {
        m_erasure.recordShownText(request.captionId, text, lineFinished);
    }

    if (lineFinished) {
        spdlog::debug(
            "Translation flicker so far: {:.2f} ({} of {} words replaced after being shown)",
            m_erasure.erasure(),
            m_erasure.erasedWords(),
            m_erasure.finalWords()
        );
    }
}
