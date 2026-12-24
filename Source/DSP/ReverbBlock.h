#pragma once

#include "../Engine/ProcessingBlock.h"

struct ReverbControls
{
    enum Mode { room, hall, plate, spring, modulate, dynamic, shimmer, delay };
    static constexpr std::array names { "Room", "Hall", "Plate", "Spring", "Modulate", "Dynamic", "Shimmer", "+Delay" };
    std::atomic<int> mode { hall };
    std::atomic<float> level { 3 }, tone { 5 }, time { 5 };
};

class ReverbBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "reverb"; }
    std::string_view getDisplayName() const noexcept override { return "Reverb"; }
    void prepare(const Spec&) override;
    void process(Audio) noexcept override;
    void reset() noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    double tailSeconds() const noexcept override;
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<ReverbControls> controls = std::make_shared<ReverbControls>();

private:
    struct Line
    {
        int length = 0;
        float low = 0;
        juce::SmoothedValue<float> decay;
    };
    std::array<Line, 8> lines;
    juce::AudioBuffer<float> memory;
    juce::SmoothedValue<float> mix, damping, fade;
    std::array<float, 16> dispersion {};
    double rate = 48000, phase = 0;
    float envelope = 0, release = 0;
    int mode = 0, cursor = 0, valid = 0, echo = 0, window = 0;
    void startMode(int) noexcept;
    float lastTone = 0, lastTime = 0;
    void targets(bool force = false) noexcept;
    float read(int channel, int distance) const noexcept;
};
