cmake_minimum_required(VERSION 3.22)
if(APPLE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "" FORCE)
endif()
project(RackMachine VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE: local (-DJUCE_PATH=...) o descargado con FetchContent
set(JUCE_PATH "" CACHE PATH "Ruta a una copia local de JUCE 8")
if(JUCE_PATH)
  add_subdirectory(${JUCE_PATH} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                            GIT_TAG 8.0.15 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(RackMachine
  COMPANY_NAME "RackMachine"
  PLUGIN_MANUFACTURER_CODE Rkmc
  PLUGIN_CODE Rkm1
  FORMATS VST3 AU Standalone
  PRODUCT_NAME "Rack Machine"
  BUNDLE_ID com.rackmachine.plugin
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  VST3_CATEGORIES Fx
  AU_MAIN_TYPE kAudioUnitType_Effect
  MICROPHONE_PERMISSION_ENABLED TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(RackMachine PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(RackMachine PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(RackMachine
  PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

option(RM_BUILD_TESTS "Compilar la prueba de humo" ON)
if(RM_BUILD_TESTS)
  enable_testing()
  add_executable(rm_smoke tests/smoke.cpp)
  target_link_libraries(rm_smoke PRIVATE RackMachine)
  target_include_directories(rm_smoke PRIVATE Source
    $<TARGET_PROPERTY:RackMachine,INCLUDE_DIRECTORIES>)
  target_compile_definitions(rm_smoke PRIVATE $<TARGET_PROPERTY:RackMachine,COMPILE_DEFINITIONS>)
  add_test(NAME smoke COMMAND rm_smoke)
endif()
