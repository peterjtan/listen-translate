#include "DataFolder.h"

#include <stdexcept>
#include <string>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace {

// The full path of the running executable, with symbolic links resolved.
std::filesystem::path executablePath() {
#if defined(_WIN32)
    std::wstring buffer(MAX_PATH, L'\0');
    while (true) {
        DWORD length =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0) {
            throw std::runtime_error("Could not find the executable's location");
        }
        if (length < buffer.size()) {
            buffer.resize(length);
            return std::filesystem::canonical(buffer);
        }
        buffer.resize(buffer.size() * 2); // the path was cut off: try a bigger buffer
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size); // asks for the required size
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        throw std::runtime_error("Could not find the executable's location");
    }
    return std::filesystem::canonical(buffer.c_str());
#else
    return std::filesystem::canonical("/proc/self/exe");
#endif
}

} // namespace

std::filesystem::path dataFolder() {
    // Worked out once: the executable doesn't move while running.
    static const std::filesystem::path s_dataFolder = executablePath().parent_path() / "data";
    return s_dataFolder;
}
