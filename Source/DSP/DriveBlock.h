#pragma once

#include "../Engine/ProcessingBlock.h"

struct DriveControls
{
    std::atomic<bool> buffered { false };
    std::atomic<float> drive { 35 }, tone { 50 }, levelDb { 0 };
    // Metal Distortion uses tone for its low shelf and adds these three controls.
    std::atomic<float> middle { 50 }, midFrequency { 50 }, high { 50 };
};

// Shared signal path. Each pedal owns its circuit and per-channel state.
class DriveBlock : public ProcessingBlock
{
public:
    void prepare(const Spec&) final;
    void reset() noexcept final;
    void process(Audio) noexcept final;
    bool handlesBypass() const noexcept final { return true; }
    int latencySamples() const noexcept final { return delay; }

    const std::shared_ptr<DriveControls> controls = std::make_shared<DriveControls>();

protected:
    float radians = 0;
    juce::SmoothedValue<float> gain, filterCoeff, level;
    void copySettingsTo(DriveBlock&) const;

private:
    virtual void prepareCircuit(double rate) = 0;
    virtual void resetCircuit() noexcept = 0;
    virtual void updateTargets() noexcept = 0;
    virtual void processWet(Audio) noexcept = 0;

    using Oversampler = juce::dsp::Oversampling<float>;
    std::unique_ptr<Oversampler> oversampler;
    juce::dsp::DryWetMixer<float> mixer { 128 };
    static constexpr double fadeSeconds = 0.05;
    int delay = 0;
    int fadeSamples = 0;
    int remaining = 0;
};
