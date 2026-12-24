#include "BluesOverdriveBlock.h"

void BluesOverdriveBlock::prepareCircuit(double)
{
    bass = 1 - std::exp(-radians * 250);
    coupling = 1 - std::exp(-radians * 35);
    dc = 1 - std::exp(-radians * 12);
}

void BluesOverdriveBlock::updateTargets() noexcept
{
    // One gain knob drives both clipping stages.
    gain.setTargetValue(1.9f * std::pow(6.5f, controls->drive.load() * 0.01f));
    const float cutoff = 950.f * std::pow(13.f, controls->tone.load() * 0.01f);
    filterCoeff.setTargetValue(1 - std::exp(-radians * cutoff));
    const auto db = controls->levelDb.load();
    level.setTargetValue(db <= -60 ? 0.f : juce::Decibels::decibelsToGain(db));
}

void BluesOverdriveBlock::processWet(Audio high) noexcept
{
    constexpr float bias = 0.1f;
    const float idle = std::tanh(bias);
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const float stage = gain.getNextValue();
        const float tone = filterCoeff.getNextValue();
        const float output = level.getNextValue();
        for (size_t ch = 0; ch < high.getNumChannels(); ++ch)
        {
            auto& s = channels[ch];
            auto& x = high.getChannelPointer(ch)[n];
            // Trim bass before asymmetric breakup, then AC-couple the second stage.
            s.low += bass * (x - s.low);
            const float first = std::tanh(stage * (x - 0.6f * s.low) + bias) - idle;
            s.coupling += coupling * (first - s.coupling);
            const float second = 0.3f * std::tanh(stage * (first - s.coupling));
            s.top += tone * (second - s.top);
            s.dc += dc * (s.top - s.dc);
            x = output * (s.top - s.dc);
        }
    }
}

std::unique_ptr<ProcessingBlock> BluesOverdriveBlock::duplicate() const
{
    auto copy = std::make_unique<BluesOverdriveBlock>();
    copySettingsTo(*copy);
    return copy;
}
