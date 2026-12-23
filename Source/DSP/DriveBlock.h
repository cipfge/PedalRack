#pragma once

#include "../Engine/ProcessingBlock.h"

struct DriveControls
{
    std::atomic<float> drive { 35 }, tone { 50 }, levelDb { 0 };
};

class DriveBlock final : public ProcessingBlock
{
public:
    explicit DriveBlock(bool hardClip) : distortion(hardClip) {}
    std::string_view getTypeId() const noexcept override { return distortion ? "distortion" : "overdrive"; }
    std::string_view getDisplayName() const noexcept override { return distortion ? "Distortion" : "Overdrive"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    int latencySamples() const noexcept override { return delay; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<DriveControls> controls = std::make_shared<DriveControls>();

private:
    using Oversampler = juce::dsp::Oversampling<float>;
    const bool distortion;
    std::unique_ptr<Oversampler> oversampler;
    juce::dsp::DryWetMixer<float> mixer { 128 };
    int delay = 0;
    float radians = 0, bassCoeff = 0;
    struct Channel { float bass = 0, treble = 0; };
    std::array<Channel, 2> channels {};
    juce::SmoothedValue<float> gain, toneCoeff, level;
    void updateTargets() noexcept;
};
