cmake_minimum_required(VERSION 3.22)

project(Receipts VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(DEFINED JUCE_PATH)
    message(STATUS "Receipts: using vendored JUCE at ${JUCE_PATH}")
    add_subdirectory(${JUCE_PATH} juce_build)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

include(FetchContent)
FetchContent_Declare(sqlite
    URL      https://www.sqlite.org/2026/sqlite-amalgamation-3540100.zip
    URL_HASH SHA256=0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR  none)
FetchContent_Declare(miniz
    URL      https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip
    URL_HASH SHA256=f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR  none)
FetchContent_MakeAvailable(sqlite miniz)

find_package(Threads REQUIRED)

add_library(receipts_sqlite STATIC ${sqlite_SOURCE_DIR}/sqlite3.c)
target_include_directories(receipts_sqlite SYSTEM PUBLIC ${sqlite_SOURCE_DIR})
target_compile_definitions(receipts_sqlite PRIVATE
    SQLITE_OMIT_LOAD_EXTENSION=1
    SQLITE_DQS=0
    SQLITE_THREADSAFE=1
    SQLITE_DEFAULT_FOREIGN_KEYS=1)
set_target_properties(receipts_sqlite PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
target_link_libraries(receipts_sqlite PUBLIC Threads::Threads)

add_library(receipts_miniz STATIC ${miniz_SOURCE_DIR}/miniz.c)
target_include_directories(receipts_miniz SYSTEM PUBLIC ${miniz_SOURCE_DIR})
set_target_properties(receipts_miniz PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)

option(RECEIPTS_BUILD_TESTS "Build the Receipts tests" ON)
option(RECEIPTS_ENABLE_COVERAGE "Instrument the core and the tests for gcov/llvm coverage" OFF)
option(RECEIPTS_RT_SANITIZE "Build rt_check with clang RealtimeSanitizer (needs clang>=20)" OFF)
option(RECEIPTS_BUILD_BENCH "Build the perf_bench micro-benchmark (fetches nanobench)" OFF)

set(RECEIPTS_CORE_SOURCES
    Source/Core/AudioFile.cpp
    Source/Core/Database.cpp
    Source/Core/Export.cpp
    Source/Core/Fingerprint.cpp
    Source/Core/Instruments.cpp
    Source/Core/Library.cpp
    Source/Core/ProjectScan.cpp)

add_library(ReceiptsCore STATIC ${RECEIPTS_CORE_SOURCES})
target_include_directories(ReceiptsCore PUBLIC Source)
target_link_libraries(ReceiptsCore PUBLIC receipts_sqlite receipts_miniz)
set_target_properties(ReceiptsCore PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
if(MSVC)
    target_compile_options(ReceiptsCore PUBLIC /utf-8)
    target_compile_definitions(ReceiptsCore PUBLIC NOMINMAX)
endif()
if(RECEIPTS_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ReceiptsCore PRIVATE --coverage -O0 -g)
    target_link_options(ReceiptsCore PUBLIC --coverage)
endif()

set(RECEIPTS_FORMATS VST3 AU Standalone)
if(APPLE OR WIN32)
    list(APPEND RECEIPTS_FORMATS AAX)
endif()

juce_add_plugin(Receipts
    COMPANY_NAME                "ZandersAudio"
    BUNDLE_ID                   com.zandersaudio.receipts
    PLUGIN_MANUFACTURER_CODE    Zand
    PLUGIN_CODE                 Rcpt
    FORMATS                     ${RECEIPTS_FORMATS}
    PRODUCT_NAME                "ZandersReceipts"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    VST3_CATEGORIES             Fx Tools
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AAX_IDENTIFIER              com.zandersaudio.receipts
    AAX_CATEGORY                AAX_ePlugInCategory_None
    DISABLE_AAX_MULTI_MONO      TRUE)

juce_generate_juce_header(Receipts)

set(RECEIPTS_APP_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Store.cpp
    Source/Zanders/ZandersTheme.cpp
    Source/Zanders/ZandersLookAndFeel.cpp)

set(RECEIPTS_JUCE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JucePlugin_AAXDisableAudioSuite=1)

target_sources(Receipts PRIVATE ${RECEIPTS_APP_SOURCES})
target_compile_definitions(Receipts PUBLIC ${RECEIPTS_JUCE_DEFINITIONS})
target_link_libraries(Receipts
    PRIVATE
        ReceiptsCore
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

set(RECEIPTS_FIXTURES ${CMAKE_CURRENT_SOURCE_DIR}/Tests/fixtures)

if(RECEIPTS_BUILD_TESTS)
    enable_testing()

    add_executable(ReceiptsCoreTests Tests/ReceiptsCoreTests.cpp)
    target_compile_definitions(ReceiptsCoreTests PRIVATE RECEIPTS_FIXTURES="${RECEIPTS_FIXTURES}")
    target_link_libraries(ReceiptsCoreTests PRIVATE ReceiptsCore)
    if(RECEIPTS_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ReceiptsCoreTests PRIVATE --coverage -O0 -g)
    endif()
    add_test(NAME ReceiptsCore COMMAND ReceiptsCoreTests)

    juce_add_console_app(ReceiptsPluginTests PRODUCT_NAME "ReceiptsPluginTests")
    juce_generate_juce_header(ReceiptsPluginTests)
    target_sources(ReceiptsPluginTests PRIVATE Tests/PluginTests.cpp ${RECEIPTS_APP_SOURCES})
    target_include_directories(ReceiptsPluginTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_definitions(ReceiptsPluginTests PRIVATE
        ${RECEIPTS_JUCE_DEFINITIONS}
        JUCE_MODAL_LOOPS_PERMITTED=1
        JucePlugin_Name="ZandersReceipts"
        RECEIPTS_FIXTURES="${RECEIPTS_FIXTURES}")
    target_link_libraries(ReceiptsPluginTests PRIVATE
        ReceiptsCore
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    if(RECEIPTS_ENABLE_COVERAGE AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(ReceiptsPluginTests PRIVATE --coverage -O0 -g)
        target_link_options(ReceiptsPluginTests PRIVATE --coverage)
    endif()

    set(RECEIPTS_GUI_TEST_LAUNCHER "")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        find_program(XVFB_RUN xvfb-run)
        if(XVFB_RUN)
            set(RECEIPTS_GUI_TEST_LAUNCHER ${XVFB_RUN} -a)
        endif()
    endif()
    add_test(NAME ReceiptsPlugin COMMAND ${RECEIPTS_GUI_TEST_LAUNCHER} $<TARGET_FILE:ReceiptsPluginTests>)
endif()

if(RECEIPTS_RT_SANITIZE)
    juce_add_console_app(rt_check PRODUCT_NAME "rt_check")
    juce_generate_juce_header(rt_check)
    set_target_properties(rt_check PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(rt_check PRIVATE Tests/rt_check.cpp ${RECEIPTS_APP_SOURCES})
    target_include_directories(rt_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
    target_compile_definitions(rt_check PRIVATE
        ${RECEIPTS_JUCE_DEFINITIONS}
        JucePlugin_Name="ZandersReceipts"
        "RECEIPTS_RT_NONBLOCKING=[[clang::nonblocking]]")
    target_compile_options(rt_check PRIVATE -fsanitize=realtime)
    target_link_options(rt_check PRIVATE -fsanitize=realtime)
    target_link_libraries(rt_check PRIVATE
        ReceiptsCore
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
endif()

if(RECEIPTS_BUILD_BENCH)
    FetchContent_Declare(nanobench
        GIT_REPOSITORY https://github.com/martinus/nanobench.git
        GIT_TAG        v4.3.11
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(nanobench)

    juce_add_console_app(perf_bench PRODUCT_NAME "perf_bench")
    juce_generate_juce_header(perf_bench)
    set_target_properties(perf_bench PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(perf_bench PRIVATE Tests/perf_bench.cpp ${RECEIPTS_APP_SOURCES})
    target_include_directories(perf_bench PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
        ${nanobench_SOURCE_DIR}/src/include)
    target_compile_definitions(perf_bench PRIVATE
        ${RECEIPTS_JUCE_DEFINITIONS}
        JucePlugin_Name="ZandersReceipts"
        RECEIPTS_FIXTURES="${RECEIPTS_FIXTURES}")
    target_link_libraries(perf_bench PRIVATE
        ReceiptsCore
        juce::juce_audio_utils
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
endif()
