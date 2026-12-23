#pragma once

#include "../Engine/ProcessingBlock.h"

// Paired streaming polyphase filters. Only constructed for non-native rates.
class RateConverter
{
public:
    using Audio = ProcessingBlock::Audio;
    RateConverter(const ProcessingBlock::Spec&, double modelRate);
    int latency() const noexcept { return delay; }
    int nativeCapacity() const noexcept { return native.getNumSamples(); }
    Audio toNative(Audio) noexcept;
    void toHost(Audio processed, Audio host) noexcept;
    void reset() noexcept;

private:
    struct Filter
    {
        void prepare(int inputRate, int outputRate, double centre, int channels, int maximum);
        void run(Audio source, Audio dest) noexcept;
        int available(int frames) const noexcept;
        void reset() noexcept;
        int step = 0, denominator = 1, taps = 0, phases = 0;
        int64_t ticks = 0;
        juce::AudioBuffer<float> history;
        std::vector<float> coefficients;
    };

    Filter input, output;
    int delay = 0;
    juce::AudioBuffer<float> native;
};
