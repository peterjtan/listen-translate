#include "translate/TranslationWorker.h"

#include "Problems.h"
#include "translate/Translator.h"

#include <algorithm>
#include <optional>
#include <spdlog/spdlog.h>

namespace {

// How many translation requests may run at the same time. Requests take about as long as the
// model needs to answer (often 0.5 s or more), while captions change every ~100 ms.
constexpr int s_maxRequestsInFlight = 3;

// How many lines before the newest finished one are remembered. Their last answers can still be
// on the way, since several short lines can finish almost at once.
constexpr uint64_t s_finishedLinesToRemember = 10;

// The end of a translation is the part most likely to change when more words are spoken, so this
// many words (Chinese/Japanese/Korean: characters) are not fixed.
constexpr size_t s_translationWordsNotFixed = 3;

// The last words of a caption are often heard wrong at first. The fixed start of a translation
// stays even if this many of them are corrected.
constexpr size_t s_captionWordsNotFixed = 2;

// After this many answers in a row that change the fixed start, the next one is shown anyway, so
// a line never gets stuck. (Measured: 2 doesn't avoid more rewrites than 1, but delays more text.)
constexpr int s_maxRejectedAnswers = 1;

std::vector<std::string> wordsWithoutSpaces(const std::string& text) {
    std::vector<std::string> words = splitIntoWords(text);
    std::erase_if(words, [](const std::string& word) {
        return trimmedText(word).empty();
    });
    return words;
}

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
    // Only the locked words of a line still being spoken: the dimmed ones are often heard wrong,
    // and their translation then showed a wrong meaning until it was corrected. Measured on a
    // real-time replay: requests -23%, translations shown from misheard words 43-49% -> 0%,
    // but the median wait for a word's translation 400-530 -> 870-920 ms.
    const std::string textToTranslate =
        caption.isFinal ? caption.fullText() : trimmedText(caption.stable);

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
    if (caption.isFinal) {
        // Even if the text is the same as before: the answer to that request may not have been
        // shown because it changed the fixed start.
        return true;
    }
    if (!m_settings.translatePartials) {
        return false;
    }

    auto previous = m_previousRequests.find(caption.id);
    if (previous == m_previousRequests.end()) {
        return true; // never translated this caption yet
    }

    bool textChanged = previous->second.text != textToTranslate;
    auto debounce = std::chrono::milliseconds(m_settings.partialDebounceMs);
    bool waitedLongEnough = Clock::now() - previous->second.sentAt >= debounce;

    return textChanged && waitedLongEnough;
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
            if (isOutdated(*request)) {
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
        const ShownTranslation& shown = m_shownTranslations[request.captionId];
        const bool lineGotShorter = request.text.size() < shown.sourceText.size();
        shownTranslation = lineGotShorter ? fixedStartFor(shown, request.text) : shown.text;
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

std::string TranslationWorker::fixedStartFor(
    const ShownTranslation& shown,
    const std::string& text
) {
    const Words captionWords = wordsWithoutSpaces(text);
    std::string longest;
    for (const FixedStart& fixed : shown.fixedStarts) {
        const bool stillApplies =
            fixed.sourceWords.size() <= captionWords.size() && std::equal(
                                                                   fixed.sourceWords.begin(),
                                                                   fixed.sourceWords.end(),
                                                                   captionWords.begin(),
                                                                   isSameWord
                                                               );
        if (stillApplies) {
            longest = fixed.text;
        }
    }
    return longest;
}

void TranslationWorker::fixStart(ShownTranslation& shown) {
    Words sourceWords = wordsWithoutSpaces(shown.sourceText);
    Words words = splitIntoWords(shown.text);
    if (sourceWords.size() <= s_captionWordsNotFixed ||
        words.size() <= s_translationWordsNotFixed) {
        return;
    }
    sourceWords.resize(sourceWords.size() - s_captionWordsNotFixed);
    words.resize(words.size() - s_translationWordsNotFixed);

    std::string text;
    for (const std::string& word : words) {
        text += word;
    }
    // Earlier ones that this one doesn't extend are no longer on screen.
    std::erase_if(shown.fixedStarts, [&](const FixedStart& fixed) {
        return !text.starts_with(fixed.text);
    });
    shown.fixedStarts.push_back(FixedStart{.text = text, .sourceWords = sourceWords});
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
    if (request.requestNumber < shown.requestNumber) {
        return; // a newer translation is on screen already
    }
    const bool lineFinished = request.isFinal && complete;

    const bool keepsFixedStart =
        visible.starts_with(trimmedText(fixedStartFor(shown, request.text)));
    const bool mayChangeStart = lineFinished || shown.rejectedAnswers >= s_maxRejectedAnswers;
    if (!keepsFixedStart && !mayChangeStart) {
        if (complete) {
            shown.rejectedAnswers++;
        }
        return;
    }

    // A newer request streams in from nothing. Keep the longer translation already on screen
    // until the new one catches up; from then on, the line grows with each piece.
    const bool sameRequest = request.requestNumber == shown.requestNumber;
    const bool caughtUp = visible.size() >= shown.text.size();
    if (!sameRequest && !caughtUp && !complete) {
        return;
    }

    const bool textChanged = visible != shown.text;
    shown.text = visible;
    shown.sourceText = request.text;
    shown.requestNumber = request.requestNumber;
    if (textChanged) {
        m_listener.onTranslation(m_pipelineId, request.captionId, request.requestNumber, visible);
    }
    if (textChanged || lineFinished) {
        m_erasure.recordShownText(request.captionId, visible, lineFinished);
    }
    if (complete) {
        shown.rejectedAnswers = 0;
        fixStart(shown);
    }

    if (lineFinished) {
        spdlog::debug(
            "Translation flicker so far: {:.2f} ({} of {} words replaced after being shown)",
            m_erasure.erasure(),
            m_erasure.erasedWords(),
            m_erasure.finalWords()
        );
        const auto isOldLine = [&](const auto& entry) {
            return entry.first + s_finishedLinesToRemember < request.captionId;
        };
        std::erase_if(m_shownTranslations, isOldLine);
        std::erase_if(m_newestRequestNumbers, isOldLine);
    }
}
