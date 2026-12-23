#include "PluginEditor.h"

PluginEditor::PluginEditor(juce::AudioProcessor& owner)
    : AudioProcessorEditor(owner)
{
    setResizable(true, true);
    setResizeLimits(240, 120, 1600, 1000);
    setSize(600, 360);
}

void PluginEditor::paint(juce::Graphics& g)
{
    g.fillAll(juce::Colour(0xff191c21));
    g.setColour(juce::Colours::white);
    g.setFont(32.0f);
    g.drawText(JucePlugin_Name, getLocalBounds(), juce::Justification::centred);
}
