#include "TransparentOverdriveBlock.h"

void TransparentOverdriveBlock::prepareCircuit(double)
{
    bass = 1 - std::exp(-radians * 408);
    treble = 1 - std::exp(-radians * 1600);
    bandwidth = 1 - std::exp(-radians * 10500);
}

void TransparentOverdriveBlock::updateTargets() noexcept
{
    gain.setTargetValue(controls->drive.load() * 0.01f);
    filterCoeff.setTargetValue(juce::Decibels::decibelsToGain((controls->tone.load() - 50) * 0.2f));
    const auto db = controls->levelDb.load();
    level.setTargetValue(db <= -60 ? 0.f : juce::Decibels::decibelsToGain(db));
}

void TransparentOverdriveBlock::processWet(Audio high) noexcept
{
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        // The gain pot simultaneously drives the clipped path and reduces clean feed-through.
        const float drive = gain.getNextValue();
        const float boost = 4 + 86 * drive * drive;
        const float shelf = filterCoeff.getNextValue();
        const float output = level.getNextValue();
        for (size_t ch = 0; ch < high.getNumChannels(); ++ch)
        {
            auto& s = channels[ch];
            auto& x = high.getChannelPointer(ch)[n];
            s.cleanLow += bass * (x - s.cleanLow);
            const float clipped = 0.26f * std::tanh(boost * (x - 0.85f * s.cleanLow));
            const float blend = std::lerp(x, clipped + 0.35f * s.cleanLow, drive);
            s.air += treble * (blend - s.air);
            s.top += bandwidth * (s.air + shelf * (blend - s.air) - s.top);
            x = output * s.top;
        }
    }
}

std::unique_ptr<ProcessingBlock> TransparentOverdriveBlock::duplicate() const
{
    auto copy = std::make_unique<TransparentOverdriveBlock>();
    copySettingsTo(*copy);
    return copy;
}
