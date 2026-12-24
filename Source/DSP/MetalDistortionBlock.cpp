#include "MetalDistortionBlock.h"

void MetalDistortionBlock::prepareCircuit(double rate)
{
    tight = 1 - std::exp(-radians * 190);
    coupling = 1 - std::exp(-radians * 720);
    bandwidth = 1 - std::exp(-radians * 6500);
    lowShelf = 1 - std::exp(-radians * 100);
    highShelf = 1 - std::exp(-radians * 5500);
    for (auto* value : { &lows, &highs, &mids, &frequency })
        value->reset(rate, 0.015);
}

void MetalDistortionBlock::updateEQ() noexcept
{
    const auto trim = [](float knob) { return juce::Decibels::decibelsToGain((knob - 50) * 0.3f) - 1; };
    lows.setTargetValue(trim(controls->tone.load()));
    mids.setTargetValue(trim(controls->middle.load()));
    highs.setTargetValue(trim(controls->high.load()));
    const float hz = 200.f * std::pow(25.f, controls->midFrequency.load() * 0.01f);
    frequency.setTargetValue(std::tan(0.5f * radians * hz));
}

void MetalDistortionBlock::resetCircuit() noexcept
{
    channels = {};
    updateEQ();
    for (auto* value : { &lows, &highs, &mids, &frequency })
        value->setCurrentAndTargetValue(value->getTargetValue());
}

void MetalDistortionBlock::updateTargets() noexcept
{
    const float drive = controls->drive.load() * 0.01f;
    gain.setTargetValue(1.5f * std::pow(42.f, drive));
    filterCoeff.setTargetValue(1.5f + 8.f * drive);
    const auto db = controls->levelDb.load();
    level.setTargetValue(db <= -60 ? 0.f : juce::Decibels::decibelsToGain(db - 13));
    updateEQ();
}

void MetalDistortionBlock::processWet(Audio high) noexcept
{
    for (size_t n = 0; n < high.getNumSamples(); ++n)
    {
        const float drive = gain.getNextValue(), second = filterCoeff.getNextValue();
        const float output = level.getNextValue();
        const float low = lows.getNextValue(), mid = mids.getNextValue(), top = highs.getNextValue();
        const float g = frequency.getNextValue();
        const float a = 1 / (1 + g * (g + 1));
        for (size_t ch = 0; ch < high.getNumChannels(); ++ch)
        {
            auto& s = channels[ch];
            auto& x = high.getChannelPointer(ch)[n];
            // Tighten bass before clipping and emphasize attack between gain stages.
            s.bass += tight * (x - s.bass);
            const float first = std::tanh(drive * (x - 0.88f * s.bass));
            s.interstage += coupling * (first - s.interstage);
            const float clipped = std::tanh(second * (first - 0.55f * s.interstage));
            s.cabinet += bandwidth * (clipped - s.cabinet);

            // Post-drive shelves and a swept state-variable band pass (Q = 1).
            s.low += lowShelf * (s.cabinet - s.low);
            s.high += highShelf * (s.cabinet - s.high);
            const float shaped = s.cabinet + low * s.low + top * (s.cabinet - s.high);
            const float band = a * (s.band + g * (shaped - s.bottom));
            const float bottom = s.bottom + g * band;
            s.band = 2 * band - s.band;
            s.bottom = 2 * bottom - s.bottom;
            x = output * (shaped + mid * band);
        }
    }
}

std::unique_ptr<ProcessingBlock> MetalDistortionBlock::duplicate() const
{
    auto copy = std::make_unique<MetalDistortionBlock>();
    copySettingsTo(*copy);
    copy->controls->middle = controls->middle.load();
    copy->controls->midFrequency = controls->midFrequency.load();
    copy->controls->high = controls->high.load();
    return copy;
}
