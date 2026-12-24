cmake_minimum_required(VERSION 3.22)
project(PedalRack VERSION 0.1.0 LANGUAGES C CXX)

add_subdirectory(External/JUCE)

# The pinned core's CMake project builds command-line tools only.
set(nam_root "${CMAKE_CURRENT_SOURCE_DIR}/External/NeuralAmpModelerCore")
file(GLOB nam_sources CONFIGURE_DEPENDS "${nam_root}/NAM/*.cpp" "${nam_root}/NAM/wavenet/*.cpp")
add_library(NamCore OBJECT ${nam_sources})
target_compile_features(NamCore PRIVATE cxx_std_20)
target_include_directories(NamCore SYSTEM PRIVATE
    "${nam_root}" "${nam_root}/Dependencies/eigen" "${nam_root}/Dependencies/nlohmann")
target_compile_definitions(NamCore PRIVATE NAM_SAMPLE_FLOAT NAM_ENABLE_A2_FAST NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(NamCore PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/bigobj>)

juce_add_binary_data(RackArt HEADER_NAME RackArt.h NAMESPACE RackArt
    SOURCES Assets/NAM.png Assets/IR.png)

juce_add_plugin(PedalRack
    COMPANY_NAME "PedalRack"
    PRODUCT_NAME "PedalRack"
    PLUGIN_MANUFACTURER_CODE Pdrk
    PLUGIN_CODE Pr01
    IS_SYNTH FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 Standalone
)

if(WIN32)
    set(icon_svg "${CMAKE_CURRENT_SOURCE_DIR}/Assets/PedalRack.svg")
    set(icon_ico "${CMAKE_CURRENT_BINARY_DIR}/PedalRack.ico")
    set(icon_rc "${CMAKE_CURRENT_BINARY_DIR}/PedalRackIcon.rc")
    add_custom_command(OUTPUT "${icon_ico}"
        COMMAND juce::juceaide winicon "${icon_ico}" "${icon_svg}"
        DEPENDS "${icon_svg}"
        VERBATIM)
    file(CONFIGURE OUTPUT "${icon_rc}" CONTENT "1 ICON \"${icon_ico}\"\n")
    # Generate the shared icon once even when both wrappers build in parallel.
    add_custom_target(PedalRackIcon DEPENDS "${icon_ico}")
    foreach(wrapper IN ITEMS PedalRack_Standalone PedalRack_VST3)
        add_dependencies(${wrapper} PedalRackIcon)
        target_sources(${wrapper} PRIVATE "${icon_rc}")
    endforeach()

    # Explorer displays the bundle folder, not the module inside Contents.
    set(vst3_bundle "$<TARGET_FILE_DIR:PedalRack_VST3>/../..")
    set(icon_ini "${CMAKE_CURRENT_BINARY_DIR}/desktop.ini")
    file(CONFIGURE OUTPUT "${icon_ini}" NEWLINE_STYLE CRLF CONTENT [=[
[.ShellClassInfo]
IconResource=Contents\Resources\PedalRack.ico,0
]=])
    add_custom_command(TARGET PedalRack_VST3 POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${icon_ico}" "${vst3_bundle}/Contents/Resources/PedalRack.ico"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${icon_ini}" "${vst3_bundle}/desktop.ini"
        COMMAND attrib +s +h "$<SHELL_PATH:${vst3_bundle}/desktop.ini>"
        COMMAND attrib +r "$<SHELL_PATH:${vst3_bundle}>"
        VERBATIM)
endif()

target_sources(PedalRack PRIVATE
    Source/DSP/Tuner.h
    Source/DSP/Tuner.cpp
    Source/UI/TunerPanel.h
    Source/UI/TunerPanel.cpp
    Source/Presets.h
    Source/Presets.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp
    Source/UI/RackLook.cpp
    Source/UI/RackLook.h
    Source/Engine/DualMixer.cpp
    Source/Engine/DualMixer.h
    Source/Engine/AudioEngine.cpp
    Source/Engine/Rack.cpp
    Source/Engine/Rack.h
    Source/Engine/AudioEngine.h
    Source/Engine/ProcessingBlock.h
    Source/Engine/SignalChain.cpp
    Source/Engine/SignalChain.h
    Source/DSP/Level.h
    Source/DSP/ReverbBlock.h
    Source/DSP/ReverbBlock.cpp
    Source/DSP/FuzzBlock.h
    Source/DSP/FuzzBlock.cpp
    Source/DSP/ChorusBlock.h
    Source/DSP/ChorusBlock.cpp
    Source/DSP/PhaserBlock.h
    Source/DSP/PhaserBlock.cpp
    Source/DSP/FlangerBlock.h
    Source/DSP/FlangerBlock.cpp
    Source/DSP/AnalogDelayBlock.h
    Source/DSP/AnalogDelayBlock.cpp
    Source/DSP/GraphicEQBlock.h
    Source/DSP/GraphicEQBlock.cpp
    Source/DSP/CompressorBlock.h
    Source/DSP/CompressorBlock.cpp
    Source/DSP/DriveBlock.h
    Source/DSP/DriveBlock.cpp
    Source/DSP/BluesOverdriveBlock.h
    Source/DSP/BluesOverdriveBlock.cpp
    Source/DSP/TransparentOverdriveBlock.h
    Source/DSP/TransparentOverdriveBlock.cpp
    Source/DSP/HighGainDistortionBlock.h
    Source/DSP/HighGainDistortionBlock.cpp
    Source/DSP/MetalDistortionBlock.h
    Source/DSP/MetalDistortionBlock.cpp
    Source/DSP/OverdriveBlock.h
    Source/DSP/OverdriveBlock.cpp
    Source/DSP/DistortionBlock.h
    Source/DSP/DistortionBlock.cpp
    Source/DSP/IRBlock.h
    Source/DSP/IRBlock.cpp
    Source/Engine/IRLoader.h
    Source/Engine/IRLoader.cpp
    Source/DSP/RateConverter.h
    Source/DSP/RateConverter.cpp
    Source/DSP/NamBlock.cpp
    Source/DSP/NamBlock.h
    Source/DSP/NamEQ.cpp
    Source/DSP/NamEQ.h
    Source/DSP/InputBlock.cpp
    Source/DSP/InputBlock.h
    Source/DSP/OutputBlock.cpp
    Source/DSP/OutputBlock.h
)

set_source_files_properties(Source/DSP/NamBlock.cpp PROPERTIES
    COMPILE_DEFINITIONS "NAM_SAMPLE_FLOAT;NAM_ENABLE_A2_FAST"
    INCLUDE_DIRECTORIES "${nam_root};${nam_root}/Dependencies/eigen;${nam_root}/Dependencies/nlohmann"
)

target_compile_features(PedalRack PUBLIC cxx_std_20)
target_compile_definitions(PedalRack PUBLIC
    JUCE_ASIO=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(PedalRack
    # Keep every architecture's static registration in the final binaries.
    INTERFACE $<TARGET_OBJECTS:NamCore>
    PRIVATE RackArt juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags
           juce::juce_recommended_warning_flags
)


include(CTest)
if(BUILD_TESTING)
    add_executable(PedalRackTests Tests/AudioEngineTests.cpp Tests/IRBlockTests.cpp Tests/RateTests.cpp
                   Tests/Performance.cpp Tests/Quality.cpp)
    target_link_libraries(PedalRackTests PRIVATE PedalRack)
    target_include_directories(PedalRackTests PRIVATE Source External/JUCE/modules)
    target_compile_definitions(PedalRackTests PRIVATE JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1)
    add_test(NAME AudioEngine COMMAND PedalRackTests)
    add_test(NAME DSPQuality COMMAND PedalRackTests --quality)
    set_tests_properties(AudioEngine PROPERTIES WORKING_DIRECTORY "${nam_root}/example_models")
endif()
