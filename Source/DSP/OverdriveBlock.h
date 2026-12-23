#pragma once

#include "DriveBlock.h"

class OverdriveBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "overdrive"; }
    std::string_view getDisplayName() const noexcept override { return "Overdrive"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float bass = 0, treble = 0; };
    std::array<Channel, 2> channels {};
    float bassCoeff = 0;

    void prepareCircuit(double rate) override;
    void resetCircuit() noexcept override { channels = {}; }
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
