#pragma once

#include "Engine/Rack.h"

class PluginProcessor;

namespace Presets
{

class PreparedRack
{
public:
    juce::Result prepare(PluginProcessor&, const juce::ValueTree&);
    juce::Result commit(PluginProcessor&);

private:
    juce::ValueTree settings;
    Rack::Staged a, b;
};

juce::ValueTree capture(PluginProcessor&);
juce::Result recall(PluginProcessor&, const juce::ValueTree&);
juce::Result write(const juce::File&, const juce::ValueTree&);
juce::ValueTree read(const juce::File&);

} // namespace Presets
