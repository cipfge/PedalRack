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
    Source/Engine/AudioEngine.cpp
    Source/Engine/AudioEngine.h
    Source/Engine/ProcessingBlock.h
    Source/Engine/SignalChain.cpp
    Source/Engine/SignalChain.h
    Source/DSP/Level.h
    Source/DSP/InputBlock.cpp
    Source/DSP/InputBlock.h
    Source/DSP/OutputBlock.cpp
    Source/DSP/OutputBlock.h
)

target_compile_features(PedalRack PUBLIC cxx_std_20)
target_compile_definitions(PedalRack PUBLIC
    JUCE_ASIO=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(PedalRack
    PRIVATE juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_warning_flags
)


include(CTest)
if(BUILD_TESTING)
    add_executable(PedalRackTests Tests/AudioEngineTests.cpp)
    target_link_libraries(PedalRackTests PRIVATE PedalRack)
    target_include_directories(PedalRackTests PRIVATE Source External/JUCE/modules)
    target_compile_definitions(PedalRackTests PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
    add_test(NAME AudioEngine COMMAND PedalRackTests)
endif()
