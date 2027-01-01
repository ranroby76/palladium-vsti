cmake_minimum_required(VERSION 3.22)
project(Palladium VERSION 0.1.0 LANGUAGES C CXX)
# The C++ runtime goes into the plugin, because not every PC has it installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE" CACHE PATH "JUCE 9 source")
add_subdirectory("${JUCE_DIR}" juce)
set(CLAP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../clap-juce-extensions-main" CACHE PATH "clap-juce-extensions source")
add_subdirectory("${CLAP_DIR}" clap EXCLUDE_FROM_ALL)
set(formats Standalone VST3)
set(native cpp)
if(APPLE)
    list(APPEND formats AU)
    set(native mm)
endif()
juce_add_plugin(Palladium
    COMPANY_NAME Fanan
    PLUGIN_MANUFACTURER_CODE Fnan
    PLUGIN_CODE Pldm
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE
    FORMATS ${formats})
juce_add_binary_data(Artwork SOURCES src/Guardians.png src/Cathedral.png src/Wall.png src/Crest.png src/Lurkers.png "assets/fanan logo.png")
target_sources(Palladium PRIVATE src/Palladium.cpp src/Threads.cpp src/Press.${native} src/Rack.h src/CrashGuard.h src/WindowSize.h
    src/Panel.h src/MidiLink.h src/Touch.h src/LinkEditor.h src/AssignmentSign.h src/Manual.h)
target_link_libraries(Palladium PRIVATE Artwork)
target_compile_features(Palladium PUBLIC cxx_std_20)
target_compile_definitions(Palladium PUBLIC JUCE_PLUGINHOST_VST3=1
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(Palladium PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
if(MSVC)
    target_compile_options(Palladium PRIVATE /MP2 /bigobj)
endif()

# JUCE 9 keeps the live IPlugView private. Build a local variant of just the
# processor module so other projects using this JUCE checkout stay unchanged.
set(proc "${JUCE_DIR}/modules/juce_audio_processors")
get_filename_component(proc "${proc}" ABSOLUTE)
set(module "${proc}/juce_audio_processors.cpp")
set(host "${proc}/format_types/juce_VST3PluginFormat.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${module}" "${host}")
file(READ "${host}" window)
set(anchor "void focusGained (FocusChangeType) override")
file(READ "${module}" unit)
set(line "#include \"format_types/juce_VST3PluginFormat.cpp\"")
string(FIND "${window}" "struct VST3PluginWindow" hasWindow)
string(FIND "${window}" "${anchor}" hasAnchor)
string(FIND "${unit}" "${line}" hasLine)
if(hasWindow EQUAL -1 OR hasAnchor EQUAL -1 OR hasLine EQUAL -1)
    message(FATAL_ERROR "Review the Palladium IParameterFinder adapter for this JUCE version")
endif()
string(REPLACE "${anchor}" "#include \"${CMAKE_CURRENT_SOURCE_DIR}/src/ParameterFinder.inc\"\n    ${anchor}" window "${window}")
string(REPLACE "${line}" "${window}" unit "${unit}")
set(local "${CMAKE_CURRENT_BINARY_DIR}/PalladiumProcessors.${native}")
file(CONFIGURE OUTPUT "${local}" CONTENT "@unit@\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/src/FindControl.inc\"\n" @ONLY)
# On the Mac JUCE compiles the .mm file, which only includes the .cpp.
if(APPLE)
    set(module "${proc}/juce_audio_processors.mm")
endif()
set_source_files_properties("${module}" PROPERTIES HEADER_FILE_ONLY TRUE)
set_source_files_properties("${local}" PROPERTIES INCLUDE_DIRECTORIES "${proc}")
target_sources(Palladium PRIVATE "${local}")

# JUCE has no CLAP of its own. The ID is what a project finds Palladium by, so it must never change.
clap_juce_extensions_plugin(TARGET Palladium
    CLAP_ID "com.fanan.palladium"
    CLAP_FEATURES instrument synthesizer sampler stereo)
set_target_properties(Palladium_CLAP PROPERTIES EXCLUDE_FROM_ALL FALSE)

# Regression tests. They compile the plugin source directly, so they can reach its internals.
option(PALLADIUM_TESTS "Build the Palladium regression tests" OFF)
if(PALLADIUM_TESTS)
    enable_testing()
    add_subdirectory(tests/fixture)
    set(tests engine ui plugins link daw claphost)
    if(WIN32)
        list(APPEND tests drag)
    endif()
    foreach(name ${tests})
        add_executable(palladium_${name} tests/${name}.cpp tests/pump.${native})
        target_compile_features(palladium_${name} PRIVATE cxx_std_20)
        target_compile_definitions(palladium_${name} PRIVATE $<TARGET_PROPERTY:Palladium,COMPILE_DEFINITIONS>)
        target_include_directories(palladium_${name} PRIVATE $<TARGET_PROPERTY:Palladium,INCLUDE_DIRECTORIES>)
        target_link_libraries(palladium_${name} PRIVATE Palladium Artwork)
        if(MSVC)
            target_compile_options(palladium_${name} PRIVATE /bigobj)
        endif()
    endforeach()
    add_test(NAME engine COMMAND palladium_engine)
    set(plugin "$<GENEX_EVAL:$<TARGET_PROPERTY:Palladium_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
    set(fixture "$<GENEX_EVAL:$<TARGET_PROPERTY:PalladiumFixture_VST3,JUCE_PLUGIN_ARTEFACT_FILE>>")
    add_test(NAME ui COMMAND palladium_ui "${plugin}" ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME daw COMMAND palladium_daw "${plugin}" "${fixture}")
    add_test(NAME clap COMMAND palladium_claphost "$<GENEX_EVAL:$<TARGET_PROPERTY:Palladium_CLAP,JUCE_PLUGIN_ARTEFACT_FILE>>" "${fixture}" ${CMAKE_CURRENT_BINARY_DIR})
    if(NOT WIN32)       # takes over the mouse, so only where nobody is using it
        add_test(NAME link COMMAND palladium_link "${fixture}" ${CMAKE_CURRENT_BINARY_DIR})
    endif()
    set_tests_properties(engine ui daw clap PROPERTIES TIMEOUT 180)
endif()
