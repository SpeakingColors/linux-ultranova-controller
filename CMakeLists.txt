cmake_minimum_required(VERSION 3.22)
project(UltraNovaController VERSION 0.8.8 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Pure C++ core and its tests (no JUCE needed): ctest, or `sh tests/run.sh`
enable_testing()
add_executable(core_test tests/test_core.cpp)
add_executable(resampler_test tests/test_resampler.cpp)
add_test(NAME resampler COMMAND resampler_test)
add_test(NAME core COMMAND core_test ${CMAKE_SOURCE_DIR}/map/params.csv)

# The plugin needs JUCE. CI clones it into third_party/JUCE.
if(EXISTS ${CMAKE_SOURCE_DIR}/third_party/JUCE/CMakeLists.txt)
    add_subdirectory(third_party/JUCE)
    include(cmake/HostKeys.cmake)   # the DAW keeps the computer keyboard on Linux
    s87_host_keys(${CMAKE_SOURCE_DIR}/third_party/JUCE)
    include(FetchContent)
    FetchContent_Declare(cat_ui GIT_REPOSITORY https://github.com/SpeakingColors/cat-ui GIT_TAG main GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(cat_ui)
    # CLAP version of the plugin (MIT licensed wrapper), pinned to one commit
    FetchContent_Declare(clap_juce GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions GIT_TAG cacbc07d54a86f35c2c4430ab37cdb57b6b746da)
    FetchContent_MakeAvailable(clap_juce)

    file(GLOB UI_ASSETS ${CMAKE_SOURCE_DIR}/assets/ui/*.jpg ${CMAKE_SOURCE_DIR}/assets/ui/*.json ${CMAKE_SOURCE_DIR}/assets/fonts/*.ttf)
    juce_add_binary_data(UltraNovaControllerData SOURCES map/params.csv ${UI_ASSETS})
    set_target_properties(UltraNovaControllerData PROPERTIES POSITION_INDEPENDENT_CODE ON)

    juce_add_plugin(UltraNovaController
        COMPANY_NAME "Studio 87"
        PLUGIN_MANUFACTURER_CODE Stu8
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon.png"
        PLUGIN_CODE Un01
        FORMATS VST3 Standalone
        PRODUCT_NAME "UltraNova Controller"
        IS_SYNTH TRUE
        IS_MIDI_EFFECT FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        VST3_CATEGORIES Instrument External
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(UltraNovaController PRIVATE src/Plugin.cpp)
    target_include_directories(UltraNovaController PRIVATE src)
    target_compile_definitions(UltraNovaController PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
    target_link_libraries(UltraNovaController PRIVATE UltraNovaControllerData cat_ui::cat_ui juce::juce_audio_utils clap_juce_extensions juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
    clap_juce_extensions_plugin(TARGET UltraNovaController CLAP_ID "com.studio87.ultranovacontroller" CLAP_FEATURES instrument synthesizer)

    # The real plugin and window with a pretend mouse: build with --target window_test, run with xvfb-run
    juce_add_console_app(window_test PRODUCT_NAME window_test NEEDS_CURL FALSE)
    target_sources(window_test PRIVATE tests/test_window.cpp)
    target_include_directories(window_test PRIVATE src)
    target_compile_definitions(window_test PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="UltraNova Controller" JucePlugin_VersionString="test" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=1)
    set_target_properties(window_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_link_libraries(window_test PRIVATE UltraNovaControllerData cat_ui::cat_ui juce::juce_audio_utils clap_juce_extensions juce::juce_recommended_config_flags)
    if(UNIX AND NOT APPLE)      # who gets the computer keyboard while the plugin window is used, with real clicks and keys: build with --target keys_test, run with xvfb-run
        juce_add_console_app(keys_test PRODUCT_NAME keys_test)
        target_sources(keys_test PRIVATE tests/linux_keys.cpp)
        target_include_directories(keys_test PRIVATE src)
        target_compile_definitions(keys_test PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="UltraNova Controller" JucePlugin_VersionString="test" JucePlugin_IsSynth=1 JucePlugin_WantsMidiInput=1 JucePlugin_ProducesMidiOutput=1)
        target_link_libraries(keys_test PRIVATE UltraNovaControllerData cat_ui::cat_ui juce::juce_audio_utils clap_juce_extensions juce::juce_recommended_config_flags X11 Xtst)
        set_target_properties(keys_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
    endif()
endif()
