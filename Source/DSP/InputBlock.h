#pragma once

#include "Level.h"

class InputBlock final : public ProcessingBlock
{
public:
    struct Parameters
    {
        const std::atomic<float>& gain;
        const std::atomic<float>& enabled;
        const std::atomic<float>& threshold;
        const std::atomic<float>& attack;
        const std::atomic<float>& release;
        const std::atomic<float>& hysteresis;
    };

    explicit InputBlock(Parameters p) : level(p.gain), params(p) {}
    std::string_view getTypeId() const noexcept override { return "input"; }
    std::string_view getDisplayName() const noexcept override { return "Input"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;

    Level level;

private:
    Parameters params;
    double sampleRate = 44100.0;
    float decay = 0, envelope = 0, gate = 1;
    bool open = false;
};
