cmake_minimum_required(VERSION 3.22)
project(MixCheck VERSION 2.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
  add_compile_options(/utf-8)
endif()

include(FetchContent)
FetchContent_Declare(JUCE
  URL https://github.com/juce-framework/JUCE/archive/refs/tags/8.0.15.zip
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(MixCheck
  PRODUCT_NAME "E-Ruler"
  COMPANY_NAME "E-Ruler"
  PLUGIN_MANUFACTURER_CODE Mxck
  PLUGIN_CODE Mxc1
  FORMATS VST3 Standalone
  VST3_CATEGORIES Fx Analyzer)

juce_add_binary_data(ERulerFonts SOURCES Resources/Nunito-ExtraBold.ttf Resources/Mitr-SemiBold.ttf)
set_target_properties(ERulerFonts PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_sources(MixCheck PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/ui/Overlays.cpp)
target_compile_definitions(MixCheck PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_USE_MP3AUDIOFORMAT=1 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(MixCheck
  PRIVATE juce::juce_audio_utils ERulerFonts
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

add_executable(core_tests tests/core_tests.cpp)
enable_testing()
add_test(NAME core COMMAND core_tests)

option(MIXCHECK_UI_TEST "Build the headless plugin test" OFF)
if(MIXCHECK_UI_TEST)
  juce_add_console_app(plugin_test)
  target_sources(plugin_test PRIVATE tests/plugin_test.cpp)
  target_link_libraries(plugin_test PRIVATE MixCheck juce::juce_audio_utils ERulerFonts)
  target_compile_definitions(plugin_test PRIVATE JucePlugin_Name="E-Ruler" JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
