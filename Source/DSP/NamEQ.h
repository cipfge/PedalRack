#pragma once

#include "../Engine/ProcessingBlock.h"

struct NamEQControls
{
    static constexpr std::array keys { "bass", "middle", "treble" };
    std::atomic<bool> enabled { false };
    std::array<std::atomic<float>, 3> knobs { 5.f, 5.f, 5.f };
};

class NamEQ
{
public:
    void prepare(double rate, const NamEQControls&);
    void reset(const NamEQControls&) noexcept;
    void process(ProcessingBlock::Audio, const NamEQControls&) noexcept;

private:
    struct Band
    {
        struct History { double x1 = 0, x2 = 0, y1 = 0, y2 = 0; };
        std::array<History, 2> channels {};
        std::array<juce::SmoothedValue<double>, 5> coefficients;
        juce::SmoothedValue<float> wet;
        float target = 0;
        void setGain(size_t index, float db, double rate, bool immediate) noexcept;
        void process(ProcessingBlock::Audio) noexcept;
    };
    void update(const NamEQControls&, bool immediate) noexcept;
    std::array<Band, 3> bands;
    double sampleRate = 48000;
};
