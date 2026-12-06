#include "App.h"
#include "DataFolder.h"

#include <exception>
#include <filesystem>
#include <memory>
#include <spdlog/cfg/env.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/spdlog.h>

namespace {

// Also writes the log to data/logs/listen-translate.log, starting a fresh file on every launch.
// If something goes wrong, that file has the details the on-screen message leaves out.
void startLogFile() {
    std::filesystem::path path = dataFolder() / "logs" / "listen-translate.log";
    try {
        std::filesystem::create_directories(path.parent_path());
        bool startFresh = true;
        auto fileSink =
            std::make_shared<spdlog::sinks::basic_file_sink_mt>(path.string(), startFresh);
        spdlog::default_logger()->sinks().push_back(fileSink);
        // Write each message right away, so nothing is lost if the app crashes.
        spdlog::flush_on(spdlog::level::trace);
    } catch (const std::exception& error) {
        spdlog::warn("No log file ({}): {}", path.string(), error.what());
    }
}

} // namespace

int main() {
    // Log level comes from the SPDLOG_LEVEL environment variable, e.g. SPDLOG_LEVEL=debug.
    spdlog::cfg::load_env_levels();

    startLogFile();

    try {
        spdlog::info("Data folder: {}", dataFolder().string());
        App app;
        app.run();
        return 0;
    } catch (const std::exception& error) {
        spdlog::critical("listen-translate failed to start: {}", error.what());
        return 1;
    }
}
