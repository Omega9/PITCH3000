cmake_minimum_required(VERSION 3.22.1)

# PITCH3000 — minimal pitch shifter + noise gate plugin. TONE3000 lives in
# external/tone3000 as a submodule; its DSP and UI primitives are compiled by
# path from there (see README.md).

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(LIB_DIR "${REPO_ROOT}/libs")
set(T3K_PLUGIN_DIR "${REPO_ROOT}/external/tone3000/plugin")
set(T3K_UI_DIR "${T3K_PLUGIN_DIR}/ui")

# Single source of truth for the version.
file(READ "${REPO_ROOT}/VERSION" P3K_VERSION_FULL)
string(STRIP "${P3K_VERSION_FULL}" P3K_VERSION_FULL)
string(REGEX REPLACE "-.*$" "" P3K_VERSION "${P3K_VERSION_FULL}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${REPO_ROOT}/VERSION")

project(PITCH3000 VERSION ${P3K_VERSION} LANGUAGES C CXX)

if(NOT MSVC)
    add_compile_options(-fsigned-char)
endif()

# CPM (the same helper TONE3000 uses; downloads itself on first configure).
include("${REPO_ROOT}/external/tone3000/cmake/cpm.cmake")

# JUCE, pinned to the version TONE3000 ships with.
CPMAddPackage(
    NAME JUCE
    GIT_TAG 9.0.7
    VERSION 9.0.7
    GITHUB_REPOSITORY juce-framework/JUCE
    SOURCE_DIR ${LIB_DIR}/juce
)

# Which files come from the TONE3000 submodule.
if(NOT EXISTS "${T3K_PLUGIN_DIR}/include/PitchShift.h")
    message(FATAL_ERROR "TONE3000 submodule is missing. Run: git submodule update --init external/tone3000")
endif()

# ---------------------------------------------------------------------------
# PitchShift's 10 ms buffer window.
#
# Upstream's PitchShift.h hardcodes the four windows 20/30/40/60 ms. Instead of
# editing the submodule (which would conflict with upstream updates), we write
# a patched copy of the header into the build tree with a fifth, 10 ms window
# prepended. The submodule stays pristine; the anchors are verified below so a
# future upstream change fails loudly instead of silently dropping 10 ms.
# ---------------------------------------------------------------------------
set(P3K_GEN_DIR "${CMAKE_BINARY_DIR}/generated/p3k")
file(MAKE_DIRECTORY "${P3K_GEN_DIR}")
file(READ "${T3K_PLUGIN_DIR}/include/PitchShift.h" _p3k_psh)
set(_p3k_psh_orig "${_p3k_psh}")
string(REPLACE
    "enum class Window { ms20, ms30, ms40, ms60 };"
    "enum class Window { ms10, ms20, ms30, ms40, ms60 };"
    _p3k_psh "${_p3k_psh}")
string(REPLACE
    "static constexpr std::array<int, 4> kWindowMs{20, 30, 40, 60};"
    "static constexpr std::array<int, 5> kWindowMs{10, 20, 30, 40, 60};"
    _p3k_psh "${_p3k_psh}")
foreach(_needle "enum class Window { ms10, ms20, ms30, ms40, ms60 };" "std::array<int, 5> kWindowMs{10, 20, 30, 40, 60};")
    string(FIND "${_p3k_psh}" "${_needle}" _p3k_pos)
    if(_p3k_pos EQUAL -1)
        message(FATAL_ERROR
            "PITCH3000: PitchShift.h no longer matches the 10 ms window patch anchors "
            "(missing: ${_needle}). Update the string(REPLACE) calls in minimal/CMakeLists.txt.")
    endif()
endforeach()
file(WRITE "${P3K_GEN_DIR}/PitchShift.h" "${_p3k_psh}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${T3K_PLUGIN_DIR}/include/PitchShift.h")

# ---------------------------------------------------------------------------
# Plugin target
# ---------------------------------------------------------------------------
juce_add_plugin(PITCH3000
    COMPANY_NAME "PITCH3000"
    PLUGIN_NAME "PITCH3000"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    PLUGIN_MANUFACTURER_CODE P3km
    PLUGIN_CODE P3K0
    FORMATS VST3 Standalone
    PRODUCT_NAME PITCH3000
    VST3_AUTO_MANIFEST TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "PITCH3000 needs microphone access for audio input processing."
    COPY_PLUGIN_AFTER_BUILD FALSE
)

