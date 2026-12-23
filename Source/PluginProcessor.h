#pragma once

#include "Engine/AudioEngine.h"
#include "DSP/NamBlock.h"
#include "DSP/IRBlock.h"

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor final : public juce::AudioProcessor
{
public:
    PluginProcessor();

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return engine.tailSeconds(); }

    void prepareToPlay(double, int) override;
    void releaseResources() override { engine.stop(); }
    void reset() override { engine.reset(); }
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    using AudioProcessor::processBlock;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    bool hasEditor() const override { return true; }
    juce::AudioProcessorEditor* createEditor() override;

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}

    void getStateInformation(juce::MemoryBlock& data) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    AudioEngine engine;

    // Temporary editor slot. Access from the message thread only.
    juce::String loadModel(const juce::File&);
    bool removeModel();
    void bypassModel(bool);
    juce::String modelStatus() const;
    bool hasModel() const { return modelId != 0; }
    bool modelBypassed() const { return bypassed; }

    struct IRSlot
    {
        ProcessingBlock::Id id;
        std::shared_ptr<IRControls> controls;
        bool bypassed = false;
    };
    bool addIR();
    bool removeIR(size_t);
    bool moveIR(size_t, int direction);
    std::vector<IRSlot> irSlots;

private:
    ProcessingBlock::Id modelId = 0;
    juce::String modelName;
    double modelRate = 0;
    bool bypassed = false;
    std::shared_ptr<const NamBlock::Indicator> indicator;
};
