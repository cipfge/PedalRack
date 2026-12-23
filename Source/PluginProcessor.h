#pragma once

#include "Engine/Rack.h"
#include "DSP/Tuner.h"

#include <juce_audio_processors/juce_audio_processors.h>

class PluginProcessor final : public juce::AudioProcessor, private juce::Timer
{
public:
    PluginProcessor();
    ~PluginProcessor() override { stopTimer(); }
    double processingLoad() const noexcept { return loadPercent.load(); }
    int lastBufferSize() const noexcept { return lastFrames.load(); }
    double hostRate() const noexcept { return rateHz.load(); }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return engine.tailSeconds(); }

    void prepareToPlay(double, int) override;
    void releaseResources() override { rack.stop(); rackB.stop(); }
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

    bool copyLaneAToB();
    void getStateInformation(juce::MemoryBlock& data) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState parameters;
    AudioEngine engine;
    Tuner tuner;

    const NamCalibration calibration { parameters.getRawParameterValue("namCalibration"),
                                       parameters.getRawParameterValue("interfaceInput") };
    Rack rack { engine, calibration };
    Rack rackB { engine, calibration, true };

private:
    void timerCallback() override;
    std::atomic<double> loadPercent { 0 }, rateHz { 0 };
    std::atomic<int> lastFrames { 0 };
    double ticksToPercent = 0;
};
