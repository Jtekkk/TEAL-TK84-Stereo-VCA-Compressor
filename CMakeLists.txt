cmake_minimum_required(VERSION 3.22)
project(TK84 VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# Path to a local JUCE checkout; falls back to fetching JUCE 8.0.8.
set(TK84_JUCE_DIR "" CACHE PATH "Path to a local JUCE source tree")
if(TK84_JUCE_DIR)
    add_subdirectory(${TK84_JUCE_DIR} ${CMAKE_BINARY_DIR}/juce EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.8
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

option(TK84_BUILD_TESTS "Build the DSP validation test harness" OFF)
set(TK84_FORMATS "VST3;Standalone" CACHE STRING "Plugin formats to build")

set(TK84_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/dsp/CompressorEngine.cpp
    Source/dsp/TransientShaper.cpp
    Source/dsp/VCAModel.cpp
    Source/dsp/MeterBallistics.cpp
    Source/gui/TealLookAndFeel.cpp
    Source/gui/SteppedKnob.cpp
    Source/gui/LedGRMeter.cpp
    Source/gui/VUMeterComponent.cpp
    Source/state/PresetManager.cpp)

set(TK84_COMPILE_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1)

set(TK84_VST3_MANIFEST TRUE)
if(MINGW)
    # Cross-compile: Steinberg's moduleinfotool does not build under mingw,
    # and the helper could not run here anyway (see mingw-feasibility.md).
    set(TK84_VST3_MANIFEST FALSE)
    # Avoid MSVC-only Windows subsystems.
    list(APPEND TK84_COMPILE_DEFS
        JUCE_USE_WIN_WEBVIEW2=0
        JUCE_USE_DIRECTWRITE=0
        JUCE_DIRECT2D=0
        JUCE_USE_WINDOWS_MEDIA_FORMAT=0
        JUCE_USE_MP3AUDIOFORMAT=0
        JUCE_USE_FLAC=0
        JUCE_USE_OGGVORBIS=0)
endif()

juce_add_plugin(TK84
    PRODUCT_NAME "TEAL TK84"
    PLUGIN_NAME "TEAL TK84 Stereo VCA Compressor"
    COMPANY_NAME "Tekk Engineering Audio Labs"
    COMPANY_COPYRIGHT "(c) 2026 Tekk Engineering Audio Labs"
    BUNDLE_ID com.tekk.teal.tk84
    PLUGIN_MANUFACTURER_CODE Tekk
    PLUGIN_CODE Tk84
    FORMATS ${TK84_FORMATS}
    VST3_AUTO_MANIFEST ${TK84_VST3_MANIFEST}
    VST3_CATEGORIES Fx Dynamics
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(TK84 PRIVATE ${TK84_SOURCES})
target_include_directories(TK84 PRIVATE Source)
target_compile_definitions(TK84 PUBLIC ${TK84_COMPILE_DEFS})
target_link_libraries(TK84
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags)

if(NOT MINGW)
    # LTO is unvalidated for the mingw cross-build (see mingw-feasibility notes).
    target_link_libraries(TK84 PUBLIC juce::juce_recommended_lto_flags)
endif()

if(TK84_BUILD_TESTS)
    juce_add_console_app(tk84_tests PRODUCT_NAME "tk84_tests")
    target_sources(tk84_tests PRIVATE tests/TestMain.cpp ${TK84_SOURCES})
    target_include_directories(tk84_tests PRIVATE Source)
    target_compile_definitions(tk84_tests PRIVATE
        ${TK84_COMPILE_DEFS}
        JUCE_MODAL_LOOPS_PERMITTED=0
        JucePlugin_Name="TEAL TK84"
        JucePlugin_ManufacturerCode=0x54656b6b
        JucePlugin_PluginCode=0x546b3834
        JucePlugin_VersionString="1.0.0")
    target_link_libraries(tk84_tests PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
