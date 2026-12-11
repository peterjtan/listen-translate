# Downloads the prebuilt Moonshine speech library for this platform and exposes it as the
# `moonshine` CMake target. Windows ARM64 has no prebuilt library; there it is built from source
# (MoonshineWindowsArm64.cmake).
#
# Set MOONSHINE_DIR to use a local build instead (a folder containing include/ and lib/).

# MOONSHINE_VERSION is set at the top of CMakeLists.txt.

# The architecture we build for. With MSVC, CMAKE_SYSTEM_PROCESSOR is the host's, which differs
# when cross-compiling; the compiler knows the target.
if(MSVC)
    set(TARGET_PROCESSOR "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
else()
    set(TARGET_PROCESSOR "${CMAKE_SYSTEM_PROCESSOR}")
endif()

if(TARGET_PROCESSOR MATCHES "arm64|aarch64|ARM64")
    set(MOONSHINE_ARCH arm64)
else()
    set(MOONSHINE_ARCH x86_64)
endif()

if(APPLE)
    set(MOONSHINE_PLATFORM macos-${MOONSHINE_ARCH})
elseif(WIN32)
    set(MOONSHINE_PLATFORM windows-${MOONSHINE_ARCH})
else()
    set(MOONSHINE_PLATFORM linux-${MOONSHINE_ARCH})
endif()

if(NOT MOONSHINE_DIR AND WIN32 AND MOONSHINE_ARCH STREQUAL "arm64")
    # No prebuilt download for Windows ARM64: built from source instead (sets MOONSHINE_DIR).
    include("${CMAKE_CURRENT_LIST_DIR}/MoonshineWindowsArm64.cmake")
elseif(NOT MOONSHINE_DIR)
    CPMAddPackage(
        NAME MoonshineVoice
        VERSION ${MOONSHINE_VERSION}
        URL "https://github.com/moonshine-ai/moonshine/releases/download/v${MOONSHINE_VERSION}/moonshine-voice-${MOONSHINE_PLATFORM}.tar.gz"
        DOWNLOAD_ONLY YES
    )
    set(MOONSHINE_DIR "${MoonshineVoice_SOURCE_DIR}")
endif()

set(MOONSHINE_LIB_DIR "${MOONSHINE_DIR}/lib")

add_library(moonshine INTERFACE)
target_include_directories(moonshine INTERFACE "${MOONSHINE_DIR}/include")

if(APPLE)
    # One static library with ONNX Runtime built in: nothing to ship next to the app.
    target_link_libraries(moonshine INTERFACE
        "${MOONSHINE_LIB_DIR}/libmoonshine.a"
        "-framework Foundation"
        "-framework CoreML"
        "-framework Accelerate"
    )
    set(MOONSHINE_RUNTIME_FILES "")
elseif(WIN32)
    # Static libraries plus onnxruntime.dll, which must sit next to the .exe.
    target_link_libraries(moonshine INTERFACE
        "${MOONSHINE_LIB_DIR}/moonshine.lib"
        "${MOONSHINE_LIB_DIR}/bin-tokenizer.lib"
        "${MOONSHINE_LIB_DIR}/ort-utils.lib"
        "${MOONSHINE_LIB_DIR}/moonshine-utils.lib"
        "${MOONSHINE_LIB_DIR}/onnxruntime.lib"
    )
    set(MOONSHINE_RUNTIME_FILES "${MOONSHINE_LIB_DIR}/onnxruntime.dll")
else()
    # Shared libraries next to the executable, found through the $ORIGIN rpath.
    target_link_libraries(moonshine INTERFACE "${MOONSHINE_LIB_DIR}/libmoonshine.so")
    target_link_options(moonshine INTERFACE "-Wl,-rpath,$ORIGIN")
    set(MOONSHINE_RUNTIME_FILES
        "${MOONSHINE_LIB_DIR}/libmoonshine.so"
        "${MOONSHINE_LIB_DIR}/libonnxruntime.so.1"
    )
endif()

# Copies Moonshine's runtime libraries (if any) next to the given executable after each build.
function(moonshine_copy_runtime_files target)
    if(MOONSHINE_RUNTIME_FILES)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${MOONSHINE_RUNTIME_FILES} $<TARGET_FILE_DIR:${target}>
        )
    endif()
endfunction()
