#include "Settings.h"

#include "DataFolder.h"
#include "Problems.h"

#include <filesystem>
#include <fstream>

static std::filesystem::path settingsFilePath() {
    return dataFolder() / "settings.json";
}

Settings Settings::load() {
    std::filesystem::path path = settingsFilePath();
    if (!std::filesystem::exists(path)) {
        return Settings{};
    }

    try {
        std::ifstream file(path);
        nlohmann::json json = nlohmann::json::parse(file);
        return json.get<Settings>();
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
