cmake_minimum_required(VERSION 3.22)
project(Palladium VERSION 0.1.0 LANGUAGES C CXX)
add_subdirectory(../JUCE juce)
juce_add_plugin(Palladium
    COMPANY_NAME Fanan
    PLUGIN_MANUFACTURER_CODE Fnan
    PLUGIN_CODE Pldm
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE
    FORMATS Standalone VST3)
juce_add_binary_data(Artwork SOURCES src/Guardians.png src/Cathedral.png src/Wall.png src/Crest.png src/Lurkers.png "assets/fanan logo.png")
target_sources(Palladium PRIVATE src/Palladium.cpp src/Panel.h)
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
set(proc "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE/modules/juce_audio_processors")
get_filename_component(proc "${proc}" ABSOLUTE)
set(module "${proc}/juce_audio_processors.cpp")
set(host "${proc}/format_types/juce_VST3PluginFormat.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${module}" "${host}")
file(READ "${host}" window)
set(anchor "void focusGained (FocusChangeType) override")
if(NOT window MATCHES "struct VST3PluginWindow" OR NOT window MATCHES "void focusGained")
    message(FATAL_ERROR "Review the Palladium IParameterFinder adapter for this JUCE version")
endif()
string(REPLACE "${anchor}" "#include \"${CMAKE_CURRENT_SOURCE_DIR}/src/ParameterFinder.inc\"\n    ${anchor}" window "${window}")
file(READ "${module}" unit)
string(REPLACE "#include \"format_types/juce_VST3PluginFormat.cpp\"" "${window}" unit "${unit}")
set(local "${CMAKE_CURRENT_BINARY_DIR}/PalladiumProcessors.cpp")
file(CONFIGURE OUTPUT "${local}" CONTENT "@unit@\n#include \"${CMAKE_CURRENT_SOURCE_DIR}/src/FindControl.inc\"\n" @ONLY)
set_source_files_properties("${module}" PROPERTIES HEADER_FILE_ONLY TRUE)
set_source_files_properties("${local}" PROPERTIES INCLUDE_DIRECTORIES "${proc}")
target_sources(Palladium PRIVATE "${local}")
