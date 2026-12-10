# The small libraries, each fetched by CPM. Versions are set at the top of CMakeLists.txt.
# Slint and Moonshine need platform-specific logic and have their own files.

# JSON (settings file, HTTP bodies) with one-line struct mapping, like Jackson.
CPMAddPackage("gh:nlohmann/json@${NLOHMANN_JSON_VERSION}")

# Enum <-> string conversion without hand-written switch statements.
CPMAddPackage("gh:Neargye/magic_enum@${MAGIC_ENUM_VERSION}")

# Logging.
CPMAddPackage(
    NAME spdlog
    GITHUB_REPOSITORY gabime/spdlog
    VERSION ${SPDLOG_VERSION}
    OPTIONS "SPDLOG_USE_STD_FORMAT ON"
)

# HTTP client for translation APIs and model downloads (wraps libcurl).
# macOS and Linux ship libcurl; on Windows cpr builds it, using the OS TLS stack. That curl is
# built without libpsl (cookie domain checks, unused here), which would otherwise need Python
# and meson to build.
if(WIN32)
    set(CURL_OPTIONS "CPR_USE_SYSTEM_CURL OFF" "CPR_USE_SYSTEM_LIB_PSL ON" "CURL_USE_LIBPSL OFF")
else()
    set(CURL_OPTIONS "CPR_USE_SYSTEM_CURL ON")
endif()
CPMAddPackage(
    NAME cpr
    GITHUB_REPOSITORY libcpr/cpr
    GIT_TAG ${CPR_VERSION}
    OPTIONS ${CURL_OPTIONS} "BUILD_SHARED_LIBS OFF"
)

# OpenAI-compatible Chat Completions client: sends our JSON request as is and parses the
# streamed answer. A maintained fork of liboai; uses the json and libcurl above.
CPMAddPackage("gh:jasonduncan/liboai@${LIBOAI_VERSION}")

# Iterating UTF-8 text by character (needed to split Chinese/Japanese into words).
CPMAddPackage("gh:nemtrif/utfcpp@${UTFCPP_VERSION}")

# Cross-platform audio capture. It is a single header; we compile it in src/audio.
# Its folder is exposed as miniaudio_SOURCE_DIR for the include path.
CPMAddPackage(
    NAME miniaudio
    GITHUB_REPOSITORY mackron/miniaudio
    GIT_TAG ${MINIAUDIO_VERSION}
    DOWNLOAD_ONLY YES
)
