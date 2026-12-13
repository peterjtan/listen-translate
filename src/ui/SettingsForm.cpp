#include "ui/SettingsForm.h"

#include "Problems.h"

#include <algorithm>
#include <cmath>
#include <magic_enum/magic_enum.hpp>

namespace ui {

namespace {

slint::SharedString toUi(const std::string& text) {
    return slint::SharedString(text);
}

std::string fromUi(const slint::SharedString& text) {
    std::string value = std::string(std::string_view(text));
    // Trim surrounding spaces.
    size_t first = value.find_first_not_of(" \t");
    size_t last = value.find_last_not_of(" \t");
    if (first == std::string::npos) {
        return "";
    }
    return value.substr(first, last - first + 1);
}

struct TranslatorChoice {
    TranslatorEngine engine;
    const char* name;
};

// What the provider dropdown shows for each engine.
const TranslatorChoice s_translatorChoices[] = {
    {TranslatorEngine::None, "None"},
    {TranslatorEngine::Google, "Google"},
    {TranslatorEngine::OpenAiCompatible, "OpenAI Compatible"},
};

slint::SharedString translatorToUi(TranslatorEngine engine) {
    for (const TranslatorChoice& choice : s_translatorChoices) {
        if (choice.engine == engine) {
            return slint::SharedString(choice.name);
        }
    }
    return slint::SharedString("None");
}

TranslatorEngine translatorFromUi(const slint::SharedString& name) {
    for (const TranslatorChoice& choice : s_translatorChoices) {
        if (std::string_view(name) == choice.name) {
            return choice.engine;
        }
    }
    return TranslatorEngine::None;
}

struct FontPreset {
    const char* label;
    const char* family; // "" = Slint's default font
};

// Fonts that come with each OS, so a choice never silently falls back to the default.
const FontPreset s_fontPresets[] = {
    {"Default", ""},
#if defined(__APPLE__)
    {"Serif", "Georgia"},
    {"Monospace", "Menlo"},
    {"Casual", "Chalkboard SE"},
#elif defined(_WIN32)
    {"Serif", "Georgia"},
    {"Monospace", "Consolas"},
    {"Casual", "Comic Sans MS"},
#else
    // DejaVu comes with almost every desktop Linux; no casual font does.
    {"Serif", "DejaVu Serif"},
    {"Monospace", "DejaVu Sans Mono"},
#endif
};

struct ThemePreset {
    const char* name;
    const char* background;
    const char* text;
    const char* translation;
};

// Contrast on a solid background (WCAG): captions 11.6:1 or more, translations 5.6:1 or more.
const ThemePreset s_themePresets[] = {
    {"Dark", "#000000", "#FFFFFF", "#FFD966"},
    {"Light", "#FFFFFF", "#1F1F1F", "#0B57D0"},
    {"Cream", "#F7F3E6", "#3B3024", "#9A4A00"},
    {"Green", "#A6F2A6", "#0F2A12", "#0B5E2E"},
    {"Cyan", "#A6F0FF", "#0B2530", "#005A8C"},
    {"Yellow", "#FFFF73", "#1F1F00", "#9A3000"},
};

template <typename Enum> slint::SharedString enumToUi(Enum value) {
    return slint::SharedString(magic_enum::enum_name(value));
}

template <typename Enum> Enum enumFromUi(const slint::SharedString& name, Enum fallback) {
    std::optional<Enum> value = magic_enum::enum_cast<Enum>(std::string_view(name));
    return value.value_or(fallback);
}

} // namespace

slint::Color parseHexColor(const std::string& text, slint::Color fallback) {
    bool looksValid = text.size() == 7 && text[0] == '#';
    if (!looksValid) {
        return fallback;
    }
    try {
        unsigned long value = std::stoul(text.substr(1), nullptr, 16);
        auto red = static_cast<uint8_t>((value >> 16) & 0xFF);
        auto green = static_cast<uint8_t>((value >> 8) & 0xFF);
        auto blue = static_cast<uint8_t>(value & 0xFF);
        return slint::Color::from_rgb_uint8(red, green, blue);
    } catch (const std::exception&) {
        return fallback;
    }
}

std::vector<std::string> translatorChoices() {
    std::vector<std::string> names;
    for (const TranslatorChoice& choice : s_translatorChoices) {
        names.push_back(choice.name);
    }
    return names;
}

std::string openAiCompatibleChoice() {
    return std::string(std::string_view(translatorToUi(TranslatorEngine::OpenAiCompatible)));
}

std::vector<FontChoice> fontChoices() {
    std::vector<FontChoice> choices;
    for (const FontPreset& preset : s_fontPresets) {
        choices.push_back(FontChoice{.label = preset.label, .family = preset.family});
    }
    return choices;
}

std::vector<ThemeChoice> themeChoices() {
    std::vector<ThemeChoice> choices;
    for (const ThemePreset& preset : s_themePresets) {
        choices.push_back(
            ThemeChoice{
                .name = preset.name,
                .background = parseHexColor(preset.background, {}),
                .text = parseHexColor(preset.text, {}),
                .translation = parseHexColor(preset.translation, {}),
                .background_hex = preset.background,
                .text_hex = preset.text,
                .translation_hex = preset.translation,
            }
        );
    }
    return choices;
}

UiSettings settingsToForm(const Settings& settings) {
    const OverlaySettings& overlay = settings.overlay;
    const AsrSettings& asr = settings.asr;
    const TranslationSettings& translation = settings.translation;

    UiSettings form;

    // Appearance
    form.opacity = overlay.opacity;
    form.font_size = overlay.fontSize;
    form.translation_font_size = overlay.translationFontSize;
    form.width = overlay.width;
    form.max_lines = overlay.maxLines;
    form.show_original = overlay.showOriginal;
    form.show_translation = overlay.showTranslation;
    form.text_color = toUi(overlay.textColor);
    form.translation_color = toUi(overlay.translationColor);
    form.background_color = toUi(overlay.backgroundColor);
    form.font_family = toUi(overlay.fontFamily);

    // Speech
    form.device =
        toUi(settings.audio.device.empty() ? s_systemDefaultDevice : settings.audio.device);
    form.language = toUi(asr.language);
    form.moonshine_model = enumToUi(asr.moonshineModel);
    form.model_dir = toUi(asr.modelDir);
    form.update_interval_ms = asr.updateIntervalMs;
    form.stability_passes = asr.stabilityPasses;
    form.held_back_words = asr.heldBackWords;

    // Translation
    form.translator = translatorToUi(translation.engine);
    form.target_language = toUi(translation.targetLanguage);
    form.translate_partials = translation.translatePartials;
    form.partial_debounce_ms = translation.partialDebounceMs;
    form.google_api_key = toUi(translation.googleApiKey);
    form.openai_base_url = toUi(translation.openAiBaseUrl);
    form.openai_api_key = toUi(translation.openAiApiKey);
    form.openai_model = toUi(translation.openAiModel);
    form.openai_request_fields = toUi(translation.openAiResponsesFields.dump());

    return form;
}

Settings formToSettings(const UiSettings& form, const Settings& current) {
    Settings settings = current;

    OverlaySettings& overlay = settings.overlay;
    // Sliders produce in-between values (29.88); keep whole pixels and whole percent.
    overlay.opacity = std::round(form.opacity * 100.0f) / 100.0f;
    overlay.fontSize = std::round(form.font_size);
    overlay.translationFontSize = std::round(form.translation_font_size);
    overlay.width = std::round(form.width);
    overlay.maxLines = std::max(form.max_lines, 1);
    overlay.showOriginal = form.show_original;
    overlay.showTranslation = form.show_translation;
    overlay.textColor = fromUi(form.text_color);
    overlay.translationColor = fromUi(form.translation_color);
    overlay.backgroundColor = fromUi(form.background_color);
    overlay.fontFamily = fromUi(form.font_family);

    std::string device = fromUi(form.device);
    if (device == s_systemDefaultDevice) {
        device = "";
    }
    settings.audio.device = device;

    AsrSettings& asr = settings.asr;
    asr.language = fromUi(form.language);
    asr.moonshineModel = enumFromUi(form.moonshine_model, MoonshineModel::TinyStreaming);
    asr.modelDir = fromUi(form.model_dir);
    asr.updateIntervalMs = std::max(form.update_interval_ms, 20);
    asr.stabilityPasses = std::max(form.stability_passes, 1);
    asr.heldBackWords = std::max(form.held_back_words, 0);

    TranslationSettings& translation = settings.translation;
    translation.engine = translatorFromUi(form.translator);
    translation.targetLanguage = fromUi(form.target_language);
    translation.translatePartials = form.translate_partials;
    translation.partialDebounceMs = std::max(form.partial_debounce_ms, 0);
    translation.googleApiKey = fromUi(form.google_api_key);
    translation.openAiBaseUrl = fromUi(form.openai_base_url);
    translation.openAiApiKey = fromUi(form.openai_api_key);
    translation.openAiModel = fromUi(form.openai_model);
    const std::string requestFields = fromUi(form.openai_request_fields);
    const auto parsed =
        nlohmann::json::parse(requestFields.empty() ? "{}" : requestFields, nullptr, false);
    if (parsed.is_object()) {
        translation.openAiResponsesFields = parsed;
    } else {
        reportWarning(
            "Request fields must be a JSON object like {\"temperature\": 0.2}; kept the previous "
            "ones.",
            "Not a JSON object: " + requestFields
        );
    }

    return settings;
}

} // namespace ui
