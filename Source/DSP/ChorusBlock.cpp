#include "ChorusBlock.h"

void ChorusBlock::prepare(const Spec& spec)
{
    sampleRate = spec.sampleRate;
    memory.setSize(2, static_cast<int>(std::ceil(0.012 * sampleRate)) + 2);
    const double radians = juce::MathConstants<double>::twoPi / sampleRate;
    lowPass = static_cast<float>(1 - std::exp(-radians * 6500));
    highPass = static_cast<float>(1 - std::exp(-radians * 75));
    for (auto* value : { &speed, &depth, &mix })
        value->reset(sampleRate, 0.02);
    reset();
}

void ChorusBlock::targets() noexcept
{
    // Logarithmic rate taper from 0.3 to 3.5 Hz.
    speed.setTargetValue(0.3f * std::pow(3.5f / 0.3f, controls->rate.load() * 0.1f));
    depth.setTargetValue(controls->depth.load() * 0.1f);
    mix.setTargetValue(isBypassed() ? 0.0f : 1.0f);
}

void ChorusBlock::reset() noexcept
{
    targets();
    for (auto* value : { &speed, &depth, &mix })
        value->setCurrentAndTargetValue(value->getTargetValue());
    memory.clear();
    channels = {};
    cursor = 0;
    phase = 0.25;
}

void ChorusBlock::process(Audio audio) noexcept
{
    targets();
    const int size = memory.getNumSamples();
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        // A shared triangle oscillator sweeps the virtual bucket-brigade clock.
        const double triangle = 4 * std::abs(phase - 0.5) - 1;
        phase += speed.getNextValue() / sampleRate;
        if (phase >= 1)
            phase -= 1;
        const double samples = sampleRate * 0.0065 / (1 + 0.32 * triangle * depth.getNextValue());
        const int offset = static_cast<int>(samples);
        const float fraction = static_cast<float>(samples - offset);
        int read = cursor - offset;
        if (read < 0)
            read += size;
        const int previous = read == 0 ? size - 1 : read - 1;
        const float amount = mix.getNextValue();
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto& x = audio.getChannelPointer(ch)[n];
            auto& s = channels[ch];
            auto* line = memory.getWritePointer(static_cast<int>(ch));
            s.bass += highPass * (x - s.bass);
            s.input += lowPass * (x - s.bass - s.input);
            line[cursor] = std::tanh(s.input);
            const float delayed = std::lerp(line[read], line[previous], fraction);
            s.output += lowPass * (delayed - s.output);
            x += amount * (0.55f * s.output - 0.25f * x);
        }
        if (++cursor == size)
            cursor = 0;
    }
}

std::unique_ptr<ProcessingBlock> ChorusBlock::duplicate() const
{
    auto copy = std::make_unique<ChorusBlock>();
    copy->controls->rate = controls->rate.load();
    copy->controls->depth = controls->depth.load();
    copy->setBypassed(isBypassed());
    return copy;
}
