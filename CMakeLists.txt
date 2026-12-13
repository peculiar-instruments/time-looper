cmake_minimum_required(VERSION 3.25)

# This tells cmake we have goodies in the /cmake folder
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include (PamplejuceVersion)

# Modern concise way to add dependencies to your project
include (CPM)

# Configures universal binaries and decides which version of macOS to support
include(PamplejuceMacOS)

# Couple tweaks that IMO should be JUCE defaults
include(JUCEDefaults)

# Change me!
# This is the internal name of the project and the name of JUCE's shared code target
# Note: This cannot have spaces (it may be 2024, but you can't have it all!)
# Worry not, JUCE's PRODUCT_NAME can have spaces (and is what DAWs display)
set(PROJECT_NAME "Pamplejuce")

# Worry not, JUCE's PRODUCT_NAME can have spaces (and is what DAWs will display)
# You can also just have it be the same thing as PROJECT_NAME
# You may want to append the major version on the end of this (and PROJECT_NAME) ala:
#   set(PROJECT_NAME "MyPlugin_v${MAJOR_VERSION}")
# Doing so enables major versions to show up in IDEs and DAWs as separate plugins
# allowing you to change parameters and behavior without breaking existing user projects
set(PRODUCT_NAME "Time Looper")

set(COMPANY_NAME "Peculiar Instruments")
set(BUNDLE_ID "com.peculiarinstruments.timelooper")

# Change me! Set the plugin formats you want built
# Valid choices: AAX Unity VST VST3 AU AUv3 Standalone
set(FORMATS Standalone AU VST3 AUv3)

# Force JUCE to work with sccache
# instruct MSVC to embed debug info (/Z7) instead of emitting a .pdb
set(CMAKE_POLICY_DEFAULT_CMP0141        NEW      CACHE STRING "" FORCE)
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT Embedded CACHE STRING "" FORCE)

# For simplicity, the name of the CMake project is also the name of the target
project(${PROJECT_NAME} VERSION ${CURRENT_VERSION})

# Log build environment info (after project() so compiler info is available)
include(PamplejuceLog)

# Defines the pamplejuce_* functions we call below (also fetches Catch2 at include time)
include(PamplejuceFunctions)

# JUCE is setup as a submodule in the /JUCE folder
# Locally, you must run `git submodule update --init --recursive` once
# and later `git submodule update --remote --merge` to keep it up to date
# On Github Actions, this is done as a part of actions/checkout
add_subdirectory(JUCE)

# Add CLAP format
add_subdirectory(modules/clap-juce-extensions EXCLUDE_FROM_ALL)

# Add any other modules you want modules here, before the juce_add_plugin call
# juce_add_module(modules/my_module)

# This adds the melatonin inspector module
add_subdirectory (modules/melatonin_inspector)

# See `docs/CMake API.md` in the JUCE repo for all config options
juce_add_plugin("${PROJECT_NAME}"
    # Icons for the standalone app
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/packaging/icon.png"

    # Change me!
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE   # Windows only
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COMPANY_NAME "${COMPANY_NAME}"
    BUNDLE_ID "${BUNDLE_ID}"

    # On MacOS, plugin is copied to /Users/yourname/Library/Audio/Plug-Ins/
    COPY_PLUGIN_AFTER_BUILD TRUE

    PLUGIN_MANUFACTURER_CODE Pcul
    PLUGIN_CODE TmLp
    # MIDI in for MIDI learn: an AU "MIDI-controlled effect" (aumf), decided 2026-12-08
    # (docs/BEHAVIOUR.md, MIDI control). Still an audio effect slot in Logic.
    NEEDS_MIDI_INPUT TRUE
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    FORMATS "${FORMATS}"

    # The name of your final executable
    # This is how it's listed in the DAW
    # This can be different from PROJECT_NAME and can have spaces!
    # You might want to use v${MAJOR_VERSION} here once you go to v2...
    PRODUCT_NAME "${PRODUCT_NAME}")

# This lets us use our code in both the JUCE targets and our Test target
# Without running into ODR violations
add_library(SharedCode INTERFACE)

clap_juce_extensions_plugin(TARGET "${PROJECT_NAME}"
    CLAP_ID "${BUNDLE_ID}"
    CLAP_FEATURES audio-effect)

# Enable fast math, C++23 and a few other target defaults
pamplejuce_shared_code_defaults()


