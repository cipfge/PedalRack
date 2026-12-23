#pragma once

#include <juce_dsp/juce_dsp.h>

// One audio producer and one editor consumer. Only the editor analyses pitch.
class Tuner
{
public:
    void prepare(double rate) noexcept;
    void capture(const juce::AudioBuffer<float>&) noexcept;
    void applyMute(juce::AudioBuffer<float>&) noexcept;

    void enable(bool);
    void mute(bool value) { muted.store(value); }
    double measure(double rate);

private:
    static constexpr int capacity = 32768;
    juce::AbstractFifo fifo { capacity };
    std::vector<float> samples = std::vector<float>(capacity);
    std::atomic<bool> enabled { false }, muted { false };
    juce::SmoothedValue<float> volume { 1.0f };

    std::array<float, 1536> history {};
    int filled = 0, pending = 0;
    float sum = 0;
    double lastRate = 0, pitch = 0;
    double detect(double rate) const;
};