# Fonts for the original TONE3000 look (Arimo + Roboto Mono, both Apache 2.0).
juce_add_binary_data(Pitch3000Assets
    NAMESPACE UiBinaryData
    HEADER_NAME UiBinaryData.h
    SOURCES
        "${T3K_UI_DIR}/assets/RobotoMono-Regular.ttf"
        "${T3K_UI_DIR}/assets/RobotoMono-Bold.ttf"
        "${T3K_UI_DIR}/assets/Arimo-Regular.ttf"
        "${T3K_UI_DIR}/assets/Arimo-Bold.ttf"
        "${T3K_UI_DIR}/assets/Arimo-Italic.ttf"
        "${T3K_UI_DIR}/assets/Arimo-BoldItalic.ttf"
)

# Our sources plus the untouched upstream DSP / MidiMapper / UI primitives.
set(P3K_UPSTREAM_UI_CORE
    "${T3K_UI_DIR}/core/Fonts.cpp"
    "${T3K_UI_DIR}/core/Help.cpp"
    "${T3K_UI_DIR}/core/Icons.cpp"
    "${T3K_UI_DIR}/core/Labels.cpp"
    "${T3K_UI_DIR}/core/Bitmap.cpp"
)
set(P3K_UPSTREAM_UI_WIDGETS
    "${T3K_UI_DIR}/widgets/Accessible.cpp"
    "${T3K_UI_DIR}/widgets/ChromeIconButton.cpp"
    "${T3K_UI_DIR}/widgets/ChromeTextButton.cpp"
    "${T3K_UI_DIR}/widgets/Clickable.cpp"
    "${T3K_UI_DIR}/widgets/DimGroup.cpp"
    "${T3K_UI_DIR}/widgets/DragScroller.cpp"
    "${T3K_UI_DIR}/widgets/IconButton.cpp"
    "${T3K_UI_DIR}/widgets/Knob.cpp"
    "${T3K_UI_DIR}/widgets/KnobFace.cpp"
    "${T3K_UI_DIR}/widgets/Popover.cpp"
    "${T3K_UI_DIR}/widgets/TextField.cpp"
)

target_sources(PITCH3000 PRIVATE
    src/Pitch3000Processor.cpp
    src/PresetStore.cpp
    ui/Editor.cpp
    ${T3K_PLUGIN_DIR}/src/PitchShift.cpp
    ${T3K_PLUGIN_DIR}/src/MidiMapper.cpp
    ${P3K_UPSTREAM_UI_CORE}
    ${P3K_UPSTREAM_UI_WIDGETS}
)

target_include_directories(PITCH3000 PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/ui"
    "${P3K_GEN_DIR}"            # patched PitchShift.h (10 ms window) comes first
    "${T3K_PLUGIN_DIR}/include"
    "${T3K_UI_DIR}"
    "${T3K_UI_DIR}/widgets"
)

target_compile_definitions(PITCH3000 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    P3K_VERSION_STRING="${P3K_VERSION_FULL}"
)

target_link_libraries(PITCH3000 PRIVATE
    Pitch3000Assets
    juce::juce_animation
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_core
    juce::juce_data_structures
    juce::juce_dsp
    juce::juce_events
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

# CLAP via clap-juce-extensions (same pinned commit as TONE3000).
CPMAddPackage(
    NAME clap-juce-extensions
    GITHUB_REPOSITORY free-audio/clap-juce-extensions
    GIT_TAG c1a5ad025f95d01e03267857fa8276ebeed16500
    SOURCE_DIR ${LIB_DIR}/clap-juce-extensions
    EXCLUDE_FROM_ALL YES
)
clap_juce_extensions_plugin(TARGET PITCH3000
    CLAP_ID "com.pitch3000.plugin"
    CLAP_FEATURES audio-effect pitch-shifter
)

option(P3K_BUILD_SMOKE_TEST "Build the console smoke test (P3KSmokeTest)" OFF)
if(P3K_BUILD_SMOKE_TEST)
    juce_add_console_app(P3KSmokeTest PRODUCT_NAME "P3KSmokeTest")
    target_sources(P3KSmokeTest PRIVATE test/SmokeTest.cpp)
    target_include_directories(P3KSmokeTest PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/ui"
        "${P3K_GEN_DIR}"
        "${T3K_PLUGIN_DIR}/include"
        "${T3K_UI_DIR}"
        "${T3K_UI_DIR}/widgets"
    )
    target_compile_definitions(P3KSmokeTest PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
    )
    target_link_libraries(P3KSmokeTest PRIVATE
        PITCH3000
        juce::juce_animation
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    )
endif()
