#pragma once

#include "DriveBlock.h"

class TransparentOverdriveBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "transparentOverdrive"; }
    std::string_view getDisplayName() const noexcept override { return "Transparent Overdrive"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float cleanLow = 0, air = 0, top = 0; };
    std::array<Channel, 2> channels {};
    float bass = 0, treble = 0, bandwidth = 0;

    void prepareCircuit(double rate) override;
    void resetCircuit() noexcept override { channels = {}; }
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
