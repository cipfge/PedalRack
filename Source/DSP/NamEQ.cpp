#include "NamEQ.h"

void NamEQ::prepare(double rate, const NamEQControls& controls)
{
    sampleRate = rate;
    for (auto& band : bands)
    {
        band.wet.reset(rate, 0.020);
        for (auto& coefficient : band.coefficients)
            coefficient.reset(rate, 0.020);
    }
    reset(controls);
}

void NamEQ::reset(const NamEQControls& controls) noexcept
{
    for (auto& band : bands)
        band.channels = {};
    update(controls, true);
}

void NamEQ::update(const NamEQControls& controls, bool immediate) noexcept
{
    constexpr std::array scales { 4.f, 3.f, 2.f };
    const bool enabled = controls.enabled.load();
    for (size_t i = 0; i < bands.size(); ++i)
    {
        const auto db = enabled ? (controls.knobs[i].load() - 5.f) * scales[i] : 0.f;
        if (immediate || db != bands[i].target)
            bands[i].setGain(i, db, sampleRate, immediate);
    }
}

void NamEQ::Band::setGain(size_t index, float db, double rate, bool immediate) noexcept
{
    // Fade to the exact input at flat settings, including during EQ bypass.
    target = db;
    if (immediate)
        wet.setCurrentAndTargetValue(db == 0 ? 0.f : 1.f);
    else
        wet.setTargetValue(db == 0 ? 0.f : 1.f);
    if (db == 0)
        return;

    // NAM's three-band tone stack, with a narrower mid cut than boost.
    using IIR = juce::dsp::IIR::ArrayCoefficients<double>;
    const auto gain = juce::Decibels::decibelsToGain(static_cast<double>(db));
    const auto c = index == 0 ? IIR::makeLowShelf(rate, 150., 0.707, gain)
                 : index == 1 ? IIR::makePeakFilter(rate, 425., db < 0 ? 1.5 : 0.7, gain)
                              : IIR::makeHighShelf(rate, std::min(1800., 0.45 * rate), 0.707, gain);
    for (size_t i = 0; i < coefficients.size(); ++i)
    {
        const double value = c[i < 3 ? i : i + 1] / c[3];
        if (immediate || wet.getCurrentValue() == 0)
            coefficients[i].setCurrentAndTargetValue(value);
        else
            coefficients[i].setTargetValue(value);
    }
}

void NamEQ::Band::process(ProcessingBlock::Audio audio) noexcept
{
    for (size_t n = 0; n < audio.getNumSamples(); ++n)
    {
        const float amount = wet.getNextValue();
        if (amount == 0)
        {
            channels = {};
            return;
        }
        const auto b0 = coefficients[0].getNextValue();
        const auto b1 = coefficients[1].getNextValue();
        const auto b2 = coefficients[2].getNextValue();
        const auto a1 = coefficients[3].getNextValue();
        const auto a2 = coefficients[4].getNextValue();
        for (size_t ch = 0; ch < audio.getNumChannels(); ++ch)
        {
            auto& s = channels[ch];
            auto& x = audio.getChannelPointer(ch)[n];
            const double y = b0 * x + b1 * s.x1 + b2 * s.x2 - a1 * s.y1 - a2 * s.y2;
            s = { x, s.x1, y, s.y1 };
            x = std::lerp(x, static_cast<float>(y), amount);
        }
    }
}

void NamEQ::process(ProcessingBlock::Audio audio, const NamEQControls& controls) noexcept
{
    update(controls, false);
    for (auto& band : bands)
        band.process(audio);
}
