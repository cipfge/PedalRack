#pragma once

#include "../Engine/ProcessingBlock.h"

struct FlangerControls
{
    std::atomic<float> manual { 5 }, width { 5 }, speed { 5 }, regen { 5 };
};

class FlangerBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "flanger"; }
    std::string_view getDisplayName() const noexcept override { return "Flanger"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    double tailSeconds() const noexcept override { return isBypassed() ? 0 : 1.2; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<FlangerControls> controls = std::make_shared<FlangerControls>();

private:
    juce::AudioBuffer<float> memory;
    std::array<float, 2> low {};
    int cursor = 0;
    float cutoff = 0;
    juce::SmoothedValue<float> manual, width, regen;
    juce::SmoothedValue<float> speed, mix;
    double rate = 48000, phase = 0;
    void targets() noexcept;
};
