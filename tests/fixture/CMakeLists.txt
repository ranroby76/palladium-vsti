# A small instrument for the tests to host. It has its own folder because the main one swaps a
# JUCE source file for Palladium's variant.
juce_add_plugin(PalladiumFixture
    PRODUCT_NAME "Palladium Fixture"
    COMPANY_NAME Fanan
    PLUGIN_MANUFACTURER_CODE Fnan
    PLUGIN_CODE Pfix
    IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE
    FORMATS VST3)
target_sources(PalladiumFixture PRIVATE Fixture.cpp)
target_compile_features(PalladiumFixture PRIVATE cxx_std_20)
target_compile_definitions(PalladiumFixture PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(PalladiumFixture PRIVATE juce::juce_audio_utils juce::juce_recommended_config_flags)
