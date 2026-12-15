cmake_minimum_required(VERSION 3.24)

project(listen-translate VERSION 0.1.0 LANGUAGES C CXX)

# ---------------------------------------------------------------------------------------------
# Dependency versions. Change a version here; the next configure downloads it.
# ---------------------------------------------------------------------------------------------

set(CPM_DOWNLOAD_VERSION 0.43.2)
# SHA-256 of that CPM.cmake release; update it with the version (shasum -a 256 CPM.cmake).
set(CPM_DOWNLOAD_SHA256 49a3bef91ceb65bb66d57255e12d1ffd22abc2f6408fa9fe4534c544a2f232aa)

set(NLOHMANN_JSON_VERSION 3.12.0)
set(MAGIC_ENUM_VERSION 0.9.7)
set(SPDLOG_VERSION 1.15.3)
set(CPR_VERSION 1.12.0)
set(LIBOAI_VERSION 4.1.0)
set(UTFCPP_VERSION 4.0.6)
# dev-0.12 includes the desktop WASAPI process-loopback fix (miniaudio issue #484).
set(MINIAUDIO_VERSION c2fe41bd21d9909e28a6dc6e9a136ca95dc68d4c)
set(SLINT_VERSION 1.19.1)
set(MOONSHINE_VERSION 0.1.6)
# Only for Windows ARM64, where Moonshine is built from source: the ONNX Runtime version that
# Moonshine bundles for the other platforms (core/third-party/onnxruntime in its source).
set(ONNXRUNTIME_VERSION 1.23.2)
set(GOOGLETEST_VERSION 1.17.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON) # lets editors (clangd, VS Code) understand the code

if(MSVC)
    # Source files are UTF-8; std::format (spdlog) requires it with MSVC.
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
endif()

# Executables look for shared libraries (Slint, ONNX Runtime) in their own folder, so the folder
# can be copied anywhere and still run.
if(APPLE)
    set(CMAKE_BUILD_RPATH "@executable_path")
elseif(UNIX)
    set(CMAKE_BUILD_RPATH "$ORIGIN")
endif()

if(APPLE)
    enable_language(OBJCXX) # the macOS system-audio tap is written in Objective-C++
    # System-audio capture (Core Audio process taps) needs macOS 14.2+.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "14.2" CACHE STRING "Minimum macOS version")
endif()

# ---------------------------------------------------------------------------------------------
# Dependencies (see the files in cmake/).
# ---------------------------------------------------------------------------------------------

include(cmake/CPM.cmake)          # package manager + cmake-cache/ download folder
include(cmake/Dependencies.cmake) # json, magic_enum, spdlog, cpr, liboai, utfcpp, miniaudio
include(cmake/Slint.cmake)        # UI toolkit
include(cmake/Moonshine.cmake)    # on-device speech recognition

# ---------------------------------------------------------------------------------------------
# The application. Everything except main.cpp goes into a library so the tests can use it.
# ---------------------------------------------------------------------------------------------

add_library(listen_translate_core STATIC
    src/App.cpp
    src/DataFolder.cpp
    src/Pipeline.cpp
    src/Settings.cpp
    src/Stabilizer.cpp
    src/Problems.cpp
    src/audio/MiniaudioImplementation.cpp
    src/audio/SoundPlayer.cpp
    src/audio/SystemAudioCapture.cpp
    src/asr/ModelDownloader.cpp
    src/asr/MoonshineRecognizer.cpp
    src/asr/SpeechRecognizer.cpp
    src/dictionary/DictionaryServices.cpp
    src/dictionary/WordLookup.cpp
    src/translate/GoogleTranslator.cpp
    src/translate/OpenAiCompatibleTranslator.cpp
    src/translate/TranslationWorker.cpp
    src/translate/Translator.cpp
    src/ui/AppWindow.cpp
    src/ui/CaptionBoard.cpp
    src/ui/CaptionWords.cpp
    src/ui/SettingsForm.cpp
    src/ui/SystemFont.cpp
)

if(WIN32)
    # Windows Runtime: asks Windows which font to use for a language (src/ui/SystemFont.cpp).
    target_link_libraries(listen_translate_core PUBLIC windowsapp)
endif()

