#pragma once

// The application: owns the settings, the running pipeline and the windows (ui::AppWindow), and
// connects them.
//
// - Pipeline results arrive on background threads (PipelineListener). App hands them over to
//   the UI thread (ui::runOnUiThread) and passes them on to the windows.
// - What the user does in the windows arrives on the UI thread, through the handlers App
//   registers with the window (see the constructor).
//
// Everything else runs on the UI thread, so no locking is needed anywhere in App.

#include "Pipeline.h"
#include "PipelineListener.h"
#include "Settings.h"
#include "ui/AppWindow.h"

#include <memory>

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

    void startPipeline();
    void stopPipeline();

    Settings m_settings;
    // Declared after m_settings, which it is created from.
    ui::AppWindow m_window;

    std::unique_ptr<Pipeline> m_pipeline;
    // Increases with every pipeline start; results from older pipelines are ignored.
    int m_currentPipelineId = 0;
    bool m_paused = false;
};
