#pragma once

#include "DualMixer.h"
#include "../DSP/InputBlock.h"
#include "../DSP/OutputBlock.h"

class AudioEngine
{
public:
    AudioEngine(InputBlock::Parameters params, const std::atomic<float>& outputGain)
        : input(params), output(outputGain) {}

    void connectDual(const std::atomic<float>& mode, DualMixer::Controls a, DualMixer::Controls b)
    {
        monoInput = &mode;
        mixer.connect(0, a);
        mixer.connect(1, b);
    }
    void prepare(ProcessingBlock::Spec);
    void stop();
    void reset() noexcept;
    void process(juce::AudioBuffer<float>&, juce::SmoothedValue<float>* outputTrim = nullptr) noexcept;

    // Odd while the control thread updates routing. Both orders carry the next even revision.
    uint64_t beginPreset() noexcept { return presetRevision.fetch_add(1) + 2; }
    void endPreset() noexcept { presetRevision.fetch_add(1); }

    void holdRestore(bool hold, bool second = false) noexcept { restoring[second].store(hold); }
    bool laneRestoring(bool second) const noexcept { return restoring[second].load(); }
    bool isRestoring() const noexcept { return laneRestoring(false) || (wantsDual() && laneRestoring(true)); }
    int activeLatency() const noexcept { return reportedLatency.load(); }
    int latencySamples() { return wantsDual() ? std::max(blocks.latencySamples(), lower.latencySamples()) : blocks.latencySamples(); }
    double tailSeconds() const noexcept { return wantsDual() ? std::max(blocks.tailSeconds(), lower.tailSeconds()) : blocks.tailSeconds(); }
    SignalChain& chain(bool second = false) noexcept { return second ? lower : blocks; }
    float inputPeak(size_t channel) const noexcept { return input.level.peak(channel); }
    float outputPeak(size_t channel) const noexcept { return output.level.peak(channel); }
    bool outputClipped(size_t channel) const noexcept;

private:
    InputBlock input;
    SignalChain blocks, lower;
    DualMixer mixer;
    const std::atomic<float>* monoInput = nullptr;
    std::atomic<bool> stereo { false };
    bool wantsDual() const noexcept { return monoInput && stereo.load() && monoInput->load() < 0.5f; }
    std::atomic<uint64_t> presetRevision { 0 };
    uint64_t renderedRevision = 0;
    bool dual = false;
    juce::SmoothedValue<float> routeGain;
    std::atomic<int> reportedLatency { 0 };
    OutputBlock output;
    std::array<std::atomic<juce::int64>, 2> lastClip {};
    std::array<std::atomic<bool>, 2> restoring {};
    juce::SmoothedValue<float> resume;
    int warmup = 0, warmupLength = 0;
    size_t maxSize = 1;
};
