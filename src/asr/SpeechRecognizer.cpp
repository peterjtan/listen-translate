#include "asr/SpeechRecognizer.h"

#include "Settings.h"
#include "asr/ModelDownloader.h"
#include "asr/MoonshineRecognizer.h"

std::unique_ptr<SpeechRecognizer> createSpeechRecognizer(
    const AsrSettings& settings,
    const ProgressCallback& reportProgress,
    const std::atomic<bool>& cancelRequested
) {
    switch (settings.engine) {
    case AsrEngine::Moonshine: {
        std::string modelDir = settings.modelDir;
        if (modelDir.empty()) {
            modelDir = ensureMoonshineModel(
                settings.language,
                settings.moonshineModel,
                reportProgress,
                cancelRequested
            );
        }
        if (cancelRequested) {
            return nullptr;
        }

        reportProgress("Loading model…");
        return std::make_unique<MoonshineRecognizer>(modelDir, settings.moonshineModel);
    }
    }
    throw std::runtime_error("Unknown speech recognition engine");
}
