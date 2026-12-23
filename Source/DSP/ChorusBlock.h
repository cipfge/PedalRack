#pragma once

#include "../Engine/ProcessingBlock.h"

struct ChorusControls
{
    std::atomic<float> rate { 4 }, depth { 5 };
};

class ChorusBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "chorus"; }
    std::string_view getDisplayName() const noexcept override { return "Chorus"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    double tailSeconds() const noexcept override { return isBypassed() ? 0 : 0.03; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<ChorusControls> controls = std::make_shared<ChorusControls>();

private:
    struct Channel { float bass = 0, input = 0, output = 0; };
    std::array<Channel, 2> channels {};
    juce::AudioBuffer<float> memory;
    juce::SmoothedValue<float> speed, depth, mix;
    double sampleRate = 48000, phase = 0;
    float lowPass = 0, highPass = 0;
    int cursor = 0;
    void targets() noexcept;
};
