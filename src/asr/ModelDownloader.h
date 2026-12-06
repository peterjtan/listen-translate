#pragma once

// Downloads the Moonshine model on first run.
//
// Moonshine tells us which files a model needs (Transcriber::getDependencies returns a JSON
// manifest with file names, URLs and sizes), so no file names are hard-coded here.

#include "Settings.h"
#include "asr/SpeechRecognizer.h"

#include <atomic>
#include <string>

// Returns the folder containing the model, downloading any files that are missing, e.g.
// data/models/en-TinyStreaming next to the executable (see DataFolder.h).
// Throws std::runtime_error if the download fails.
std::string ensureMoonshineModel(
    const std::string& language,
    MoonshineModel model,
    const ProgressCallback& reportProgress,
    const std::atomic<bool>& cancelRequested
);
