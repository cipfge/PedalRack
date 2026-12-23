#include "PhaserBlock.h"

void PhaserBlock::prepare(const Spec& spec)
{
    rate = spec.sampleRate;
    for (auto* value : { &speed, &mix })
        value->reset(rate, 0.02);
    reset();
}

void PhaserBlock::targets() noexcept
{
    speed.setTargetValue(0.12f * std::pow(75.0f, controls->speed.load() * 0.1f));
    mix.setTargetValue(isBypassed() ? 0.0f : 1.0f);
}

void PhaserBlock::reset() noexcept
{
    targets();
    for (auto* value : { &speed, &mix })
        value->setCurrentAndTargetValue(value->getTargetValue());
    phase = 0.25;
    channels = {};
}

void PhaserBlock::process(Audio audio) noexcept
{
    targets();
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const double sweep = 2 * std::abs(phase - 0.5);
        phase += speed.getNextValue() / rate;
        if (phase >= 1)
            phase -= 1;
        const float amount = mix.getNextValue();
        // Four first-order all-pass sections create two moving notches
        // when combined with the dry guitar.
        const double hz = std::min(rate * 0.4, 160 * std::exp2(4 * sweep));
        const auto g = static_cast<float>(std::tan(juce::MathConstants<double>::pi * hz / rate));
        const float coefficient = g / (1 + g);
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto& x = audio.getChannelPointer(ch)[n];
            auto& state = channels[ch];
            float wet = x + 0.24f * state.feedback;
            for (float& z : state.stages)
            {
                const float v = coefficient * (wet - z);
                const float low = z + v;
                z += 2 * v;
                wet = 2 * low - wet;
            }
            state.feedback = wet;
            x += amount * 0.5f * (wet - x);
        }
    }
}

std::unique_ptr<ProcessingBlock> PhaserBlock::duplicate() const
{
    auto copy = std::make_unique<PhaserBlock>();
    copy->controls->speed = controls->speed.load();
    copy->setBypassed(isBypassed());
    return copy;
}
