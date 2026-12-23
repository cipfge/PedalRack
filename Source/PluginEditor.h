#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor;

class PluginEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginEditor(PluginProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    PluginProcessor& rack;
    juce::TextButton load { "Load NAM" }, remove { "Remove" };
    juce::ToggleButton bypass { "Bypass NAM" };
    juce::Label status;
    juce::String error;
    std::unique_ptr<juce::FileChooser> chooser;
    void setupIR();
    void selectIR(int index);
    void refreshIR(bool settled);
    juce::ComboBox instances;
    juce::TextButton addIR { "+ IR" }, deleteIR { "Remove" }, up { "Up" }, down { "Down" }, wav { "Load WAV" };
    juce::ToggleButton normalise { "Normalize" }, bypassIR { "Bypass IR" };
    juce::Label info, orderLabel;
    std::array<juce::Slider, 3> irSliders;
    std::array<juce::Label, 3> irLabels;
    using State = juce::AudioProcessorValueTreeState;
    juce::ToggleButton gate { "Noise Gate" };
    std::array<juce::Label, 6> labels;
    std::array<juce::Slider, 6> sliders;
    std::array<std::unique_ptr<State::SliderAttachment>, 6> attachments;
    State::ButtonAttachment gateAttachment;
};
