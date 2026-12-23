#include "PluginProcessor.h"
#include "PluginEditor.h"

static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    const auto add = [&](const char* id, const char* name, float low, float high,
                         float initial, const char* unit, float skew = 1.0f)
    {
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID { id, 1 }, name, juce::NormalisableRange<float>(low, high, 0.01f, skew),
            initial, juce::AudioParameterFloatAttributes().withLabel(unit)));
    };
    add("inputGain", "Input Gain", -24, 24, 0, "dB");
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "gateEnabled", 1 }, "Gate Enabled", false));
    add("gateThreshold", "Gate Threshold", -90, 0, -60, "dB");
    add("gateAttack", "Gate Attack", 0.1f, 100, 2, "ms", 0.4f);
    add("gateRelease", "Gate Release", 5, 1000, 150, "ms", 0.5f);
    add("gateHysteresis", "Gate Hysteresis", 0, 24, 6, "dB");
    add("outputGain", "Output Gain", -60, 12, 0, "dB");
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "monoInput", 1 }, "Mono Input (Left)", false));
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "namCalibration", 1 }, "NAM Calibration", false));
    add("interfaceInput", "Interface Input at 0 dBFS", -30, 36, 12, "dBu");
    return layout;
}

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      parameters(*this, nullptr, "PedalRack", makeLayout()),
      engine({ *parameters.getRawParameterValue("inputGain"),
               *parameters.getRawParameterValue("gateEnabled"),
               *parameters.getRawParameterValue("gateThreshold"),
               *parameters.getRawParameterValue("gateAttack"),
               *parameters.getRawParameterValue("gateRelease"),
               *parameters.getRawParameterValue("gateHysteresis") },
             *parameters.getRawParameterValue("outputGain"))
{
    startTimerHz(30);
}

void PluginProcessor::timerCallback()
{
    // Hosts must be notified off the audio thread, even with no editor open.
    const auto samples = engine.activeLatency();
    if (samples != getLatencySamples())
        setLatencySamples(samples);
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& input = layouts.getMainInputChannelSet();
    return input == layouts.getMainOutputChannelSet()
        && (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void PluginProcessor::prepareToPlay(double rate, int size)
{
    monoMix.reset(rate, 0.005);
    monoMix.setCurrentAndTargetValue(monoInput->load());
    rateHz.store(rate);
    ticksToPercent = 100.0 * rate / static_cast<double>(juce::Time::getHighResolutionTicksPerSecond());
    loadPercent.store(0);
    lastFrames.store(size);
    rack.prepare({ rate, static_cast<juce::uint32>(std::max(1, size)),
                     static_cast<juce::uint32>(getTotalNumInputChannels()) });
    setLatencySamples(engine.latencySamples());
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto start = juce::Time::getHighResolutionTicks();
    if (buffer.getNumChannels() == 2 && buffer.getNumSamples() > 0)
    {
        monoMix.setTargetValue(monoInput->load());
        if (monoMix.isSmoothing())
        {
            const auto* left = buffer.getReadPointer(0);
            auto* right = buffer.getWritePointer(1);
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                right[i] = std::lerp(right[i], left[i], monoMix.getNextValue());
        }
        else if (monoMix.getCurrentValue() > 0.5f)
            buffer.copyFrom(1, 0, buffer, 0, 0, buffer.getNumSamples());
    }
    engine.process(buffer);
    const auto frames = buffer.getNumSamples();
    if (frames > 0)
    {
        const double elapsed = static_cast<double>(juce::Time::getHighResolutionTicks() - start);
        const double load = elapsed * ticksToPercent / frames;
        const double weight = std::min(1.0, frames / (0.25 * rateHz.load()));
        const auto previous = loadPercent.load();
        loadPercent.store(previous + weight * (load - previous));
        lastFrames.store(frames);
    }
}

void PluginProcessor::getStateInformation(juce::MemoryBlock& data)
{
    auto state = parameters.copyState();
    state.setProperty("version", 2, nullptr);
    state.appendChild(rack.save(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, data);
}

void PluginProcessor::setStateInformation(const void* data, int size)
{
    const auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName("PedalRack"))
        return;
    const auto version = xml->getIntAttribute("version");
    if (version != 1 && version != 2)
        return;
    auto state = juce::ValueTree::fromXml(*xml);
    const auto chain = state.getChildWithName("Chain");
    if (!rack.restore(version == 1 ? juce::ValueTree("Chain") : chain))
        return;
    if (chain.isValid())
        state.removeChild(chain, nullptr);
    if (!state.getChildWithProperty("id", "monoInput").isValid())
        parameters.getParameter("monoInput")->setValueNotifyingHost(0.0f);
    for (const auto* id : { "namCalibration", "interfaceInput" })
        if (!state.getChildWithProperty("id", id).isValid())
            if (auto* param = parameters.getParameter(id))
                param->setValueNotifyingHost(param->getDefaultValue());
    parameters.replaceState(state);
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}
