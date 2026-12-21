cmake_minimum_required(VERSION 3.22)
project(et-5m-organ VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:/utf-8>)
endif()

option(ET5M_BUILD_TESTS "Build Catch2 DSP and plugin verification tests" ON)
option(ET5M_BUILD_PLUGIN "Build JUCE 8 audio plugins and UI preview" ON)
option(ET5M_ENABLE_AUV3 "Enable AUv3 target on Apple platforms (macOS / iOS)" ON)
set(ET5M_JUCE_DIR "" CACHE PATH "Optional local JUCE directory")
set(ET5M_CATCH2_DIR "" CACHE PATH "Optional local Catch2 directory")

add_library(et5m_dsp STATIC
    dsp/src/ToneGenerator.cpp
    dsp/src/UpperManual.cpp
    dsp/src/VibratoLfo.cpp
    dsp/src/LowerManualAndMixer.cpp
    dsp/src/PedalManual.cpp
    dsp/src/SpringReverb.cpp
    dsp/src/TubeMainAmp.cpp
    dsp/src/ET5MEngine.cpp
)

target_include_directories(et5m_dsp
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/dsp/include>
)

target_compile_features(et5m_dsp PUBLIC cxx_std_20)
set_target_properties(et5m_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(MSVC)
    target_compile_options(et5m_dsp PRIVATE /W4)
else()
    target_compile_options(et5m_dsp PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    add_executable(et5m_render
        tools/et5m_render.cpp
    )
    target_link_libraries(et5m_render PRIVATE et5m_dsp)
    if(MSVC)
        target_compile_options(et5m_render PRIVATE /W4)
    else()
        target_compile_options(et5m_render PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(ET5M_BUILD_TESTS AND NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    include(CTest)
    if(ET5M_CATCH2_DIR)
        add_subdirectory("${ET5M_CATCH2_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/catch2" EXCLUDE_FROM_ALL)
        list(APPEND CMAKE_MODULE_PATH "${ET5M_CATCH2_DIR}/extras")
    else()
        include(FetchContent)
        FetchContent_Declare(
            Catch2
            GIT_REPOSITORY https://github.com/catchorg/Catch2.git
            GIT_TAG v3.7.1
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(Catch2)
        list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
    endif()
    include(Catch)

    add_executable(et5m_dsp_tests
        tests/test_et5m_dsp.cpp
    )
    target_link_libraries(et5m_dsp_tests PRIVATE et5m_dsp Catch2::Catch2WithMain)
    if(MSVC)
        target_compile_options(et5m_dsp_tests PRIVATE /W4)
    else()
        target_compile_options(et5m_dsp_tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    catch_discover_tests(et5m_dsp_tests)
endif()

if(ET5M_BUILD_PLUGIN AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/plugin/CMakeLists.txt")
    add_subdirectory(plugin)
endif()
