# Moonshine for Windows ARM64, which has no prebuilt download: builds the same library from
# Moonshine's source, at configure time, and lays it out like the prebuilt download (include/ and
# lib/ with the same files). Included by Moonshine.cmake, which then uses it like the download.
#
# Moonshine's source bundles prebuilt ONNX Runtime libraries for each platform, but none for
# Windows ARM64. We use Microsoft's official ARM64 build of the same version instead.
#
# Sets MOONSHINE_DIR. MOONSHINE_VERSION and ONNXRUNTIME_VERSION are set at the top of
# CMakeLists.txt.

CPMAddPackage(
    NAME MoonshineSource
    VERSION ${MOONSHINE_VERSION}
    URL "https://github.com/moonshine-ai/moonshine/archive/refs/tags/v${MOONSHINE_VERSION}.tar.gz"
    DOWNLOAD_ONLY YES
)
CPMAddPackage(
    NAME OnnxRuntimeWindowsArm64
    VERSION ${ONNXRUNTIME_VERSION}
    URL "https://github.com/microsoft/onnxruntime/releases/download/v${ONNXRUNTIME_VERSION}/onnxruntime-win-arm64-${ONNXRUNTIME_VERSION}.zip"
    DOWNLOAD_ONLY YES
)

set(moonshineSource "${MoonshineSource_SOURCE_DIR}/core")

# Moonshine links the ONNX Runtime it finds in this folder on every Windows build. This source is
# only used for ARM64, so the ARM64 one goes there. (If a newer Moonshine looks elsewhere, its
# build fails with "library machine type 'x64' conflicts with target machine type 'ARM64'".)
file(COPY
    "${OnnxRuntimeWindowsArm64_SOURCE_DIR}/lib/onnxruntime.lib"
    "${OnnxRuntimeWindowsArm64_SOURCE_DIR}/lib/onnxruntime.dll"
    DESTINATION "${moonshineSource}/third-party/onnxruntime/lib/windows/x86_64"
)

# Built in the build folder, since it depends on the compiler. Only the first configure builds it.
set(moonshineBuild "${CMAKE_BINARY_DIR}/moonshine-windows-arm64")
set(MOONSHINE_DIR "${moonshineBuild}/dist")
if(NOT EXISTS "${MOONSHINE_DIR}/lib/moonshine.lib")
    message(STATUS "Building Moonshine ${MOONSHINE_VERSION} for Windows ARM64 from source (once)")
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -S "${moonshineSource}" -B "${moonshineBuild}"
            -G "${CMAKE_GENERATOR}"
            "-DCMAKE_MAKE_PROGRAM=${CMAKE_MAKE_PROGRAM}"
            "-DCMAKE_C_COMPILER=${CMAKE_C_COMPILER}"
            "-DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}"
            -DCMAKE_BUILD_TYPE=Release
        OUTPUT_FILE "${moonshineBuild}-configure.log"
        ERROR_FILE "${moonshineBuild}-configure.log"
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Configuring Moonshine failed; see ${moonshineBuild}-configure.log")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" --build "${moonshineBuild}" --target moonshine
        OUTPUT_FILE "${moonshineBuild}-build.log"
        ERROR_FILE "${moonshineBuild}-build.log"
        RESULT_VARIABLE result
    )
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Building Moonshine failed; see ${moonshineBuild}-build.log")
    endif()

    # The same files as in the prebuilt download.
    file(COPY
        "${moonshineSource}/moonshine-c-api.h"
        "${moonshineSource}/moonshine-cpp.h"
        DESTINATION "${MOONSHINE_DIR}/include"
    )
    file(COPY
        "${moonshineBuild}/moonshine.lib"
        "${moonshineBuild}/bin-tokenizer/bin-tokenizer.lib"
        "${moonshineBuild}/ort-utils/ort-utils.lib"
        "${moonshineBuild}/moonshine-utils/moonshine-utils.lib"
        "${OnnxRuntimeWindowsArm64_SOURCE_DIR}/lib/onnxruntime.lib"
        "${OnnxRuntimeWindowsArm64_SOURCE_DIR}/lib/onnxruntime.dll"
        DESTINATION "${MOONSHINE_DIR}/lib"
    )
endif()
