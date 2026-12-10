#include "asr/ModelDownloader.h"

#include "DataFolder.h"
#include "Problems.h"

#include <cpr/cpr.h>
#ifdef ERROR
#undef ERROR // Windows macro (from wingdi.h, through cpr) that breaks an enum in moonshine-cpp.h
#endif
#include <filesystem>
#include <fstream>
#include <magic_enum/magic_enum.hpp>
#include <moonshine-cpp.h>
#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace fs = std::filesystem;

namespace {

struct ModelFile {
    std::string name;
    std::string url;
    uint64_t sizeInBytes = 0; // 0 when the manifest doesn't say
};

// The manifest looks like:
//   {"groups": [{"files": [{"name": "encoder.ort", "url": "https://...", "size": 12345}]}]}
std::vector<ModelFile> fetchModelFileList(const std::string& language, MoonshineModel model) {
    std::string modelArch = std::to_string(static_cast<int>(model));
    std::string manifestText;
    try {
        manifestText =
            moonshine::Transcriber::getDependencies(language, {{"model_arch", modelArch}});
    } catch (const std::exception& error) {
        throw UserFacingError(
            "No speech model for the language \"" + language +
                "\". Check the spoken language in Settings.",
            "No Moonshine " + std::string(magic_enum::enum_name(model)) + " model for language '" +
                language + "': " + error.what()
        );
    }

    nlohmann::json manifest = nlohmann::json::parse(manifestText);
    std::vector<ModelFile> files;
    for (const nlohmann::json& group : manifest["groups"]) {
        for (const nlohmann::json& file : group["files"]) {
            ModelFile modelFile;
            modelFile.name = file["name"].get<std::string>();
            modelFile.url = file["url"].get<std::string>();
            if (file.contains("size") && file["size"].is_number()) {
                modelFile.sizeInBytes = file["size"].get<uint64_t>();
            }
            files.push_back(modelFile);
        }
    }
    return files;
}

fs::path modelFolder(const std::string& language, MoonshineModel model) {
    std::string folderName = language + "-" + std::string(magic_enum::enum_name(model));
    return dataFolder() / "models" / folderName;
}

} // namespace

std::string ensureMoonshineModel(
    const std::string& language,
    MoonshineModel model,
    const ProgressCallback& reportProgress,
    const std::atomic<bool>& cancelRequested
) {
    fs::path folder = modelFolder(language, model);
    fs::create_directories(folder);

    std::vector<ModelFile> missingFiles;
    for (const ModelFile& file : fetchModelFileList(language, model)) {
        if (!fs::exists(folder / file.name)) {
            missingFiles.push_back(file);
        }
    }

    uint64_t totalBytes = 0;
    for (const ModelFile& file : missingFiles) {
        totalBytes += file.sizeInBytes;
    }
    uint64_t bytesFromFinishedFiles = 0;

    for (const ModelFile& file : missingFiles) {
        spdlog::info("Downloading {}", file.url);

        // Write to "<name>.part" first and rename at the end, so an interrupted download never
        // leaves a broken file that looks complete.
        fs::path partialPath = folder / (file.name + ".part");
        std::ofstream output(partialPath, std::ios::binary);
        if (!output) {
            throw UserFacingError(
                "Couldn't save the speech model. Make sure the app's folder can be written to.",
                "Can't create " + partialPath.string()
            );
        }

        // Called by cpr while downloading. Returning false cancels the download.
        auto onProgress = [&](cpr::cpr_off_t /*downloadTotal*/,
                              cpr::cpr_off_t downloadedNow,
                              cpr::cpr_off_t /*uploadTotal*/,
                              cpr::cpr_off_t /*uploadedNow*/,
                              intptr_t /*userData*/) {
            if (totalBytes > 0) {
                uint64_t done = bytesFromFinishedFiles + static_cast<uint64_t>(downloadedNow);
                uint64_t percent = done * 100 / totalBytes;
                reportProgress("Downloading speech model… " + std::to_string(percent) + "%");
            }
            return !cancelRequested;
        };

        cpr::Response response =
            cpr::Download(output, cpr::Url{file.url}, cpr::ProgressCallback{onProgress});
        output.close();
        // A failed write (such as a full disk) must not leave a broken file that looks complete.
        bool written = !output.fail();

        if (cancelRequested) {
            fs::remove(partialPath);
            return folder.string();
        }
        if (response.error || response.status_code != 200) {
            fs::remove(partialPath);
            throw UserFacingError(
                "Couldn't download the speech model. Check your internet connection.",
                "Downloading " + file.url + " failed: HTTP " +
                    std::to_string(response.status_code) + " " + response.error.message
            );
        }
        if (!written) {
            fs::remove(partialPath);
            throw UserFacingError(
                "Couldn't save the speech model. Check that there is enough free disk space.",
                "Writing " + partialPath.string() + " failed"
            );
        }

        fs::rename(partialPath, folder / file.name);
        bytesFromFinishedFiles += file.sizeInBytes;
    }

    return folder.string();
}
