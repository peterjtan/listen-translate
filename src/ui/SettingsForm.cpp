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

template <typename Enum> slint::SharedString enumToUi(Enum value) {
    return slint::SharedString(magic_enum::enum_name(value));
}

template <typename Enum> Enum enumFromUi(const slint::SharedString& name, Enum fallback) {
    std::optional<Enum> value = magic_enum::enum_cast<Enum>(std::string_view(name));
    return value.value_or(fallback);
}

} // namespace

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
