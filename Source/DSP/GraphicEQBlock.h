#pragma once

#include "../Engine/ProcessingBlock.h"

struct EQControls
{
    static constexpr std::array frequencies { 100, 200, 400, 800, 1600, 3200, 6400 };
    static constexpr std::array keys { "hz100", "hz200", "hz400", "hz800", "hz1600", "hz3200", "hz6400", "level" };
    std::array<std::atomic<float>, keys.size()> db {};
};

class GraphicEQBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "graphicEQ"; }
    std::string_view getDisplayName() const noexcept override { return "Graphic EQ"; }
    void prepare(const Spec&) override;
    void reset() noexcept override;
    void process(Audio) noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<EQControls> controls = std::make_shared<EQControls>();

private:
    struct Filter
    {
        struct State { double band = 0, low = 0; };
        std::array<State, 2> states {};
        double g = 0;
        juce::SmoothedValue<double> damping, amount;
    };
    std::array<Filter, EQControls::frequencies.size()> filters;
    juce::SmoothedValue<float> level;
    void updateTargets() noexcept;
};
