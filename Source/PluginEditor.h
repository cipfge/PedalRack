#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class PluginEditor final : public juce::AudioProcessorEditor
{
public:
    explicit PluginEditor(juce::AudioProcessor&);
    void paint(juce::Graphics&) override;
};
