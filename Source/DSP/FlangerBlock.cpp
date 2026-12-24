#include "FlangerBlock.h"

void FlangerBlock::prepare(const Spec& spec)
{
    rate = spec.sampleRate;
    memory.setSize(2, static_cast<int>(std::ceil(0.0128 * rate)) + 3);
    cutoff = static_cast<float>(1 - std::exp(-juce::MathConstants<double>::twoPi * 7200 / rate));
    for (auto* value : { &speed, &mix, &manual, &width, &regen })
        value->reset(rate, 0.02);
    reset();
}

void FlangerBlock::targets() noexcept
{
    speed.setTargetValue(0.1f * std::pow(100.0f, controls->speed.load() * 0.1f));
    mix.setTargetValue(isBypassed() ? 0.0f : 1.0f);
    manual.setTargetValue(controls->manual.load() * 0.1f);
    width.setTargetValue(controls->width.load() * 0.1f);
    regen.setTargetValue(controls->regen.load() * 0.092f);
}

void FlangerBlock::reset() noexcept
{
    targets();
    for (auto* value : { &speed, &mix, &manual, &width, &regen })
        value->setCurrentAndTargetValue(value->getTargetValue());
    phase = 0.25;
    memory.clear();
    low = {};
    cursor = 0;
}

void FlangerBlock::process(Audio audio) noexcept
{
    targets();
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const double sweep = 2 * std::abs(phase - 0.5);
        phase += speed.getNextValue() / rate;
        if (phase >= 1)
            phase -= 1;
        const float amount = mix.getNextValue();
        // Manual sets the clock position. Width blends toward a full
        // triangle sweep over five octaves of delay (12.8 to 0.4 ms).
        const double position = std::lerp(static_cast<double>(manual.getNextValue()), sweep,
                                          static_cast<double>(width.getNextValue()));
        const double samples = 0.0128 * rate * std::exp2(-5 * position);
        const int offset = static_cast<int>(samples);
        const float fraction = static_cast<float>(samples - offset);
        const int size = memory.getNumSamples();
        int read = cursor - offset;
        if (read < 0)
            read += size;
        const int previous = read == 0 ? size - 1 : read - 1;
        const int older = previous == 0 ? size - 1 : previous - 1;
        const int newer = read + 1 == size ? 0 : read + 1;
        // Four-point Lagrange interpolation around the fractional delay.
        const float curve = fraction * (1 - fraction) / 6;
        const float feedback = regen.getNextValue();
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto& x = audio.getChannelPointer(ch)[n];
            auto* line = memory.getWritePointer(static_cast<int>(ch));
            const float a = line[read], b = line[previous];
            const float tap = std::lerp(a, b, fraction)
                + curve * ((2 - fraction) * (2 * a - line[newer] - b)
                         + (1 + fraction) * (2 * b - a - line[older]));
            low[ch] += cutoff * (tap - low[ch]);
            line[cursor] = std::tanh(x + feedback * low[ch]);
            x += amount * (0.5f * low[ch] - 0.35f * x);
        }
        if (++cursor == size)
            cursor = 0;
    }
}

std::unique_ptr<ProcessingBlock> FlangerBlock::duplicate() const
{
    auto copy = std::make_unique<FlangerBlock>();
    copy->controls->speed = controls->speed.load();
    copy->controls->manual = controls->manual.load();
    copy->controls->width = controls->width.load();
    copy->controls->regen = controls->regen.load();
    copy->setBypassed(isBypassed());
    return copy;
}
