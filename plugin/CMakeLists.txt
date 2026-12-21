cmake_minimum_required(VERSION 3.22)

if(ET5M_JUCE_DIR)
    add_subdirectory("${ET5M_JUCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    set(JUCE_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(JUCE_BUILD_EXTRAS OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.18-security
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

set(ET5M_BUNDLE_ID "com.yuguenorgan.et5m" CACHE STRING "Apple bundle identifier for ET-5M Organ")

if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(ET5M_PLUGIN_FORMATS Standalone)
    if(ET5M_ENABLE_AUV3)
        list(APPEND ET5M_PLUGIN_FORMATS AUv3)
    endif()
elseif(APPLE)
    set(ET5M_PLUGIN_FORMATS VST3 AU Standalone)
    if(ET5M_ENABLE_AUV3)
        list(APPEND ET5M_PLUGIN_FORMATS AUv3)
    endif()
else()
    set(ET5M_PLUGIN_FORMATS VST3 Standalone)
endif()

juce_add_plugin(ET5MOrgan
    COMPANY_NAME "Yuguen Organ"
    COMPANY_WEBSITE "https://github.com/yugen-tanaka"
    PRODUCT_NAME "ET-5M Organ"
    BUNDLE_ID "${ET5M_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE YgOr
    PLUGIN_CODE ET5M
    ICON_BIG "${PROJECT_SOURCE_DIR}/assets/icon_1024.png"
    ICON_SMALL "${PROJECT_SOURCE_DIR}/assets/icon_256.png"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_AUTO_MANIFEST FALSE
    HARDENED_RUNTIME_ENABLED FALSE
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    AU_SANDBOX_SAFE TRUE
    VST3_CATEGORIES "Instrument" "Synth"
    MICROPHONE_PERMISSION_ENABLED FALSE
    REQUIRES_FULL_SCREEN FALSE
    BACKGROUND_AUDIO_ENABLED TRUE
    TARGETED_DEVICE_FAMILY "1,2"
    IPHONEOS_DEPLOYMENT_TARGET "15.0"
    IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight UIInterfaceOrientationPortrait
    FORMATS ${ET5M_PLUGIN_FORMATS}
)

target_sources(ET5MOrgan PRIVATE
    src/PluginParameters.hpp
    src/PluginParameters.cpp
    src/FactoryPresets.hpp
    src/FactoryPresets.cpp
    src/PluginProcessor.hpp
    src/PluginProcessor.cpp
    src/PluginEditor.hpp
    src/PluginEditor.cpp
)

target_include_directories(ET5MOrgan PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(ET5MOrgan PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_ASIO=0
)

target_link_libraries(ET5MOrgan
    PRIVATE
        et5m_dsp
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
)

if(APPLE)
    target_compile_options(ET5MOrgan PUBLIC
        -Wno-unknown-warning-option
        -Wno-nontrivial-memcall
        -Wno-deprecated-declarations
    )
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    add_executable(et5m_ui_preview
        tools/UiPreviewRenderer.cpp
    )
    target_link_libraries(et5m_ui_preview PRIVATE
        ET5MOrgan
        et5m_dsp
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags
    )

    if(ET5M_BUILD_TESTS)
        add_executable(et5m_plugin_tests
            ${CMAKE_SOURCE_DIR}/tests/test_et5m_plugin.cpp
        )
        target_link_libraries(et5m_plugin_tests PRIVATE
            ET5MOrgan
            et5m_dsp
            Catch2::Catch2WithMain
            juce::juce_audio_utils
            juce::juce_audio_processors
            juce::juce_gui_extra
            juce::juce_recommended_config_flags
            juce::juce_recommended_warning_flags
        )
        catch_discover_tests(et5m_plugin_tests)
    endif()
endif()
