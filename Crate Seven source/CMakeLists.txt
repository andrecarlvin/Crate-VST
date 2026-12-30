cmake_minimum_required(VERSION 3.22)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")
if(APPLE AND NOT DEFINED CMAKE_OSX_ARCHITECTURES)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
endif()
project(CrateSeven VERSION 1.5.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

option(CRATE_BUILD_TESTS "Build the test programs" OFF)
option(CRATE_LINUX_CURL "Use libcurl on Linux (needed for downloads)" ON)
set(JUCE_PATH "" CACHE PATH "Local JUCE checkout. Leave empty to download it.")

if(JUCE_PATH)
  add_subdirectory(${JUCE_PATH} JUCE EXCLUDE_FROM_ALL)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(FORMATS VST3)
if(APPLE)
  list(APPEND FORMATS AU)
endif()

juce_add_plugin(CrateSeven
  COMPANY_NAME "Smart Crate"
  BUNDLE_ID com.smartcrate.crateseven
  PLUGIN_MANUFACTURER_CODE Smcr
  PLUGIN_CODE Crt7
  FORMATS ${FORMATS}
  PRODUCT_NAME "Crate Seven"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT TRUE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  VST3_CATEGORIES Instrument Sampler
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  NEEDS_CURL ${CRATE_LINUX_CURL}
  COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(CrateAssets SOURCES Assets/ArchivoBlack-Regular.ttf Assets/DMSans-Regular.ttf Assets/DMSans-Bold.ttf)

target_sources(CrateSeven PRIVATE
  Source/Dsp.cpp Source/HqStems.cpp Source/Digger.cpp Source/YouTube.cpp Source/WebmOpus.cpp Source/Exporter.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
if(UNIX AND NOT APPLE AND NOT CRATE_LINUX_CURL)
  set(CURL_FLAG 0)
else()
  set(CURL_FLAG 1)
endif()
set(CRATE_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=${CURL_FLAG} JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_STRICT_REFCOUNTEDPOINTER=1 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_include_directories(CrateSeven PRIVATE ThirdParty)
target_compile_definitions(CrateSeven PUBLIC ${CRATE_DEFS})
target_link_libraries(CrateSeven
  PRIVATE CrateAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)

if(CRATE_BUILD_TESTS)
  juce_add_console_app(EngineTest PRODUCT_NAME EngineTest NEEDS_CURL ${CRATE_LINUX_CURL})
  target_sources(EngineTest PRIVATE Tests/EngineTest.cpp Source/Dsp.cpp Source/Digger.cpp Source/YouTube.cpp Source/WebmOpus.cpp Source/HqStems.cpp Source/Exporter.cpp)
  target_include_directories(EngineTest PRIVATE ThirdParty Source)
  target_compile_definitions(EngineTest PRIVATE ${CRATE_DEFS})
  target_link_libraries(EngineTest PRIVATE juce::juce_audio_formats juce::juce_dsp juce::juce_data_structures juce::juce_recommended_config_flags)

  juce_add_console_app(PluginTest PRODUCT_NAME PluginTest NEEDS_CURL ${CRATE_LINUX_CURL})
  target_sources(PluginTest PRIVATE Tests/PluginTest.cpp)
  target_include_directories(PluginTest PRIVATE Source ThirdParty)
  target_compile_definitions(PluginTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(PluginTest PRIVATE CrateSeven CrateAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)

  juce_add_console_app(YouTubeTest PRODUCT_NAME YouTubeTest NEEDS_CURL ${CRATE_LINUX_CURL})
  target_sources(YouTubeTest PRIVATE Tests/YouTubeTest.cpp)
  target_include_directories(YouTubeTest PRIVATE Source ThirdParty)
  target_compile_definitions(YouTubeTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(YouTubeTest PRIVATE CrateSeven CrateAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)

  juce_add_console_app(DiscogsTest PRODUCT_NAME DiscogsTest NEEDS_CURL ${CRATE_LINUX_CURL})
  target_sources(DiscogsTest PRIVATE Tests/DiscogsTest.cpp)
  target_include_directories(DiscogsTest PRIVATE Source ThirdParty)
  target_compile_definitions(DiscogsTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(DiscogsTest PRIVATE CrateSeven CrateAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)

  juce_add_console_app(StemTest PRODUCT_NAME StemTest NEEDS_CURL ${CRATE_LINUX_CURL})
  target_sources(StemTest PRIVATE Tests/StemTest.cpp)
  target_include_directories(StemTest PRIVATE Source ThirdParty)
  target_compile_definitions(StemTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(StemTest PRIVATE CrateSeven CrateAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_gui_extra)

  juce_add_console_app(HostTest PRODUCT_NAME HostTest NEEDS_CURL ${CRATE_LINUX_CURL})
  target_sources(HostTest PRIVATE Tests/HostTest.cpp)
  target_compile_definitions(HostTest PRIVATE ${CRATE_DEFS} JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(HostTest PRIVATE juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_extra juce::juce_recommended_config_flags)
endif()
