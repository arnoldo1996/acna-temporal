cmake_minimum_required(VERSION 3.22)
project(ACNA_TEMPORAL VERSION 0.2.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# JUCE is fetched at configure time. For air-gapped builds, replace this with
# add_subdirectory(path/to/JUCE) and point JUCE_DIR at your local checkout.
include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.10
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

# On Windows JUCE copies VST3 bundles to %CommonProgramW6432%\VST3, i.e.
# C:\Program Files\Common Files\VST3. On macOS/Linux it uses the platform
# default VST3 folder. Disable this if the machine has no write permission
# there (the explicit install_vst3 target can be used instead).
option(ACNA_TEMPORAL_COPY_VST3_AFTER_BUILD
       "Copy the built VST3 to the system VST3 folder after building" ON)

juce_add_plugin(ACNA_TEMPORAL
    COMPANY_NAME "ACNA Audio"
    BUNDLE_ID "audio.acna.temporal"
    PLUGIN_MANUFACTURER_CODE Acna
    PLUGIN_CODE AcTp
    FORMATS VST3 Standalone
    PRODUCT_NAME "ACNA TEMPORAL"
    PLUGIN_CATEGORY "Fx"
    VST3_CATEGORIES "Fx"
    DESCRIPTION "Modular spectral and temporal multi-effect"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${ACNA_TEMPORAL_COPY_VST3_AFTER_BUILD}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/acna-icon.png"
    )

juce_generate_juce_header(ACNA_TEMPORAL)

target_sources(ACNA_TEMPORAL PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/Engine/ModuleBase.cpp
    Source/Engine/ModuleManager.cpp
    Source/Engine/RoutingGraph.cpp
    Source/Modulation/ModulationEngine.cpp
    Source/Modulation/ParameterRegistry.cpp
    Source/Modules/UtilityModules.cpp
)

target_include_directories(ACNA_TEMPORAL PRIVATE Source)
target_compile_definitions(ACNA_TEMPORAL PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)
target_link_libraries(ACNA_TEMPORAL PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_gui_extra
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_lto_flags
           juce::juce_recommended_warning_flags
)

# Headless crash / NaN / state-integrity gate. Build with
# -DACNA_TEMPORAL_BUILD_SMOKE_TEST=OFF for a release build.
option(ACNA_TEMPORAL_BUILD_SMOKE_TEST "Build the headless smoke test" ON)
if (ACNA_TEMPORAL_BUILD_SMOKE_TEST)
    juce_add_console_app(ACNA_TEMPORAL_SmokeTest PRODUCT_NAME "ACNA TEMPORAL Smoke Test")
    target_sources(ACNA_TEMPORAL_SmokeTest PRIVATE Tests/SmokeTest.cpp)
    target_link_libraries(ACNA_TEMPORAL_SmokeTest PRIVATE
        ACNA_TEMPORAL
        juce::juce_audio_utils
        juce::juce_dsp
    )
endif()

# ---------------------------------------------------------------------------
# System VST3 installation.
#
# The build itself copies the VST3 bundle to the platform default folder
# (Windows: C:\Program Files\Common Files\VST3) when
# ACNA_TEMPORAL_COPY_VST3_AFTER_BUILD is ON. This target performs the same
# copy explicitly, which is useful for packaging or when the post-build copy
# was disabled:
#
#   cmake --build build --config Release --target install_vst3
# ---------------------------------------------------------------------------
if (APPLE)
    set(ACNA_TEMPORAL_SYSTEM_VST3_DIR "$ENV{HOME}/Library/Audio/Plug-Ins/VST3")
elseif (WIN32)
    if (CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(ACNA_TEMPORAL_SYSTEM_VST3_DIR "$ENV{CommonProgramW6432}/VST3")
    else()
        set(ACNA_TEMPORAL_SYSTEM_VST3_DIR "$ENV{CommonProgramFiles\(x86\)}/VST3")
    endif()
else()
    set(ACNA_TEMPORAL_SYSTEM_VST3_DIR "$ENV{HOME}/.vst3")
endif()

if (TARGET ACNA_TEMPORAL_VST3)
    add_custom_target(install_vst3
        COMMAND ${CMAKE_COMMAND} -E make_directory "${ACNA_TEMPORAL_SYSTEM_VST3_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "$<TARGET_GENEX_EVAL:ACNA_TEMPORAL_VST3,$<TARGET_PROPERTY:ACNA_TEMPORAL_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>"
                "${ACNA_TEMPORAL_SYSTEM_VST3_DIR}/ACNA TEMPORAL.vst3"
        DEPENDS ACNA_TEMPORAL_VST3
        COMMENT "Installing ACNA TEMPORAL.vst3 to ${ACNA_TEMPORAL_SYSTEM_VST3_DIR}"
        VERBATIM)
endif()
