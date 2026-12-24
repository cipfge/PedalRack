#pragma once

#include "DriveBlock.h"

class BluesOverdriveBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "bluesOverdrive"; }
    std::string_view getDisplayName() const noexcept override { return "Blues Overdrive"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float low = 0, coupling = 0, top = 0, dc = 0; };
    std::array<Channel, 2> channels {};
    float bass = 0, coupling = 0, dc = 0;

    void prepareCircuit(double rate) override;
    void resetCircuit() noexcept override { channels = {}; }
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
