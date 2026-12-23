#pragma once

#include "../Engine/ProcessingBlock.h"

struct PhaserControls
{
    std::atomic<float> speed { 5 };
};

class PhaserBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "phaser"; }
    std::string_view getDisplayName() const noexcept override { return "Phaser"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    double tailSeconds() const noexcept override { return isBypassed() ? 0 : 0.05; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<PhaserControls> controls = std::make_shared<PhaserControls>();

private:
    struct Channel { std::array<float, 4> stages {}; float feedback = 0; };
    std::array<Channel, 2> channels {};
    juce::SmoothedValue<float> speed, mix;
    double rate = 48000, phase = 0;
    void targets() noexcept;
};
