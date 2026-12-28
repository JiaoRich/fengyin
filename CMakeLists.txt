cmake_minimum_required(VERSION 3.22)
project(FengYin VERSION 1.4.2 LANGUAGES C CXX)
option(FENGYIN_ARCHIVED_VIDEO_RECORDING "Build archived video-recording diagnostics, never for release" OFF)
add_compile_definitions(FENGYIN_RELEASE_VERSION="${PROJECT_VERSION}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Main binaries use static MSVC. Third-party plug-ins still need the bundled
# official shared VC++ prerequisite; static linking here does not supply it.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/utf-8)
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 9.0.2
    GIT_SHALLOW TRUE
    PATCH_COMMAND ${CMAKE_COMMAND}
        -DJUCE_SOURCE_DIR=<SOURCE_DIR>
        -P ${CMAKE_SOURCE_DIR}/scripts/patch-juce-wasapi-raw.cmake
)
FetchContent_MakeAvailable(JUCE)
# Cached or explicitly supplied JUCE trees must receive the same checked,
# idempotent patches as a fresh FetchContent download.
execute_process(COMMAND ${CMAKE_COMMAND} -DJUCE_SOURCE_DIR=${juce_SOURCE_DIR}
    -P ${CMAKE_SOURCE_DIR}/scripts/patch-juce-wasapi-raw.cmake
    COMMAND_ERROR_IS_FATAL ANY)

    add_executable(FengYinDjHostTests native/Source/StageSession.cpp tests/test_dj_host.cpp tests/test_performance_reset_delivery.cpp native/Source/MidiInputService.cpp tests/test_performance_reverb_runtime.cpp
        native/Source/PluginHostEngine.cpp native/Source/SwamExpressionCurve.cpp
        native/Source/RecordingService.cpp native/Source/AccompanimentAudioService.cpp
        native/Source/MasterOutputService.cpp native/Source/SoundPresetStore.cpp)
    target_include_directories(FengYinDjHostTests PRIVATE native/Source)
    target_compile_definitions(FengYinDjHostTests PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(FengYinDjHostTests PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_cryptography juce::juce_recommended_config_flags)
    if(MSVC)
        target_compile_options(FengYinDjHostTests PRIVATE /UNDEBUG)
        target_link_libraries(FengYinDjHostTests PRIVATE shell32)
    else()
        target_compile_options(FengYinDjHostTests PRIVATE -UNDEBUG)
    endif()

target_sources(FengYinDjHostTests PRIVATE tests/test_sf2_host.cpp)
target_link_libraries(FengYinDjHostTests PRIVATE setupapi cfgmgr32)
