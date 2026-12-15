#pragma once

// User settings, saved as JSON in data/settings.json next to the executable (see DataFolder.h).
//
// The values written next to each field are the defaults a new user gets. Fields missing from
// the file also get their default, so old settings files keep working when fields are added.

#include <nlohmann/json.hpp>
#include <string>

// ----- Look of the caption window -----

struct OverlaySettings {
    // Background opacity, from 0.0 (fully transparent) to 1.0 (solid).
    float opacity = 0.55f;
    float fontSize = 26.0f;
    float translationFontSize = 22.0f;
    float width = 900.0f;
    // How many caption lines to show (previous lines + the current one).
    int maxLines = 2;
    bool showOriginal = true;
    bool showTranslation = true;
    std::string textColor = "#FFFFFF";
    std::string translationColor = "#FFD966";
    std::string backgroundColor = "#000000";
    // Font family name for the captions, as installed on the system. Empty = the UI's default.
    std::string fontFamily;

    bool operator==(const OverlaySettings& other) const = default;
};

// ----- Audio capture -----

struct AudioSettings {
    // Output device to capture. Empty means the system default.
    std::string device;

    bool operator==(const AudioSettings& other) const = default;
};

// ----- Speech recognition -----

enum class AsrEngine {
    Moonshine,
};

// Moonshine streaming model sizes. The numbers match MOONSHINE_MODEL_ARCH_* in Moonshine's API.
enum class MoonshineModel {
    TinyStreaming = 2,
    SmallStreaming = 4,
    MediumStreaming = 5,
};

struct AsrSettings {
    AsrEngine engine = AsrEngine::Moonshine;
    // The spoken language, e.g. "en", "zh", "ja", "es".
    std::string language = "en";
    MoonshineModel moonshineModel = MoonshineModel::TinyStreaming;
    // Use model files from this folder. Empty means: download automatically.
    std::string modelDir;
    // How often to check the recognizer for new results. (Moonshine itself re-analyzes once
    // 200 ms of new audio has arrived, so this mainly sets how quickly results are picked up.)
    int updateIntervalMs = 100;
    // Words are locked once this many guesses in a row agree on them.
    // Higher = fewer visible corrections, but words lock a little later.
    int stabilityPasses = 2;
    // The last words of an unfinished sentence are the most likely to change; this many are
    // held back until the sentence ends or later guesses confirm them.
    // Higher = less flicker, but words appear later (each word ≈ 150 ms more delay).
    int heldBackWords = 0;

    bool operator==(const AsrSettings& other) const = default;
};

// ----- Translation -----

enum class TranslatorEngine {
    None,
    Google,
    // Any endpoint implementing the OpenAI Responses API.
    OpenAiCompatible,
};

struct TranslationSettings {
    static constexpr char s_openAiModelPlaceholder[] = "gpt-6-luna";
    static constexpr char s_openAiFieldsRequired[] = "Enter a base URL, API key, and model.";

    TranslatorEngine engine = TranslatorEngine::None;
    std::string targetLanguage = "zh-CN";
    // Also translate the sentence that is still being spoken, not only finished ones.
    bool translatePartials = true;
    // Minimum time between translations of the same unfinished sentence. 0 translates every
    // change; at most 3 requests run at once (see TranslationWorker.h), which limits the cost.
    int partialDebounceMs = 0;
    std::string googleApiKey;
    std::string openAiBaseUrl = "https://api.openai.com/v1";
    std::string openAiApiKey;
    std::string openAiModel;
    // Extra fields for the Responses API request, as the provider documents them, e.g.
    // {"temperature": 0.2}. They can't replace "model", "instructions", "input" or "stream".
    // Remove "reasoning" for models that don't accept it.
    // (Named differently from the earlier Chat Completions fields, whose "reasoning_effort"
    // the Responses API rejects, so old settings files start from this default.)
    nlohmann::json openAiResponsesFields = {
        {"reasoning", {{"effort", "none"}}},
        {"store", false},
        {"temperature", 0},
    };

    bool missingRequiredOpenAiFields() const;
    bool operator==(const TranslationSettings& other) const = default;
};

// ----- Everything together -----

struct Settings {
    OverlaySettings overlay;
    AudioSettings audio;
    AsrSettings asr;
    TranslationSettings translation;

    bool operator==(const Settings& other) const = default;

    // Loads settings from disk, or returns the defaults if there is no valid file yet.
    static Settings load();

    void save() const;
};

// ----- JSON mapping -----
// Each line below generates to_json/from_json for one type. "WITH_DEFAULT" means fields missing
// from the JSON keep the default values written above.

NLOHMANN_JSON_SERIALIZE_ENUM(
    AsrEngine,
    {
        {AsrEngine::Moonshine, "Moonshine"},
    }
)

NLOHMANN_JSON_SERIALIZE_ENUM(
    MoonshineModel,
    {
        {MoonshineModel::TinyStreaming, "TinyStreaming"},
        {MoonshineModel::SmallStreaming, "SmallStreaming"},
        {MoonshineModel::MediumStreaming, "MediumStreaming"},
    }
)

NLOHMANN_JSON_SERIALIZE_ENUM(
    TranslatorEngine,
    {
        {TranslatorEngine::None, "None"},
        {TranslatorEngine::Google, "Google"},
        {TranslatorEngine::OpenAiCompatible, "OpenAiCompatible"},
        // Older settings files: only read, never written (the first match is written).
        {TranslatorEngine::OpenAiCompatible, "OpenAi"},
    }
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(
    OverlaySettings,
    opacity,
    fontSize,
    translationFontSize,
    width,
    maxLines,
    showOriginal,
    showTranslation,
    textColor,
    translationColor,
    backgroundColor,
    fontFamily
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(AudioSettings, device)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(
    AsrSettings,
    engine,
    language,
    moonshineModel,
    modelDir,
    updateIntervalMs,
    stabilityPasses,
    heldBackWords
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(
    TranslationSettings,
    engine,
    targetLanguage,
    translatePartials,
    partialDebounceMs,
    googleApiKey,
    openAiBaseUrl,
    openAiApiKey,
    openAiModel,
    openAiResponsesFields
)

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT(Settings, overlay, audio, asr, translation)
