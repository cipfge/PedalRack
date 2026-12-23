#pragma once

#include "../Engine/ProcessingBlock.h"

// Shared mono/stereo gain stage. Publish peaks once per host buffer.
class Level
{
public:
    explicit Level(const std::atomic<float>& db) : gainDb(db) {}

    void prepare(double rate)
    {
        gain.reset(rate, 0.020);
        reset();
    }

    void reset() noexcept
    {
        gain.setCurrentAndTargetValue(target());
        peaks = {};
        publish();
    }

    void begin() noexcept
    {
        peaks = {};
        gain.setTargetValue(target());
    }

    void process(ProcessingBlock::Audio audio) noexcept
    {
        for (size_t i = 0; i < audio.getNumSamples(); ++i)
        {
            const float scale = gain.getNextValue();
            for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
            {
                auto& sample = audio.getChannelPointer(ch)[i];
                sample *= scale;
                peaks[ch] = std::max(peaks[ch], std::abs(sample));
            }
        }
    }

    void publish() noexcept
    {
        for (size_t ch = 0; ch < peaks.size(); ++ch)
            readings[ch].store(peaks[ch], std::memory_order_relaxed);
    }

    float peak(size_t ch) const noexcept
    {
        return ch < readings.size() ? readings[ch].load(std::memory_order_relaxed) : 0.0f;
    }

private:
    float target() const noexcept
    {
        return juce::Decibels::decibelsToGain(gainDb.load(std::memory_order_relaxed));
    }

    const std::atomic<float>& gainDb;
    juce::SmoothedValue<float> gain;
    std::array<float, 2> peaks {};
    std::array<std::atomic<float>, 2> readings {};
};
