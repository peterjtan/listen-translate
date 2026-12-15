#include "ui/AppWindow.h"

#include "audio/SystemAudioCapture.h"
#include "ui/CaptionWords.h"
#include "ui/SettingsForm.h"
#include "ui/SystemFont.h"

#include <algorithm>
#include <chrono>
#include <magic_enum/magic_enum.hpp>

namespace ui {

namespace {

// How long a problem stays on screen (the details are in the log file).
constexpr std::chrono::seconds s_problemDisplayTime(5);

std::shared_ptr<slint::VectorModel<slint::SharedString>> toStringList(
    const std::vector<std::string>& items
) {
    auto list = std::make_shared<slint::VectorModel<slint::SharedString>>();
    for (const std::string& item : items) {
        list->push_back(slint::SharedString(item));
    }
    return list;
}

// Moves `window` by a distance in logical pixels (as the UI reports mouse movement). The window
// position is in physical pixels, which differ on high-resolution screens.
void moveWindowBy(slint::Window& window, float deltaX, float deltaY) {
    float scale = window.scale_factor();
    slint::PhysicalPosition position = window.position();
    position.x += static_cast<int32_t>(deltaX * scale);
    position.y += static_cast<int32_t>(deltaY * scale);
    window.set_position(position);
}

std::string joined(const std::vector<std::string>& items, const std::string& separator) {
    std::string result;
    for (const std::string& item : items) {
        result += (result.empty() ? "" : separator) + item;
    }
    return result;
}

std::shared_ptr<slint::VectorModel<CaptionWord>> toCaptionWords(const DisplayLine& line) {
    auto words = std::make_shared<slint::VectorModel<CaptionWord>>();
    for (const CaptionWordPiece& piece : captionWords(line.stable, line.tentative)) {
        words->push_back(
            CaptionWord{
                .text = slint::SharedString(piece.text),
                .lookup = slint::SharedString(piece.lookup),
                .space_after = piece.spaceAfter,
                .stable = piece.stable,
            }
        );
    }
    return words;
}

template <typename Enum> std::vector<std::string> enumNames() {
    std::vector<std::string> names;
    for (std::string_view name : magic_enum::enum_names<Enum>()) {
        names.push_back(std::string(name));
    }
    return names;
}

} // namespace

AppWindow::AppWindow(const Settings& settings) :
    m_settings(settings),
    m_overlay(Overlay::create()),
    m_captionRows(std::make_shared<slint::VectorModel<CaptionLine>>()),
    m_captionBoard(settings.overlay.maxLines) {
    m_overlay->set_lines(m_captionRows);
    applyAppearance();
    connectOverlayCallbacks();
}

void AppWindow::run() {
    m_overlay->run(); // returns when the window closes or quit is requested
}

void AppWindow::onPauseToggled(std::function<void()> handler) {
    m_pauseToggledHandler = std::move(handler);
}

void AppWindow::onSettingsEdited(std::function<void(const Settings&)> handler) {
    m_settingsEditedHandler = std::move(handler);
}

void AppWindow::onWordClicked(std::function<void(const std::string& word)> handler) {
    m_wordClickedHandler = std::move(handler);
}

void AppWindow::onRecordingPlayed(
    std::function<void(const std::vector<uint8_t>& recording)> handler
) {
    m_recordingPlayedHandler = std::move(handler);
}

void AppWindow::applySettings(const Settings& settings) {
    Settings oldSettings = m_settings;
    m_settings = settings;
    applyAppearance();

    if (oldSettings.overlay.maxLines != m_settings.overlay.maxLines) {
        m_captionBoard.setMaxLines(m_settings.overlay.maxLines);
        showCaptions();
    }
}

void AppWindow::setPaused(bool paused) {
    m_overlay->set_paused(paused);
}

void AppWindow::showStatus(const std::string& message) {
    m_overlay->set_status(slint::SharedString(message));
}

// ----- Captions -----

void AppWindow::clearCaptions() {
    m_captionBoard.clear();
    showCaptions();
}

void AppWindow::showCaption(const Caption& caption) {
    m_captionBoard.applyCaption(caption);
    showCaptions();
}

void AppWindow::showTranslation(
    uint64_t captionId,
    uint64_t requestNumber,
    const std::string& text
) {
    m_captionBoard.applyTranslation(captionId, requestNumber, text);
    showCaptions();
}

void AppWindow::showCaptions() {
    std::vector<DisplayLine> lines = m_captionBoard.displayLines();

    // Remove or add rows so the counts match, then update only the rows whose content changed,
    // so the UI redraws as little as possible.
    while (m_captionRows->row_count() > lines.size()) {
        m_captionRows->erase(0);
        m_shownLines.erase(m_shownLines.begin());
    }
    while (m_captionRows->row_count() < lines.size()) {
        m_captionRows->push_back(CaptionLine{});
        m_shownLines.push_back(DisplayLine{});
    }

    for (size_t index = 0; index < lines.size(); index++) {
        const DisplayLine& line = lines[index];
        if (m_shownLines[index] == line) {
            continue;
        }
        bool wordsChanged = m_shownLines[index].stable != line.stable ||
                            m_shownLines[index].tentative != line.tentative;
        CaptionLine row = m_captionRows->row_data(index).value_or(CaptionLine{});
        if (wordsChanged || row.words == nullptr) {
            row.words = toCaptionWords(line);
        }
        row.translation = slint::SharedString(line.translation);
        row.is_final = line.isFinal;
        m_captionRows->set_row_data(index, row);
        m_shownLines[index] = line;
    }
}

// ----- Problems -----

void AppWindow::showProblem(bool isError, const std::string& summary) {
    // A warning doesn't replace an error that is still on screen.
    bool errorShown = m_overlay->get_problem_is_error() && !m_overlay->get_problem().empty();
    if (!isError && errorShown) {
        return;
    }

    m_overlay->set_problem(slint::SharedString(summary));
    m_overlay->set_problem_is_error(isError);
    m_problemTimer.start(slint::TimerMode::SingleShot, s_problemDisplayTime, [&]() {
        dismissProblem();
    });
}

void AppWindow::dismissProblem() {
    m_problemTimer.stop();
    m_overlay->set_problem("");
    m_overlay->set_problem_is_error(false);
}

// ----- Caption window -----

void AppWindow::connectOverlayCallbacks() {
    m_overlay->on_drag_moved([&](float deltaX, float deltaY) {
        moveWindowBy(m_overlay->window(), deltaX, deltaY);
    });
    m_overlay->on_look_up([&](int lineIndex, int wordIndex, float wordX) {
        lookUpWord(lineIndex, wordIndex, wordX);
    });
    m_overlay->on_open_settings([&]() {
        openSettingsWindow();
    });
    m_overlay->on_toggle_pause([&]() {
        if (m_pauseToggledHandler) {
            m_pauseToggledHandler();
        }
    });
    m_overlay->on_quit([]() {
        slint::quit_event_loop();
    });
    m_overlay->on_dismiss_problem([&]() {
        dismissProblem();
    });
}

void AppWindow::applyAppearance() {
    const OverlaySettings& appearance = m_settings.overlay;
    slint::Color white = slint::Color::from_rgb_uint8(255, 255, 255);
    slint::Color softYellow = slint::Color::from_rgb_uint8(255, 217, 102);

    m_overlay->set_bg_opacity(appearance.opacity);
    m_overlay->set_font_size(appearance.fontSize);
    m_overlay->set_translation_font_size(appearance.translationFontSize);
    m_overlay->set_caption_width(appearance.width);
    m_overlay->set_show_original(appearance.showOriginal);
    m_overlay->set_show_translation(appearance.showTranslation);
    m_overlay->set_text_color(parseHexColor(appearance.textColor, white));
    m_overlay->set_translation_color(parseHexColor(appearance.translationColor, softYellow));
    m_overlay->set_bg_color(parseHexColor(appearance.backgroundColor, slint::Color{}));

    // The font chosen in the settings, or else the operating system's font for each language
    // (see SystemFont.h).
    std::string originalFont = appearance.fontFamily;
    std::string translationFont = appearance.fontFamily;
    if (appearance.fontFamily.empty()) {
        originalFont = systemFontFor(m_settings.asr.language);
        translationFont = systemFontFor(m_settings.translation.targetLanguage);
    }
    m_overlay->set_original_font_family(slint::SharedString(originalFont));
    m_overlay->set_translation_font_family(slint::SharedString(translationFont));
}

// ----- Settings window -----

void AppWindow::openSettingsWindow() {
    if (m_settingsWindowVisible) {
        (*m_settingsWindow)->show(); // already open: just bring it forward
        return;
    }

    // A new window each time, so it starts from the current settings.
    m_settingsWindow = SettingsWindow::create();
    slint::ComponentHandle<SettingsWindow>& window = *m_settingsWindow;

    std::vector<std::string> devices = {s_systemDefaultDevice};
    for (const std::string& device : SystemAudioCapture::listDevices()) {
        devices.push_back(device);
    }
    window->set_devices(toStringList(devices));
    window->set_models(toStringList(enumNames<MoonshineModel>()));
    window->set_translators(toStringList(translatorChoices()));
    window->set_openai_compatible_translator(slint::SharedString(openAiCompatibleChoice()));
    window->set_openai_model_placeholder(
        slint::SharedString(TranslationSettings::s_openAiModelPlaceholder)
    );
    if (m_settings.translation.missingRequiredOpenAiFields()) {
        window->set_openai_validation_error(
            slint::SharedString(TranslationSettings::s_openAiFieldsRequired)
        );
    }
    window->set_fonts(std::make_shared<slint::VectorModel<FontChoice>>(fontChoices()));
    window->set_themes(std::make_shared<slint::VectorModel<ThemeChoice>>(themeChoices()));
    window->set_s(settingsToForm(m_settings));

    window->on_apply([&](const UiSettings& form) {
        onSettingsFormChanged(form);
    });
    window->on_open_settings([&]() {
        openSettingsWindow();
    });
    window->on_close_clicked([&]() {
        closeSettingsWindow();
    });
    // The window's own close button.
    window->window().on_close_requested([&]() {
        closeSettingsWindow();
        return slint::CloseRequestResponse::HideWindow;
    });

    // The caption window floats above everything and would otherwise cover the settings.
    m_overlay->set_stay_on_top(false);
    window->show();
    m_settingsWindowVisible = true;
}

void AppWindow::closeSettingsWindow() {
    if (m_settingsWindow.has_value()) {
        (*m_settingsWindow)->hide();
    }
    m_settingsWindowVisible = false;
    m_overlay->set_stay_on_top(true);
}

void AppWindow::onSettingsFormChanged(const UiSettings& form) {
    Settings edited = formToSettings(form, m_settings);
    const bool missingFields = edited.translation.missingRequiredOpenAiFields();
    (*m_settingsWindow)
        ->set_openai_validation_error(
            slint::SharedString(missingFields ? TranslationSettings::s_openAiFieldsRequired : "")
        );
    if (missingFields) {
        edited.translation = m_settings.translation;
    }
    if (edited != m_settings && m_settingsEditedHandler) {
        m_settingsEditedHandler(edited); // App applies them, which calls applySettings()
    }
}

// ----- Dictionary window -----

void AppWindow::lookUpWord(int lineIndex, int wordIndex, float wordX) {
    if (lineIndex < 0 || static_cast<size_t>(lineIndex) >= m_shownLines.size()) {
        return;
    }
    const DisplayLine& line = m_shownLines[lineIndex];
    std::vector<CaptionWordPiece> words = captionWords(line.stable, line.tentative);
    if (wordIndex < 0 || static_cast<size_t>(wordIndex) >= words.size()) {
        return;
    }
    const std::string& word = words[wordIndex].lookup;
    if (word.empty()) {
        return;
    }

    openDictionaryWindow(word, wordX);
    if (m_wordClickedHandler) {
        m_wordClickedHandler(word);
    }
}

void AppWindow::openDictionaryWindow(const std::string& word, float wordX) {
    if (!m_dictionaryWindow.has_value()) {
        m_dictionaryWindow = DictionaryWindow::create();
        slint::ComponentHandle<DictionaryWindow>& window = *m_dictionaryWindow;
        window->on_open_settings([&]() {
            openSettingsWindow();
        });
        window->on_close_clicked([&]() {
            closeDictionaryWindow();
        });
        window->on_drag_moved([&](float deltaX, float deltaY) {
            moveWindowBy((*m_dictionaryWindow)->window(), deltaX, deltaY);
        });
        window->on_play([&](int index) {
            const std::vector<Pronunciation>& pronunciations = m_dictionaryEntry.pronunciations;
            if (index >= 0 && static_cast<size_t>(index) < pronunciations.size() &&
                m_recordingPlayedHandler) {
                m_recordingPlayedHandler(pronunciations[index].recording);
            }
        });
    }

    m_clickedWordX = wordX;
    m_dictionaryEntry = DictionaryEntry{.word = word};
    m_overlay->set_selected_word(slint::SharedString(word));
    showDictionaryMessage("Looking up…");
    (*m_dictionaryWindow)->show();
}

void AppWindow::closeDictionaryWindow() {
    if (m_dictionaryWindow.has_value()) {
        (*m_dictionaryWindow)->hide();
    }
    m_overlay->set_selected_word("");
}

void AppWindow::showDictionaryEntry(const DictionaryEntry& entry) {
    if (!m_dictionaryWindow.has_value()) {
        return;
    }
    m_dictionaryEntry = entry;
    slint::ComponentHandle<DictionaryWindow>& window = *m_dictionaryWindow;

    auto pronunciations = std::make_shared<slint::VectorModel<DictionaryPronunciation>>();
    for (const Pronunciation& pronunciation : entry.pronunciations) {
        pronunciations->push_back(
            DictionaryPronunciation{
                .accent = slint::SharedString(pronunciation.accent),
                .ipa = slint::SharedString(pronunciation.ipa),
                .has_recording = !pronunciation.recording.empty(),
            }
        );
    }
    auto senses = std::make_shared<slint::VectorModel<DictionarySense>>();
    for (const Sense& sense : entry.senses) {
        auto definitions = std::make_shared<slint::VectorModel<DictionaryDefinition>>();
        for (const Definition& definition : sense.definitions) {
            definitions->push_back(
                DictionaryDefinition{
                    .text = slint::SharedString(definition.definition),
                    .example = slint::SharedString(definition.example),
                    .synonyms = slint::SharedString(joined(definition.synonyms, ", ")),
                }
            );
        }
        senses->push_back(
            DictionarySense{
                .part_of_speech = slint::SharedString(sense.partOfSpeech),
                .definitions = definitions,
            }
        );
    }

    window->set_word(slint::SharedString(entry.word));
    window->set_pronunciations(pronunciations);
    window->set_translation(slint::SharedString(entry.translation));
    window->set_senses(senses);
    window->set_message("");
    placeDictionaryWindow();
}

void AppWindow::showDictionaryMessage(const std::string& message) {
    if (!m_dictionaryWindow.has_value()) {
        return;
    }
    slint::ComponentHandle<DictionaryWindow>& window = *m_dictionaryWindow;
    window->set_word(slint::SharedString(m_dictionaryEntry.word));
    window->set_pronunciations(std::make_shared<slint::VectorModel<DictionaryPronunciation>>());
    window->set_translation("");
    window->set_senses(std::make_shared<slint::VectorModel<DictionarySense>>());
    window->set_message(slint::SharedString(message));
    placeDictionaryWindow();
}

void AppWindow::placeDictionaryWindow() {
    slint::ComponentHandle<DictionaryWindow>& dictionary = *m_dictionaryWindow;
    slint::Window& captions = m_overlay->window();
    float scale = captions.scale_factor();
    constexpr float gap = 8;

    slint::PhysicalPosition captionsAt = captions.position();
    slint::PhysicalSize captionsSize = captions.size();
    auto width = static_cast<int32_t>(dictionary->get_card_width() * scale);
    auto height = static_cast<int32_t>(dictionary->get_card_height() * scale);

    // Starts a little left of the word, but stays within the caption window's width.
    int32_t x = captionsAt.x + static_cast<int32_t>((m_clickedWordX - 24) * scale);
    x = std::min(x, captionsAt.x + static_cast<int32_t>(captionsSize.width) - width);
    x = std::max(x, captionsAt.x);

    // The screen size isn't known; "above" fits whenever the captions aren't at the very top.
    int32_t above = captionsAt.y - height - static_cast<int32_t>(gap * scale);
    int32_t below = captionsAt.y + static_cast<int32_t>(captionsSize.height + gap * scale);
    dictionary->window().set_position(slint::PhysicalPosition({x, above >= 0 ? above : below}));
}

} // namespace ui
