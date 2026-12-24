#pragma once

#include "DriveBlock.h"

class MetalDistortionBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "metalDistortion"; }
    std::string_view getDisplayName() const noexcept override { return "Metal Distortion"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float bass = 0, interstage = 0, cabinet = 0, low = 0, high = 0, band = 0, bottom = 0; };
    std::array<Channel, 2> channels {};
    float tight = 0, coupling = 0, bandwidth = 0, lowShelf = 0, highShelf = 0;
    juce::SmoothedValue<float> lows, highs, mids, frequency;
    void updateEQ() noexcept;

    void prepareCircuit(double rate) override;
    void resetCircuit() noexcept override;
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
