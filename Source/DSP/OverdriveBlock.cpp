#include "OverdriveBlock.h"

void OverdriveBlock::prepareCircuit(double)
{
    bassCoeff = 1.0f - std::exp(-radians * 600.0f);
}

void OverdriveBlock::updateTargets() noexcept
{
    const auto db = controls->levelDb.load();
    gain.setTargetValue(juce::Decibels::decibelsToGain(controls->drive.load() * 0.32f));
    const auto cutoff = 900.0f * std::pow(12.0f, controls->tone.load() * 0.01f);
    filterCoeff.setTargetValue(1.0f - std::exp(-radians * cutoff));
    level.setTargetValue(0.25f * juce::Decibels::decibelsToGain(db));
}

void OverdriveBlock::processWet(Audio high) noexcept
{
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const auto boost = gain.getNextValue();
        const auto alpha = filterCoeff.getNextValue();
        const auto output = level.getNextValue();
        for (size_t c = 0; c < high.getNumChannels(); ++c)
        {
            auto& state = channels[c];
            auto& sample = high.getChannelPointer(c)[n];
            state.bass += bassCoeff * (sample - state.bass);
            const float clipped = std::tanh(boost * (sample - 0.75f * state.bass)) + 0.75f * state.bass;
            state.treble += alpha * (clipped - state.treble);
            sample = output * state.treble;
        }
    }
}

std::unique_ptr<ProcessingBlock> OverdriveBlock::duplicate() const
{
    auto copy = std::make_unique<OverdriveBlock>();
    copySettingsTo(*copy);
    copy->controls->tone = controls->tone.load();
    return copy;
}
