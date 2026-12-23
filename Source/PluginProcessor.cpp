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
}

bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const
{
    const auto& input = layouts.getMainInputChannelSet();
    return input == layouts.getMainOutputChannelSet()
        && (input == juce::AudioChannelSet::mono() || input == juce::AudioChannelSet::stereo());
}

void PluginProcessor::prepareToPlay(double rate, int size)
{
    engine.prepare({ rate, static_cast<juce::uint32>(std::max(1, size)),
                     static_cast<juce::uint32>(getTotalNumInputChannels()) });
    setLatencySamples(engine.latencySamples());
}

void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    engine.process(buffer);
}

void PluginProcessor::getStateInformation(juce::MemoryBlock& data)
{
    auto state = parameters.copyState();
    state.setProperty("version", 1, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary(*xml, data);
}

void PluginProcessor::setStateInformation(const void* data, int size)
{
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName("PedalRack") && xml->getIntAttribute("version") == 1)
            parameters.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessorEditor* PluginProcessor::createEditor()
{
    return new PluginEditor(*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new PluginProcessor();
}


juce::String PluginProcessor::loadModel(const juce::File& file)
{
    try
    {
        auto block = std::make_unique<NamBlock>(std::filesystem::path(file.getFullPathName().toWideCharPointer()));
        const auto status = block->status();
        const auto rate = block->expectedRate();
        block->setBypassed(bypassed);
        auto& chain = engine.chain();
        const auto result = hasModel() ? chain.replace(modelId, std::move(block), modelId)
                                       : chain.add(std::move(block), modelId);
        if (result != SignalChain::Result::ok)
            return "Chain busy or full. Retry after playback resumes.";
        indicator = status;
        modelRate = rate;
        modelName = file.getFileName();
        return {};
    }
    catch (const std::exception& e)
    {
        return "Cannot load model: " + juce::String::fromUTF8(e.what());
    }
}

bool PluginProcessor::removeModel()
{
    if (!hasModel() || engine.chain().remove(modelId) != SignalChain::Result::ok)
        return false;
    modelId = 0;
    indicator.reset();
    bypassed = false;
    return true;
}

void PluginProcessor::bypassModel(bool value)
{
    if (engine.chain().setBypassed(modelId, value))
        bypassed = value;
}

juce::String PluginProcessor::modelStatus() const
{
    if (!indicator)
        return "No model loaded";
    switch (indicator->load())
    {
        case NamBlock::Status::waiting: return modelName + " (waiting for audio)";
        case NamBlock::Status::rateMismatch:
            return "Dry - set device to " + juce::String(modelRate, 0) + " Hz for " + modelName;
        case NamBlock::Status::failed: return "Dry - model failed: " + modelName;
        case NamBlock::Status::ready: return modelName;
    }
    return {};
}


bool PluginProcessor::addIR()
{
    auto block = std::make_unique<IRBlock>();
    IRSlot slot { block->getInstanceId(), block->controls };
    if (engine.chain().add(std::move(block), slot.id) != SignalChain::Result::ok)
        return false;
    irSlots.push_back(std::move(slot));
    return true;
}

bool PluginProcessor::removeIR(size_t index)
{
    if (index >= irSlots.size() || engine.chain().remove(irSlots[index].id) != SignalChain::Result::ok)
        return false;
    irSlots.erase(irSlots.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool PluginProcessor::moveIR(size_t index, int direction)
{
    if (index >= irSlots.size())
        return false;
    const auto id = irSlots[index].id;
    const auto order = engine.chain().orderIds();
    const auto pos = std::find(order.begin(), order.end(), id);
    if (pos == order.end())
        return false;
    const auto target = static_cast<size_t>(std::distance(order.begin(), pos) + direction);
    return engine.chain().move(id, target) == SignalChain::Result::ok;
}
