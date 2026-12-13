# Tests (GoogleTest). Run with: ctest --test-dir build --output-on-failure
# GOOGLETEST_VERSION is set at the top of CMakeLists.txt.

CPMAddPackage(
    NAME googletest
    GITHUB_REPOSITORY google/googletest
    VERSION ${GOOGLETEST_VERSION}
    OPTIONS "INSTALL_GTEST OFF" "gtest_force_shared_crt ON"
)
enable_testing()
include(GoogleTest)

add_executable(listen_translate_tests
    tests/StabilizerTest.cpp
    tests/CaptionBoardTest.cpp
    tests/CaptionWordsTest.cpp
    tests/DictionaryTest.cpp
    tests/TranslationWorkerTest.cpp
    tests/ProblemsTest.cpp
    tests/MoonshineEndToEndTest.cpp
)
target_link_libraries(listen_translate_tests PRIVATE listen_translate_core GTest::gtest_main)
target_compile_definitions(listen_translate_tests PRIVATE
    TEST_ASSETS_DIR="${PROJECT_SOURCE_DIR}/tests/assets"
)
copy_runtime_libraries(listen_translate_tests)
gtest_discover_tests(listen_translate_tests DISCOVERY_MODE PRE_TEST)
