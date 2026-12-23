#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Engine/Rack.h"
#include "UI/RackLook.h"

class PluginProcessor;

class PluginEditor final : public juce::AudioProcessorEditor
{
public:
    enum class Theme { saved, classic, minimalistic };
    explicit PluginEditor(PluginProcessor&, Theme = Theme::saved);
    ~PluginEditor() override;
    void resized() override;

private:
    class View;
    std::unique_ptr<View> view;
};
