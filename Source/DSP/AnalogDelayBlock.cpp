#include "AnalogDelayBlock.h"

namespace
{
constexpr double tau = juce::MathConstants<double>::twoPi;
constexpr double modulationMs = 1.5;
constexpr float feedbackScale = 0.095f; // Keep the feedback loop below unity.
}

void AnalogDelayBlock::prepare(const Spec& spec)
{
    rate = spec.sampleRate;
    memory.setSize(2, static_cast<int>(std::ceil(rate * 0.61)) + 2);
    highPass = static_cast<float>(1 - std::exp(-tau * 65 / rate));
    glide = 1 - std::exp(-1 / (0.06 * rate));
    for (auto* value : { &feedback, &blend, &depth, &active })
        value->reset(rate, 0.015);
    reset();
}

void AnalogDelayBlock::updateTargets() noexcept
{
    feedback.setTargetValue(controls->regen.load() * feedbackScale);
    blend.setTargetValue(controls->mix.load() * 0.1f);
    depth.setTargetValue(controls->mod.load() ? 1.0f : 0.0f);
    active.setTargetValue(isBypassed() ? 0.0f : 1.0f);
}

void AnalogDelayBlock::reset() noexcept
{
    updateTargets();
    for (auto* value : { &feedback, &blend, &depth, &active })
        value->setCurrentAndTargetValue(value->getTargetValue());
    // The valid count masks all old samples, including on a live lane switch.
    filters = {};
    writeIndex = valid = 0;
    phase = 0;
    delay = controls->timeMs.load();
}

double AnalogDelayBlock::tailSeconds() const noexcept
{
    if (isBypassed() || controls->mix.load() == 0)
        return 0;
    const auto gain = controls->regen.load() * feedbackScale;
    const double repeats = gain > 0 ? 1 + std::ceil(std::log(0.001) / std::log(gain)) : 1;
    return repeats * (controls->timeMs.load() + modulationMs) * 0.001 + 0.03;
}

void AnalogDelayBlock::process(Audio audio) noexcept
{
    updateTargets();
    const int size = memory.getNumSamples();
    const double target = controls->timeMs.load();
    // Longer clock periods in a bucket-brigade delay reduce the useful bandwidth.
    const double cutoff = 5800 - 4.5 * target;
    const auto lp = static_cast<float>(1 - std::exp(-tau * cutoff / rate));
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const float wet = active.getNextValue() * blend.getNextValue();
        const float regen = feedback.getNextValue();
        delay += glide * (target - delay);
        const double samples = (delay + depth.getNextValue() * modulationMs * std::sin(phase)) * (rate * 0.001);
        phase += tau * 0.8 / rate;
        if (phase >= tau)
            phase -= tau;

        if (active.getCurrentValue() == 0)
        {
            // Invalidate old echoes without clearing a large buffer on bypass.
            valid = 0;
            filters = {};
            continue;
        }
        const int offset = static_cast<int>(samples);
        const float fraction = static_cast<float>(samples - offset);
        int read = writeIndex - offset;
        if (read < 0)
            read += size;
        const int previous = read == 0 ? size - 1 : read - 1;
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto* line = memory.getWritePointer(static_cast<int>(ch));
            auto& input = audio.getChannelPointer(ch)[n];
            const float a = valid >= offset ? line[read] : 0;
            const float b = valid > offset ? line[previous] : 0;
            const float tap = a + fraction * (b - a);
            auto& f = filters[ch];
            f.bass += highPass * (tap - f.bass);
            f.low += lp * (tap - f.bass - f.low);
            f.smooth += lp * (f.low - f.smooth);
            line[writeIndex] = std::tanh(input + regen * f.smooth);
            input += wet * (f.smooth - input);
        }
        valid = std::min(size, valid + 1);
        if (++writeIndex == size)
            writeIndex = 0;
    }
}

std::unique_ptr<ProcessingBlock> AnalogDelayBlock::duplicate() const
{
    auto copy = std::make_unique<AnalogDelayBlock>();
    copy->controls->regen = controls->regen.load();
    copy->controls->mix = controls->mix.load();
    copy->controls->timeMs = controls->timeMs.load();
    copy->controls->mod = controls->mod.load();
    copy->setBypassed(isBypassed());
    return copy;
}
