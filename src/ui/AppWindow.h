#pragma once

// The app's windows: the always-on-top caption window (Overlay) and the settings window.
//
// AppWindow shows what App tells it to (captions, status, problems, settings). When the user
// does something that App has to act on, it calls the matching handler App registered with
// onPauseToggled() / onSettingsEdited(), like Slint's own on_...() callbacks. It knows nothing
// about the pipeline or how settings are stored; App decides what happens.
//
// UI thread only: App hands data over from background threads before calling in here.

#include "Settings.h"
#include "Stabilizer.h"
#include "listen_translate_ui.h" // generated from ui/listen_translate_ui.slint
#include "ui/CaptionBoard.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace ui {

// Runs `task` on the UI thread soon. Safe to call from any thread; this is how data from
// background threads reaches the windows.
void runOnUiThread(std::function<void()> task);

class AppWindow {
  public:
    explicit AppWindow(const Settings& settings);

    AppWindow(const AppWindow&) = delete;
    AppWindow& operator=(const AppWindow&) = delete;

    // Shows the caption window and runs until the user quits.
    void run();

    // Sets what to do when the pause/resume button is clicked.
    void onPauseToggled(std::function<void()> handler);

    // Sets what to do when something is changed in the settings window. The handler gets all
    // settings, the changed ones and the rest.
    void onSettingsEdited(std::function<void(const Settings&)> handler);

    // Takes new settings: updates the caption window's look, and the settings window opens
    // with these values next time.
    void applySettings(const Settings& settings);

    void setPaused(bool paused);

    // A status line such as "Downloading speech model… 42%". An empty message clears it.
    void showStatus(const std::string& message);

    void clearCaptions();
    void showCaption(const Caption& caption);
    // See CaptionBoard::applyTranslation.
    void showTranslation(uint64_t captionId, uint64_t requestNumber, const std::string& text);

    // Shows a problem's summary above the captions for a few seconds (see Problems.h).
    void showProblem(bool isError, const std::string& summary);

  private:
    void connectOverlayCallbacks();
    void moveWindowBy(float deltaX, float deltaY);
    void applyAppearance();
    void dismissProblem();

    void openSettingsWindow();
    void closeSettingsWindow();
    void onSettingsFormChanged(const UiSettings& form);

    // Copies the caption board into the window.
    void showCaptions();

    std::function<void()> m_pauseToggledHandler;
    std::function<void(const Settings&)> m_settingsEditedHandler;

    // The settings in effect (the settings window starts from these).
    Settings m_settings;

    slint::ComponentHandle<Overlay> m_overlay;
    std::optional<slint::ComponentHandle<SettingsWindow>> m_settingsWindow;
    bool m_settingsWindowVisible = false;

    // The rows the caption window displays, and the lines they come from.
    std::shared_ptr<slint::VectorModel<CaptionLine>> m_captionRows;
    CaptionBoard m_captionBoard;

    // Hides the problem banner after a few seconds.
    slint::Timer m_problemTimer;
};

} // namespace ui
