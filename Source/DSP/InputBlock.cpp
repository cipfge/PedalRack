#include "InputBlock.h"

void InputBlock::prepare(const Spec& spec)
{
    sampleRate = spec.sampleRate;
    decay = static_cast<float>(std::exp(-1.0 / (0.010 * sampleRate)));
    level.prepare(sampleRate);
    reset();
}

void InputBlock::reset() noexcept
{
    level.reset();
    envelope = 0;
    open = false;
    gate = params.enabled.load() >= 0.5f ? 0.0f : 1.0f;
}

void InputBlock::process(Audio audio) noexcept
{
    level.process(audio);
    const bool enabled = params.enabled.load() >= 0.5f;
    if (!enabled && gate == 1.0f)
    {
        envelope = 0;
        open = false;
        return;
    }

    const float db = params.threshold.load();
    const float high = juce::Decibels::decibelsToGain(db);
    const float low = juce::Decibels::decibelsToGain(db - params.hysteresis.load(), -120.0f);
    const auto step = [this](float ms) { return static_cast<float>(1000.0 / (sampleRate * ms)); };
    const float up = step(enabled ? params.attack.load() : 5.0f);
    const float down = step(params.release.load());

    auto* left = audio.getChannelPointer(0);
    auto* right = audio.getNumChannels() == 2 ? audio.getChannelPointer(1) : nullptr;
    for (size_t i = 0; i < audio.getNumSamples(); ++i)
    {
        const float peak = std::max(std::abs(left[i]), right ? std::abs(right[i]) : 0.0f);
        envelope = std::max(peak, envelope * decay);
        open = envelope >= (open ? low : high);
        gate = (!enabled || open) ? std::min(1.0f, gate + up) : std::max(0.0f, gate - down);
        left[i] *= gate;
        if (right)
            right[i] *= gate;
    }
}