if(APPLE)
    # macOS needs a Core Audio "tap" to expose system audio as an input device for miniaudio.
    target_sources(listen_translate_core PRIVATE src/audio/MacSystemAudioTap.mm)
    set_source_files_properties(src/audio/MacSystemAudioTap.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(listen_translate_core PUBLIC
        "-framework CoreAudio"
        "-framework AudioToolbox"
        "-framework Foundation"
    )
endif()

# Only macOS needs the application menu. On Windows, a MenuBar also disables transparency.
set(PLATFORM_WINDOW "${CMAKE_CURRENT_SOURCE_DIR}/ui/platform_window_generic.slint")
if(APPLE)
    set(PLATFORM_WINDOW "${CMAKE_CURRENT_SOURCE_DIR}/ui/platform_window_mac.slint")
endif()

# Compiles the Slint UI into typed C++ window classes in namespace `ui`.
slint_target_sources(listen_translate_core ui/listen_translate_ui.slint
    NAMESPACE ui
    EDITION 1.19
    LIBRARY_PATHS "platform-window=${PLATFORM_WINDOW}"
)
# Build UI images into the executable. Slint's desktop default refers to them by
# their absolute path on the build machine, which breaks as soon as the app is moved.
set_property(TARGET listen_translate_core PROPERTY SLINT_EMBED_RESOURCES embed-files)

target_include_directories(listen_translate_core PUBLIC src ${miniaudio_SOURCE_DIR})
target_link_libraries(listen_translate_core PUBLIC
    Slint::Slint
    moonshine
    nlohmann_json::nlohmann_json
    magic_enum::magic_enum
    spdlog::spdlog
    cpr::cpr
    oai
    utf8cpp
)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

add_executable(listen-translate src/main.cpp)
target_link_libraries(listen-translate PRIVATE listen_translate_core)

if(WIN32)
    enable_language(RC)
    target_sources(listen-translate PRIVATE assets/icons/app-icon.rc)
    set_source_files_properties(assets/icons/app-icon.rc PROPERTIES
        INCLUDE_DIRECTORIES "${PROJECT_SOURCE_DIR}/assets/icons"
        OBJECT_DEPENDS "${PROJECT_SOURCE_DIR}/assets/icons/app-icon.ico"
    )
    # Release builds are GUI apps without a console window, still starting at main().
    set_target_properties(listen-translate PROPERTIES WIN32_EXECUTABLE $<CONFIG:Release>)
    target_link_options(listen-translate PRIVATE $<$<CONFIG:Release>:/ENTRY:mainCRTStartup>)
elseif(APPLE)
    target_sources(listen-translate PRIVATE assets/icons/app-icon.icns)
    set_source_files_properties(assets/icons/app-icon.icns PROPERTIES
        MACOSX_PACKAGE_LOCATION Resources
    )
    # macOS associates the audio permission with this bundle when launched from Finder.
    set(LISTEN_TRANSLATE_MAC_BUILD_NUMBER "1" CACHE STRING "macOS bundle build number")
    set_target_properties(listen-translate PROPERTIES
        OUTPUT_NAME "Listen Translate"
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${PROJECT_SOURCE_DIR}/cmake/Info.plist
        MACOSX_BUNDLE_BUNDLE_NAME "Listen Translate"
        MACOSX_BUNDLE_ICON_FILE app-icon.icns
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.peterjtan.listen-translate
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
        MACOSX_BUNDLE_BUNDLE_VERSION ${LISTEN_TRANSLATE_MAC_BUILD_NUMBER}
    )
endif()

# Copies the shared libraries an executable needs (Slint, and ONNX Runtime on Windows/Linux)
# next to it after each build.

function(copy_runtime_libraries target)
    add_custom_command(TARGET ${target} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:slint_cpp-shared> $<TARGET_FILE_DIR:${target}>
    )
    moonshine_copy_runtime_files(${target})
endfunction()

copy_runtime_libraries(listen-translate)

# ---------------------------------------------------------------------------------------------
# Tests (GoogleTest). Run with: ctest --test-dir build --output-on-failure
# ---------------------------------------------------------------------------------------------

option(LISTEN_TRANSLATE_BUILD_TESTS "Build the tests" ON)
if(LISTEN_TRANSLATE_BUILD_TESTS)
    include(cmake/Tests.cmake)
endif()
