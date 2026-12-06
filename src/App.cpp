#include "App.h"

#include "Problems.h"

App::App() :
    m_settings(Settings::load()),
    m_window(m_settings) {
    m_window.onPauseToggled([&]() {
        togglePause();
    });
    m_window.onSettingsEdited([&](const Settings& settings) {
        applySettings(settings);
    });

    // Called on whichever thread reported the problem: hand it over to the UI thread.
    setProblemHandler([&](bool isError, const std::string& summary) {
        ui::runOnUiThread([&, isError, summary]() {
            m_window.showProblem(isError, summary);
        });
    });
}

App::~App() {
    setProblemHandler({}); // nothing may reach this object once it's gone
    stopPipeline();
}

void App::run() {
    startPipeline();
    m_window.run();
}

// ----- Pipeline -----

void App::startPipeline() {
    stopPipeline();

    m_window.clearCaptions();
    m_paused = false;
    m_window.setPaused(false);

    m_currentPipelineId++;
    m_pipeline = std::make_unique<Pipeline>(m_currentPipelineId, m_settings, *this);
}

void App::stopPipeline() {
    // Destroying the pipeline stops it and waits for its threads.
    m_pipeline.reset();
}

void App::onStatus(int pipelineId, const std::string& message) {
    // Called on a background thread: hand the data over to the UI thread.
    ui::runOnUiThread([&, pipelineId, message]() {
        if (pipelineId != m_currentPipelineId) {
            return; // from a pipeline that has since been replaced
        }
        m_window.showStatus(message);
    });
}

void App::onCaption(int pipelineId, const Caption& caption) {
    ui::runOnUiThread([&, pipelineId, caption]() {
        if (pipelineId != m_currentPipelineId) {
            return;
        }
        m_window.showCaption(caption);
    });
}

void App::onTranslation(
    int pipelineId,
    uint64_t captionId,
    uint64_t requestNumber,
    const std::string& text
) {
    ui::runOnUiThread([&, pipelineId, captionId, requestNumber, text]() {
        if (pipelineId != m_currentPipelineId) {
            return;
        }
        m_window.showTranslation(captionId, requestNumber, text);
    });
}

// ----- User actions -----

void App::togglePause() {
    m_paused = !m_paused;
    m_window.setPaused(m_paused);
    if (m_pipeline != nullptr) {
        m_pipeline->setPaused(m_paused);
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
        startPipeline();
    }
}
