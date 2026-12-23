#pragma once

#include "../Engine/ProcessingBlock.h"

struct DelayControls
{
    std::atomic<float> regen { 4 }, mix { 3 }, timeMs { 300 };
    std::atomic<bool> mod { false };
};

class AnalogDelayBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "analogDelay"; }
    std::string_view getDisplayName() const noexcept override { return "Analog Delay"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    double tailSeconds() const noexcept override;
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<DelayControls> controls = std::make_shared<DelayControls>();

private:
    struct Filter { float bass = 0, low = 0, smooth = 0; };
    std::array<Filter, 2> filters {};
    juce::AudioBuffer<float> memory;
    juce::SmoothedValue<float> feedback, blend, depth, active;
    double rate = 48000, phase = 0, delay = 0, glide = 0;
    float highPass = 0;
    int writeIndex = 0, valid = 0;
    void updateTargets() noexcept;
};
