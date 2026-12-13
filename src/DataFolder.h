#pragma once

// Where the app keeps its files: a "data" folder next to the executable (on macOS inside the
// app bundle, in listen-translate.app/Contents/MacOS/), e.g.
//   listen-translate          (the executable)
//   data/settings.json
//   data/models/en-TinyStreaming/...
//
// Keeping everything beside the executable makes the app portable: copy or move the folder and
// the settings and downloaded models come along; delete it and nothing is left behind.

#include <filesystem>

// The data folder (it may not exist yet). Throws std::runtime_error if the executable's own
// location can't be determined.
std::filesystem::path dataFolder();
