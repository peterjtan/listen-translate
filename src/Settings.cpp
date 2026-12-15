#include "Settings.h"

#include "DataFolder.h"
#include "Problems.h"

#include <filesystem>
#include <fstream>

static std::filesystem::path settingsFilePath() {
    return dataFolder() / "settings.json";
}

bool TranslationSettings::missingRequiredOpenAiFields() const {
    const auto isBlank = [](const std::string& value) {
        return value.find_first_not_of(" \t\r\n") == std::string::npos;
    };
    return engine == TranslatorEngine::OpenAiCompatible &&
           (isBlank(openAiBaseUrl) || isBlank(openAiApiKey) || isBlank(openAiModel));
}

Settings Settings::load() {
    std::filesystem::path path = settingsFilePath();
    if (!std::filesystem::exists(path)) {
        return Settings{};
    }

    try {
        std::ifstream file(path);
        nlohmann::json json = nlohmann::json::parse(file);
        Settings settings = json.get<Settings>();
        if (settings.translation.missingRequiredOpenAiFields()) {
            reportError(TranslationSettings::s_openAiFieldsRequired);
        }
        return settings;
    } catch (const std::exception& error) {
        reportWarning(
            "Couldn't read the settings file, so the defaults are used.",
            path.string() + ": " + error.what()
        );
        return Settings{};
    }
}

void Settings::save() const {
    std::filesystem::path path = settingsFilePath();
    try {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path);
        nlohmann::json json = *this;
        file << json.dump(4);
        file.close();
        // File streams report failures through their state, not exceptions.
        if (file.fail()) {
            reportError("Couldn't save the settings.", path.string() + ": write failed");
        }
    } catch (const std::exception& error) {
        reportError("Couldn't save the settings.", path.string() + ": " + error.what());
    }
}
