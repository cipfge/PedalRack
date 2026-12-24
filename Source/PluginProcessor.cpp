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
        juce::ParameterID { "monoInput", 1 }, "Mono Input (Left)", true));
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID { "namCalibration", 1 }, "NAM Input Calibration", false));
    add("interfaceInput", "Interface Input at 0 dBFS", -30, 36, 12, "dBu");
    const auto flag = [&](const char* id, const char* name)
    {
        layout.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { id, 1 }, name, false));
    };
    add("gainA", "A Level", -60, 12, 0, "dB");
    add("panA", "A Pan", -100, 100, -100, "%");
    flag("muteA", "A Mute");
    flag("bypassA", "A Bypass");
    add("gainB", "B Level", -60, 12, 0, "dB");
    add("panB", "B Pan", -100, 100, 100, "%");
    flag("muteB", "B Mute");
    flag("bypassB", "B Bypass");
    layout.add(std::make_unique<juce::AudioParameterInt>(
        juce::ParameterID { "tunerReference", 1 }, "Tuner A4 Reference", 400, 480, 440,
        juce::AudioParameterIntAttributes().withLabel("Hz")));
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
    const auto controls = [this](const juce::String& suffix)
    {
        return DualMixer::Controls { parameters.getRawParameterValue("gain" + suffix),
                                     parameters.getRawParameterValue("pan" + suffix),
                                     parameters.getRawParameterValue("mute" + suffix),
                                     parameters.getRawParameterValue("bypass" + suffix) };
    };
    engine.connectDual(*parameters.getRawParameterValue("monoInput"), controls("A"), controls("B"));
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
    rateHz.store(rate);
    tuner.prepare(rate);
    ticksToPercent = 100.0 * rate / static_cast<double>(juce::Time::getHighResolutionTicksPerSecond());
    loadPercent.store(0);
    lastFrames.store(size);
    const ProcessingBlock::Spec spec { rate, static_cast<juce::uint32>(std::max(1, size)),
                                       static_cast<juce::uint32>(getTotalNumInputChannels()) };
    rackB.prepare(spec);
    rack.prepare(spec);
    setLatencySamples(engine.latencySamples());
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    const auto start = juce::Time::getHighResolutionTicks();
    tuner.capture(buffer);
    engine.process(buffer, tuner.muteGain());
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

bool PluginProcessor::copyLaneAToB()
{
    auto chain = rack.save();
    for (auto node : chain)
        node.setProperty("id", juce::Uuid().toString(), nullptr);
    return chain.getNumChildren() > 0 && rackB.restore(chain);
}

void PluginProcessor::getStateInformation(juce::MemoryBlock& data)
{
    auto state = parameters.copyState();
    state.setProperty("version", 3, nullptr);
    state.appendChild(rack.save(), nullptr);
    juce::ValueTree lower("LaneB");
    lower.appendChild(rackB.save(), nullptr);
    state.appendChild(lower, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, data);
}

void PluginProcessor::setStateInformation(const void* data, int size)
{
    const auto xml = getXmlFromBinary(data, size);
    if (!xml || !xml->hasTagName("PedalRack"))
        return;
    const auto version = xml->getIntAttribute("version");
    if (version < 1 || version > 3)
        return;
    auto state = juce::ValueTree::fromXml(*xml);
    const auto chain = state.getChildWithName("Chain");
    const auto lower = state.getChildWithName("LaneB");
    const auto a = version == 1 ? juce::ValueTree("Chain") : chain;
    // Legacy stereo projects ran the same block settings on both channels.
    auto b = version < 3 ? juce::ValueTree("Chain") : lower.getChildWithName("Chain");
    const auto mono = state.getChildWithProperty("id", "monoInput");
    if (version == 2 && static_cast<float>(mono["value"]) < 0.5f && a.isValid())
    {
        b = a.createCopy();
        for (auto node : b)
            node.setProperty("id", juce::Uuid().toString(), nullptr);
    }
    if (!Rack::validState(a) || !Rack::validState(b))
        return;
    // Older sessions used the input calibration switch for both trims.
    const bool calibrated = static_cast<float>(state.getChildWithProperty("id", "namCalibration")["value"]) > 0.5f;
    for (auto lane : { a, b })
        for (auto node : lane)
            if (node.hasType("NAM") && !node.hasProperty("outputMode"))
                node.setProperty("outputMode", calibrated ? 1 : 0, nullptr);
    rackB.restore(b);
    rack.restore(a);
    if (lower.isValid())
        state.removeChild(lower, nullptr);
    if (chain.isValid())
        state.removeChild(chain, nullptr);
    // Sessions predating the input switch always used stereo.
    if (!mono.isValid())
        state.appendChild(juce::ValueTree("PARAM", { { "id", "monoInput" }, { "value", 0.0f } }), nullptr);
    for (const auto* id : { "namCalibration", "interfaceInput", "gainA", "panA", "muteA", "bypassA",
                            "gainB", "panB", "muteB", "bypassB", "tunerReference" })
        if (!state.getChildWithProperty("id", id).isValid())
            if (auto* param = parameters.getParameter(id))
                param->setValueNotifyingHost(param->getDefaultValue());
    const auto obsolete = state.getChildWithProperty("id", "dual");
    if (obsolete.isValid())
        state.removeChild(obsolete, nullptr);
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