# Manually list all .h and .cpp files for the plugin
# If you are like me, you'll use globs for your sanity.
# Just ensure you employ CONFIGURE_DEPENDS so the build system picks up changes
# If you want to appease the CMake gods and avoid globs, manually add files like so:
# set(SourceFiles Source/PluginEditor.h Source/PluginProcessor.h Source/PluginEditor.cpp Source/PluginProcessor.cpp)
file(GLOB_RECURSE SourceFiles CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/source/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/source/*.h")
target_sources(SharedCode INTERFACE ${SourceFiles})

# The default MIDI CC map, generated from midi/midi-map.json (also read by uc4ctl).
include("${CMAKE_CURRENT_SOURCE_DIR}/midi/MidiMap.cmake")
timelooper_midi_map(SharedCode "${CMAKE_CURRENT_SOURCE_DIR}/midi/midi-map.json" "${CMAKE_CURRENT_BINARY_DIR}/generated")

# Adds a BinaryData target for embedding assets into the binary
juce_add_binary_data(TimeLooperUI
    HEADER_NAME TimeLooperUI.h
    NAMESPACE TimeLooperUI
    SOURCES
        source/ui/index.html
        source/ui/style.css
        source/ui/app.js
        source/ui/rotary.js
        source/ui/toggle.js
        source/ui/switch.js
        source/ui/selector.js
        source/ui/presets.js
        source/ui/display.js
        source/ui/midi.js
        source/ui/describe.js
        source/ui/knob.png
        source/ui/knob-large.png
        source/ui/enamel.png
        source/ui/walnut.png
        source/ui/screw.png
        source/ui/serif-600.woff2
        source/ui/serif-700.woff2
        source/ui/sans-600.woff2
        JUCE/modules/juce_gui_extra/native/typescript/webview-interop/dist/index.js)
set_target_properties(TimeLooperUI PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

# MacOS only: Cleans up folder and target organization on Xcode.
pamplejuce_xcode_prettify()

# The listening controls (the Tuning and Reverb panels). On by default: v1 ships with them
# visible (thegdyne, 2026-12-13). -DTIMELOOPER_TUNING=OFF builds without them.
option(TIMELOOPER_TUNING "Listening controls (Tuning and Reverb panels)" ON)

# This is where you can set preprocessor definitions for JUCE and your plugin
target_compile_definitions(SharedCode
    INTERFACE

    TIMELOOPER_TUNING=$<BOOL:${TIMELOOPER_TUNING}>

    JUCE_WEB_BROWSER=1
    JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1   # Windows only
    JUCE_USE_CURL=0     # If you set this to 1, add `NEEDS_CURL TRUE` to the `juce_add_plugin` call
    JUCE_VST3_CAN_REPLACE_VST2=0

    # Uncomment if you are paying for a an Indie/Pro license or releasing under GPLv3
    # JUCE_DISPLAY_SPLASH_SCREEN=0

    # lets the app known if we're Debug or Release
    CMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE}"
    VERSION="${CURRENT_VERSION}"

)

# Link to any other modules you added (with juce_add_module) here!
# Usually JUCE modules must have PRIVATE visibility
# See https://github.com/juce-framework/JUCE/blob/master/docs/CMake%20API.md#juce_add_module
# However, with Pamplejuce, you'll link modules to SharedCode with INTERFACE visibility
# This allows the JUCE plugin targets and the Tests target to link against it
target_link_libraries(SharedCode
    INTERFACE
    TimeLooperUI
    melatonin_inspector
    juce_audio_utils
    juce_audio_processors
    juce_dsp
    juce_gui_basics
    juce_gui_extra
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Link-time optimisation for release builds. The Linux dev folder (build-linux) turns it off:
# an LTO link took about 2 minutes on every change (docs/LINUX.md).
option(TIMELOOPER_LTO "Link-time optimisation in Release builds" ON)
if (TIMELOOPER_LTO)
    target_link_libraries(SharedCode INTERFACE juce::juce_recommended_lto_flags)
endif ()

# Link the JUCE plugin targets our SharedCode target
target_link_libraries("${PROJECT_NAME}" PRIVATE SharedCode)

# IPP support, comment out to disable
include(PamplejuceIPP)

# Everything related to the tests target
pamplejuce_add_tests()

# On Linux, juce_add_plugin gives the plugin its WebKit/GTK headers and the embedded
# subprocess helper (NEEDS_WEB_BROWSER); the test executable compiles the same
# juce_gui_extra, so it needs them too. Here rather than in cmake/Tests.cmake, which is the
# upstream cmake-includes submodule.
if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(Tests PRIVATE juce::pkgconfig_JUCE_BROWSER_LINUX_DEPS)
    juce_link_with_embedded_linux_subprocess(Tests)
endif ()

# A small VST3 host that checks which threads the built plug-in uses to tell the host about
# parameter changes (tools/vst3-thread-probe). Off by default; see docs/LINUX.md.
option(TIMELOOPER_VST3_PROBE "Build the VST3 thread probe" OFF)
if (TIMELOOPER_VST3_PROBE)
    juce_add_console_app(Vst3ThreadProbe PRODUCT_NAME "Vst3ThreadProbe")
    target_sources(Vst3ThreadProbe PRIVATE tools/vst3-thread-probe/Main.cpp)
    target_compile_definitions(Vst3ThreadProbe PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(Vst3ThreadProbe PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif ()

# The WebView knob's JavaScript test runs under ctest when Node is available (it is on CI).
find_program(NODE_EXECUTABLE node)
if (NODE_EXECUTABLE)
    add_test(NAME RotaryControlJS COMMAND "${NODE_EXECUTABLE}" --test "${CMAKE_CURRENT_SOURCE_DIR}/tests/RotaryControl.test.mjs")
endif()

# A separate target for Benchmarks (keeps the Tests target fast)
pamplejuce_add_benchmarks()

# Output some config for CI (like our PRODUCT_NAME)
include(GitHubENV)
