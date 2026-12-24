#pragma once

#include <juce_data_structures/juce_data_structures.h>

class PluginProcessor;

namespace Presets
{
juce::ValueTree capture(PluginProcessor&);
juce::Result recall(PluginProcessor&, const juce::ValueTree&);
juce::Result write(const juce::File&, const juce::ValueTree&);
juce::ValueTree read(const juce::File&);
}
