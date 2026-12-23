#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Engine/Rack.h"

class PluginProcessor;

class PluginEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit PluginEditor(PluginProcessor&);
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void setupChain();
    void refresh();
    void changed();
    PluginProcessor& owner;
    Rack& rack;
    Rack::Key selected;
    std::shared_ptr<IRControls> ir;
    std::vector<Rack::Item> rows;
    juce::StringArray displayed;
    juce::ComboBox instances;
    juce::TextButton addNam { "+ NAM" }, addIR { "+ IR" }, remove { "Remove" }, copy { "Duplicate" },
                     up { "Up" }, down { "Down" }, load { "Load file" };
    juce::ToggleButton bypass { "Bypass" }, normalise { "Normalize" }, lite { "A2 Lite" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Label info, orderLabel, diagnostics;
    std::array<juce::Slider, 3> irSliders;
    std::array<juce::Label, 3> irLabels;
    using State = juce::AudioProcessorValueTreeState;
    juce::ToggleButton gate { "Noise Gate" };
    std::array<juce::Label, 6> labels;
    std::array<juce::Slider, 6> sliders;
    std::array<std::unique_ptr<State::SliderAttachment>, 6> attachments;
    State::ButtonAttachment gateAttachment;
};
