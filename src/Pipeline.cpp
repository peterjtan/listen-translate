#include "Pipeline.h"

#include "Problems.h"
#include "Stabilizer.h"
#include "asr/SpeechRecognizer.h"
#include "audio/SystemAudioCapture.h"
#include "translate/TranslationWorker.h"
#include "translate/Translator.h"

#include <chrono>
#include <spdlog/spdlog.h>
#include <vector>

using Clock = std::chrono::steady_clock;

namespace {

// Runs one step of starting up. Errors without a summary for the user get `summaryIfUnknown`.
template <typename Step> auto runStep(const std::string& summaryIfUnknown, Step step) {
    try {
        return step();
    } catch (const UserFacingError&) {
        throw;
    } catch (const std::exception& error) {
        throw UserFacingError(summaryIfUnknown, error.what());
    }
}

} // namespace

Pipeline::Pipeline(int id, const Settings& settings, PipelineListener& listener) :
    m_id(id),
    m_settings(settings),
    m_listener(listener),
    m_thread([&]() {
        run();
    }) {
}

Pipeline::~Pipeline() {
    m_stopRequested = true;
    m_thread.join();
}

void Pipeline::setPaused(bool paused) {
    m_paused = paused;
}

void Pipeline::run() {
    try {
        runUntilStopped();
    } catch (const UserFacingError& error) {
        reportError(error.summary(), error.what());
        m_listener.onStatus(m_id, "Stopped because of an error.");
    } catch (const std::exception& error) {
        reportError("Captions stopped because of an unexpected error.", error.what());
        m_listener.onStatus(m_id, "Stopped because of an error.");
    }
}

void Pipeline::runUntilStopped() {
    // 1. Load the speech model (downloading it on first run).
    auto reportProgress = [&](const std::string& message) {
        m_listener.onStatus(m_id, message);
    };
    std::unique_ptr<SpeechRecognizer> recognizer =
        runStep("Couldn't load the speech model.", [&]() {
            return createSpeechRecognizer(m_settings.asr, reportProgress, m_stopRequested);
        });
    if (recognizer == nullptr || m_stopRequested) {
        return;
    }

    // 2. Start capturing system audio (16 kHz mono, ready for the model).
    std::unique_ptr<SystemAudioCapture> capture = runStep("Couldn't record system audio.", [&]() {
        return std::make_unique<SystemAudioCapture>(m_settings.audio.device);
    });
    spdlog::info("Listening to {}", capture->deviceName());
    m_listener.onStatus(m_id, "");

    // 3. Translation runs on its own thread (only if a translator is configured).
    std::unique_ptr<TranslationWorker> translationWorker;
    if (std::unique_ptr<Translator> translator = createTranslator(m_settings.translation)) {
        translationWorker = std::make_unique<TranslationWorker>(
            std::move(translator),
            m_settings.translation,
            m_settings.asr.language,
            m_id,
            m_listener
        );
    }

    // 4. At a fixed rate until asked to stop: hand the new audio to the recognizer and report
    //    what it recognized.
    Stabilizer stabilizer(m_settings.asr.stabilityPasses, m_settings.asr.heldBackWords);
    auto updateInterval = std::chrono::milliseconds(std::max(m_settings.asr.updateIntervalMs, 20));
    std::vector<float> newSamples;

    while (!m_stopRequested) {
        Clock::time_point tickStarted = Clock::now();

        capture->takeSamples(newSamples);
        if (!m_paused && !newSamples.empty()) {
            recognizer->addAudio(newSamples);
        }
        pollRecognizer(*recognizer, stabilizer, translationWorker.get());

        std::this_thread::sleep_until(tickStarted + updateInterval);
    }
}

void Pipeline::pollRecognizer(
    SpeechRecognizer& recognizer,
    Stabilizer& stabilizer,
    TranslationWorker* translationWorker
) {
    std::vector<Segment> changedSegments;
    try {
        changedSegments = recognizer.poll();
    } catch (const std::exception& error) {
        // Report it once, not on every update, while the problem lasts.
        if (!m_recognizerFailing) {
            reportWarning("Speech recognition hit a problem.", error.what());
            m_recognizerFailing = true;
        }
        return;
    }
    if (m_recognizerFailing) {
        spdlog::info("Speech recognition works again");
        m_recognizerFailing = false;
    }

    for (const Segment& segment : changedSegments) {
        if (segment.text.empty()) {
            continue;
        }
        for (const Caption& caption : stabilizer.update(segment)) {
            if (caption.isFinal) {
                spdlog::debug("Caption: {}", caption.stable);
            }
            m_listener.onCaption(m_id, caption);
            if (translationWorker != nullptr) {
                translationWorker->submit(caption);
            }
        }
    }
}
