#pragma once

#include "DriveBlock.h"

class DistortionBlock final : public DriveBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "distortion"; }
    std::string_view getDisplayName() const noexcept override { return "Distortion"; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

private:
    struct Channel { float bass = 0, treble = 0, feedback = 0, dc = 0; };
    std::array<Channel, 2> channels {};
    // Positive half of the antiparallel diode transfer, indexed by drive voltage.
    std::vector<float> diodeCurve;
    float capacitor = 0, coupling = 0, bandwidth = 0;
    float clip(float voltage, Channel&) const noexcept;

    void prepareCircuit(double rate) override;
    void resetCircuit() noexcept override { channels = {}; }
    void updateTargets() noexcept override;
    void processWet(Audio) noexcept override;
};
