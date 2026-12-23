#pragma once

#include "DriveBlock.h"

class FuzzBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "fuzz"; }
    std::string_view getDisplayName() const noexcept override { return "Fuzz"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float input = 0, loaded = 0, emitter = 0, output = 0, dc = 0; };
    std::array<Channel, 2> channels {};
    float coupling = 0, bypassCap = 0, treble = 0, dcBlock = 0;
    void prepareCircuit(double) override;
    void resetCircuit() noexcept override { channels = {}; }
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
