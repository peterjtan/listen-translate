#include "DataFolder.h"

#include <stdexcept>

#if defined(_WIN32)
#include <string>
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <climits> // PATH_MAX
#endif

namespace {

// Each OS's own way to ask for the running executable's full path. Only the current OS's
// function is compiled.

#if defined(_WIN32)

std::filesystem::path windowsExecutablePath() {
    std::wstring buffer(MAX_PATH, L'\0');
    while (true) {
        DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            throw std::runtime_error("Could not find the executable's location");
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return buffer;
        }
        buffer.resize(buffer.size() * 2); // the path was cut off: try a bigger buffer
    }
}

#elif defined(__APPLE__)

// Through the bundle API; inside Listen Translate.app this is Contents/MacOS/Listen Translate.
std::filesystem::path macExecutablePath() {
    CFURLRef url = CFBundleCopyExecutableURL(CFBundleGetMainBundle());
    if (url == nullptr) {
        throw std::runtime_error("Could not find the executable's location");
    }
    char path[PATH_MAX];
    bool converted =
        CFURLGetFileSystemRepresentation(url, true, reinterpret_cast<UInt8*>(path), sizeof(path));
    CFRelease(url);
    if (!converted) {
        throw std::runtime_error("Could not find the executable's location");
    }
    return path;
}

#else

std::filesystem::path linuxExecutablePath() {
    return "/proc/self/exe"; // a link to the executable, resolved by canonical() below
}

#endif

// The full path of the running executable, with symbolic links resolved.
std::filesystem::path executablePath() {
#if defined(_WIN32)
    return std::filesystem::canonical(windowsExecutablePath());
#elif defined(__APPLE__)
    return std::filesystem::canonical(macExecutablePath());
#else
    return std::filesystem::canonical(linuxExecutablePath());
#endif
}

} // namespace

std::filesystem::path dataFolder() {
    // Worked out once: the executable doesn't move while running.
    static const std::filesystem::path s_dataFolder = executablePath().parent_path() / "data";
    return s_dataFolder;
}
