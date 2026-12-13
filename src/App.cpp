#include "App.h"

#include "Problems.h"
#include "translate/OpenAiCompatibleTranslator.h"

App::App() :
    m_settings(Settings::load()),
    m_window(m_settings) {
    // liboai keeps one API key for the whole program. Nothing runs yet, so it's safe to set.
    setOpenAiApiKey(m_settings.translation.openAiApiKey);

    m_window.onPauseToggled([&]() {
        togglePause();
    });
    m_window.onSettingsEdited([&](const Settings& settings) {
        applySettings(settings);
    });
    m_window.onWordClicked([&](const std::string& word) {
        lookUpWord(word);
    });
    m_window.onRecordingPlayed([&](const std::vector<uint8_t>& recording) {
        playRecording(recording);
    });

    // Called on whichever thread reported the problem: hand it over to the UI thread
    // (slint::invoke_from_event_loop runs the lambda there soon; safe from any thread).
    setProblemHandler([&](bool isError, const std::string& summary) {
        slint::invoke_from_event_loop([=, this]() {
            m_window.showProblem(isError, summary);
        });
    });
}

App::~App() {
    setProblemHandler({}); // nothing may reach this object once it's gone
    stopPipeline();
    m_wordLookup.reset(); // waits for a lookup still running
    m_soundPlayer.stop();
}

void App::run() {
    startWordLookup();
    startPipeline();
    m_window.run();
}

// ----- Pipeline -----

void App::startPipeline() {
    stopPipeline();
    m_paused = false;
    m_window.setPaused(false);
    m_pipeline = std::make_unique<Pipeline>(m_currentPipelineId, m_settings, *this);
}

void App::stopPipeline() {
    m_pipeline.reset(); // stops it and waits for its threads
    // Results it already queued for the UI thread are ignored from now on (showFromPipeline).
    m_currentPipelineId++;
    m_window.clearCaptions();
    m_window.showStatus("");
}

void App::startWordLookup() {
    // Results arrive on a background thread: hand them over to the UI thread.
    auto onResult = [=, this](const WordLookup::Result& result) {
        slint::invoke_from_event_loop([=, this]() {
            showLookupResult(result);
        });
    };
    m_wordLookup =
        std::make_unique<WordLookup>(m_settings.translation, m_settings.asr.language, onResult);
}

void App::showLookupResult(const WordLookup::Result& result) {
    if (result.stop.stop_requested()) {
        return; // a newer word was clicked, or the settings changed
    }
    if (result.entry.has_value()) {
        m_window.showDictionaryEntry(*result.entry);
    } else {
        m_window.showDictionaryMessage(result.problem);
    }
}

void App::onStatus(int pipelineId, const std::string& message) {
    showFromPipeline(pipelineId, [=, this]() {
        m_window.showStatus(message);
    });
}

void App::onCaption(int pipelineId, const Caption& caption) {
    showFromPipeline(pipelineId, [=, this]() {
        m_window.showCaption(caption);
    });
}

void App::onTranslation(
    int pipelineId,
    uint64_t captionId,
    uint64_t requestNumber,
    const std::string& text
) {
    showFromPipeline(pipelineId, [=, this]() {
        m_window.showTranslation(captionId, requestNumber, text);
    });
}

void App::showFromPipeline(int pipelineId, std::function<void()> show) {
    slint::invoke_from_event_loop([=, this]() {
        // The result may have waited in the queue while the settings changed and the pipeline
        // was replaced; then it no longer belongs on screen.
        if (pipelineId == m_currentPipelineId) {
            show();
        }
    });
}

// ----- User actions -----

void App::togglePause() {
    // Pausing stops the pipeline (and clears the captions); resuming starts a new one, which
    // reloads the speech model (about 2 s with the Small model).
    if (m_paused) {
        startPipeline();
    } else {
        stopPipeline();
        m_paused = true;
        m_window.setPaused(true);
    }
}

void App::lookUpWord(const std::string& word) {
    if (m_wordLookup != nullptr) {
        m_wordLookup->lookUp(word);
    }
}

void App::playRecording(const std::vector<uint8_t>& recording) {
    // The capture leaves this app's own sound out (macOS, Windows), so it keeps running.
    try {
        m_soundPlayer.play(recording);
    } catch (const UserFacingError& error) {
        reportWarning(error.summary(), error.what());
    }
}

void App::applySettings(const Settings& settings) {
    Settings oldSettings = m_settings;
    m_settings = settings;
    m_settings.save();
    m_window.applySettings(m_settings);

    // Restarting reloads the model, so only do it if something it depends on changed.
    bool pipelineSettingsChanged = oldSettings.audio != m_settings.audio ||
                                   oldSettings.asr != m_settings.asr ||
                                   oldSettings.translation != m_settings.translation;
    if (pipelineSettingsChanged) {
        // The API key may only change while no request reads it: after the old pipeline and
        // word lookup have stopped, before the new ones start. (This also resumes if paused.)
        stopPipeline();
        m_wordLookup.reset();
        setOpenAiApiKey(m_settings.translation.openAiApiKey);
        startWordLookup();
        startPipeline();
    }
}
