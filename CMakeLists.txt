cmake_minimum_required(VERSION 3.22)

# C is required by JUCE (SheenBidi); omitting it makes CMake 4 fail at
# generate time with "Missing variable is: CMAKE_C_COMPILE_OBJECT".
project(TimeDust VERSION 1.0.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.15
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

# Windows: 64-bit VST3.  macOS: Audio Unit (plus VST3, which is free once AU builds).
set(TIME_DUST_FORMATS VST3)
if(APPLE)
    list(APPEND TIME_DUST_FORMATS AU)
endif()

juce_add_plugin(TimeDust
    COMPANY_NAME "D.A PRODUCTION"
    COMPANY_COPYRIGHT "D.A PRODUCTION"
    BUNDLE_ID com.daproduction.timedust
    PLUGIN_MANUFACTURER_CODE DaPr
    PLUGIN_CODE TmDs
    FORMATS ${TIME_DUST_FORMATS}
    PRODUCT_NAME "TIME DUST"
    DESCRIPTION "Progressive tape deterioration"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx)

juce_add_binary_data(TimeDustArtwork SOURCES
    Assets/panel.png
    Assets/knob.png
    Assets/large.png
    Assets/reel.png
    Assets/wave.png
    Assets/window.png
    Assets/button.png)

target_sources(TimeDust PRIVATE Source/Plugin.cpp)

target_compile_definitions(TimeDust PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)

target_link_libraries(TimeDust
    PRIVATE
        TimeDustArtwork
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags)

# Offline DSP harness; runs with plain g++ too, no JUCE required.
add_executable(dsp_checks Tests/check.cpp)
enable_testing()
add_test(NAME dsp_checks COMMAND dsp_checks)
