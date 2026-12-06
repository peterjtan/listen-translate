#include "translate/TranslationWorker.h"

#include "Problems.h"
#include "translate/Translator.h"

#include <optional>
#include <spdlog/spdlog.h>

namespace {

// How many translation requests may run at the same time. Requests take about as long as the
// model needs to answer (often 0.5 s or more), while captions change every ~100 ms.
constexpr int s_maxRequestsInFlight = 3;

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
    // The whole line as currently recognized, including words that may still change: waiting
    // for them to lock would delay the translation further.
    const std::string textToTranslate = caption.fullText();

    if (!shouldTranslate(caption, textToTranslate)) {
        return;
    }

    const Clock::time_point now = Clock::now();
    m_previousRequests[caption.id] = PreviousRequest{.text = textToTranslate, .sentAt = now};
    if (caption.isFinal) {
        // Older captions will never be translated again; forget them.
        std::erase_if(m_previousRequests, [&](const auto& entry) {
            return entry.first != caption.id;
        });
    }

    const uint64_t requestNumber = m_nextRequestNumber++;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_newestRequestNumbers[caption.id] = requestNumber;
    }
    m_queue.push(
        Request{
            .captionId = caption.id,
            .requestNumber = requestNumber,
            .text = textToTranslate,
            .isFinal = caption.isFinal,
            .submittedAt = now,
        }
    );
}

bool TranslationWorker::shouldTranslate(
    const Caption& caption,
    const std::string& textToTranslate
) const {
    bool hasText = textToTranslate.find_first_not_of(" \t\n") != std::string::npos;
    if (!hasText) {
        return false;
    }
    if (!caption.isFinal && !m_settings.translatePartials) {
        return false;
    }

    auto previous = m_previousRequests.find(caption.id);
    if (previous == m_previousRequests.end()) {
        return true; // never translated this caption yet
    }

    bool textChanged = previous->second.text != textToTranslate;
    auto debounce = std::chrono::milliseconds(m_settings.partialDebounceMs);
    bool waitedLongEnough = Clock::now() - previous->second.sentAt >= debounce;

    return textChanged && (caption.isFinal || waitedLongEnough);
}

void TranslationWorker::run() {
    // Nothing returned means the worker is shutting down.
    while (std::optional<Request> request = m_queue.pop()) {
        if (isOutdated(*request)) {
            continue;
        }
        try {
            translate(*request);
        } catch (const UserFacingError& error) {
            reportWarning(error.summary(), error.what());
        } catch (const std::exception& error) {
            reportWarning("Translation failed.", error.what());
        }
    }
}

bool TranslationWorker::isOutdated(const Request& request) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return request.requestNumber < m_newestRequestNumbers[request.captionId];
}

void TranslationWorker::translate(const Request& request) {
    const Clock::time_point startedAt = Clock::now();
    std::optional<Clock::time_point> firstTextAt;
    std::string received; // the answer so far
    const auto onDelta = [&](std::string_view delta) {
        firstTextAt = firstTextAt.value_or(Clock::now());
        received += delta;
        show(request, received, false);
    };
    std::string shownTranslation;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        shownTranslation = m_shownTranslations[request.captionId].text;
    }
    const std::string answer = m_translator->translate(
        request.text,
        m_sourceLanguage,
        m_settings.targetLanguage,
        shownTranslation,
        onDelta
    );
    show(request, answer, true);

    const auto millisecondsSince = [](Clock::time_point start) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
    };
    spdlog::debug(
        "Translated {} in {} ms (queued {} ms, first text after {} ms): {}",
        request.isFinal ? "line" : "partial line",
        millisecondsSince(startedAt),
        std::chrono::duration_cast<std::chrono::milliseconds>(startedAt - request.submittedAt)
            .count(),
        firstTextAt
            ? std::chrono::duration_cast<std::chrono::milliseconds>(*firstTextAt - startedAt)
                  .count()
            : -1,
        answer
    );
}

void TranslationWorker::show(
    const Request& request,
    const std::string& translation,
    bool complete
) {
    if (m_queue.isClosed()) {
        return;
    }
    const std::string visible = trimmedText(translation);
    if (visible.empty()) {
        return;
    }

    std::lock_guard<std::mutex> lock(m_mutex);
    ShownTranslation& shown = m_shownTranslations[request.captionId];
    if (request.requestNumber < shown.requestNumber || visible == shown.text) {
        return; // a newer translation is on screen already, or nothing changed
    }
    // A newer request streams in from nothing. Keep the longer translation already on screen
    // until the new one catches up; from then on, the line grows with each piece.
    const bool sameRequest = request.requestNumber == shown.requestNumber;
    const bool caughtUp = visible.size() >= shown.text.size();
    if (!sameRequest && !caughtUp && !complete) {
        return;
    }

    shown = ShownTranslation{.text = visible, .requestNumber = request.requestNumber};
    m_listener.onTranslation(m_pipelineId, request.captionId, request.requestNumber, visible);

    const bool lineFinished = request.isFinal && complete;
    m_erasure.recordShownText(request.captionId, visible, lineFinished);
    if (lineFinished) {
        spdlog::debug(
            "Translation flicker so far: {:.2f} ({} of {} words replaced after being shown)",
            m_erasure.erasure(),
            m_erasure.erasedWords(),
            m_erasure.finalWords()
        );
    }

    if (request.isFinal && complete) {
        // Lines from before this finished one are done: forget them (a late answer for one of
        // them would be older than what the screen shows anyway).
        std::erase_if(m_shownTranslations, [&](const auto& entry) {
            return entry.second.requestNumber < request.requestNumber;
        });
        std::erase_if(m_newestRequestNumbers, [&](const auto& entry) {
            return entry.second < request.requestNumber;
        });
    }
}
