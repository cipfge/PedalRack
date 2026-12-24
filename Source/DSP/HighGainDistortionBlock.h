#pragma once

#include "DriveBlock.h"

class HighGainDistortionBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "highGainDistortion"; }
    std::string_view getDisplayName() const noexcept override { return "High-Gain Distortion"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float low = 0, mid = 0, opAmp = 0, filtered = 0; };
    std::array<Channel, 2> channels {};
    float bass = 0, presence = 0, slew = 0;

    void prepareCircuit(double rate) override;
    void resetCircuit() noexcept override { channels = {}; }
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
