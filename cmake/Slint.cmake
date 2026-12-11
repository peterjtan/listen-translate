# UI toolkit. Uses the prebuilt download where Slint publishes one (macOS arm64, Linux x86_64 and
# arm64); anywhere else (e.g. Windows, which only has an installer) an installed Slint must be
# found, or the configure stops. SLINT_VERSION is set at the top of CMakeLists.txt.
#
# Provides the Slint::Slint target, slint_target_sources(), and the slint_cpp-shared target
# (the shared library to copy next to executables).

set(SLINT_PREBUILT "")
if(APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "arm64")
    set(SLINT_PREBUILT "Darwin-arm64")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
    set(SLINT_PREBUILT "Linux-x86_64")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64")
    set(SLINT_PREBUILT "Linux-arm64")
endif()

if(SLINT_PREBUILT)
    CPMAddPackage(
        NAME SlintPrebuilt
        URL "https://github.com/slint-ui/slint/releases/download/v${SLINT_VERSION}/Slint-cpp-${SLINT_VERSION}-${SLINT_PREBUILT}.tar.gz"
        DOWNLOAD_ONLY YES
    )
    find_package(Slint REQUIRED PATHS "${SlintPrebuilt_SOURCE_DIR}/lib/cmake/Slint" NO_DEFAULT_PATH)
else()
    find_package(Slint QUIET)
    if(NOT Slint_FOUND)
        message(FATAL_ERROR
            "Slint has no prebuilt download for this platform (${CMAKE_SYSTEM_NAME} ${CMAKE_SYSTEM_PROCESSOR}). "
            "Install Slint ${SLINT_VERSION} (on Windows: the Slint-cpp-${SLINT_VERSION}-win64-MSVC-AMD64 or "
            "-ARM64 installer, matching the compiler, from "
            "https://github.com/slint-ui/slint/releases) and configure again, passing "
            "-DCMAKE_PREFIX_PATH=<install folder> if CMake doesn't find it.")
    endif()
endif()
