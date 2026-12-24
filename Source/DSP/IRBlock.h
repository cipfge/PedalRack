#pragma once

#include "../Engine/IRLoader.h"

class IRBlock final : public ProcessingBlock
{
public:
    std::string_view getTypeId() const noexcept override { return "ir"; }
    std::string_view getDisplayName() const noexcept override { return "Impulse Response"; }
    void prime() { loader->prime(); }
    void prepare(const Spec&) override;
    void process(Audio) noexcept override;
    void reset() noexcept override;
    bool handlesBypass() const noexcept override { return true; }
    double tailSeconds() const noexcept override { return loader->tail(); }
    std::unique_ptr<ProcessingBlock> duplicate() const override;

    const std::shared_ptr<IRControls> controls = std::make_shared<IRControls>();

private:
    struct Cut
    {
        juce::dsp::FirstOrderTPTFilter<float> first;
        std::array<juce::dsp::StateVariableTPTFilter<float>, 4> sections;
        std::array<juce::SmoothedValue<float>, 4> weights;
        int order = 2;
        bool fading = false;
        void reset() noexcept;
        void cutoff(float);
        juce::SmoothedValue<float> frequency, mix;
        void prepare(const Spec&, bool highPass, float hz, int slope);
        void target(float hz, int slope);
        void advance();
        float apply(int channel, float sample) noexcept;
        float amount = 0, maximum = 20000;
    };

    std::unique_ptr<IRLoader> loader = std::make_unique<IRLoader>(controls);
    juce::AudioBuffer<float> currentBuffer, previousBuffer;
    Cut low, high;
    juce::SmoothedValue<float> gain, wet, transition;
    int current = -1;
    int previous = -1;
};
