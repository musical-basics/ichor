cmake_minimum_required(VERSION 3.22)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS")
    # Live 10 is Intel-only (runs under Rosetta); Live 11 and Logic are Apple Silicon.
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

project(Ichor VERSION 1.4.0 LANGUAGES C CXX)
if(APPLE)
    enable_language(OBJC OBJCXX)
endif()

option(ICHOR_INSTALL "Copy the plugins into ~/Library/Audio/Plug-Ins after building, over the ones that are there" OFF)
option(ICHOR_TOOLS "Build command line tools and tests" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(libs/JUCE EXCLUDE_FROM_ALL)

# ---- synth core: no JUCE ----
file(GLOB ICHOR_CORE CONFIGURE_DEPENDS Source/core/*.cpp Source/dsp/*.cpp Source/dsp/fx/*.cpp)
add_library(ichor_core STATIC ${ICHOR_CORE})
target_include_directories(ichor_core PUBLIC Source)
target_compile_options(ichor_core PRIVATE -Wall -Wextra -Wshadow $<$<CONFIG:Release>:-O3>)
set_target_properties(ichor_core PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- plugin ----
juce_add_plugin(Ichor
    COMPANY_NAME "Musicalbasics"
    BUNDLE_ID com.musicalbasics.ichor
    PLUGIN_MANUFACTURER_CODE Mbsc
    PLUGIN_CODE Ichr
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Ichor"
    DESCRIPTION "Wavetable synthesizer"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    MICROPHONE_PERMISSION_ENABLED FALSE
    COPY_PLUGIN_AFTER_BUILD ${ICHOR_INSTALL})

file(GLOB_RECURSE ICHOR_PRESETS CONFIGURE_DEPENDS Presets/Factory/*.ichor)
juce_add_binary_data(IchorPresets NAMESPACE IchorPresets HEADER_NAME IchorPresets.h SOURCES ${ICHOR_PRESETS} Presets/README.md)

file(GLOB_RECURSE ICHOR_UI CONFIGURE_DEPENDS Source/plugin/*.cpp Source/ui/*.cpp)
# Development aid: build with only the kit/layout files whose name matches, plus extra files from elsewhere.
set(ICHOR_UI_ONLY "" CACHE STRING "Regex of Source/ui/{kit,layouts}/*.cpp files to include; empty = all")
set(ICHOR_UI_EXTRA "" CACHE STRING "Additional UI sources")
if(ICHOR_UI_ONLY)
    set(all ${ICHOR_UI})
    list(FILTER all INCLUDE REGEX "/ui/(kit|layouts)/")
    list(REMOVE_ITEM ICHOR_UI ${all})
    list(FILTER all INCLUDE REGEX "/ui/(kit|layouts)/(${ICHOR_UI_ONLY})\\.cpp$")
    list(APPEND ICHOR_UI ${all})
endif()
list(APPEND ICHOR_UI ${ICHOR_UI_EXTRA})
set(ICHOR_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_REPORT_APP_USAGE=0)

target_sources(Ichor PRIVATE ${ICHOR_UI})
target_include_directories(Ichor PRIVATE Source)
target_compile_definitions(Ichor PUBLIC ${ICHOR_DEFS})
target_link_libraries(Ichor
    PRIVATE ichor_core IchorPresets juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Nothing but the entry points may be visible from outside: macOS merges weak symbols of the same name between a host and all its plugins, and two copies of JUCE then use
# each other's objects (found by Styx on 29 December 2026). JUCE signs a bundle only when it also installs it, so the seal is set here, last.
if(APPLE)
    foreach(kind VST3 AU)
        string(TOLOWER ${kind} name)
        set(list ${CMAKE_CURRENT_SOURCE_DIR}/Source/plugin/exports_${name}.txt)
        target_link_options(Ichor_${kind} PRIVATE "LINKER:-exported_symbols_list,${list}")
        set_target_properties(Ichor_${kind} PROPERTIES LINK_DEPENDS ${list})
        add_custom_command(TARGET Ichor_${kind} POST_BUILD COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:Ichor_${kind}>" VERBATIM)
    endforeach()
    add_custom_command(TARGET Ichor_Standalone POST_BUILD COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:Ichor_Standalone>" VERBATIM)
endif()

if(ICHOR_TOOLS)
    add_executable(ichor_render tools/render_cli.cpp)
    target_link_libraries(ichor_render PRIVATE ichor_core)

    # Renders the real plugin editor to PNG files without a host.
    juce_add_console_app(ichor_shots PRODUCT_NAME "ichor_shots")
    file(GLOB ICHOR_VIZTESTS CONFIGURE_DEPENDS tools/viztests/*.cpp)
    target_sources(ichor_shots PRIVATE tools/shots.cpp ${ICHOR_VIZTESTS} ${ICHOR_UI})
    target_include_directories(ichor_shots PRIVATE Source tools)
    target_compile_definitions(ichor_shots PRIVATE ${ICHOR_DEFS} JucePlugin_Name="Ichor" ICHOR_SHOTS=1 JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(ichor_shots PRIVATE ichor_core IchorPresets juce::juce_audio_utils
        juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

    enable_testing()
    file(GLOB ICHOR_TESTS CONFIGURE_DEPENDS tests/test_*.cpp)
    foreach(t ${ICHOR_TESTS})
        get_filename_component(name ${t} NAME_WE)
        add_executable(${name} EXCLUDE_FROM_ALL ${t})
        target_link_libraries(${name} PRIVATE ichor_core)
        add_test(NAME ${name} COMMAND ${name})
        list(APPEND ICHOR_TEST_TARGETS ${name})
    endforeach()
    add_custom_target(ichor_tests DEPENDS ${ICHOR_TEST_TARGETS})

    # The built plugins: what they show to the outside, and how they get on with our other plugins in one program (ICHOR_FAMILY: their bundles, separated by ;).
    if(APPLE)
        set(ICHOR_FAMILY "" CACHE STRING "Other plugins that plugin_family loads together with Ichor")
        juce_add_console_app(plugin_family PRODUCT_NAME "plugin_family")
        set_target_properties(plugin_family PROPERTIES EXCLUDE_FROM_ALL ON)
        target_sources(plugin_family PRIVATE tests/plugin/family.mm)
        target_compile_definitions(plugin_family PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_REPORT_APP_USAGE=0 JUCE_PLUGINHOST_VST3=1 JUCE_PLUGINHOST_AU=1 JUCE_MODAL_LOOPS_PERMITTED=1)
        target_link_libraries(plugin_family PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
        add_dependencies(plugin_family Ichor_VST3 Ichor_AU)
        get_target_property(vst3 Ichor_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
        get_target_property(au Ichor_AU JUCE_PLUGIN_ARTEFACT_FILE)
        add_test(NAME symbols_vst3 COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/symbols.sh $<TARGET_FILE:Ichor_VST3> _GetPluginFactory _bundleEntry _bundleExit)
        add_test(NAME symbols_au COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/symbols.sh $<TARGET_FILE:Ichor_AU> _IchorAUFactory)
        add_test(NAME plugin_family COMMAND plugin_family ${vst3} ${au} ${ICHOR_FAMILY})
        add_test(NAME au_order COMMAND plugin_family --order ${au} ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/au_order.txt)
        add_test(NAME au_order_114 COMMAND plugin_family --order ${au} ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/au_order_114.txt)      # the list of 1.1.4, read from its release
        add_test(NAME au_order_121 COMMAND plugin_family --order ${au} ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/au_order_121.txt)      # and that of 1.2.1
        add_test(NAME au_order_131 COMMAND plugin_family --order ${au} ${CMAKE_CURRENT_SOURCE_DIR}/tests/plugin/au_order_131.txt)      # and that of 1.3.1
    endif()
endif()
