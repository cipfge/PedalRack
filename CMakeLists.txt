cmake_minimum_required(VERSION 3.22)
project(PedalRack VERSION 0.1.0 LANGUAGES C CXX)

add_subdirectory(External/JUCE)

juce_add_plugin(PedalRack
    COMPANY_NAME "PedalRack"
    PRODUCT_NAME "PedalRack"
    PLUGIN_MANUFACTURER_CODE Pdrk
    PLUGIN_CODE Pr01
    IS_SYNTH FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 Standalone
)

target_sources(PedalRack PRIVATE
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
)

target_compile_features(PedalRack PUBLIC cxx_std_20)
target_compile_definitions(PedalRack PUBLIC
    JUCE_ASIO=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(PedalRack
    PRIVATE juce::juce_audio_utils
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_warning_flags
)
