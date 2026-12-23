#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor;

class PluginEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor(PluginProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    using State = juce::AudioProcessorValueTreeState;
    juce::ToggleButton gate { "Noise Gate" };
    std::array<juce::Label, 6> labels;
    std::array<juce::Slider, 6> sliders;
    std::array<std::unique_ptr<State::SliderAttachment>, 6> attachments;
    State::ButtonAttachment gateAttachment;
};
