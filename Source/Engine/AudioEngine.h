#pragma once

#include "SignalChain.h"
#include "../DSP/InputBlock.h"
#include "../DSP/OutputBlock.h"

class AudioEngine
{
public:
    AudioEngine(InputBlock::Parameters params, const std::atomic<float>& outputGain)
        : input(params), output(outputGain) {}

    void prepare(ProcessingBlock::Spec);
    void stop();
    void reset() noexcept;
    void process(juce::AudioBuffer<float>&) noexcept;

    void holdRestore(bool hold) noexcept { restoring.store(hold); }
    bool isRestoring() const noexcept { return restoring.load(); }
    int activeLatency() const noexcept { return blocks.activeLatency(); }
    int latencySamples() { return blocks.latencySamples(); }
    double tailSeconds() const noexcept { return blocks.tailSeconds(); }
    SignalChain& chain() noexcept { return blocks; }
    float inputPeak(size_t channel) const noexcept { return input.level.peak(channel); }
    float outputPeak(size_t channel) const noexcept { return output.level.peak(channel); }

private:
    InputBlock input;
    SignalChain blocks;
    OutputBlock output;
    std::atomic<bool> restoring { false };
    juce::SmoothedValue<float> resume;
    int warmup = 0, warmupLength = 0;
    size_t maxSize = 1;
};
