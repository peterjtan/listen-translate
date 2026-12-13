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
#include "dictionary/DictionaryEntry.h"
#include "listen_translate_ui.h" // generated from ui/listen_translate_ui.slint
#include "ui/CaptionBoard.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace ui {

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

    // Sets what to do when a word in the captions is clicked: look up `word`. The dictionary
    // window is already open, saying it's looking the word up.
    void onWordClicked(std::function<void(const std::string& word)> handler);

    // Sets what to do when a pronunciation's speaker button is clicked: play `recording`.
    void onRecordingPlayed(std::function<void(const std::vector<uint8_t>& recording)> handler);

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

    // Fills the dictionary window (if it's still open) with an entry, or with a message such as
    // why there is none.
    void showDictionaryEntry(const DictionaryEntry& entry);
    void showDictionaryMessage(const std::string& message);

    // Shows a problem's summary above the captions for a few seconds (see Problems.h).
    void showProblem(bool isError, const std::string& summary);

  private:
    void connectOverlayCallbacks();
    void lookUpWord(int lineIndex, int wordIndex, float wordX);
    void applyAppearance();
    void dismissProblem();

    void openSettingsWindow();
    void closeSettingsWindow();
    void onSettingsFormChanged(const UiSettings& form);

    void openDictionaryWindow(const std::string& word, float wordX);
    void closeDictionaryWindow();
    // Puts the dictionary window above the captions (below if there's no room), near the word.
    void placeDictionaryWindow();

    // Copies the caption board into the window.
    void showCaptions();

    std::function<void()> m_pauseToggledHandler;
    std::function<void(const Settings&)> m_settingsEditedHandler;
    std::function<void(const std::string&)> m_wordClickedHandler;
    std::function<void(const std::vector<uint8_t>&)> m_recordingPlayedHandler;

    // The settings in effect (the settings window starts from these).
    Settings m_settings;

    slint::ComponentHandle<Overlay> m_overlay;
    std::optional<slint::ComponentHandle<SettingsWindow>> m_settingsWindow;
    bool m_settingsWindowVisible = false;

    // The rows the caption window displays, and the lines they come from.
    std::shared_ptr<slint::VectorModel<CaptionLine>> m_captionRows;
    std::vector<DisplayLine> m_shownLines; // what m_captionRows shows
    CaptionBoard m_captionBoard;

    // Created when a word is first clicked, then reused.
    std::optional<slint::ComponentHandle<DictionaryWindow>> m_dictionaryWindow;
    DictionaryEntry m_dictionaryEntry; // the entry it shows (for its recordings)
    float m_clickedWordX = 0;          // in the caption window, logical pixels

    // Hides the problem banner after a few seconds.
    slint::Timer m_problemTimer;
};

} // namespace ui
