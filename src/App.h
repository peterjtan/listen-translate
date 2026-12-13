#pragma once

// The application: owns the settings, the running pipeline and the windows (ui::AppWindow), and
// connects them.
//
// - Pipeline results arrive on background threads (PipelineListener). App hands them over to
//   the UI thread (slint::invoke_from_event_loop) and passes them on to the windows.
// - What the user does in the windows arrives on the UI thread, through the handlers App
//   registers with the window (see the constructor).
//
// Everything else runs on the UI thread, so no locking is needed anywhere in App.

#include "Pipeline.h"
#include "PipelineListener.h"
#include "Settings.h"
#include "audio/SoundPlayer.h"
#include "dictionary/WordLookup.h"
#include "ui/AppWindow.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

class App : public PipelineListener {
  public:
    App();
    ~App() override;

    // Shows the caption window and runs until the user quits.
    void run();

    // PipelineListener (called from background threads)
    void onStatus(int pipelineId, const std::string& message) override;
    void onCaption(int pipelineId, const Caption& caption) override;
    void onTranslation(
        int pipelineId,
        uint64_t captionId,
        uint64_t requestNumber,
        const std::string& text
    ) override;

  private:
    // What the user asked for in the windows (UI thread).
    void togglePause();
    void applySettings(const Settings& settings);
    void lookUpWord(const std::string& word);
    void playRecording(const std::vector<uint8_t>& recording);

    // Runs `show` on the UI thread soon, unless the pipeline that reported it (`pipelineId`)
    // has been replaced by then. Called from background threads.
    void showFromPipeline(int pipelineId, std::function<void()> show);

    // Starts the pipeline (stopping any running one) and unpauses.
    void startPipeline();
    // Stops the pipeline, clears the captions and the status line.
    void stopPipeline();
    // Creates the word lookup for the current settings. The one it replaces must be gone first
    // if the API key changes.
    void startWordLookup();
    // Shows a word lookup's result in the dictionary window, unless it's outdated (UI thread).
    void showLookupResult(const WordLookup::Result& result);

    Settings m_settings;
    // Declared after m_settings, which it is created from.
    ui::AppWindow m_window;

    std::unique_ptr<Pipeline> m_pipeline;
    // Increases with every pipeline start; results from older pipelines are ignored.
    int m_currentPipelineId = 0;
    bool m_paused = false;

    // Looks up clicked words. Recreated with the pipeline, as it uses the same translation
    // settings.
    std::unique_ptr<WordLookup> m_wordLookup;

    SoundPlayer m_soundPlayer;
};
